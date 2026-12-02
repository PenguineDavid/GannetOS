/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Host-testable checks for kernel/crypto/x25519.c. See
   test_crypto_sha256.c's header comment for why this duplicates
   rather than #includes the real implementation. */

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>

typedef int64_t gf[16];

static const gf _121665 = {0xDB41, 1};

static void car25519(gf o)
{
    int i;
    int64_t c;
    for (i = 0; i < 16; i++)
    {
        o[i] += (1LL << 16);
        c = o[i] >> 16;
        o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
        o[i] -= c << 16;
    }
}

static void sel25519(gf p, gf q, int b)
{
    int64_t t, c = ~(b - 1);
    int i;
    for (i = 0; i < 16; i++)
    {
        t = c & (p[i] ^ q[i]);
        p[i] ^= t;
        q[i] ^= t;
    }
}

static void pack25519(uint8_t o[32], const gf n)
{
    int i, j, b;
    gf m, t;
    for (i = 0; i < 16; i++)
    {
        t[i] = n[i];
    }
    car25519(t);
    car25519(t);
    car25519(t);
    for (j = 0; j < 2; j++)
    {
        m[0] = t[0] - 0xffed;
        for (i = 1; i < 15; i++)
        {
            m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
            m[i - 1] &= 0xffff;
        }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        b = (int)((m[15] >> 16) & 1);
        m[14] &= 0xffff;
        sel25519(t, m, 1 - b);
    }
    for (i = 0; i < 16; i++)
    {
        o[2 * i] = (uint8_t)(t[i] & 0xff);
        o[2 * i + 1] = (uint8_t)(t[i] >> 8);
    }
}

static void unpack25519(gf o, const uint8_t n[32])
{
    int i;
    for (i = 0; i < 16; i++)
    {
        o[i] = n[2 * i] + ((int64_t)n[2 * i + 1] << 8);
    }
    o[15] &= 0x7fff;
}

static void fadd(gf o, const gf a, const gf b)
{
    for (int i = 0; i < 16; i++)
    {
        o[i] = a[i] + b[i];
    }
}

static void fsub(gf o, const gf a, const gf b)
{
    for (int i = 0; i < 16; i++)
    {
        o[i] = a[i] - b[i];
    }
}

static void fmul(gf o, const gf a, const gf b)
{
    int64_t t[31];
    for (int i = 0; i < 31; i++)
    {
        t[i] = 0;
    }
    for (int i = 0; i < 16; i++)
    {
        for (int j = 0; j < 16; j++)
        {
            t[i + j] += a[i] * b[j];
        }
    }
    for (int i = 0; i < 15; i++)
    {
        t[i] += 38 * t[i + 16];
    }
    for (int i = 0; i < 16; i++)
    {
        o[i] = t[i];
    }
    car25519(o);
    car25519(o);
}

static void fsquare(gf o, const gf a)
{
    fmul(o, a, a);
}

static void finverse(gf o, const gf i)
{
    gf c;
    int a;
    for (a = 0; a < 16; a++)
    {
        c[a] = i[a];
    }
    for (a = 253; a >= 0; a--)
    {
        fsquare(c, c);
        if (a != 2 && a != 4)
        {
            fmul(c, c, i);
        }
    }
    for (a = 0; a < 16; a++)
    {
        o[a] = c[a];
    }
}

static void x25519(uint8_t out[32], const uint8_t scalar[32], const uint8_t point[32])
{
    uint8_t z[32];
    int64_t x[80];
    int64_t r, i;
    gf a, b, c, d, e, f;

    for (i = 0; i < 31; i++)
    {
        z[i] = scalar[i];
    }
    z[31] = (uint8_t)((scalar[31] & 127) | 64);
    z[0] &= 248;

    unpack25519(x, point);
    for (i = 0; i < 16; i++)
    {
        b[i] = x[i];
        d[i] = a[i] = c[i] = 0;
    }
    a[0] = d[0] = 1;

    for (i = 254; i >= 0; --i)
    {
        r = (z[i >> 3] >> (i & 7)) & 1;
        sel25519(a, b, (int)r);
        sel25519(c, d, (int)r);
        fadd(e, a, c);
        fsub(a, a, c);
        fadd(c, b, d);
        fsub(b, b, d);
        fsquare(d, e);
        fsquare(f, a);
        fmul(a, c, a);
        fmul(c, b, e);
        fadd(e, a, c);
        fsub(a, a, c);
        fsquare(b, a);
        fsub(c, d, f);
        fmul(a, c, _121665);
        fadd(a, a, d);
        fmul(c, c, a);
        fmul(a, d, f);
        fmul(d, b, x);
        fsquare(b, e);
        sel25519(a, b, (int)r);
        sel25519(c, d, (int)r);
    }

    for (i = 0; i < 16; i++)
    {
        x[i + 16] = a[i];
        x[i + 32] = c[i];
        x[i + 48] = b[i];
        x[i + 64] = d[i];
    }
    finverse(x + 32, x + 32);
    fmul(x + 16, x + 16, x + 32);
    pack25519(out, x + 16);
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

    /* RFC 7748 section 5.2, X25519 test 1 */
    uint8_t scalar1[32] = {0xa5,0x46,0xe3,0x6b,0xf0,0x52,0x7c,0x9d,0x3b,0x16,0x15,0x4b,0x82,0x46,0x5e,0xdd,
                            0x62,0x14,0x4c,0x0a,0xc1,0xfc,0x5a,0x18,0x50,0x6a,0x22,0x44,0xba,0x44,0x9a,0xc4};
    uint8_t u1[32] = {0xe6,0xdb,0x68,0x67,0x58,0x30,0x30,0xdb,0x35,0x94,0xc1,0xa4,0x24,0xb1,0x5f,0x7c,
                       0x72,0x66,0x24,0xec,0x26,0xb3,0x35,0x3b,0x10,0xa9,0x03,0xa6,0xd0,0xab,0x1c,0x4c};
    uint8_t exp1[32] = {0xc3,0xda,0x55,0x37,0x9d,0xe9,0xc6,0x90,0x8e,0x94,0xea,0x4d,0xf2,0x8d,0x08,0x4f,
                         0x32,0xec,0xcf,0x03,0x49,0x1c,0x71,0xf7,0x54,0xb4,0x07,0x55,0x77,0xa2,0x85,0x52};
    uint8_t out[32];
    x25519(out, scalar1, u1);
    fails += check("x25519 RFC 7748 section 5.2 test 1", out, exp1, 32);

    /* RFC 7748 section 5.2, X25519 test 2 */
    uint8_t scalar2[32] = {0x4b,0x66,0xe9,0xd4,0xd1,0xb4,0x67,0x3c,0x5a,0xd2,0x26,0x91,0x95,0x7d,0x6a,0xf5,
                            0xc1,0x1b,0x64,0x21,0xe0,0xea,0x01,0xd4,0x2c,0xa4,0x16,0x9e,0x79,0x18,0xba,0x0d};
    uint8_t u2[32] = {0xe5,0x21,0x0f,0x12,0x78,0x68,0x11,0xd3,0xf4,0xb7,0x95,0x9d,0x05,0x38,0xae,0x2c,
                       0x31,0xdb,0xe7,0x10,0x6f,0xc0,0x3c,0x3e,0xfc,0x4c,0xd5,0x49,0xc7,0x15,0xa4,0x93};
    uint8_t exp2[32] = {0x95,0xcb,0xde,0x94,0x76,0xe8,0x90,0x7d,0x7a,0xad,0xe4,0x5c,0xb4,0xb8,0x73,0xf8,
                         0x8b,0x59,0x5a,0x68,0x79,0x9f,0xa1,0x52,0xe6,0xf8,0xf7,0x64,0x7a,0xac,0x79,0x57};
    x25519(out, scalar2, u2);
    fails += check("x25519 RFC 7748 section 5.2 test 2", out, exp2, 32);

    /* RFC 7748 section 5.2 iterated tests, starting from k=u=9 */
    uint8_t k[32], u[32];
    memset(k, 0, 32); k[0] = 9;
    memset(u, 0, 32); u[0] = 9;
    x25519(out, k, u);
    uint8_t exp_iter1[32] = {0x42,0x2c,0x8e,0x7a,0x62,0x27,0xd7,0xbc,0xa1,0x35,0x0b,0x3e,0x2b,0xb7,0x27,0x9f,
                              0x78,0x97,0xb8,0x7b,0xb6,0x85,0x4b,0x78,0x3c,0x60,0xe8,0x03,0x11,0xae,0x30,0x79};
    fails += check("x25519 RFC 7748 1-iteration chain", out, exp_iter1, 32);

    memset(k, 0, 32); k[0] = 9;
    memset(u, 0, 32); u[0] = 9;
    for (int iter = 0; iter < 1000; iter++)
    {
        x25519(out, k, u);
        memcpy(u, k, 32);
        memcpy(k, out, 32);
    }
    uint8_t exp_iter1000[32] = {0x68,0x4c,0xf5,0x9b,0xa8,0x33,0x09,0x55,0x28,0x00,0xef,0x56,0x6f,0x2f,0x4d,0x3c,
                                  0x1c,0x38,0x87,0xc4,0x93,0x60,0xe3,0x87,0x5f,0x2e,0xb9,0x4d,0x99,0x53,0x2c,0x51};
    fails += check("x25519 RFC 7748 1000-iteration chain", k, exp_iter1000, 32);

    printf("\n%d failure(s)\n", fails);
    return fails ? 1 : 0;
}