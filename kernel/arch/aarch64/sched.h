/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef AARCH64_SCHED_H
#define AARCH64_SCHED_H

#include <stdint.h>

/* Tasks for EL0 apps. Slot 0 is the shell, which runs on the kernel's own
   page tables; every other slot is one task of the running app, with its own
   kernel stack, saved FP registers and address space (mmu.h). Scheduling is
   cooperative: a task runs until it yields, waits for a key, or exits. */

/* Runs an app to completion from the shell and returns its exit status.
   `entry` is what the first task jumps to (the task start stub); it calls
   `app_entry` with x0..x2 = argc, argv, api and exits with the result.
   Returns 139 if the app faulted, 130 if it was cancelled with Ctrl+C. */
int sched_run_app(uintptr_t start_stub, uintptr_t app_entry, int argc, uintptr_t argv,
                  uintptr_t api, uintptr_t stack_top);

/* From a system call: starts a new task running entry(arg) in the same app
   and returns its id (>= 0), or -1 if there is no free slot. */
int sched_spawn(uintptr_t entry, uintptr_t arg);

/* Lets another ready task of the app run; returns when it is this task's
   turn again (immediately if there is none). */
void sched_yield(void);

/* Ends the calling task; ending the app's first task ends the whole app. */
void sched_exit(int status) __attribute__((noreturn));

/* Ends the whole app with `status` and returns control to the shell. */
void sched_kill_app(int status) __attribute__((noreturn));

/* Asks for the running app to be cancelled (Ctrl+C). Takes effect the next
   time the app makes a system call. Ignored if no app is running. */
void task_request_cancel(void);
int sched_cancel_pending(void);

#endif