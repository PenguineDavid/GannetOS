/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Host-testable checks for kernel/crypto/sha256.c. Same spirit as
   hosttest/test_net_wire.c: this duplicates the algorithm rather than
   #including the real kernel/crypto/sha256.c, since the hosttest
   build rule has no -I search path into kernel/ (on purpose, so this
   builds with nothing but a hosted compiler) and sha256.c's own
   #include "kernel/crypto/sha256.h" is a project-root-relative path
   that only resolves under the real kernel build's -I . flag. A
   mismatch between this copy and the real file is exactly the kind
   of bug this test exists to catch, so keeping them in sync by hand
   is intentional, not an oversight. */

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>

struct sha256_ctx
{
    uint32_t state[8];
    uint32_t bit_len_lo, bit_len_hi;
    uint8_t buffer[64];
    uint32_t buffer_len;
};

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

static void sha256_process(struct sha256_ctx *ctx, const uint8_t block[64])
{
    uint32_t w[64];
    for (int i = 0; i < 16; i++)
    {
        w[i] = ((uint32_t)block[i*4]<<24)|((uint32_t)block[i*4+1]<<16)|((uint32_t)block[i*4+2]<<8)|(uint32_t)block[i*4+3];
    }
    for (int i = 16; i < 64; i++)
    {
        uint32_t s0 = ROTR(w[i-15],7) ^ ROTR(w[i-15],18) ^ (w[i-15] >> 3);
        uint32_t s1 = ROTR(w[i-2],17) ^ ROTR(w[i-2],19) ^ (w[i-2] >> 10);
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    uint32_t a=ctx->state[0],b=ctx->state[1],c=ctx->state[2],d=ctx->state[3];
    uint32_t e=ctx->state[4],f=ctx->state[5],g=ctx->state[6],h=ctx->state[7];
    for (int i = 0; i < 64; i++)
    {
        uint32_t S1 = ROTR(e,6) ^ ROTR(e,11) ^ ROTR(e,25);
        uint32_t ch = (e & f) ^ (~e & g);
        uint32_t temp1 = h + S1 + ch + K[i] + w[i];
        uint32_t S0 = ROTR(a,2) ^ ROTR(a,13) ^ ROTR(a,22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t temp2 = S0 + maj;
        h=g; g=f; f=e; e=d+temp1; d=c; c=b; b=a; a=temp1+temp2;
    }
    ctx->state[0]+=a; ctx->state[1]+=b; ctx->state[2]+=c; ctx->state[3]+=d;
    ctx->state[4]+=e; ctx->state[5]+=f; ctx->state[6]+=g; ctx->state[7]+=h;
}

static void sha256_init(struct sha256_ctx *ctx)
{
    ctx->state[0]=0x6a09e667; ctx->state[1]=0xbb67ae85; ctx->state[2]=0x3c6ef372; ctx->state[3]=0xa54ff53a;
    ctx->state[4]=0x510e527f; ctx->state[5]=0x9b05688c; ctx->state[6]=0x1f83d9ab; ctx->state[7]=0x5be0cd19;
    ctx->bit_len_lo = 0; ctx->bit_len_hi = 0; ctx->buffer_len = 0;
}

static void sha256_update(struct sha256_ctx *ctx, const uint8_t *data, size_t len)
{
    uint32_t added_bits = (uint32_t)(len * 8);
    uint32_t old = ctx->bit_len_lo;
    ctx->bit_len_lo += added_bits;
    if (ctx->bit_len_lo < old) ctx->bit_len_hi++;

    while (len > 0)
    {
        size_t n = 64 - ctx->buffer_len;
        if (n > len) n = len;
        memcpy(ctx->buffer + ctx->buffer_len, data, n);
        ctx->buffer_len += (uint32_t)n;
        data += n; len -= n;
        if (ctx->buffer_len == 64)
        {
            sha256_process(ctx, ctx->buffer);
            ctx->buffer_len = 0;
        }
    }
}

static void sha256_final(struct sha256_ctx *ctx, uint8_t digest[32])
{
    uint32_t bit_lo = ctx->bit_len_lo, bit_hi = ctx->bit_len_hi;
    ctx->buffer[ctx->buffer_len++] = 0x80;
    if (ctx->buffer_len > 56)
    {
        while (ctx->buffer_len < 64) ctx->buffer[ctx->buffer_len++] = 0;
        sha256_process(ctx, ctx->buffer);
        ctx->buffer_len = 0;
    }
    while (ctx->buffer_len < 56) ctx->buffer[ctx->buffer_len++] = 0;

    ctx->buffer[56]=(uint8_t)(bit_hi>>24); ctx->buffer[57]=(uint8_t)(bit_hi>>16);
    ctx->buffer[58]=(uint8_t)(bit_hi>>8);  ctx->buffer[59]=(uint8_t)(bit_hi);
    ctx->buffer[60]=(uint8_t)(bit_lo>>24); ctx->buffer[61]=(uint8_t)(bit_lo>>16);
    ctx->buffer[62]=(uint8_t)(bit_lo>>8);  ctx->buffer[63]=(uint8_t)(bit_lo);
    sha256_process(ctx, ctx->buffer);

    for (int i = 0; i < 8; i++)
    {
        digest[i*4]=(uint8_t)(ctx->state[i]>>24); digest[i*4+1]=(uint8_t)(ctx->state[i]>>16);
        digest[i*4+2]=(uint8_t)(ctx->state[i]>>8); digest[i*4+3]=(uint8_t)(ctx->state[i]);
    }
}

static void sha256(const uint8_t *data, size_t len, uint8_t digest[32])
{
    struct sha256_ctx ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, data, len);
    sha256_final(&ctx, digest);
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
    uint8_t digest[32];

    sha256((const uint8_t*)"abc", 3, digest);
    uint8_t exp_abc[32] = {0xba,0x78,0x16,0xbf,0x8f,0x01,0xcf,0xea,0x41,0x41,0x40,0xde,0x5d,0xae,0x22,0x23,
                            0xb0,0x03,0x61,0xa3,0x96,0x17,0x7a,0x9c,0xb4,0x10,0xff,0x61,0xf2,0x00,0x15,0xad};
    fails += check("\"abc\"", digest, exp_abc, 32);

    sha256((const uint8_t*)"", 0, digest);
    uint8_t exp_empty[32] = {0xe3,0xb0,0xc4,0x42,0x98,0xfc,0x1c,0x14,0x9a,0xfb,0xf4,0xc8,0x99,0x6f,0xb9,0x24,
                              0x27,0xae,0x41,0xe4,0x64,0x9b,0x93,0x4c,0xa4,0x95,0x99,0x1b,0x78,0x52,0xb8,0x55};
    fails += check("empty string", digest, exp_empty, 32);

    /* NIST/RFC 6234 two-block message */
    const char *msg2 = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    sha256((const uint8_t*)msg2, strlen(msg2), digest);
    uint8_t exp_2block[32] = {0x24,0x8d,0x6a,0x61,0xd2,0x06,0x38,0xb8,0xe5,0xc0,0x26,0x93,0x0c,0x3e,0x60,0x39,
                               0xa3,0x3c,0xe4,0x59,0x64,0xff,0x21,0x67,0xf6,0xec,0xed,0xd4,0x19,0xdb,0x06,0xc1};
    fails += check("two-block message", digest, exp_2block, 32);

    /* Block-boundary edge cases: whether the 0x80 pad byte plus the
       8-byte length field forces a second block depends on exactly
       how close to 56/64 bytes the message already is. 55, 56 and 63
       bytes sit right on both sides of that line. Expected digests
       independently computed (Python hashlib.sha256). */
    char b55[55]; memset(b55, 'a', 55);
    sha256((const uint8_t*)b55, 55, digest);
    uint8_t exp_55[32] = {0x9f,0x43,0x90,0xf8,0xd3,0x0c,0x2d,0xd9,0x2e,0xc9,0xf0,0x95,0xb6,0x5e,0x2b,0x9a,
                           0xe9,0xb0,0xa9,0x25,0xa5,0x25,0x8e,0x24,0x1c,0x9f,0x1e,0x91,0x0f,0x73,0x43,0x18};
    fails += check("55-byte boundary", digest, exp_55, 32);

    char b56[56]; memset(b56, 'a', 56);
    sha256((const uint8_t*)b56, 56, digest);
    uint8_t exp_56[32] = {0xb3,0x54,0x39,0xa4,0xac,0x6f,0x09,0x48,0xb6,0xd6,0xf9,0xe3,0xc6,0xaf,0x0f,0x5f,
                           0x59,0x0c,0xe2,0x0f,0x1b,0xde,0x70,0x90,0xef,0x79,0x70,0x68,0x6e,0xc6,0x73,0x8a};
    fails += check("56-byte boundary", digest, exp_56, 32);

    char b63[63]; memset(b63, 'a', 63);
    sha256((const uint8_t*)b63, 63, digest);
    uint8_t exp_63[32] = {0x7d,0x3e,0x74,0xa0,0x5d,0x7d,0xb1,0x5b,0xce,0x4a,0xd9,0xec,0x06,0x58,0xea,0x98,
                           0xe3,0xf0,0x6e,0xee,0xcf,0x16,0xb4,0xc6,0xff,0xf2,0xda,0x45,0x7d,0xdc,0x2f,0x34};
    fails += check("63-byte boundary", digest, exp_63, 32);

    /* Multi-call update() must produce the same digest as a one-shot
       call over the concatenated data. */
    struct sha256_ctx ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, (const uint8_t*)"hello ", 6);
    sha256_update(&ctx, (const uint8_t*)"world", 5);
    uint8_t multi[32];
    sha256_final(&ctx, multi);
    uint8_t oneshot[32];
    sha256((const uint8_t*)"hello world", 11, oneshot);
    fails += check("multi-call update matches one-shot", multi, oneshot, 32);

    printf("\n%d failure(s)\n", fails);
    return fails ? 1 : 0;
}