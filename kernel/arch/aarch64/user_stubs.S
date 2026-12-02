/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* The code an app calls into: one tiny stub per system call, then the task
   start stub. This is a blob of EL0 machine code kept in the kernel's
   read-only data; the loader copies it into each app's own stub page, and
   the app_api_t function pointers point at the copies. Each stub is 16 bytes
   (USER_STUB_SIZE): load the call number into x8, trap, return. The kernel
   puts the result in x0, where the app's C code expects a return value. */

#include "kernel/arch/aarch64/user_sys.h"

.section ".rodata"
.balign 16
.global user_stubs_start
user_stubs_start:

.set stub_n, 0
.rept SYS_COUNT
    mov     x8, #stub_n
    svc     #0
    ret
    .balign USER_STUB_SIZE
    .set stub_n, stub_n + 1
.endr

/* Task start stub (index SYS_COUNT): every task, the app's first and any it
   spawns, begins here with x3 = the function to run and x0..x2 = its
   arguments. When that function returns, the task exits with its result. */
    blr     x3
    mov     x8, #SYS_EXIT_TASK
    svc     #0
    .balign USER_STUB_SIZE

.global user_stubs_end
user_stubs_end: