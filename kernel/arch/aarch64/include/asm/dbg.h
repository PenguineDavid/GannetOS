/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* aarch64 counterpart of the x86 debugcon trace. On x86 the trace goes to a
   separate QEMU channel, so it never mixes with the screen; the only
   equivalent here is the serial port, which is also the shell's console. So
   the calls compile to nothing unless the build defines
   GANNETOS_DEBUG_SERIAL (add -DGANNETOS_DEBUG_SERIAL to aarch64_CFLAGS). */
#ifndef ASM_DBG_H
#define ASM_DBG_H
#include <stdint.h>
#include "kernel/arch/aarch64/uart.h"

#ifdef GANNETOS_DEBUG_SERIAL
static inline void dbg_putc(char c) { uart_putc(c); }
#else
static inline void dbg_putc(char c) { (void)c; }
#endif
static inline void dbg_str(const char *s)
{
    while (*s)
    {
        dbg_putc(*s++);
    }
}
static inline void dbg_hex(uint32_t v)
{
    for (int i = 28; i >= 0; i -= 4)
    {
        dbg_putc("0123456789abcdef"[(v >> i) & 15]);
    }
}
static inline void dbg_line(const char *s, uint32_t v)
{
    dbg_str(s);
    dbg_hex(v);
    dbg_putc('\n');
}
#endif