/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "kernel/arch/aarch64/mbox.h"
#include "kernel/arch/aarch64/board.h"
#include "asm/mmio.h"

#define MBOX_READ    (MBOX_BASE + 0x00)
#define MBOX_STATUS0 (MBOX_BASE + 0x18)
#define MBOX_WRITE   (MBOX_BASE + 0x20)
#define MBOX_STATUS1 (MBOX_BASE + 0x38)

#define MBOX_FULL  0x80000000u
#define MBOX_EMPTY 0x40000000u

#define MBOX_SPIN_LIMIT 20000000u
#define CACHE_LINE 64u

/* Clean and invalidate by virtual address to the point of coherency. The
   GPU reads the request from RAM and writes the reply to RAM, so a dirty
   line (stale request) or a clean stale line (stale reply) would both be
   wrong. Harmless when the data cache is off. */
static void cache_flush(const volatile void *start, uint32_t bytes)
{
    uintptr_t p = (uintptr_t)start & ~(uintptr_t)(CACHE_LINE - 1);
    uintptr_t end = (uintptr_t)start + bytes;
    for (; p < end; p += CACHE_LINE)
    {
        __asm__ volatile("dc civac, %0" :: "r"(p) : "memory");
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

int mbox_call(volatile uint32_t *msg, uint32_t channel)
{
    uint32_t bytes = msg[0];
    uint32_t word = ((uint32_t)(uintptr_t)msg & ~0xFu) | (channel & 0xFu);

    cache_flush(msg, bytes);

    for (uint32_t spin = 0; mmio_read32(MBOX_STATUS1) & MBOX_FULL; spin++)
    {
        if (spin > MBOX_SPIN_LIMIT)
        {
            return 0;
        }
    }
    mmio_write32(MBOX_WRITE, word);

    for (uint32_t spin = 0; spin < MBOX_SPIN_LIMIT; spin++)
    {
        if (mmio_read32(MBOX_STATUS0) & MBOX_EMPTY)
        {
            continue;
        }
        if (mmio_read32(MBOX_READ) == word)
        {
            cache_flush(msg, bytes);
            return msg[1] == MBOX_REPLY_OK;
        }
    }
    return 0;
}

static int try_framebuffer(uint32_t width, uint32_t height, mbox_fb_result_t *out)
{
    static volatile uint32_t msg[MBOX_FB_WORDS] __attribute__((aligned(16)));
    mbox_fb_build(msg, width, height, 32);
    if (!mbox_call(msg, MBOX_CH_PROP))
    {
        return -1;
    }
    return mbox_fb_parse(msg, 32, out);
}

static int display_size(uint32_t *width, uint32_t *height)
{
    static volatile uint32_t msg[MBOX_DISPLAY_WORDS] __attribute__((aligned(16)));
    mbox_display_build(msg);
    if (!mbox_call(msg, MBOX_CH_PROP))
    {
        return -1;
    }
    return mbox_display_parse(msg, width, height);
}

/* There is no way to see why a real display refused a mode, so try three in
   turn: the size we want, then what the firmware says the display is (capped
   at 1920x1080 to keep the back buffer small), then plain 640x480. */
int mbox_framebuffer(uint32_t width, uint32_t height, mbox_fb_result_t *out)
{
    if (try_framebuffer(width, height, out) == 0)
    {
        return 0;
    }
    uint32_t nw, nh;
    if (display_size(&nw, &nh) == 0)
    {
        if (nw > 1920 || nh > 1080)
        {
            nw = 1920;
            nh = 1080;
        }
        if ((nw != width || nh != height) && try_framebuffer(nw, nh, out) == 0)
        {
            return 0;
        }
    }
    return try_framebuffer(640, 480, out);
}
