/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "kernel/arch/aarch64/mmu.h"
#include "kernel/arch/aarch64/board.h"
#include "kernel/arch/aarch64/mmu_desc.h"

static uint64_t l1_table[512] __attribute__((aligned(4096)));
static uint64_t l2_table[512] __attribute__((aligned(4096)));   /* covers 0..1 GiB */

#define MAX_ASPACES 9

/* Four 4 KiB tables per address space: its own level 1, a copy of the kernel's
   first-GiB level 2 with the app block remapped for EL0, and the level 2 and
   level 3 tables that reach the private page at 1 GiB. */
typedef struct
{
    uint64_t l1[512];
    uint64_t l2_low[512];
    uint64_t l2_priv[512];
    uint64_t l3_priv[512];
    int used;
} __attribute__((aligned(4096))) aspace_t;

/* The struct's own alignment matters, not just the array's: a translation
   table pointer holds only address bits 47:12, so a table that is not 4 KiB
   aligned is silently read from the wrong place. Without the attribute above
   the struct is 16392 bytes and every address space after the first is
   misaligned. */
_Static_assert(sizeof(aspace_t) % 4096 == 0, "address spaces must stay 4 KiB aligned in an array");

static aspace_t aspaces[MAX_ASPACES];

#define SCTLR_M (1ull << 0)
#define SCTLR_C (1ull << 2)
#define SCTLR_I (1ull << 12)

int mmu_enable(uintptr_t nc_start, uintptr_t nc_bytes)
{
    uintptr_t nc_first = 0, nc_last = 0;
    if (nc_bytes)
    {
        if (nc_start + nc_bytes > MMU_L1_BLOCK_BYTES)
        {
            return -1;
        }
        nc_first = nc_start >> 21;
        nc_last = (nc_start + nc_bytes - 1) >> 21;
    }

    for (unsigned i = 0; i < 512; i++)
    {
        uint64_t pa = (uint64_t)i << 21;
        unsigned attr = (pa >= BOARD_LOW_DEVICE_BASE) ? MMU_ATTR_DEVICE : MMU_ATTR_NORMAL;
        if (nc_bytes && i >= nc_first && i <= nc_last)
        {
            attr = MMU_ATTR_NC;
        }
        if (pa >= DMA_POOL_BASE && pa < DMA_POOL_BASE + DMA_POOL_BYTES)
        {
            attr = MMU_ATTR_NC;
        }
        l2_table[i] = mmu_l2_block(pa, attr);
    }
    for (unsigned i = 0; i < 512; i++)
    {
        l1_table[i] = 0;
    }
    l1_table[0] = mmu_table_desc((uint64_t)(uintptr_t)l2_table);
    l1_table[3] = mmu_l1_block(3ull * MMU_L1_BLOCK_BYTES, MMU_ATTR_DEVICE);
#if defined(BOARD_RPI4)
    /* The PCIe controller's memory window: PCI devices (the VL805 USB
       controller) appear here. See pcie.c. */
    l1_table[24] = mmu_l1_block(24ull * MMU_L1_BLOCK_BYTES, MMU_ATTR_DEVICE);
#endif

    uint64_t mmfr0;
    __asm__ volatile("mrs %0, id_aa64mmfr0_el1" : "=r"(mmfr0));
    uint64_t ips = mmfr0 & 0xF;
    if (ips > 5)
    {
        ips = 5;
    }

    /* T0SZ=25: 39-bit VA, walk starts at level 1. IRGN0/ORGN0=1: table walks
       are write-back cacheable. SH0=3: inner shareable. TG0=0: 4 KiB pages.
       EPD1=1: no walks for the upper (TTBR1) half, we never use it. */
    uint64_t tcr = 25ull | (1ull << 8) | (1ull << 10) | (3ull << 12) |
                   (1ull << 23) | (ips << 32);

    __asm__ volatile(
        "msr mair_el1, %0\n"
        "msr tcr_el1, %1\n"
        "msr ttbr0_el1, %2\n"
        "isb\n"
        "tlbi vmalle1\n"
        "ic iallu\n"
        "dsb sy\n"
        "isb\n"
        :: "r"((uint64_t)MMU_MAIR_VALUE), "r"(tcr), "r"((uint64_t)(uintptr_t)l1_table)
        : "memory");

    uint64_t sctlr;
    __asm__ volatile("mrs %0, sctlr_el1" : "=r"(sctlr));
    sctlr |= SCTLR_M | SCTLR_C | SCTLR_I;
    sctlr &= ~(1ull << 1);                 /* A: allow unaligned normal accesses */
    __asm__ volatile("msr sctlr_el1, %0\nisb" :: "r"(sctlr) : "memory");
    return 0;
}

uint64_t mmu_kernel_ttbr0(void)
{
    return (uint64_t)(uintptr_t)l1_table;
}

uint64_t mmu_aspace_create(uint64_t app_block_pa, uint64_t private_pa)
{
    aspace_t *a = 0;
    for (int i = 0; i < MAX_ASPACES; i++)
    {
        if (!aspaces[i].used)
        {
            a = &aspaces[i];
            break;
        }
    }
    if (!a)
    {
        return 0;
    }
    a->used = 1;
    for (int i = 0; i < 512; i++)
    {
        a->l1[i] = l1_table[i];
        a->l2_low[i] = l2_table[i];
        a->l2_priv[i] = 0;
        a->l3_priv[i] = 0;
    }
    a->l1[0] = mmu_table_desc((uint64_t)(uintptr_t)a->l2_low);
    a->l2_low[(app_block_pa >> 21) & 511] = mmu_l2_block_user(app_block_pa);

    a->l1[1] = mmu_table_desc((uint64_t)(uintptr_t)a->l2_priv);
    a->l2_priv[0] = mmu_table_desc((uint64_t)(uintptr_t)a->l3_priv);
    a->l3_priv[0] = mmu_l3_page_user_data(private_pa);
    __asm__ volatile("dsb ish" ::: "memory");
    return (uint64_t)(uintptr_t)a->l1;
}

void mmu_aspace_destroy(uint64_t ttbr0)
{
    for (int i = 0; i < MAX_ASPACES; i++)
    {
        if ((uint64_t)(uintptr_t)aspaces[i].l1 == ttbr0)
        {
            aspaces[i].used = 0;
        }
    }
}

void mmu_switch(uint64_t ttbr0)
{
    __asm__ volatile(
        "msr ttbr0_el1, %0\n"
        "isb\n"
        "tlbi vmalle1\n"
        "dsb ish\n"
        "isb\n"
        :: "r"(ttbr0) : "memory");
}