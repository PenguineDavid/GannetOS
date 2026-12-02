/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Two pieces of assembly the scheduler (sched.c) cannot be written without. */

.section ".text"

/* void ctx_switch(uint64_t *old_ksp, uint64_t new_ksp)
   Saves the callee-saved registers and stack pointer of the task running now
   into *old_ksp and resumes the task whose saved stack pointer is new_ksp.
   Everything else is caller-saved, so by the C calling convention the
   compiler has already saved what it needs across this call.

   A task that has never run has a fabricated frame on its kernel stack whose
   saved x30 is the function to start, so "resuming" it simply returns there. */
.global ctx_switch
ctx_switch:
    sub     sp, sp, #112
    stp     x19, x20, [sp, #0]
    stp     x21, x22, [sp, #16]
    stp     x23, x24, [sp, #32]
    stp     x25, x26, [sp, #48]
    stp     x27, x28, [sp, #64]
    stp     x29, x30, [sp, #80]
    mov     x9, sp
    str     x9, [x0]
    mov     sp, x1
    ldp     x19, x20, [sp, #0]
    ldp     x21, x22, [sp, #16]
    ldp     x23, x24, [sp, #32]
    ldp     x25, x26, [sp, #48]
    ldp     x27, x28, [sp, #64]
    ldp     x29, x30, [sp, #80]
    add     sp, sp, #112
    ret

/* void enter_el0(pc, user_sp, x0, x1, x2, x3, kernel_stack_top)
   Drops to EL0: the user stack pointer and the return address are loaded,
   the saved program status is zero (EL0, 64-bit, nothing masked), the
   arguments go to x0..x3, and the EL1 stack pointer is left at the top of
   this task's kernel stack, where the next exception from EL0 will start
   using it. Does not return. */
.global enter_el0
enter_el0:
    msr     sp_el0, x1
    msr     elr_el1, x0
    msr     spsr_el1, xzr
    mov     x9, x6
    mov     x0, x2
    mov     x1, x3
    mov     x2, x4
    mov     x3, x5
    mov     sp, x9
    eret