/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "arch/paging.h"
#include "kernel/arch/x86_64/isr.h"
#include "kernel/ui/fb.h"
#include "kernel/ui/terminal.h"
#include "kernel/mem/pmm.h"
#include "kernel/proc/task.h"
#include "asm/dbg.h"
#include <stdint.h>

extern void terminal_update(void);

/* ----------------------------------------------------------------------
   Layout of the 64-bit tables
   ----------------------------------------------------------------------
   Four-level paging: PML4 -> PDPT -> PD -> PT, with 4 KiB pages everywhere
   (large pages would make the per-page guard pages and the per-task private
   page tables much coarser). Every address GannetOS maps lives below
   512 GiB, so PML4[0] is the only top-level entry ever used, and each
   "directory" handed around the kernel is simply the physical address of a
   PML4 table whose PML4[0] points at that directory's own PDPT.

   Tables are allocated from the same frame pool (pmm.c) that backs private
   task pages, instead of static arrays: a 4-level hierarchy for 8 tasks
   would otherwise cost a few hundred KiB of .bss, and .bss is squeezed
   between 1 MiB and the fixed app region at 2 MiB.

   The kernel identity-maps the first 64 MiB (as the 32-bit kernel does)
   plus the framebuffer. A task's directory is a private PML4 + PDPT whose
   entries initially point at the kernel's page directories. When a task
   needs a private page, the page directory covering it is first copied
   (copy-on-write at table granularity), then the page table under it is
   copied the same way - exactly the scheme the 32-bit paging.c uses one
   level up. Which tables belong to which directory is tracked in a small
   registry, so freeing a task never frees a table it merely shares.
   ---------------------------------------------------------------------- */

#define PAGE_ENTRIES 512
#define ADDR_MASK 0x000FFFFFFFFFF000ull

#define PAGING_IDENTITY_LOW_BYTES (64u * 1024u * 1024u)

#define MAX_TASK_DIRECTORIES 8
#define MAX_OWNED_TABLES 192

typedef uint64_t pte_t;

static uintptr_t kernel_pml4;
static uintptr_t kernel_pdpt;

static struct
{
    uintptr_t table;
    uintptr_t owner; /* directory (PML4 address) this table belongs to */
} owned[MAX_OWNED_TABLES];

static struct
{
    uintptr_t pml4;
    uintptr_t pdpt;
    uint8_t used;
} dirs[MAX_TASK_DIRECTORIES];

static int g_paging_enabled = 0;

static pte_t *alloc_table(uintptr_t owner)
{
    for (int i = 0; i < MAX_OWNED_TABLES; i++)
    {
        if (owned[i].owner == 0)
        {
            uint32_t frame = pmm_alloc_frame();
            if (frame == 0)
            {
                return 0;
            }
            owned[i].table = frame;
            owned[i].owner = owner;
            return (pte_t *)(uintptr_t)frame;
        }
    }
    return 0;
}

static uintptr_t table_owner(const pte_t *table)
{
    for (int i = 0; i < MAX_OWNED_TABLES; i++)
    {
        if (owned[i].owner != 0 && owned[i].table == (uintptr_t)table)
        {
            return owned[i].owner;
        }
    }
    return 0;
}

static void free_table(pte_t *table)
{
    for (int i = 0; i < MAX_OWNED_TABLES; i++)
    {
        if (owned[i].owner != 0 && owned[i].table == (uintptr_t)table)
        {
            owned[i].owner = 0;
            owned[i].table = 0;
            pmm_free_frame((uint32_t)(uintptr_t)table);
            return;
        }
    }
}

static pte_t *pdpt_of(uintptr_t dir)
{
    return (pte_t *)(uintptr_t)(((pte_t *)dir)[0] & ADDR_MASK);
}

/* Returns the page directory covering pdpt_idx as a table owned by dir,
   copying a shared one (or creating a fresh one) first if necessary. */
static pte_t *private_pd(uintptr_t dir, uint32_t pdpt_idx, uint64_t extra_flags)
{
    pte_t *pdpt = pdpt_of(dir);
    pte_t entry = pdpt[pdpt_idx];

    if (entry & PAGE_PRESENT)
    {
        pte_t *pd = (pte_t *)(uintptr_t)(entry & ADDR_MASK);
        if (table_owner(pd) == dir)
        {
            return pd;
        }
        pte_t *copy = alloc_table(dir);
        if (!copy)
        {
            return 0;
        }
        for (int i = 0; i < PAGE_ENTRIES; i++)
        {
            copy[i] = pd[i];
        }
        pdpt[pdpt_idx] = (uint64_t)(uintptr_t)copy | PAGE_PRESENT | PAGE_RW | extra_flags;
        return copy;
    }

    pte_t *fresh = alloc_table(dir);
    if (!fresh)
    {
        return 0;
    }
    pdpt[pdpt_idx] = (uint64_t)(uintptr_t)fresh | PAGE_PRESENT | PAGE_RW | extra_flags;
    return fresh;
}

static void identity_map_range(uint64_t phys_start, uint64_t length, uint64_t flags)
{
    uint64_t start = phys_start & ~(uint64_t)(PAGE_SIZE - 1);
    uint64_t end = (phys_start + length + PAGE_SIZE - 1) & ~(uint64_t)(PAGE_SIZE - 1);

    for (uint64_t addr = start; addr < end; addr += PAGE_SIZE)
    {
        uint32_t pdpt_idx = (uint32_t)((addr >> 30) & 0x1FF);
        uint32_t pd_idx = (uint32_t)((addr >> 21) & 0x1FF);
        uint32_t pt_idx = (uint32_t)((addr >> 12) & 0x1FF);

        pte_t *pd = private_pd(kernel_pml4, pdpt_idx, 0);
        if (!pd)
        {
            goto out_of_tables;
        }
        if (!(pd[pd_idx] & PAGE_PRESENT))
        {
            pte_t *pt = alloc_table(kernel_pml4);
            if (!pt)
            {
                goto out_of_tables;
            }
            pd[pd_idx] = (uint64_t)(uintptr_t)pt | PAGE_PRESENT | PAGE_RW;
        }
        pte_t *pt = (pte_t *)(uintptr_t)(pd[pd_idx] & ADDR_MASK);
        pt[pt_idx] = addr | flags | PAGE_PRESENT;
    }
    return;

out_of_tables:
    terminal_puts("paging_init: out of page-table frames\n", TERMINAL_LIGHT_RED);
    terminal_update();
    for (;;)
    {
        asm volatile("cli; hlt");
    }
}

void paging_mark_kernel_region_user(uintptr_t vaddr, uintptr_t length)
{
    uintptr_t start = vaddr & ~(uintptr_t)(PAGE_SIZE - 1);
    uintptr_t end = (vaddr + length + PAGE_SIZE - 1) & ~(uintptr_t)(PAGE_SIZE - 1);

    ((pte_t *)kernel_pml4)[0] |= PAGE_USER;

    for (uintptr_t addr = start; addr < end; addr += PAGE_SIZE)
    {
        pte_t *pdpt = pdpt_of(kernel_pml4);
        uint32_t pdpt_idx = (uint32_t)((addr >> 30) & 0x1FF);
        if (!(pdpt[pdpt_idx] & PAGE_PRESENT))
        {
            continue;
        }
        pdpt[pdpt_idx] |= PAGE_USER;
        pte_t *pd = (pte_t *)(uintptr_t)(pdpt[pdpt_idx] & ADDR_MASK);
        uint32_t pd_idx = (uint32_t)((addr >> 21) & 0x1FF);
        if (!(pd[pd_idx] & PAGE_PRESENT))
        {
            continue;
        }
        pd[pd_idx] |= PAGE_USER;
        pte_t *pt = (pte_t *)(uintptr_t)(pd[pd_idx] & ADDR_MASK);
        uint32_t pt_idx = (uint32_t)((addr >> 12) & 0x1FF);
        if (pt[pt_idx] & PAGE_PRESENT)
        {
            pt[pt_idx] |= PAGE_USER;
        }
    }
}

void paging_get_directory_entries(uintptr_t dir_phys, uintptr_t vaddr,
                                  uint32_t *pde_out, uint32_t *pte_out)
{
    uint64_t pde = 0;
    uint64_t pte = 0;

    if (dir_phys && (((pte_t *)dir_phys)[0] & PAGE_PRESENT))
    {
        pte_t *pdpt = pdpt_of(dir_phys);
        pte_t pdpte = pdpt[(vaddr >> 30) & 0x1FF];
        if (pdpte & PAGE_PRESENT)
        {
            pte_t *pd = (pte_t *)(uintptr_t)(pdpte & ADDR_MASK);
            pde = pd[(vaddr >> 21) & 0x1FF];
            if (pde & PAGE_PRESENT)
            {
                pte_t *pt = (pte_t *)(uintptr_t)(pde & ADDR_MASK);
                pte = pt[(vaddr >> 12) & 0x1FF];
            }
        }
    }

    if (pde_out)
    {
        *pde_out = (uint32_t)pde;
    }
    if (pte_out)
    {
        *pte_out = (uint32_t)pte;
    }
}

void paging_unmap_page(uintptr_t vaddr)
{
    uintptr_t addr = vaddr & ~(uintptr_t)(PAGE_SIZE - 1);
    pte_t *pdpt = pdpt_of(kernel_pml4);
    pte_t pdpte = pdpt[(addr >> 30) & 0x1FF];
    if (!(pdpte & PAGE_PRESENT))
    {
        return;
    }
    pte_t *pd = (pte_t *)(uintptr_t)(pdpte & ADDR_MASK);
    pte_t pde = pd[(addr >> 21) & 0x1FF];
    if (!(pde & PAGE_PRESENT))
    {
        return;
    }
    pte_t *pt = (pte_t *)(uintptr_t)(pde & ADDR_MASK);
    pt[(addr >> 12) & 0x1FF] &= ~(uint64_t)PAGE_PRESENT;
    asm volatile("invlpg (%0)" : : "r"(addr) : "memory");
}

/* ---------------------------------------------------------------------- */

static void put_hex64(uint64_t v)
{
    static const char hex[] = "0123456789ABCDEF";
    terminal_puts("0x", TERMINAL_WHITE);
    for (int i = 60; i >= 0; i -= 4)
    {
        terminal_putchar(hex[(v >> i) & 0xF], TERMINAL_WHITE);
    }
}

static void put_hex8(uint8_t value)
{
    static const char hex[] = "0123456789ABCDEF";
    terminal_putchar(hex[value >> 4], TERMINAL_WHITE);
    terminal_putchar(hex[value & 0x0f], TERMINAL_WHITE);
}

/* Runs on the #DF IST stack (see gdt.c / isr_df_stub). Never returns. */
void df_fault_handler(void)
{
    dbg_str("DOUBLE FAULT\n");
    terminal_puts("\n*** DOUBLE FAULT ***\n", TERMINAL_LIGHT_RED);
    terminal_puts("task ", TERMINAL_WHITE);
    put_hex64((uint64_t)task_current_id());
    terminal_puts(" likely overran its own stack past the guard page -\n"
                  "the original fault couldn't be delivered on that stack,\n"
                  "so this ran on a separate emergency stack instead.\n",
                  TERMINAL_WHITE);
    terminal_puts("system halted.\n", TERMINAL_LIGHT_RED);
    terminal_update();
    for (;;)
    {
        asm volatile("cli; hlt");
    }
}

void page_fault_handler(struct isr_frame *f)
{
    uint64_t fault_addr;
    asm volatile("mov %%cr2, %0" : "=r"(fault_addr));
    uint64_t error_code = f->error_code;
    int from_ring3 = (error_code & 0x4) != 0;

    dbg_str("PAGE FAULT\n");
    dbg_line("  addr(lo)=", (uint32_t)fault_addr);
    dbg_line("  rip(lo)=", (uint32_t)f->rip);
    dbg_line("  err=", (uint32_t)error_code);

    if (from_ring3)
    {
        uint32_t pde, pte, rip_pde, rip_pte;
        paging_get_directory_entries(task_current_cr3(), (uintptr_t)fault_addr, &pde, &pte);
        paging_get_directory_entries(task_current_cr3(), (uintptr_t)f->rip, &rip_pde, &rip_pte);

        terminal_puts("\n*** ring3 task killed: page fault at ", TERMINAL_LIGHT_RED);
        put_hex64(fault_addr);
        terminal_puts(error_code & 0x2 ? " (write)" : " (read)", TERMINAL_LIGHT_RED);
        terminal_puts(", faulting instruction at ", TERMINAL_LIGHT_RED);
        put_hex64(f->rip);
        terminal_puts(" (", TERMINAL_LIGHT_RED);
        terminal_puts(error_code & 0x1 ? "protection" : "not-present", TERMINAL_LIGHT_RED);
        terminal_puts(error_code & 0x10 ? ", instruction-fetch" : ", data", TERMINAL_LIGHT_RED);
        terminal_puts(")\nPDE=", TERMINAL_WHITE);
        put_hex64(pde);
        terminal_puts(" PTE=", TERMINAL_WHITE);
        put_hex64(pte);
        terminal_puts(" RIP_PDE=", TERMINAL_WHITE);
        put_hex64(rip_pde);
        terminal_puts(" RIP_PTE=", TERMINAL_WHITE);
        put_hex64(rip_pte);
        terminal_puts("\nUSER_RSP=", TERMINAL_WHITE);
        put_hex64(f->rsp);
        terminal_puts(" RAX=", TERMINAL_WHITE);
        put_hex64(f->rax);
        terminal_puts(" RDI=", TERMINAL_WHITE);
        put_hex64(f->rdi);
        terminal_puts(" RSI=", TERMINAL_WHITE);
        put_hex64(f->rsi);
        terminal_puts("\nRIP bytes:", TERMINAL_WHITE);
        for (int offset = -8; offset <= 8; offset++)
        {
            uintptr_t address = (uintptr_t)f->rip + (uintptr_t)(intptr_t)offset;
            uint32_t p1, p2;
            paging_get_directory_entries(task_current_cr3(), address, &p1, &p2);
            if (!(p2 & PAGE_PRESENT))
            {
                continue; /* never fault again while reporting a fault */
            }
            terminal_putchar(' ', TERMINAL_WHITE);
            put_hex8(*(const uint8_t *)address);
        }
        terminal_puts(" ***\n", TERMINAL_LIGHT_RED);
        task_exit();
    }

    terminal_puts("\n*** PAGE FAULT ***\n", TERMINAL_LIGHT_RED);
    terminal_puts("fault address: ", TERMINAL_WHITE);
    put_hex64(fault_addr);
    terminal_putchar('\n', TERMINAL_WHITE);
    terminal_puts("faulting rip: ", TERMINAL_WHITE);
    put_hex64(f->rip);
    terminal_putchar('\n', TERMINAL_WHITE);
    terminal_puts("error code: ", TERMINAL_WHITE);
    put_hex64(error_code);
    terminal_puts("  (", TERMINAL_WHITE);
    terminal_puts(error_code & 0x1 ? "present" : "not-present", TERMINAL_WHITE);
    terminal_puts(error_code & 0x2 ? ", write" : ", read", TERMINAL_WHITE);
    terminal_puts(error_code & 0x4 ? ", user" : ", kernel", TERMINAL_WHITE);
    if (error_code & 0x8)
    {
        terminal_puts(", reserved-bit-violation", TERMINAL_WHITE);
    }
    if (error_code & 0x10)
    {
        terminal_puts(", instruction-fetch", TERMINAL_WHITE);
    }
    terminal_puts(")\n", TERMINAL_WHITE);
    terminal_puts("this is a kernel-mode fault - a genuine kernel bug, halting.\n", TERMINAL_LIGHT_RED);
    terminal_update();
    for (;;)
    {
        asm volatile("cli; hlt");
    }
}

/* ---------------------------------------------------------------------- */

void paging_init(void)
{
    /* The frame pool must be ready first: the tables below come from it. */
    pmm_init();

    pte_t *pml4 = (pte_t *)(uintptr_t)pmm_alloc_frame();
    pte_t *pdpt = (pte_t *)(uintptr_t)pmm_alloc_frame();
    if (!pml4 || !pdpt)
    {
        terminal_puts("paging_init: no frames for the top-level tables\n", TERMINAL_LIGHT_RED);
        terminal_update();
        for (;;)
        {
            asm volatile("cli; hlt");
        }
    }
    kernel_pml4 = (uintptr_t)pml4;
    kernel_pdpt = (uintptr_t)pdpt;
    pml4[0] = (uint64_t)kernel_pdpt | PAGE_PRESENT | PAGE_RW;

    identity_map_range(0, PAGING_IDENTITY_LOW_BYTES, PAGE_RW);

    /* Same reasoning as the 32-bit kernel: the VBE linear framebuffer lives
       far above RAM, and the terminal's own pixel writes would fault
       without a mapping for it once these tables are live. */
    uint64_t fb_bytes = (uint64_t)fb_info.height * fb_info.pitch;
    identity_map_range(fb_info.phys_base, fb_bytes, PAGE_RW);

    asm volatile("mov %0, %%cr3" : : "r"(kernel_pml4) : "memory");
    g_paging_enabled = 1;
}

int paging_enabled(void)
{
    return g_paging_enabled;
}

uintptr_t paging_kernel_directory_phys(void)
{
    return kernel_pml4;
}

uintptr_t paging_clone_kernel_directory(void)
{
    int slot = -1;
    for (int i = 0; i < MAX_TASK_DIRECTORIES; i++)
    {
        if (!dirs[i].used)
        {
            slot = i;
            break;
        }
    }
    if (slot < 0)
    {
        terminal_puts("paging_clone_kernel_directory: directory pool exhausted - "
                      "raise MAX_TASK_DIRECTORIES\n",
                      TERMINAL_LIGHT_RED);
        return 0;
    }

    pte_t *pml4 = (pte_t *)(uintptr_t)pmm_alloc_frame();
    pte_t *pdpt = (pte_t *)(uintptr_t)pmm_alloc_frame();
    if (!pml4 || !pdpt)
    {
        if (pml4)
        {
            pmm_free_frame((uint32_t)(uintptr_t)pml4);
        }
        if (pdpt)
        {
            pmm_free_frame((uint32_t)(uintptr_t)pdpt);
        }
        return 0;
    }

    pte_t *kpml4 = (pte_t *)kernel_pml4;
    pte_t *kpdpt = (pte_t *)kernel_pdpt;
    for (int i = 0; i < PAGE_ENTRIES; i++)
    {
        pml4[i] = kpml4[i];
        pdpt[i] = kpdpt[i];
    }
    /* This directory's PML4[0] must reach ITS OWN PDPT, not the kernel's,
       so private page directories can be swapped in without affecting
       anyone else. The U bit is needed for any ring3 mapping beneath it. */
    pml4[0] = (uint64_t)(uintptr_t)pdpt | PAGE_PRESENT | PAGE_RW | PAGE_USER;

    dirs[slot].pml4 = (uintptr_t)pml4;
    dirs[slot].pdpt = (uintptr_t)pdpt;
    dirs[slot].used = 1;
    return (uintptr_t)pml4;
}

void paging_free_directory(uintptr_t dir_phys)
{
    for (int i = 0; i < MAX_TASK_DIRECTORIES; i++)
    {
        if (dirs[i].used && dirs[i].pml4 == dir_phys)
        {
            pmm_free_frame((uint32_t)dirs[i].pml4);
            pmm_free_frame((uint32_t)dirs[i].pdpt);
            dirs[i].used = 0;
            dirs[i].pml4 = 0;
            dirs[i].pdpt = 0;
            return;
        }
    }
}

void paging_switch_directory(uintptr_t phys_addr)
{
    asm volatile("mov %0, %%cr3" : : "r"(phys_addr) : "memory");
}

uintptr_t paging_map_private_page(uintptr_t dir_phys, uintptr_t vaddr)
{
    uint32_t pdpt_idx = (uint32_t)((vaddr >> 30) & 0x1FF);
    uint32_t pd_idx = (uint32_t)((vaddr >> 21) & 0x1FF);
    uint32_t pt_idx = (uint32_t)((vaddr >> 12) & 0x1FF);

    pte_t *pd = private_pd(dir_phys, pdpt_idx, PAGE_USER);
    if (!pd)
    {
        return 0;
    }

    pte_t pde = pd[pd_idx];
    pte_t *pt;
    if ((pde & PAGE_PRESENT) && table_owner((pte_t *)(uintptr_t)(pde & ADDR_MASK)) == dir_phys)
    {
        pt = (pte_t *)(uintptr_t)(pde & ADDR_MASK);
    }
    else
    {
        pt = alloc_table(dir_phys);
        if (!pt)
        {
            return 0;
        }
        if (pde & PAGE_PRESENT)
        {
            const pte_t *existing = (const pte_t *)(uintptr_t)(pde & ADDR_MASK);
            for (int j = 0; j < PAGE_ENTRIES; j++)
            {
                pt[j] = existing[j];
            }
        }
        pd[pd_idx] = (uint64_t)(uintptr_t)pt | PAGE_PRESENT | PAGE_RW | PAGE_USER;
    }

    uint32_t frame = pmm_alloc_frame();
    if (frame == 0)
    {
        return 0;
    }
    pt[pt_idx] = (uint64_t)frame | PAGE_PRESENT | PAGE_RW | PAGE_USER;
    return frame;
}

void paging_free_private_pages(uintptr_t dir_phys)
{
    pte_t *pdpt = pdpt_of(dir_phys);

    for (uint32_t i = 0; i < PAGE_ENTRIES; i++)
    {
        if (!(pdpt[i] & PAGE_PRESENT))
        {
            continue;
        }
        pte_t *pd = (pte_t *)(uintptr_t)(pdpt[i] & ADDR_MASK);
        if (table_owner(pd) != dir_phys)
        {
            continue; /* a kernel (or other task's) directory we only share */
        }

        for (uint32_t j = 0; j < PAGE_ENTRIES; j++)
        {
            if (!(pd[j] & PAGE_PRESENT))
            {
                continue;
            }
            pte_t *pt = (pte_t *)(uintptr_t)(pd[j] & ADDR_MASK);
            if (table_owner(pt) != dir_phys)
            {
                continue;
            }
            for (uint32_t k = 0; k < PAGE_ENTRIES; k++)
            {
                if (pt[k] & PAGE_PRESENT)
                {
                    pmm_free_frame((uint32_t)(pt[k] & ADDR_MASK));
                }
            }
            free_table(pt);
            pd[j] = 0;
        }

        free_table(pd);
        pdpt[i] = 0;
    }
}

void paging_share_pde(uintptr_t dst_dir_phys, uintptr_t src_dir_phys, uintptr_t vaddr)
{
    uint32_t pdpt_idx = (uint32_t)((vaddr >> 30) & 0x1FF);
    uint32_t pd_idx = (uint32_t)((vaddr >> 21) & 0x1FF);

    pte_t src_pdpte = pdpt_of(src_dir_phys)[pdpt_idx];
    if (!(src_pdpte & PAGE_PRESENT))
    {
        return;
    }
    const pte_t *src_pd = (const pte_t *)(uintptr_t)(src_pdpte & ADDR_MASK);

    pte_t *dst_pd = private_pd(dst_dir_phys, pdpt_idx, PAGE_USER);
    if (!dst_pd)
    {
        return;
    }
    dst_pd[pd_idx] = src_pd[pd_idx];
}