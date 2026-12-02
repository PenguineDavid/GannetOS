/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* aarch64 implementation of kernel/drivers/pit/pit.h on the ARM generic
   timer. The counter (CNTPCT_EL0) runs by itself at a fixed frequency, so a
   tick count can be computed on demand with no interrupt at all, which is
   all the network stack's timeouts need. When the scheduler is ported, the
   same timer's compare register will raise the periodic interrupt. */

#include "kernel/drivers/pit/pit.h"
#include "kernel/arch/aarch64/board.h"

/* Used only if the firmware left CNTFRQ_EL0 at zero. */
#if defined(BOARD_RPI4)
#define FALLBACK_HZ 54000000ull
#else
#define FALLBACK_HZ 19200000ull
#endif

static uint64_t base_count;
static uint64_t counts_per_tick;

static uint64_t read_count(void)
{
    uint64_t v;
    __asm__ volatile("isb\n mrs %0, cntpct_el0" : "=r"(v) :: "memory");
    return v;
}

void pit_init(uint32_t frequency_hz)
{
    uint64_t freq;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(freq));
    if (freq == 0)
    {
        freq = FALLBACK_HZ;
    }
    if (frequency_hz == 0)
    {
        frequency_hz = 100;
    }
    counts_per_tick = freq / frequency_hz;
    if (counts_per_tick == 0)
    {
        counts_per_tick = 1;
    }
    base_count = read_count();
}

uint32_t pit_ticks(void)
{
    if (counts_per_tick == 0)
    {
        return 0;
    }
    return (uint32_t)((read_count() - base_count) / counts_per_tick);
}