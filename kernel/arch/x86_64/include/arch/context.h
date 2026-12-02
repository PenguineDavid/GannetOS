/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef ARCH_CONTEXT_H
#define ARCH_CONTEXT_H

/* Number of callee-saved general registers task_switch_asm pushes below the
   saved flags word: rbp, rbx, r12, r13, r14, r15. A new task's first-run
   stack frame (task.c) is fabricated with this many zero words so that the
   context switch's pops line up with it. Must match isr_wrappers.S. */
#define ARCH_SWITCH_SAVED_REGS 6

#endif