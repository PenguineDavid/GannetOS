/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* RFC 8439 section 2.3/2.4 ChaCha20, IETF variant (32-bit block
   counter, 96-bit nonce). Verified against the section 2.3.2 block
   test vector and the section 2.4.2 "sunscreen" encryption test
   vector. See hosttest/test_crypto_chacha20.c. Only 32-bit adds,
   XORs, and fixed-amount rotates - no 64-bit arithmetic anywhere, so
   none of the no-libgcc concerns that apply to sha256.c/poly1305.c
   apply here. */

#include "kernel/crypto/chacha20.h"
#include <string.h>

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

/* One ChaCha quarter-round. Kept as a macro rather than a function
   since it operates on four caller-local variables by name (not by
   pointer) - the do/while(0) wrapper just makes it behave like a
   single statement wherever it's invoked below. */
#define QR(a, b, c, d)                    \
    do                                     \
    {                                      \
        a += b; d ^= a; d = ROTL32(d, 16); \
        c += d; b ^= c; b = ROTL32(b, 12); \
        a += b; d ^= a; d = ROTL32(d, 8);  \
        c += d; b ^= c; b = ROTL32(b, 7);  \
    } while (0)

void chacha20_block(const uint8_t key[CHACHA20_KEY_LEN], uint32_t counter,
                     const uint8_t nonce[CHACHA20_NONCE_LEN], uint8_t out[64])
{
    uint32_t state[16];
    static const uint32_t constants[4] = {0x61707865, 0x3320646e, 0x79622d32, 0x6b206574}; /* "expand 32-byte k" */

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

    for (int i = 0; i < 10; i++) /* 10 double-rounds = 20 rounds */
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

void chacha20_crypt(const uint8_t key[CHACHA20_KEY_LEN], uint32_t counter,
                     const uint8_t nonce[CHACHA20_NONCE_LEN],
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