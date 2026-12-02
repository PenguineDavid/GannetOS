/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* FIPS 180-4 SHA-256. Verified against the standard "abc" and empty-
   string vectors, a two-block message, and the block-boundary edge
   cases at 55/56/63-byte inputs (the padding byte and the 8-byte
   length field either do or don't force a second block, depending on
   exactly where the message ends - those three lengths exercise both
   sides of that line). See hosttest/test_crypto_sha256.c. */

#include "kernel/crypto/sha256.h"
#include <string.h>

static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

#define ROTR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha256_process(struct sha256_ctx *ctx, const uint8_t block[SHA256_BLOCK_LEN])
{
    uint32_t w[64];
    for (int i = 0; i < 16; i++)
    {
        w[i] = ((uint32_t)block[i * 4] << 24) | ((uint32_t)block[i * 4 + 1] << 16) |
               ((uint32_t)block[i * 4 + 2] << 8) | (uint32_t)block[i * 4 + 3];
    }
    for (int i = 16; i < 64; i++)
    {
        uint32_t s0 = ROTR(w[i - 15], 7) ^ ROTR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ROTR(w[i - 2], 17) ^ ROTR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    uint32_t a = ctx->state[0], b = ctx->state[1], c = ctx->state[2], d = ctx->state[3];
    uint32_t e = ctx->state[4], f = ctx->state[5], g = ctx->state[6], h = ctx->state[7];

    for (int i = 0; i < 64; i++)
    {
        uint32_t S1 = ROTR(e, 6) ^ ROTR(e, 11) ^ ROTR(e, 25);
        uint32_t ch = (e & f) ^ (~e & g);
        uint32_t temp1 = h + S1 + ch + K[i] + w[i];
        uint32_t S0 = ROTR(a, 2) ^ ROTR(a, 13) ^ ROTR(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t temp2 = S0 + maj;
        h = g; g = f; f = e; e = d + temp1;
        d = c; c = b; b = a; a = temp1 + temp2;
    }

    ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}

void sha256_init(struct sha256_ctx *ctx)
{
    ctx->state[0] = 0x6a09e667; ctx->state[1] = 0xbb67ae85;
    ctx->state[2] = 0x3c6ef372; ctx->state[3] = 0xa54ff53a;
    ctx->state[4] = 0x510e527f; ctx->state[5] = 0x9b05688c;
    ctx->state[6] = 0x1f83d9ab; ctx->state[7] = 0x5be0cd19;
    ctx->bit_len_lo = 0;
    ctx->bit_len_hi = 0;
    ctx->buffer_len = 0;
}

void sha256_update(struct sha256_ctx *ctx, const uint8_t *data, size_t len)
{
    uint32_t added_bits = (uint32_t)(len * 8);
    uint32_t old = ctx->bit_len_lo;
    ctx->bit_len_lo += added_bits;
    if (ctx->bit_len_lo < old)
    {
        ctx->bit_len_hi++; /* carry out of the low half - plain ADC, no 64-bit op needed */
    }

    while (len > 0)
    {
        size_t n = SHA256_BLOCK_LEN - ctx->buffer_len;
        if (n > len)
        {
            n = len;
        }
        memcpy(ctx->buffer + ctx->buffer_len, data, n);
        ctx->buffer_len += (uint32_t)n;
        data += n;
        len -= n;
        if (ctx->buffer_len == SHA256_BLOCK_LEN)
        {
            sha256_process(ctx, ctx->buffer);
            ctx->buffer_len = 0;
        }
    }
}

void sha256_final(struct sha256_ctx *ctx, uint8_t digest[SHA256_DIGEST_LEN])
{
    uint32_t bit_lo = ctx->bit_len_lo, bit_hi = ctx->bit_len_hi;

    /* Append the mandatory 0x80 bit-marker byte. If that pushes past
       byte 56 (no room left for the 8-byte length in this block),
       zero-pad out to a full block, process it, and start a fresh
       one - then pad *that* block with zeros up to byte 56 either
       way. This is the one part of SHA-256 padding that's genuinely
       fiddly to get right; see the 55/56/63-byte hosttest cases,
       which sit right on both sides of this branch. */
    ctx->buffer[ctx->buffer_len++] = 0x80;
    if (ctx->buffer_len > 56)
    {
        while (ctx->buffer_len < SHA256_BLOCK_LEN)
        {
            ctx->buffer[ctx->buffer_len++] = 0;
        }
        sha256_process(ctx, ctx->buffer);
        ctx->buffer_len = 0;
    }
    while (ctx->buffer_len < 56)
    {
        ctx->buffer[ctx->buffer_len++] = 0;
    }

    ctx->buffer[56] = (uint8_t)(bit_hi >> 24); ctx->buffer[57] = (uint8_t)(bit_hi >> 16);
    ctx->buffer[58] = (uint8_t)(bit_hi >> 8);  ctx->buffer[59] = (uint8_t)(bit_hi);
    ctx->buffer[60] = (uint8_t)(bit_lo >> 24); ctx->buffer[61] = (uint8_t)(bit_lo >> 16);
    ctx->buffer[62] = (uint8_t)(bit_lo >> 8);  ctx->buffer[63] = (uint8_t)(bit_lo);
    sha256_process(ctx, ctx->buffer);

    for (int i = 0; i < 8; i++)
    {
        digest[i * 4]     = (uint8_t)(ctx->state[i] >> 24);
        digest[i * 4 + 1] = (uint8_t)(ctx->state[i] >> 16);
        digest[i * 4 + 2] = (uint8_t)(ctx->state[i] >> 8);
        digest[i * 4 + 3] = (uint8_t)(ctx->state[i]);
    }
}

void sha256(const uint8_t *data, size_t len, uint8_t digest[SHA256_DIGEST_LEN])
{
    struct sha256_ctx ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, data, len);
    sha256_final(&ctx, digest);
}