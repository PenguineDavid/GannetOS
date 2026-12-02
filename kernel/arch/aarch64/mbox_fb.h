/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef MBOX_FB_H
#define MBOX_FB_H

#include <stdint.h>

/* Message layouts for the VideoCore property mailbox (channel 8), kept free
   of any hardware access so hosttest/test_aarch64_mbox_fb.c can build a
   message and parse a hand-made reply with this same code.

   A property message is an array of 32-bit words:
       [0] total size in bytes   [1] request code (0), reply code on return
       then tags:  id, value-buffer size in bytes, request/response word,
                   value words...
       then a zero end tag.
   The GPU sets bit 31 of a tag's response word when it handled that tag and
   writes 0x80000000 into word [1] when the whole message succeeded. */

#define MBOX_REPLY_OK        0x80000000u
#define MBOX_TAG_DONE_BIT    0x80000000u

#define MBOX_TAG_FB_ALLOC        0x00040001u
#define MBOX_TAG_FB_GET_PITCH    0x00040008u
#define MBOX_TAG_FB_SET_PHYS_WH  0x00048003u
#define MBOX_TAG_FB_SET_VIRT_WH  0x00048004u
#define MBOX_TAG_FB_SET_DEPTH    0x00048005u
#define MBOX_TAG_FB_SET_ORDER    0x00048006u
#define MBOX_TAG_FB_SET_VOFFSET  0x00048009u
#define MBOX_TAG_SET_CLOCK_RATE  0x00038002u
#define MBOX_TAG_GET_PHYS_WH     0x00040003u

#define MBOX_CLOCK_UART 2u

/* Word counts of the two fixed messages. */
#define MBOX_FB_WORDS     36u
#define MBOX_CLOCK_WORDS  9u
#define MBOX_DISPLAY_WORDS 8u

/* Fixed word indices inside the framebuffer message. Spelled out because the
   build and the parse must agree on them exactly. */
#define MBOX_FB_I_PHYS_W     5u
#define MBOX_FB_I_PHYS_H     6u
#define MBOX_FB_I_DEPTH      20u
#define MBOX_FB_I_ALLOC_BASE 28u
#define MBOX_FB_I_ALLOC_SIZE 29u
#define MBOX_FB_I_PITCH      33u

typedef struct
{
    uint32_t base;    /* ARM physical address of pixel memory */
    uint32_t size;    /* bytes the GPU reserved */
    uint32_t width;
    uint32_t height;
    uint32_t depth;   /* bits per pixel */
    uint32_t pitch;   /* bytes per row */
} mbox_fb_result_t;

/* Fills `buf` (MBOX_FB_WORDS words, 16-byte aligned by the caller) with one
   message that sets a width x height x depth display with no virtual
   scrolling and BGR pixel order, then allocates it and reads back the pitch.
   BGR order means a 32-bit pixel reads 0xAARRGGBB, which is what kernel/ui/fb.c
   is told through the colour masks. */
static inline void mbox_fb_build(volatile uint32_t *buf, uint32_t width,
                                 uint32_t height, uint32_t depth)
{
    for (uint32_t i = 0; i < MBOX_FB_WORDS; i++)
    {
        buf[i] = 0;
    }
    buf[0] = MBOX_FB_WORDS * 4u;
    buf[1] = 0;

    buf[2] = MBOX_TAG_FB_SET_PHYS_WH; buf[3] = 8; buf[4] = 0;
    buf[5] = width;                   buf[6] = height;

    buf[7] = MBOX_TAG_FB_SET_VIRT_WH; buf[8] = 8; buf[9] = 0;
    buf[10] = width;                  buf[11] = height;

    buf[12] = MBOX_TAG_FB_SET_VOFFSET; buf[13] = 8; buf[14] = 0;
    buf[15] = 0;                       buf[16] = 0;

    buf[17] = MBOX_TAG_FB_SET_DEPTH;  buf[18] = 4; buf[19] = 0;
    buf[20] = depth;

    buf[21] = MBOX_TAG_FB_SET_ORDER;  buf[22] = 4; buf[23] = 0;
    buf[24] = 0;                      /* 0 = BGR, 1 = RGB */

    buf[25] = MBOX_TAG_FB_ALLOC;      buf[26] = 8; buf[27] = 0;
    buf[28] = 16;                     /* in: alignment, out: base */
    buf[29] = 0;                      /* out: size */

    buf[30] = MBOX_TAG_FB_GET_PITCH;  buf[31] = 4; buf[32] = 0;
    buf[33] = 0;                      /* out: pitch */

    buf[34] = 0;                      /* end tag */
}

/* Validates the reply and extracts the result. Returns 0 on success, -1 if
   the GPU rejected the message, skipped any tag, or returned an unusable
   framebuffer (no memory, no pitch, or a depth other than the one asked
   for: the GPU silently substitutes what it supports, and fb.c assumes the
   masks it was given). The GPU hands back a bus address; the ARM sees the
   same memory 0xC0000000 lower, which is the & 0x3FFFFFFF. */
static inline int mbox_fb_parse(const volatile uint32_t *buf, uint32_t want_depth,
                                mbox_fb_result_t *out)
{
    if (buf[1] != MBOX_REPLY_OK)
    {
        return -1;
    }
    static const uint8_t response_words[] = {4, 9, 14, 19, 23, 27, 32};
    for (unsigned i = 0; i < sizeof(response_words); i++)
    {
        if (!(buf[response_words[i]] & MBOX_TAG_DONE_BIT))
        {
            return -1;
        }
    }
    out->width  = buf[MBOX_FB_I_PHYS_W];
    out->height = buf[MBOX_FB_I_PHYS_H];
    out->depth  = buf[MBOX_FB_I_DEPTH];
    out->base   = buf[MBOX_FB_I_ALLOC_BASE] & 0x3FFFFFFFu;
    out->size   = buf[MBOX_FB_I_ALLOC_SIZE];
    out->pitch  = buf[MBOX_FB_I_PITCH];
    if (out->base == 0 || out->size == 0 || out->pitch == 0 ||
        out->depth != want_depth)
    {
        return -1;
    }
    return 0;
}

/* One-tag message that sets a clock's rate (used to pin the PL011 reference
   clock to 48 MHz so the baud divisor is known, not assumed). Word [5] on
   return holds the rate the firmware actually applied. */
static inline void mbox_clock_build(volatile uint32_t *buf, uint32_t clock_id,
                                    uint32_t rate_hz)
{
    for (uint32_t i = 0; i < MBOX_CLOCK_WORDS; i++)
    {
        buf[i] = 0;
    }
    buf[0] = MBOX_CLOCK_WORDS * 4u;
    buf[1] = 0;
    buf[2] = MBOX_TAG_SET_CLOCK_RATE; buf[3] = 12; buf[4] = 0;
    buf[5] = clock_id;
    buf[6] = rate_hz;
    buf[7] = 0;                       /* skip_turbo = 0 */
    buf[8] = 0;                       /* end tag */
}

/* Asks the firmware what size the attached display really is. Used as a
   fallback when the size we would like is refused. */
static inline void mbox_display_build(volatile uint32_t *buf)
{
    for (uint32_t i = 0; i < MBOX_DISPLAY_WORDS; i++)
    {
        buf[i] = 0;
    }
    buf[0] = MBOX_DISPLAY_WORDS * 4u;
    buf[2] = MBOX_TAG_GET_PHYS_WH; buf[3] = 8; buf[4] = 0;
    /* [5] width and [6] height are filled in by the GPU; [7] is the end tag */
}

/* 0 and the size on success, -1 if the reply is unusable. */
static inline int mbox_display_parse(const volatile uint32_t *buf,
                                     uint32_t *width, uint32_t *height)
{
    if (buf[1] != MBOX_REPLY_OK || !(buf[4] & MBOX_TAG_DONE_BIT))
    {
        return -1;
    }
    if (buf[5] == 0 || buf[6] == 0)
    {
        return -1;
    }
    *width = buf[5];
    *height = buf[6];
    return 0;
}

#endif
