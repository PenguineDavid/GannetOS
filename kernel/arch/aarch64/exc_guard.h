/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef AARCH64_EXC_GUARD_H
#define AARCH64_EXC_GUARD_H

/* Lets code probe an address that may not exist without taking the machine
   down. Between exc_guard_begin() and exc_guard_end(), a synchronous data
   abort at EL1 is not fatal: the faulting instruction is skipped and the
   fault is recorded. exc_guard_end() returns 1 if one happened. Used to
   tell real hardware from an emulator that does not model a device. A load
   that faulted leaves its destination register unchanged, so never trust a
   value read when exc_guard_end() reports a fault. */
void exc_guard_begin(void);
int exc_guard_end(void);

#endif