/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* RFC 8439 section 2.5 Poly1305, using the classic 32-bit-limb
   ("donna-32") technique: the 130-bit accumulator is held as five
   26-bit limbs, so every multiply is a 32x32->64 widening multiply
   and every carry propagation is a shift by a constant amount. Both
   of those compile to plain x86 instructions (MUL, SHRD/SHR) with no
   libgcc call - confirmed directly against the host compiler, since
   -m32 -nostdlib links no libgcc and a real 64-bit divide would pull
   in __udivdi3, which nothing here provides. What this rules out is
   any 64-bit division or a variable-amount 64-bit shift; neither is
   needed by this algorithm, so nothing here is working around that.
   Verified against the RFC 8439 section 2.5.2 test vector, including
   feeding the message across two separate update() calls that don't
   land on a 16-byte boundary. See hosttest/test_crypto_poly1305.c. */

#include "kernel/crypto/poly1305.h"
#include <string.h>

static uint32_t u8to32le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static void u32to8le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

void poly1305_init(struct poly1305_ctx *ctx, const uint8_t key[POLY1305_KEY_LEN])
{
    uint32_t t0 = u8to32le(key + 0), t1 = u8to32le(key + 4);
    uint32_t t2 = u8to32le(key + 8), t3 = u8to32le(key + 12);

    /* Clamp per RFC 8439 (r &= 0x0ffffffc0ffffffc0ffffffc0fffffff)
       folded directly into these masks, while splitting the 128-bit
       little-endian r into five 26-bit limbs in the same pass. */
    ctx->r[0] = t0 & 0x3ffffff;
    ctx->r[1] = ((t0 >> 26) | (t1 << 6)) & 0x3ffff03;
    ctx->r[2] = ((t1 >> 20) | (t2 << 12)) & 0x3ffc0ff;
    ctx->r[3] = ((t2 >> 14) | (t3 << 18)) & 0x3f03fff;
    ctx->r[4] = (t3 >> 8) & 0x00fffff;

    ctx->h[0] = ctx->h[1] = ctx->h[2] = ctx->h[3] = ctx->h[4] = 0;

    ctx->pad[0] = u8to32le(key + 16);
    ctx->pad[1] = u8to32le(key + 20);
    ctx->pad[2] = u8to32le(key + 24);
    ctx->pad[3] = u8to32le(key + 28);

    ctx->buffer_len = 0;
    ctx->final = 0;
}

/* Absorbs exactly bytes/16 full 16-byte blocks (bytes must already be
   a multiple of 16 - callers only ever pass 16 at a time from the
   leftover buffer, or a bulk multiple-of-16 chunk from update()). */
static void poly1305_blocks(struct poly1305_ctx *ctx, const uint8_t *m, size_t bytes)
{
    const uint32_t hibit = ctx->final ? 0 : (1UL << 24); /* the implicit "1" bit above each 16-byte block, per RFC 8439; omitted for the final short block once ctx->final is set */
    uint32_t r0 = ctx->r[0], r1 = ctx->r[1], r2 = ctx->r[2], r3 = ctx->r[3], r4 = ctx->r[4];
    uint32_t s1 = r1 * 5, s2 = r2 * 5, s3 = r3 * 5, s4 = r4 * 5; /* r*5 precomputed for the mod (2^130-5) reduction below */
    uint32_t h0 = ctx->h[0], h1 = ctx->h[1], h2 = ctx->h[2], h3 = ctx->h[3], h4 = ctx->h[4];

    while (bytes >= 16)
    {
        uint32_t t0 = u8to32le(m + 0), t1 = u8to32le(m + 4);
        uint32_t t2 = u8to32le(m + 8), t3 = u8to32le(m + 12);

        h0 += t0 & 0x3ffffff;
        h1 += (uint32_t)(((uint64_t)t1 << 32 | t0) >> 26) & 0x3ffffff;
        h2 += (uint32_t)(((uint64_t)t2 << 32 | t1) >> 20) & 0x3ffffff;
        h3 += (uint32_t)(((uint64_t)t3 << 32 | t2) >> 14) & 0x3ffffff;
        h4 += (t3 >> 8) | hibit;

        uint64_t d0 = (uint64_t)h0 * r0 + (uint64_t)h1 * s4 + (uint64_t)h2 * s3 + (uint64_t)h3 * s2 + (uint64_t)h4 * s1;
        uint64_t d1 = (uint64_t)h0 * r1 + (uint64_t)h1 * r0 + (uint64_t)h2 * s4 + (uint64_t)h3 * s3 + (uint64_t)h4 * s2;
        uint64_t d2 = (uint64_t)h0 * r2 + (uint64_t)h1 * r1 + (uint64_t)h2 * r0 + (uint64_t)h3 * s4 + (uint64_t)h4 * s3;
        uint64_t d3 = (uint64_t)h0 * r3 + (uint64_t)h1 * r2 + (uint64_t)h2 * r1 + (uint64_t)h3 * r0 + (uint64_t)h4 * s4;
        uint64_t d4 = (uint64_t)h0 * r4 + (uint64_t)h1 * r3 + (uint64_t)h2 * r2 + (uint64_t)h3 * r1 + (uint64_t)h4 * r0;

        uint32_t c;
        c = (uint32_t)(d0 >> 26); h0 = (uint32_t)d0 & 0x3ffffff;
        d1 += c;                  c = (uint32_t)(d1 >> 26); h1 = (uint32_t)d1 & 0x3ffffff;
        d2 += c;                  c = (uint32_t)(d2 >> 26); h2 = (uint32_t)d2 & 0x3ffffff;
        d3 += c;                  c = (uint32_t)(d3 >> 26); h3 = (uint32_t)d3 & 0x3ffffff;
        d4 += c;                  c = (uint32_t)(d4 >> 26); h4 = (uint32_t)d4 & 0x3ffffff;
        h0 += c * 5;               c = (h0 >> 26); h0 &= 0x3ffffff;
        h1 += c;

        m += 16;
        bytes -= 16;
    }

    ctx->h[0] = h0; ctx->h[1] = h1; ctx->h[2] = h2; ctx->h[3] = h3; ctx->h[4] = h4;
}

void poly1305_update(struct poly1305_ctx *ctx, const uint8_t *data, size_t len)
{
    if (ctx->buffer_len)
    {
        size_t n = 16 - ctx->buffer_len;
        if (n > len)
        {
            n = len;
        }
        memcpy(ctx->buffer + ctx->buffer_len, data, n);
        ctx->buffer_len += (uint32_t)n;
        data += n;
        len -= n;
        if (ctx->buffer_len == 16)
        {
            poly1305_blocks(ctx, ctx->buffer, 16);
            ctx->buffer_len = 0;
        }
    }

    if (len >= 16)
    {
        size_t full = len & ~(size_t)15;
        poly1305_blocks(ctx, data, full);
        data += full;
        len -= full;
    }

    if (len)
    {
        memcpy(ctx->buffer, data, len);
        ctx->buffer_len = (uint32_t)len;
    }
}

void poly1305_final(struct poly1305_ctx *ctx, uint8_t tag[POLY1305_TAG_LEN])
{
    if (ctx->buffer_len)
    {
        uint8_t buf[16];
        memset(buf, 0, 16);
        memcpy(buf, ctx->buffer, ctx->buffer_len);
        buf[ctx->buffer_len] = 1; /* the "1" byte that stands in for the omitted hibit on this short final block */
        ctx->final = 1;
        poly1305_blocks(ctx, buf, 16);
    }

    uint32_t h0 = ctx->h[0], h1 = ctx->h[1], h2 = ctx->h[2], h3 = ctx->h[3], h4 = ctx->h[4];
    uint32_t c, g0, g1, g2, g3, g4;

    c = h1 >> 26; h1 &= 0x3ffffff;
    h2 += c;     c = h2 >> 26; h2 &= 0x3ffffff;
    h3 += c;     c = h3 >> 26; h3 &= 0x3ffffff;
    h4 += c;     c = h4 >> 26; h4 &= 0x3ffffff;
    h0 += c * 5; c = h0 >> 26; h0 &= 0x3ffffff;
    h1 += c;

    /* Compute h - p (p = 2^130-5) and take it instead whenever h >= p,
       done branchlessly via a mask so the timing doesn't depend on
       the secret accumulator value. */
    g0 = h0 + 5; c = g0 >> 26; g0 &= 0x3ffffff;
    g1 = h1 + c; c = g1 >> 26; g1 &= 0x3ffffff;
    g2 = h2 + c; c = g2 >> 26; g2 &= 0x3ffffff;
    g3 = h3 + c; c = g3 >> 26; g3 &= 0x3ffffff;
    g4 = h4 + c - (1UL << 26);

    uint32_t mask = (g4 >> 31) - 1; /* all-1s if h+5 didn't overflow past 2^130 (so g is the right reduced value), else all-0s */
    g0 &= mask; g1 &= mask; g2 &= mask; g3 &= mask; g4 &= mask;
    mask = ~mask;
    h0 = (h0 & mask) | g0;
    h1 = (h1 & mask) | g1;
    h2 = (h2 & mask) | g2;
    h3 = (h3 & mask) | g3;
    h4 = (h4 & mask) | g4;

    uint32_t f0 = (h0) | (h1 << 26);
    uint32_t f1 = (h1 >> 6) | (h2 << 20);
    uint32_t f2 = (h2 >> 12) | (h3 << 14);
    uint32_t f3 = (h3 >> 18) | (h4 << 8);

    uint64_t t;
    t = (uint64_t)f0 + ctx->pad[0];            f0 = (uint32_t)t;
    t = (uint64_t)f1 + ctx->pad[1] + (t >> 32); f1 = (uint32_t)t;
    t = (uint64_t)f2 + ctx->pad[2] + (t >> 32); f2 = (uint32_t)t;
    t = (uint64_t)f3 + ctx->pad[3] + (t >> 32); f3 = (uint32_t)t;

    u32to8le(tag + 0, f0);
    u32to8le(tag + 4, f1);
    u32to8le(tag + 8, f2);
    u32to8le(tag + 12, f3);
}

void poly1305_mac(const uint8_t key[POLY1305_KEY_LEN], const uint8_t *data, size_t len, uint8_t tag[POLY1305_TAG_LEN])
{
    struct poly1305_ctx ctx;
    poly1305_init(&ctx, key);
    poly1305_update(&ctx, data, len);
    poly1305_final(&ctx, tag);
}