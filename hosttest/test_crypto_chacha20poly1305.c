/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Host-testable checks for kernel/crypto/chacha20poly1305.c.
   Duplicates chacha20.c and poly1305.c too, since the AEAD
   construction is built directly on both - see
   test_crypto_sha256.c's header comment for why the hosttest build
   can't just #include the real kernel/ sources. */

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>

/* ---- chacha20 ---- */

#define ROTL32(v, n) (((v) << (n)) | ((v) >> (32 - (n))))

static uint32_t u8to32le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void u32to8le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

#define QR(a, b, c, d)                    \
    do                                     \
    {                                      \
        a += b; d ^= a; d = ROTL32(d, 16); \
        c += d; b ^= c; b = ROTL32(b, 12); \
        a += b; d ^= a; d = ROTL32(d, 8);  \
        c += d; b ^= c; b = ROTL32(b, 7);  \
    } while (0)

static void chacha20_block(const uint8_t key[32], uint32_t counter, const uint8_t nonce[12], uint8_t out[64])
{
    uint32_t state[16];
    static const uint32_t constants[4] = {0x61707865, 0x3320646e, 0x79622d32, 0x6b206574};

    for (int i = 0; i < 4; i++)
    {
        state[i] = constants[i];
    }
    for (int i = 0; i < 8; i++)
    {
        state[4 + i] = u8to32le(key + i * 4);
    }
    state[12] = counter;
    for (int i = 0; i < 3; i++)
    {
        state[13 + i] = u8to32le(nonce + i * 4);
    }

    uint32_t x[16];
    memcpy(x, state, sizeof(x));

    for (int i = 0; i < 10; i++)
    {
        QR(x[0], x[4], x[8],  x[12]);
        QR(x[1], x[5], x[9],  x[13]);
        QR(x[2], x[6], x[10], x[14]);
        QR(x[3], x[7], x[11], x[15]);
        QR(x[0], x[5], x[10], x[15]);
        QR(x[1], x[6], x[11], x[12]);
        QR(x[2], x[7], x[8],  x[13]);
        QR(x[3], x[4], x[9],  x[14]);
    }
    for (int i = 0; i < 16; i++)
    {
        x[i] += state[i];
    }
    for (int i = 0; i < 16; i++)
    {
        u32to8le(out + i * 4, x[i]);
    }
}

static void chacha20_crypt(const uint8_t key[32], uint32_t counter, const uint8_t nonce[12],
                            const uint8_t *in, uint8_t *out, size_t len)
{
    uint8_t block[64];
    size_t i = 0;
    while (len > 0)
    {
        chacha20_block(key, counter, nonce, block);
        counter++;
        size_t n = len < 64 ? len : 64;
        for (size_t j = 0; j < n; j++)
        {
            out[i + j] = in[i + j] ^ block[j];
        }
        i += n;
        len -= n;
    }
}

/* ---- poly1305 ---- */

struct poly1305_ctx
{
    uint32_t r[5];
    uint32_t h[5];
    uint32_t pad[4];
    uint8_t  buffer[16];
    uint32_t buffer_len;
    int      final;
};

static void poly1305_init(struct poly1305_ctx *ctx, const uint8_t key[32])
{
    uint32_t t0 = u8to32le(key + 0), t1 = u8to32le(key + 4);
    uint32_t t2 = u8to32le(key + 8), t3 = u8to32le(key + 12);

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

static void poly1305_blocks(struct poly1305_ctx *ctx, const uint8_t *m, size_t bytes)
{
    const uint32_t hibit = ctx->final ? 0 : (1UL << 24);
    uint32_t r0 = ctx->r[0], r1 = ctx->r[1], r2 = ctx->r[2], r3 = ctx->r[3], r4 = ctx->r[4];
    uint32_t s1 = r1 * 5, s2 = r2 * 5, s3 = r3 * 5, s4 = r4 * 5;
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

static void poly1305_update(struct poly1305_ctx *ctx, const uint8_t *data, size_t len)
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

static void poly1305_final(struct poly1305_ctx *ctx, uint8_t tag[16])
{
    if (ctx->buffer_len)
    {
        uint8_t buf[16];
        memset(buf, 0, 16);
        memcpy(buf, ctx->buffer, ctx->buffer_len);
        buf[ctx->buffer_len] = 1;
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

    g0 = h0 + 5; c = g0 >> 26; g0 &= 0x3ffffff;
    g1 = h1 + c; c = g1 >> 26; g1 &= 0x3ffffff;
    g2 = h2 + c; c = g2 >> 26; g2 &= 0x3ffffff;
    g3 = h3 + c; c = g3 >> 26; g3 &= 0x3ffffff;
    g4 = h4 + c - (1UL << 26);

    uint32_t mask = (g4 >> 31) - 1;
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

/* ---- AEAD construction (RFC 8439 section 2.8) ---- */

static const uint8_t zero16[16] = {0};

static void write_len64le(uint8_t buf[8], uint64_t len)
{
    for (int i = 0; i < 8; i++)
    {
        buf[i] = (uint8_t)(len >> (8 * i));
    }
}

static void compute_tag(const uint8_t otk[32], const uint8_t *aad, size_t aad_len,
                         const uint8_t *ct, size_t ct_len, uint8_t tag[16])
{
    struct poly1305_ctx pctx;
    poly1305_init(&pctx, otk);

    poly1305_update(&pctx, aad, aad_len);
    size_t aad_pad = (16 - (aad_len % 16)) % 16;
    if (aad_pad)
    {
        poly1305_update(&pctx, zero16, aad_pad);
    }

    poly1305_update(&pctx, ct, ct_len);
    size_t ct_pad = (16 - (ct_len % 16)) % 16;
    if (ct_pad)
    {
        poly1305_update(&pctx, zero16, ct_pad);
    }

    uint8_t lenbuf[16];
    write_len64le(lenbuf, (uint64_t)aad_len);
    write_len64le(lenbuf + 8, (uint64_t)ct_len);
    poly1305_update(&pctx, lenbuf, 16);

    poly1305_final(&pctx, tag);
}

static int constant_time_eq(const uint8_t *a, const uint8_t *b, size_t n)
{
    uint8_t diff = 0;
    for (size_t i = 0; i < n; i++)
    {
        diff |= (uint8_t)(a[i] ^ b[i]);
    }
    return diff == 0;
}

static void chacha20poly1305_encrypt(const uint8_t key[32], const uint8_t nonce[12],
                                      const uint8_t *aad, size_t aad_len,
                                      const uint8_t *plaintext, size_t pt_len,
                                      uint8_t *ciphertext_out, uint8_t tag_out[16])
{
    uint8_t otk[64];
    chacha20_block(key, 0, nonce, otk);
    chacha20_crypt(key, 1, nonce, plaintext, ciphertext_out, pt_len);
    compute_tag(otk, aad, aad_len, ciphertext_out, pt_len, tag_out);
}

static int chacha20poly1305_decrypt(const uint8_t key[32], const uint8_t nonce[12],
                                     const uint8_t *aad, size_t aad_len,
                                     const uint8_t *ciphertext, size_t ct_len,
                                     const uint8_t tag[16], uint8_t *plaintext_out)
{
    uint8_t otk[64];
    chacha20_block(key, 0, nonce, otk);

    uint8_t computed_tag[16];
    compute_tag(otk, aad, aad_len, ciphertext, ct_len, computed_tag);

    if (!constant_time_eq(computed_tag, tag, 16))
    {
        return 0;
    }

    chacha20_crypt(key, 1, nonce, ciphertext, plaintext_out, ct_len);
    return 1;
}

static int check(const char *name, const uint8_t *got, const uint8_t *expected, size_t n)
{
    if (memcmp(got, expected, n) == 0)
    {
        printf("PASS: %s\n", name);
        return 0;
    }
    printf("FAIL: %s\n", name);
    return 1;
}

int main(void)
{
    int fails = 0;

    /* RFC 8439 section 2.8.2 test vector */
    uint8_t key[32];
    for (int i = 0; i < 32; i++)
    {
        key[i] = (uint8_t)(0x80 + i);
    }
    uint8_t nonce[12] = {0x07, 0, 0, 0, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47};
    uint8_t aad[12] = {0x50, 0x51, 0x52, 0x53, 0xc0, 0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7};
    const char *pt = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, sunscreen would be it.";
    size_t ptlen = strlen(pt);

    uint8_t ct[128], tag[16];
    chacha20poly1305_encrypt(key, nonce, aad, 12, (const uint8_t *)pt, ptlen, ct, tag);

    uint8_t exp_ct[114] = {
        0xd3,0x1a,0x8d,0x34,0x64,0x8e,0x60,0xdb,0x7b,0x86,0xaf,0xbc,0x53,0xef,0x7e,0xc2,
        0xa4,0xad,0xed,0x51,0x29,0x6e,0x08,0xfe,0xa9,0xe2,0xb5,0xa7,0x36,0xee,0x62,0xd6,
        0x3d,0xbe,0xa4,0x5e,0x8c,0xa9,0x67,0x12,0x82,0xfa,0xfb,0x69,0xda,0x92,0x72,0x8b,
        0x1a,0x71,0xde,0x0a,0x9e,0x06,0x0b,0x29,0x05,0xd6,0xa5,0xb6,0x7e,0xcd,0x3b,0x36,
        0x92,0xdd,0xbd,0x7f,0x2d,0x77,0x8b,0x8c,0x98,0x03,0xae,0xe3,0x28,0x09,0x1b,0x58,
        0xfa,0xb3,0x24,0xe4,0xfa,0xd6,0x75,0x94,0x55,0x85,0x80,0x8b,0x48,0x31,0xd7,0xbc,
        0x3f,0xf4,0xde,0xf0,0x8e,0x4b,0x7a,0x9d,0xe5,0x76,0xd2,0x65,0x86,0xce,0xc6,0x4b,
        0x61,0x16
    };
    uint8_t exp_tag[16] = {0x1a, 0xe1, 0x0b, 0x59, 0x4f, 0x09, 0xe2, 0x6a, 0x7e, 0x90, 0x2e, 0xcb, 0xd0, 0x60, 0x06, 0x91};

    fails += check("chacha20poly1305_encrypt ciphertext", ct, exp_ct, 114);
    fails += check("chacha20poly1305_encrypt tag", tag, exp_tag, 16);

    uint8_t recovered[128];
    int ok = chacha20poly1305_decrypt(key, nonce, aad, 12, ct, ptlen, tag, recovered);
    if (ok && memcmp(recovered, pt, ptlen) == 0)
    {
        printf("PASS: chacha20poly1305_decrypt round-trip\n");
    }
    else
    {
        printf("FAIL: chacha20poly1305_decrypt round-trip\n");
        fails++;
    }

    uint8_t bad_ct[128];
    memcpy(bad_ct, ct, ptlen);
    bad_ct[5] ^= 0x01;
    int should_fail = chacha20poly1305_decrypt(key, nonce, aad, 12, bad_ct, ptlen, tag, recovered);
    if (!should_fail)
    {
        printf("PASS: chacha20poly1305_decrypt rejects a tampered ciphertext\n");
    }
    else
    {
        printf("FAIL: chacha20poly1305_decrypt rejects a tampered ciphertext\n");
        fails++;
    }

    uint8_t bad_tag[16];
    memcpy(bad_tag, tag, 16);
    bad_tag[0] ^= 0x01;
    should_fail = chacha20poly1305_decrypt(key, nonce, aad, 12, ct, ptlen, bad_tag, recovered);
    if (!should_fail)
    {
        printf("PASS: chacha20poly1305_decrypt rejects a tampered tag\n");
    }
    else
    {
        printf("FAIL: chacha20poly1305_decrypt rejects a tampered tag\n");
        fails++;
    }

    printf("\n%d failure(s)\n", fails);
    return fails ? 1 : 0;
}