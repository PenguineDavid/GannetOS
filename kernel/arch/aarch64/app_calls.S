/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Calls an app on its own stack and gets back to the caller whether the app
   returns normally or calls exit_task().

     int app_call(app_entry_t entry, int argc, char **argv, app_api_t *api,
                  uintptr_t stack_top);

   The callee-saved registers and the caller's stack pointer are kept on the
   caller's stack, and the stack pointer is parked in app_saved_sp, so
   app_exit_now() (called from deep inside the app, on the app's stack) can
   drop straight back here without unwinding anything. Only one app runs at a
   time, so one saved pointer is enough. */

.section ".text"
.global app_call
.global app_exit_now

app_call:
    stp     x29, x30, [sp, #-96]!
    stp     x19, x20, [sp, #16]
    stp     x21, x22, [sp, #32]
    stp     x23, x24, [sp, #48]
    stp     x25, x26, [sp, #64]
    stp     x27, x28, [sp, #80]
    mov     x9, sp
    adrp    x10, app_saved_sp
    str     x9, [x10, :lo12:app_saved_sp]

    mov     x5, x0                  /* entry */
    mov     x0, x1                  /* argc */
    mov     x1, x2                  /* argv */
    mov     x2, x3                  /* api  */
    mov     sp, x4                  /* the app's own stack */
    blr     x5
    /* w0 = the app's return value; fall into the common exit path */

app_exit_now:                       /* w0 = status, callable from anywhere */
    adrp    x10, app_saved_sp
    ldr     x9, [x10, :lo12:app_saved_sp]
    mov     sp, x9
    ldp     x19, x20, [sp, #16]
    ldp     x21, x22, [sp, #32]
    ldp     x23, x24, [sp, #48]
    ldp     x25, x26, [sp, #64]
    ldp     x27, x28, [sp, #80]
    ldp     x29, x30, [sp], #96
    ret

.section ".bss"
.balign 8
app_saved_sp:
    .skip 8