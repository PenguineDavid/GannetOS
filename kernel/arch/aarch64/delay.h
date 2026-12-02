/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef AARCH64_DELAY_H
#define AARCH64_DELAY_H

#include <stdint.h>

/* Busy-wait timing from the ARM generic counter, which runs from reset at a
   fixed rate. The firmware normally sets CNTFRQ_EL0; 54 MHz is the Pi 4's
   crystal-derived rate if it did not. */

static inline uint64_t delay_count(void)
{
    uint64_t v;
    __asm__ volatile("isb\n mrs %0, cntpct_el0" : "=r"(v) :: "memory");
    return v;
}

static inline uint64_t delay_freq(void)
{
    uint64_t f;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(f));
    return f ? f : 54000000ull;
}

/* Microseconds since the counter started. */
static inline uint64_t now_us(void)
{
    return delay_count() / (delay_freq() / 1000000ull);
}

static inline void delay_us_precise(uint32_t us)
{
    uint64_t start = now_us();
    while (now_us() - start < us)
    {
    }
}

static inline void delay_ms_precise(uint32_t ms)
{
    delay_us_precise(ms * 1000u);
}

#endif