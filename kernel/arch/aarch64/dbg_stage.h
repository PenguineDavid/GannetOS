/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef AARCH64_DBG_STAGE_H
#define AARCH64_DBG_STAGE_H

/* Debug aid for locating an SError on real hardware. An SError is
   asynchronous: the CPU reports it some time after the access that caused it,
   at an unrelated instruction. DBG_STAGE(n) runs dsb sy then isb, which waits
   for every outstanding device access to finish and takes any pending SError
   right there, and only afterwards records n. So the number shown in the
   exception report is the last marker that passed cleanly, and the culprit is
   the code between that marker and the next one. Defined in exceptions.c. */
extern volatile int dbg_stage;

#define DBG_STAGE(n)                                              \
    do                                                            \
    {                                                             \
        __asm__ volatile("dsb sy\n isb" ::: "memory");            \
        dbg_stage = (n);                                          \
    } while (0)

#endif