/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef AARCH64_APP_API_H
#define AARCH64_APP_API_H

#include <stdint.h>
#include "sys/syscall.h"

/* Fills the app_api_t table an app receives so that each function points at
   its system-call stub (user_stubs.S, copied to `stub_base`, a user address).
   Calling one traps into usys_dispatch(). The colour values are plain data. */
void usys_fill_api(app_api_t *dst, uintptr_t stub_base);

/* Handles one system call from EL0: `nr` is the number from user_sys.h, a0..a5
   the arguments in x0..x5. Every pointer is checked against the app's own
   memory before the kernel touches it; a bad one gives an error result, never
   a kernel fault. The return value goes back to the app in x0. */
long usys_dispatch(uint64_t nr, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4,
                   uint64_t a5);

#endif