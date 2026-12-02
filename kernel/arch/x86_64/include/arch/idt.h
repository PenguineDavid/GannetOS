/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef IDT_H
#define IDT_H

#include <stdint.h>

/* 64-bit interrupt gate descriptor, 16 bytes. */
struct idt_entry
{
    uint16_t base_low;
    uint16_t selector;
    uint8_t  ist;      /* bits 0-2: interrupt stack table index, 0 = none */
    uint8_t  flags;    /* present, DPL, gate type */
    uint16_t base_mid;
    uint32_t base_high;
    uint32_t zero;
} __attribute__((packed));

struct idt_ptr
{
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

void idt_set_gate(uint8_t num, uintptr_t base, uint16_t selector, uint8_t flags);
void idt_set_gate_ist(uint8_t num, uintptr_t base, uint16_t selector, uint8_t flags, uint8_t ist);
void idt_init(void);

#endif