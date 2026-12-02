/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Host-testable checks for kernel/crypto/hmac_sha256.c. Duplicates
   both that file and sha256.c (HMAC needs SHA-256 underneath) rather
   than #including them - see test_crypto_sha256.c's header comment
   for why the hosttest build can't reach into kernel/ at all. */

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
        h=g; g=f; f=e; e=d+temp1;
        d=c; c=b; b=a; a=temp1+temp2;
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
    if (ctx->bit_len_lo < old)
    {
        ctx->bit_len_hi++;
    }
    while (len > 0)
    {
        size_t n = 64 - ctx->buffer_len;
        if (n > len)
        {
            n = len;
        }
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
        while (ctx->buffer_len < 64)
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

#define HKDF_MAX_INFO_LEN 256
#define HKDF_MAX_OKM_LEN (255 * 32)

static void hmac_sha256(const uint8_t *key, size_t key_len, const uint8_t *data, size_t data_len, uint8_t out[32])
{
    uint8_t k[64];
    memset(k, 0, 64);
    if (key_len > 64)
    {
        sha256(key, key_len, k);
    }
    else
    {
        memcpy(k, key, key_len);
    }

    uint8_t ipad[64], opad[64];
    for (int i = 0; i < 64; i++)
    {
        ipad[i] = k[i] ^ 0x36;
        opad[i] = k[i] ^ 0x5c;
    }

    struct sha256_ctx ctx;
    uint8_t inner[32];
    sha256_init(&ctx);
    sha256_update(&ctx, ipad, 64);
    sha256_update(&ctx, data, data_len);
    sha256_final(&ctx, inner);

    sha256_init(&ctx);
    sha256_update(&ctx, opad, 64);
    sha256_update(&ctx, inner, 32);
    sha256_final(&ctx, out);
}

static void hkdf_extract(const uint8_t *salt, size_t salt_len, const uint8_t *ikm, size_t ikm_len, uint8_t prk[32])
{
    hmac_sha256(salt, salt_len, ikm, ikm_len, prk);
}

static int hkdf_expand(const uint8_t prk[32], const uint8_t *info, size_t info_len, uint8_t *okm, size_t okm_len)
{
    if (okm_len > HKDF_MAX_OKM_LEN || info_len > HKDF_MAX_INFO_LEN)
    {
        return -1;
    }

    uint8_t t[32];
    uint32_t t_len = 0;
    uint32_t n = (uint32_t)((okm_len + 31) / 32);
    size_t produced = 0;

    for (uint32_t i = 1; i <= n; i++)
    {
        uint8_t buf[32 + HKDF_MAX_INFO_LEN + 1];
        uint32_t pos = 0;
        memcpy(buf + pos, t, t_len); pos += t_len;
        memcpy(buf + pos, info, info_len); pos += (uint32_t)info_len;
        buf[pos++] = (uint8_t)i;

        hmac_sha256(prk, 32, buf, pos, t);
        t_len = 32;

        size_t n_copy = (okm_len - produced) < 32 ? (okm_len - produced) : 32;
        memcpy(okm + produced, t, n_copy);
        produced += n_copy;
    }
    return 0;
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

    /* RFC 4231 test case 2: a key shorter than the SHA-256 block size. */
    uint8_t mac[32];
    hmac_sha256((const uint8_t*)"Jefe", 4, (const uint8_t*)"what do ya want for nothing?", 28, mac);
    uint8_t exp_mac[32] = {0x5b,0xdc,0xc1,0x46,0xbf,0x60,0x75,0x4e,0x6a,0x04,0x24,0x26,0x08,0x95,0x75,0xc7,
                            0x5a,0x00,0x3f,0x08,0x9d,0x27,0x39,0x83,0x9d,0xec,0x58,0xb9,0x64,0xec,0x38,0x43};
    fails += check("hmac-sha256 RFC 4231 test case 2", mac, exp_mac, 32);

    /* RFC 5869 test case 1 (basic, SHA-256) */
    uint8_t ikm[22]; memset(ikm, 0x0b, 22);
    uint8_t salt[13] = {0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0a,0x0b,0x0c};
    uint8_t info[10] = {0xf0,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,0xf9};
    uint8_t prk[32];
    hkdf_extract(salt, 13, ikm, 22, prk);
    uint8_t exp_prk[32] = {0x07,0x77,0x09,0x36,0x2c,0x2e,0x32,0xdf,0x0d,0xdc,0x3f,0x0d,0xc4,0x7b,0xba,0x63,
                            0x90,0xb6,0xc7,0x3b,0xb5,0x0f,0x9c,0x31,0x22,0xec,0x84,0x4a,0xd7,0xc2,0xb3,0xe5};
    fails += check("hkdf-extract RFC 5869 test case 1", prk, exp_prk, 32);

    uint8_t okm[42];
    hkdf_expand(prk, info, 10, okm, 42);
    uint8_t exp_okm[42] = {0x3c,0xb2,0x5f,0x25,0xfa,0xac,0xd5,0x7a,0x90,0x43,0x4f,0x64,0xd0,0x36,0x2f,0x2a,
                            0x2d,0x2d,0x0a,0x90,0xcf,0x1a,0x5a,0x4c,0x5d,0xb0,0x2d,0x56,0xec,0xc4,0xc5,0xbf,
                            0x34,0x00,0x72,0x08,0xd5,0xb8,0x87,0x18,0x58,0x65};
    fails += check("hkdf-expand RFC 5869 test case 1", okm, exp_okm, 42);

    printf("\n%d failure(s)\n", fails);
    return fails ? 1 : 0;
}