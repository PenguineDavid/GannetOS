/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Host-testable checks for kernel/crypto/chacha20.c. See
   test_crypto_sha256.c's header comment for why this duplicates
   rather than #includes the real implementation. */

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>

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

    /* RFC 8439 section 2.3.2 block test vector */
    uint8_t key[32];
    for (int i = 0; i < 32; i++)
    {
        key[i] = (uint8_t)i;
    }
    uint8_t nonce[12] = {0, 0, 0, 0x09, 0, 0, 0, 0x4a, 0, 0, 0, 0};
    uint8_t block[64];
    chacha20_block(key, 1, nonce, block);
    uint8_t exp_block[64] = {
        0x10,0xf1,0xe7,0xe4,0xd1,0x3b,0x59,0x15,0x50,0x0f,0xdd,0x1f,0xa3,0x20,0x71,0xc4,
        0xc7,0xd1,0xf4,0xc7,0x33,0xc0,0x68,0x03,0x04,0x22,0xaa,0x9a,0xc3,0xd4,0x6c,0x4e,
        0xd2,0x82,0x64,0x46,0x07,0x9f,0xaa,0x09,0x14,0xc2,0xd7,0x05,0xd9,0x8b,0x02,0xa2,
        0xb5,0x12,0x9c,0xd1,0xde,0x16,0x4e,0xb9,0xcb,0xd0,0x83,0xe8,0xa2,0x50,0x3c,0x4e
    };
    fails += check("chacha20_block RFC 8439 section 2.3.2", block, exp_block, 64);

    /* RFC 8439 section 2.4.2 "sunscreen" encryption test vector */
    uint8_t nonce2[12] = {0, 0, 0, 0, 0, 0, 0, 0x4a, 0, 0, 0, 0};
    const char *plaintext =
        "Ladies and Gentlemen of the class of '99: If I could offer you "
        "only one tip for the future, sunscreen would be it.";
    size_t ptlen = strlen(plaintext);
    uint8_t ciphertext[200];
    chacha20_crypt(key, 1, nonce2, (const uint8_t *)plaintext, ciphertext, ptlen);
    uint8_t exp_ct[114] = {
        0x6e,0x2e,0x35,0x9a,0x25,0x68,0xf9,0x80,0x41,0xba,0x07,0x28,0xdd,0x0d,0x69,0x81,
        0xe9,0x7e,0x7a,0xec,0x1d,0x43,0x60,0xc2,0x0a,0x27,0xaf,0xcc,0xfd,0x9f,0xae,0x0b,
        0xf9,0x1b,0x65,0xc5,0x52,0x47,0x33,0xab,0x8f,0x59,0x3d,0xab,0xcd,0x62,0xb3,0x57,
        0x16,0x39,0xd6,0x24,0xe6,0x51,0x52,0xab,0x8f,0x53,0x0c,0x35,0x9f,0x08,0x61,0xd8,
        0x07,0xca,0x0d,0xbf,0x50,0x0d,0x6a,0x61,0x56,0xa3,0x8e,0x08,0x8a,0x22,0xb6,0x5e,
        0x52,0xbc,0x51,0x4d,0x16,0xcc,0xf8,0x06,0x81,0x8c,0xe9,0x1a,0xb7,0x79,0x37,0x36,
        0x5a,0xf9,0x0b,0xbf,0x74,0xa3,0x5b,0xe6,0xb4,0x0b,0x8e,0xed,0xf2,0x78,0x5e,0x42,
        0x87,0x4d
    };
    if (ptlen != 114)
    {
        printf("FAIL: plaintext length (got %zu, expected 114)\n", ptlen);
        fails++;
    }
    fails += check("chacha20_crypt RFC 8439 section 2.4.2", ciphertext, exp_ct, 114);

    /* Decryption is the same operation applied to the ciphertext -
       running it forward again must recover the original plaintext. */
    uint8_t roundtrip[200];
    chacha20_crypt(key, 1, nonce2, ciphertext, roundtrip, ptlen);
    fails += check("chacha20_crypt round-trip", roundtrip, (const uint8_t *)plaintext, ptlen);

    printf("\n%d failure(s)\n", fails);
    return fails ? 1 : 0;
}