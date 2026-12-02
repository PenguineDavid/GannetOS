/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/*
 * Debug trace over QEMU's debugcon port (0xE9). Output appears on the host
 * when QEMU is started with -debugcon stdio (or -debugcon file:dbg.txt).
 * Independent of the framebuffer, terminal and scheduler.
 */
#ifndef ASM_DBG_H
#define ASM_DBG_H

#include <stdint.h>
#include "asm/io.h"

static inline void dbg_putc(char c) { outb(0xE9, (uint8_t)c); }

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