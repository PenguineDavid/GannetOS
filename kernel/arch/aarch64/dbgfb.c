/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "kernel/arch/aarch64/dbgfb.h"

#define BAR_HEIGHT 16u

static uint32_t fb_base, fb_pitch, fb_width, fb_height;
static int active;

void dbgfb_init(uint32_t base, uint32_t pitch, uint32_t width, uint32_t height)
{
    fb_base = base;
    fb_pitch = pitch;
    fb_width = width;
    fb_height = height;
    active = (base != 0 && pitch != 0 && width != 0);
}

void dbgfb_disable(void)
{
    active = 0;
}

int dbgfb_active(void)
{
    return active;
}

void dbgfb_bar(unsigned row, uint32_t rgb)
{
    if (!active || (row + 1) * BAR_HEIGHT > fb_height)
    {
        return;
    }
    for (uint32_t y = row * BAR_HEIGHT; y < (row + 1) * BAR_HEIGHT; y++)
    {
        volatile uint32_t *line = (volatile uint32_t *)(uintptr_t)(fb_base + y * fb_pitch);
        for (uint32_t x = 0; x < fb_width; x++)
        {
            line[x] = rgb;
        }
    }
}
