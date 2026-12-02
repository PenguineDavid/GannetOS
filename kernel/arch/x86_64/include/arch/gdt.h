/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef GDT_H
#define GDT_H

#include <stdint.h>

/* Same selector numbers as the 32-bit GDT so the shared kernel code and the
   hand-written ring3 entry stubs (0x23 / 0x1B) keep working unchanged. The
   user code segment is a 64-bit one here, and the TSS descriptor takes two
   slots (0x28 and 0x30). */
#define GDT_KERNEL_CODE_SEL 0x08
#define GDT_KERNEL_DATA_SEL 0x10
#define GDT_USER_CODE_SEL   (0x18 | 3)
#define GDT_USER_DATA_SEL   (0x20 | 3)
#define GDT_TSS_SEL         0x28

struct gdt_entry
{
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t  base_mid;
    uint8_t  access;
    uint8_t  granularity;
    uint8_t  base_high;
} __attribute__((packed));

/* 64-bit system segment descriptor (TSS), 16 bytes. */
struct gdt_tss_entry
{
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t  base_mid;
    uint8_t  access;
    uint8_t  granularity;
    uint8_t  base_high;
    uint32_t base_upper;
    uint32_t reserved;
} __attribute__((packed));

struct gdt_ptr
{
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

struct tss64
{
    uint32_t reserved0;
    uint64_t rsp0;
    uint64_t rsp1;
    uint64_t rsp2;
    uint64_t reserved1;
    uint64_t ist[7];
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iomap_base;
} __attribute__((packed));

void gdt_init(void);
void tss_set_kernel_stack(uintptr_t rsp0);

/* Installs the #DF handler on its own IST stack. kernel_cr3 is unused here
   (the 32-bit version needed it for a hardware task gate) and is kept so
   shared code can call both architectures identically. */
void df_handler_init(uintptr_t kernel_cr3);

#endif