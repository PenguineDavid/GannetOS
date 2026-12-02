/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef AARCH64_DBGFB_H
#define AARCH64_DBGFB_H

#include <stdint.h>

/* Boot progress without a serial cable: paints a 16-pixel-tall coloured bar
   straight into the framebuffer, one bar row per boot stage, using nothing
   but 32-bit stores. It works with the MMU off or on and does not depend on
   the UART, fb.c or the terminal, so it still shows how far boot got when
   any of those is what hangs. Cleared when the real terminal starts. */

void dbgfb_init(uint32_t base, uint32_t pitch, uint32_t width, uint32_t height);
void dbgfb_disable(void);
int dbgfb_active(void);

/* Paint bar number `row` (0 is the top) with a 0xRRGGBB colour. */
void dbgfb_bar(unsigned row, uint32_t rgb);

#endif
