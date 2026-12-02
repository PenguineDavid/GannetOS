/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* RFC 7748 X25519 (Curve25519 Diffie-Hellman). Field elements mod
   2^255-19 are held as gf, an array of 16 "limbs" in radix 2^16 -
   each limb is a full int64_t, deliberately not packed tightly
   against the 2^255 bound, so multiplying two limbs never risks
   overflowing 64 bits and carry propagation is just an add and a
   constant right-shift by 16. That combination of operations was
   checked directly against the host compiler (see poly1305.c's
   comment on the same constraint): 32x32->64 and 64x64->64
   multiplication and any *constant*-amount 64-bit shift compile to
   plain instructions with no libgcc call, but a real 64-bit
   divide/mod would pull in __udivdi3, which -m32 -nostdlib links
   nothing to provide. This whole field-arithmetic structure (the
   16-limb radix-2^16 representation, the biased carry trick in
   car25519, and the Montgomery ladder built from it) follows the
   well-known public-domain design used by djb/Bernstein's TweetNaCl,
   reimplemented here rather than copied so it fits this kernel's own
   types and calling conventions; the design itself is what makes a
   division-free, libgcc-free X25519 possible on a 32-bit target.
   Verified against both RFC 7748 section 5.2 test vectors and the
   1-iteration and 1000-iteration base-point chains from the same
   section. See hosttest/test_crypto_x25519.c. The 1,000,000-iteration
   chain is deliberately not part of the hosttest suite - it's
   correctness-equivalent to the 1000-iteration one but takes far
   longer to run for no extra confidence, so it's not worth the
   `make hosttests` time on every build. */

#include "kernel/crypto/x25519.h"
#include <stdint.h>

typedef int64_t gf[16];

const uint8_t x25519_basepoint[X25519_KEY_LEN] = {9};

static const gf _121665 = {0xDB41, 1}; /* the curve constant (486662-2)/4, in radix 2^16 */

/* Normalizes every limb of o back into (roughly) [0, 2^16) by
   propagating carries all the way around, including the wraparound
   from limb 15 back into limb 0 - which, because 2^256 = 2 * 2^255 =
   2*19 = 38 (mod 2^255-19), gets multiplied by 38 instead of carried
   in at weight 1 like every other limb. That's the "* (i==15)"
   term below; the rest of the expression is an ordinary carry. */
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

/* Constant-time conditional swap: swaps p and q if b is 1, leaves
   both unchanged if b is 0, without branching on b - the Montgomery
   ladder's inner loop calls this on every bit of the secret scalar,
   so a data-dependent branch here would leak the scalar through
   timing. */
static void sel25519(gf p, gf q, int b)
{
    int64_t t, c = ~(b - 1); /* all-1s if b==1, all-0s if b==0 */
    int i;
    for (i = 0; i < 16; i++)
    {
        t = c & (p[i] ^ q[i]);
        p[i] ^= t;
        q[i] ^= t;
    }
}

/* Packs a field element into its canonical 32-byte little-endian
   form. Subtracts p = 2^255-19 (via m) and keeps that instead
   whenever t >= p; the double swap-select is the standard trick for
   doing that comparison without leaking t through a branch. */
static void pack25519(uint8_t o[X25519_KEY_LEN], const gf n)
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

static void unpack25519(gf o, const uint8_t n[X25519_KEY_LEN])
{
    int i;
    for (i = 0; i < 16; i++)
    {
        o[i] = n[2 * i] + ((int64_t)n[2 * i + 1] << 8);
    }
    o[15] &= 0x7fff; /* the top bit of a u-coordinate input is ignored, per RFC 7748 section 5 */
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

/* Schoolbook multiply (16x16 products, no Karatsuba - simplicity was
   chosen over speed here) followed by the mod (2^255-19) reduction:
   every limb from 16 upward represents a weight of 2^255 or higher,
   and 2^255 = 19 (mod 2^255-19), so each such limb gets multiplied by
   38 (19 doubled, since these limbs already carry an implicit factor
   of 2 relative to limb 0 - same reasoning as car25519's wraparound
   term) and folded back into limb i-16. */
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

/* a^-1 mod (2^255-19) via Fermat's little theorem: a^(p-2) mod p,
   computed by square-and-multiply over the fixed 255-bit exponent
   p-2 = 2^255-21. The two skipped multiplies (a==2, a==4) are where
   p-2's binary expansion has a 0 bit, not an optimization - they're
   required for correctness, not optional. */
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

void x25519(uint8_t out[X25519_KEY_LEN], const uint8_t scalar[X25519_KEY_LEN], const uint8_t point[X25519_KEY_LEN])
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
    z[0] &= 248; /* RFC 7748 section 5 clamping: fixes the low 3 bits and the top two bits of the scalar */

    unpack25519(x, point);
    for (i = 0; i < 16; i++)
    {
        b[i] = x[i];
        d[i] = a[i] = c[i] = 0;
    }
    a[0] = d[0] = 1;

    /* Montgomery ladder, one step per bit from the top (254) down to
       0 - bit 255 is never set after clamping, so it's skipped. */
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