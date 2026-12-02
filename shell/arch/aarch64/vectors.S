/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* The EL1 exception vector table. For now every vector, synchronous
   exception, IRQ, FIQ and SError from every source, saves the full register
   state and calls exception_handler() in kernel/arch/aarch64/exceptions.c,
   which reports it and halts, unless it is a guarded probe (exc_guard.h),
   in which case execution resumes after the faulting instruction. Interrupt delivery, the syscall (SVC) path and
   task switching replace this as those subsystems are ported; this is the
   aarch64 counterpart of shell/arch/x86_64/isr_wrappers.S.

   The frame layout must match exc_frame_t in exceptions.h:
     0   x0 .. x30  (31 * 8 = 248 bytes)
     248 sp   256 elr   264 spsr   272 esr   280 far   288 vector index
   304 bytes total, a multiple of 16 so SP stays aligned. */

.macro ventry index
    .balign 0x80
    sub     sp, sp, #304
    stp     x0, x1, [sp, #0]
    mov     x1, #\index
    b       exc_common
.endm

.section ".text.vectors", "ax"
.balign 0x800
.global vectors
vectors:
    ventry 0
    ventry 1
    ventry 2
    ventry 3
    ventry 4
    ventry 5
    ventry 6
    ventry 7
    ventry 8
    ventry 9
    ventry 10
    ventry 11
    ventry 12
    ventry 13
    ventry 14
    ventry 15

exc_common:
    stp     x2,  x3,  [sp, #16]
    stp     x4,  x5,  [sp, #32]
    stp     x6,  x7,  [sp, #48]
    stp     x8,  x9,  [sp, #64]
    stp     x10, x11, [sp, #80]
    stp     x12, x13, [sp, #96]
    stp     x14, x15, [sp, #112]
    stp     x16, x17, [sp, #128]
    stp     x18, x19, [sp, #144]
    stp     x20, x21, [sp, #160]
    stp     x22, x23, [sp, #176]
    stp     x24, x25, [sp, #192]
    stp     x26, x27, [sp, #208]
    stp     x28, x29, [sp, #224]
    str     x30,      [sp, #240]
    add     x2, sp, #304            /* SP before the push */
    mrs     x3, elr_el1
    mrs     x4, spsr_el1
    mrs     x5, esr_el1
    mrs     x6, far_el1
    stp     x2, x3, [sp, #248]
    stp     x4, x5, [sp, #264]
    stp     x6, x1, [sp, #280]
    mov     x0, sp
    bl      exception_handler
    cbnz    x0, 1f

    /* Handled: return to the interrupted code. The handler may have changed
       the saved ELR (to skip a faulting instruction), so reload it. */
    ldr     x2, [sp, #256]          /* elr  */
    ldr     x3, [sp, #264]          /* spsr */
    msr     elr_el1, x2
    msr     spsr_el1, x3
    ldp     x0,  x1,  [sp, #0]
    ldp     x2,  x3,  [sp, #16]
    ldp     x4,  x5,  [sp, #32]
    ldp     x6,  x7,  [sp, #48]
    ldp     x8,  x9,  [sp, #64]
    ldp     x10, x11, [sp, #80]
    ldp     x12, x13, [sp, #96]
    ldp     x14, x15, [sp, #112]
    ldp     x16, x17, [sp, #128]
    ldp     x18, x19, [sp, #144]
    ldp     x20, x21, [sp, #160]
    ldp     x22, x23, [sp, #176]
    ldp     x24, x25, [sp, #192]
    ldp     x26, x27, [sp, #208]
    ldp     x28, x29, [sp, #224]
    ldr     x30,      [sp, #240]
    add     sp, sp, #304
    eret
1:  wfe
    b       1b