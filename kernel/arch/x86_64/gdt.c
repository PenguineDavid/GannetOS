/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "arch/gdt.h"
#include "arch/idt.h"

/* Null, kernel code, kernel data, user code, user data, then the two-slot
   TSS descriptor. */
#define GDT_SLOTS 7

static struct gdt_entry gdt[GDT_SLOTS];
static struct gdt_ptr   gdt_p;
static struct tss64     tss;

#define DF_STACK_SIZE 4096
static uint8_t df_stack[DF_STACK_SIZE] __attribute__((aligned(16)));

extern void isr_df_stub(void);

static void gdt_set_gate(int num, uint8_t access, uint8_t flags)
{
    /* Base and limit are ignored for code and data segments in long mode. */
    gdt[num].limit_low = 0xFFFF;
    gdt[num].base_low = 0;
    gdt[num].base_mid = 0;
    gdt[num].access = access;
    gdt[num].granularity = (uint8_t)(0x0F | flags);
    gdt[num].base_high = 0;
}

static void write_tss(int num)
{
    uint64_t base = (uint64_t)(uintptr_t)&tss;
    uint8_t *p = (uint8_t *)&tss;
    for (unsigned i = 0; i < sizeof(tss); i++)
    {
        p[i] = 0;
    }
    tss.iomap_base = (uint16_t)sizeof(tss);

    struct gdt_tss_entry *d = (struct gdt_tss_entry *)&gdt[num];
    d->limit_low = (uint16_t)(sizeof(tss) - 1);
    d->base_low = (uint16_t)(base & 0xFFFF);
    d->base_mid = (uint8_t)((base >> 16) & 0xFF);
    d->access = 0x89; /* present, 64-bit TSS (available) */
    d->granularity = 0;
    d->base_high = (uint8_t)((base >> 24) & 0xFF);
    d->base_upper = (uint32_t)(base >> 32);
    d->reserved = 0;
}

void gdt_init(void)
{
    gdt_set_gate(0, 0x00, 0x00);
    gdt[0].limit_low = 0;
    gdt[0].granularity = 0;
    gdt_set_gate(1, 0x9A, 0xA0); /* kernel code: L=1 (64-bit) */
    gdt_set_gate(2, 0x92, 0xC0); /* kernel data */
    gdt_set_gate(3, 0xFA, 0xA0); /* user code, DPL 3, L=1 */
    gdt_set_gate(4, 0xF2, 0xC0); /* user data, DPL 3 */
    write_tss(5);

    gdt_p.limit = (uint16_t)(sizeof(gdt) - 1);
    gdt_p.base = (uint64_t)(uintptr_t)&gdt;

    asm volatile("lgdt %0" : : "m"(gdt_p) : "memory");

    /* Reload CS with a far return, then the data segment registers. */
    asm volatile(
        "pushq %[cs]\n\t"
        "leaq 1f(%%rip), %%rax\n\t"
        "pushq %%rax\n\t"
        "lretq\n\t"
        "1:\n\t"
        "movw %[ds], %%ax\n\t"
        "movw %%ax, %%ds\n\t"
        "movw %%ax, %%es\n\t"
        "movw %%ax, %%ss\n\t"
        "xorl %%eax, %%eax\n\t"
        "movw %%ax, %%fs\n\t"
        "movw %%ax, %%gs\n\t"
        :
        : [cs] "i"((uint64_t)GDT_KERNEL_CODE_SEL), [ds] "i"((uint16_t)GDT_KERNEL_DATA_SEL)
        : "rax", "memory");

    asm volatile("ltr %0" : : "r"((uint16_t)GDT_TSS_SEL));
}

void tss_set_kernel_stack(uintptr_t rsp0)
{
    tss.rsp0 = rsp0;
}

void df_handler_init(uintptr_t kernel_cr3)
{
    (void)kernel_cr3;
    tss.ist[0] = (uint64_t)(uintptr_t)(df_stack + sizeof(df_stack)); /* IST1 */
    idt_set_gate_ist(8, (uintptr_t)isr_df_stub, GDT_KERNEL_CODE_SEL, 0x8E, 1);
}