/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* RFC 8439 section 2.8 AEAD construction. Verified against the
   section 2.8.2 test vector (key/nonce/aad/plaintext all taken
   straight from the RFC) for both the ciphertext and the tag, plus a
   decrypt round-trip and a one-byte-tamper-must-be-rejected check.
   See hosttest/test_crypto_chacha20poly1305.c. Poly1305 is fed the
   AAD, then ciphertext, then the two 8-byte little-endian lengths
   incrementally via poly1305_update() rather than through one big
   assembled buffer - that keeps this file's own stack usage at a
   handful of bytes regardless of how large a TLS record or SSH
   packet ends up being, unlike an earlier draft of this that built
   the whole MAC input in one fixed-size scratch array. */

#include "kernel/crypto/chacha20poly1305.h"
#include "kernel/crypto/chacha20.h"
#include "kernel/crypto/poly1305.h"

static const uint8_t zero16[16] = {0};

static void write_len64le(uint8_t buf[8], uint64_t len)
{
    for (int i = 0; i < 8; i++)
    {
        buf[i] = (uint8_t)(len >> (8 * i));
    }
}

static void compute_tag(const uint8_t otk[CHACHA20POLY1305_KEY_LEN],
                         const uint8_t *aad, size_t aad_len,
                         const uint8_t *ct, size_t ct_len,
                         uint8_t tag[CHACHA20POLY1305_TAG_LEN])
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

/* Constant-time byte-compare so tag verification doesn't leak, via
   timing, how many leading bytes of a forged tag happened to match -
   the classic reason to never use memcmp() for this. */
static int constant_time_eq(const uint8_t *a, const uint8_t *b, size_t n)
{
    uint8_t diff = 0;
    for (size_t i = 0; i < n; i++)
    {
        diff |= (uint8_t)(a[i] ^ b[i]);
    }
    return diff == 0;
}

void chacha20poly1305_encrypt(const uint8_t key[CHACHA20POLY1305_KEY_LEN],
                               const uint8_t nonce[CHACHA20POLY1305_NONCE_LEN],
                               const uint8_t *aad, size_t aad_len,
                               const uint8_t *plaintext, size_t pt_len,
                               uint8_t *ciphertext_out,
                               uint8_t tag_out[CHACHA20POLY1305_TAG_LEN])
{
    uint8_t otk[64]; /* only the first 32 bytes are the poly1305 key; the rest of this keystream block is discarded, per the RFC */
    chacha20_block(key, 0, nonce, otk);

    chacha20_crypt(key, 1, nonce, plaintext, ciphertext_out, pt_len);

    compute_tag(otk, aad, aad_len, ciphertext_out, pt_len, tag_out);
}

int chacha20poly1305_decrypt(const uint8_t key[CHACHA20POLY1305_KEY_LEN],
                              const uint8_t nonce[CHACHA20POLY1305_NONCE_LEN],
                              const uint8_t *aad, size_t aad_len,
                              const uint8_t *ciphertext, size_t ct_len,
                              const uint8_t tag[CHACHA20POLY1305_TAG_LEN],
                              uint8_t *plaintext_out)
{
    uint8_t otk[64];
    chacha20_block(key, 0, nonce, otk);

    uint8_t computed_tag[CHACHA20POLY1305_TAG_LEN];
    compute_tag(otk, aad, aad_len, ciphertext, ct_len, computed_tag);

    if (!constant_time_eq(computed_tag, tag, CHACHA20POLY1305_TAG_LEN))
    {
        return 0; /* plaintext_out deliberately left untouched - caller must not use it */
    }

    chacha20_crypt(key, 1, nonce, ciphertext, plaintext_out, ct_len);
    return 1;
}