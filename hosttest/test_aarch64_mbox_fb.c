/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Checks the VideoCore mailbox message builders and the framebuffer reply
   parser in kernel/arch/aarch64/mbox_fb.h, #included directly. The message
   is a flat array of words where every tag's position is a hand-counted
   index; one off-by-one there makes the GPU ignore a tag, and the symptom on
   a Pi is a black screen with nothing to explain it. The reply used for the
   parse test is built independently below, word by word, the way the GPU
   lays it out, rather than by running the builder and editing its output. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/arch/aarch64/mbox_fb.h"

static int failures = 0;

static void check(const char *name, int condition)
{
    printf("%s: %s\n", condition ? "PASS" : "FAIL", name);
    if (!condition)
    {
        failures++;
    }
}

/* A successful reply for a 1024x768x32 display whose buffer the GPU placed at
   bus address 0xC1234000, 3 MiB, pitch 4096. */
static void make_good_reply(uint32_t w[MBOX_FB_WORDS])
{
    memset(w, 0, MBOX_FB_WORDS * sizeof(uint32_t));
    w[0] = MBOX_FB_WORDS * 4;
    w[1] = 0x80000000u;
    w[2] = 0x00048003; w[3] = 8; w[4] = 0x80000008; w[5] = 1024; w[6] = 768;
    w[7] = 0x00048004; w[8] = 8; w[9] = 0x80000008; w[10] = 1024; w[11] = 768;
    w[12] = 0x00048009; w[13] = 8; w[14] = 0x80000008;
    w[17] = 0x00048005; w[18] = 4; w[19] = 0x80000004; w[20] = 32;
    w[21] = 0x00048006; w[22] = 4; w[23] = 0x80000004; w[24] = 0;
    w[25] = 0x00040001; w[26] = 8; w[27] = 0x80000008; w[28] = 0xC1234000u; w[29] = 3u << 20;
    w[30] = 0x00040008; w[31] = 4; w[32] = 0x80000004; w[33] = 4096;
}

int main(void)
{
    uint32_t m[MBOX_FB_WORDS];

    /* ---- builder ---- */
    memset(m, 0xAA, sizeof(m));
    mbox_fb_build(m, 1280, 720, 32);
    check("message size field is 144 bytes", m[0] == 144);
    check("request code is 0", m[1] == 0);
    check("physical size tag and values", m[2] == 0x48003 && m[3] == 8 && m[5] == 1280 && m[6] == 720);
    check("virtual size tag matches the physical size", m[7] == 0x48004 && m[10] == 1280 && m[11] == 720);
    check("virtual offset is zero", m[12] == 0x48009 && m[15] == 0 && m[16] == 0);
    check("depth tag", m[17] == 0x48005 && m[18] == 4 && m[20] == 32);
    check("pixel order is BGR (0)", m[21] == 0x48006 && m[24] == 0);
    check("allocate tag asks for 16-byte alignment, output words zero",
          m[25] == 0x40001 && m[26] == 8 && m[28] == 16 && m[29] == 0);
    check("pitch tag with a zero output", m[30] == 0x40008 && m[31] == 4 && m[33] == 0);
    check("end tag", m[34] == 0);
    check("padding word is cleared, not left as garbage", m[35] == 0);
    check("every tag's response word starts at 0 (request)",
          m[4] == 0 && m[9] == 0 && m[14] == 0 && m[19] == 0 && m[23] == 0 && m[27] == 0 && m[32] == 0);

    /* ---- parser ---- */
    mbox_fb_result_t r;
    make_good_reply(m);
    check("a good reply parses", mbox_fb_parse(m, 32, &r) == 0);
    check("width and height", r.width == 1024 && r.height == 768);
    check("bus address is converted to the ARM address", r.base == 0x01234000u);
    check("size, pitch, depth", r.size == (3u << 20) && r.pitch == 4096 && r.depth == 32);

    make_good_reply(m);
    m[1] = 0x80000001u;
    check("overall failure code is rejected", mbox_fb_parse(m, 32, &r) == -1);

    static const int response_idx[] = {4, 9, 14, 19, 23, 27, 32};
    int each_missing_rejected = 1;
    for (unsigned n = 0; n < sizeof(response_idx) / sizeof(response_idx[0]); n++)
    {
        make_good_reply(m);
        m[response_idx[n]] &= 0x7FFFFFFFu;
        if (mbox_fb_parse(m, 32, &r) != -1)
        {
            each_missing_rejected = 0;
        }
    }
    check("a reply missing any one tag's done bit is rejected", each_missing_rejected);

    make_good_reply(m);
    m[28] = 0;
    check("no framebuffer address is rejected", mbox_fb_parse(m, 32, &r) == -1);

    make_good_reply(m);
    m[33] = 0;
    check("zero pitch is rejected", mbox_fb_parse(m, 32, &r) == -1);

    make_good_reply(m);
    m[20] = 16;
    check("a depth other than the one requested is rejected", mbox_fb_parse(m, 32, &r) == -1);

    /* ---- clock message ---- */
    uint32_t c[MBOX_CLOCK_WORDS];
    memset(c, 0xAA, sizeof(c));
    mbox_clock_build(c, MBOX_CLOCK_UART, 48000000u);
    check("clock message size is 36 bytes", c[0] == 36 && c[1] == 0);
    check("clock tag, 12-byte value buffer", c[2] == 0x38002 && c[3] == 12 && c[4] == 0);
    check("clock id 2, 48 MHz, no skip-turbo flag", c[5] == 2 && c[6] == 48000000u && c[7] == 0);
    check("clock message ends with the end tag", c[8] == 0);

    /* ---- display size query ---- */
    uint32_t d[MBOX_DISPLAY_WORDS];
    memset(d, 0xAA, sizeof(d));
    mbox_display_build(d);
    check("display query size is 32 bytes, request code 0", d[0] == 32 && d[1] == 0);
    check("display query tag 0x40003 with an 8-byte value buffer", d[2] == 0x40003 && d[3] == 8 && d[4] == 0);
    check("display query outputs and end tag are zero", d[5] == 0 && d[6] == 0 && d[7] == 0);
    uint32_t dw = 0, dh = 0;
    d[1] = 0x80000000u; d[4] = 0x80000008u; d[5] = 1920; d[6] = 1080;
    check("display reply parses", mbox_display_parse(d, &dw, &dh) == 0 && dw == 1920 && dh == 1080);
    d[4] = 8;
    check("display reply without the done bit is rejected", mbox_display_parse(d, &dw, &dh) == -1);
    d[4] = 0x80000008u; d[6] = 0;
    check("display reply with a zero dimension is rejected", mbox_display_parse(d, &dw, &dh) == -1);

    return failures;
}
