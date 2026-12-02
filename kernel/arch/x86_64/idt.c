/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "arch/idt.h"
#include <stdint.h>

#define IDT_ENTRIES 256

static struct idt_entry idt[IDT_ENTRIES];
static struct idt_ptr idt_p = {0, 0};

extern void isr_default(void);

/* Entry points for CPU exception vectors 0-31 (excluding NMI, left on the
   default handler, and #DF, which gdt.c's df_handler_init() installs on its
   own IST stack). Defined in isr_wrappers.S. */
extern void (*const exception_stubs[32])(void);

void idt_set_gate_ist(uint8_t num, uintptr_t base, uint16_t selector, uint8_t flags, uint8_t ist)
{
    idt[num].base_low = (uint16_t)(base & 0xFFFF);
    idt[num].base_mid = (uint16_t)((base >> 16) & 0xFFFF);
    idt[num].base_high = (uint32_t)((uint64_t)base >> 32);
    idt[num].selector = selector;
    idt[num].ist = (uint8_t)(ist & 0x7);
    idt[num].flags = flags;
    idt[num].zero = 0;
}

void idt_set_gate(uint8_t num, uintptr_t base, uint16_t selector, uint8_t flags)
{
    idt_set_gate_ist(num, base, selector, flags, 0);
}

void idt_init(void)
{
    uint8_t *idt_bytes = (uint8_t *)idt;
    for (int i = 0; i < (int)(sizeof(struct idt_entry) * IDT_ENTRIES); i++)
    {
        idt_bytes[i] = 0;
    }

    idt_p.limit = (uint16_t)(sizeof(struct idt_entry) * IDT_ENTRIES - 1);
    idt_p.base = (uint64_t)(uintptr_t)&idt[0];

    /* Everything not claimed by a driver is acknowledged and ignored, like
       the 32-bit isr_default. */
    for (int i = 0; i < IDT_ENTRIES; i++)
    {
        idt_set_gate((uint8_t)i, (uintptr_t)isr_default, 0x08, 0x8E);
    }

    /* CPU exceptions report and halt (or kill the offending ring3 task)
       instead of silently re-executing the faulting instruction forever. */
    for (int i = 0; i < 32; i++)
    {
        if (i == 2 || i == 8)
        {
            continue;
        }
        idt_set_gate((uint8_t)i, (uintptr_t)exception_stubs[i], 0x08, 0x8E);
    }

    asm volatile("lidt %0" : : "m"(idt_p));
}