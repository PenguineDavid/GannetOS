/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef X86_64_ISR_H
#define X86_64_ISR_H

#include <stdint.h>

/* Register frame as built by exception_common in isr_wrappers.S: the fifteen
   general registers pushed by software (r15 lowest), then the vector number
   and error code (a fake 0 for vectors where the CPU pushes none), then the
   frame the CPU itself pushed. */
struct isr_frame
{
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rbp, rdi, rsi, rdx, rcx, rbx, rax;
    uint64_t vector;
    uint64_t error_code;
    uint64_t rip, cs, rflags, rsp, ss;
};

/* Called from isr_wrappers.S. */
void exception_handler(struct isr_frame *frame);

/* Implemented in paging.c. */
void page_fault_handler(struct isr_frame *frame);
void df_fault_handler(void);

#endif