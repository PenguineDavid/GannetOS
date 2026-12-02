/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* RFC 2104 HMAC and RFC 5869 HKDF, both instantiated with SHA-256.
   Verified against RFC 4231 test case 2 (a key shorter than the
   block size, which is the common case for both TLS and SSH) and
   RFC 5869's basic SHA-256 test case for Extract and Expand. See
   hosttest/test_crypto_hmac_hkdf.c. */

#include "kernel/crypto/hmac_sha256.h"
#include <string.h>

/* info is capped at this length so hkdf_expand's internal T(i) ||
   info || counter buffer can live on the stack instead of needing an
   allocator. Every HKDF label this kernel will ever pass (TLS 1.3
   and SSH key-schedule labels are a handful of bytes) is far under
   this; it exists so a mistake fails loudly via the -1 return
   instead of silently overrunning a stack buffer. */
#define HKDF_MAX_INFO_LEN 256

void hmac_sha256(const uint8_t *key, size_t key_len,
                  const uint8_t *data, size_t data_len,
                  uint8_t out[SHA256_DIGEST_LEN])
{
    uint8_t k[SHA256_BLOCK_LEN];
    memset(k, 0, SHA256_BLOCK_LEN);
    if (key_len > SHA256_BLOCK_LEN)
    {
        sha256(key, key_len, k); /* keys longer than the block size are hashed down first, per RFC 2104 */
    }
    else
    {
        memcpy(k, key, key_len);
    }

    uint8_t ipad[SHA256_BLOCK_LEN], opad[SHA256_BLOCK_LEN];
    for (int i = 0; i < SHA256_BLOCK_LEN; i++)
    {
        ipad[i] = k[i] ^ 0x36;
        opad[i] = k[i] ^ 0x5c;
    }

    struct sha256_ctx ctx;
    uint8_t inner[SHA256_DIGEST_LEN];
    sha256_init(&ctx);
    sha256_update(&ctx, ipad, SHA256_BLOCK_LEN);
    sha256_update(&ctx, data, data_len);
    sha256_final(&ctx, inner);

    sha256_init(&ctx);
    sha256_update(&ctx, opad, SHA256_BLOCK_LEN);
    sha256_update(&ctx, inner, SHA256_DIGEST_LEN);
    sha256_final(&ctx, out);
}

void hkdf_extract(const uint8_t *salt, size_t salt_len,
                   const uint8_t *ikm, size_t ikm_len,
                   uint8_t prk[SHA256_DIGEST_LEN])
{
    /* RFC 5869: PRK = HMAC-Hash(salt, IKM) - salt is the HMAC key. */
    hmac_sha256(salt, salt_len, ikm, ikm_len, prk);
}

int hkdf_expand(const uint8_t prk[SHA256_DIGEST_LEN],
                const uint8_t *info, size_t info_len,
                uint8_t *okm, size_t okm_len)
{
    if (okm_len > HKDF_MAX_OKM_LEN || info_len > HKDF_MAX_INFO_LEN)
    {
        return -1;
    }

    uint8_t t[SHA256_DIGEST_LEN];
    uint32_t t_len = 0;
    uint32_t n = (uint32_t)((okm_len + SHA256_DIGEST_LEN - 1) / SHA256_DIGEST_LEN);
    size_t produced = 0;

    for (uint32_t i = 1; i <= n; i++)
    {
        uint8_t buf[SHA256_DIGEST_LEN + HKDF_MAX_INFO_LEN + 1];
        uint32_t pos = 0;
        memcpy(buf + pos, t, t_len); pos += t_len;
        memcpy(buf + pos, info, info_len); pos += (uint32_t)info_len;
        buf[pos++] = (uint8_t)i;

        hmac_sha256(prk, SHA256_DIGEST_LEN, buf, pos, t);
        t_len = SHA256_DIGEST_LEN;

        size_t n_copy = (okm_len - produced) < SHA256_DIGEST_LEN ? (okm_len - produced) : SHA256_DIGEST_LEN;
        memcpy(okm + produced, t, n_copy);
        produced += n_copy;
    }
    return 0;
}