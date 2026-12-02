/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef HMAC_SHA256_H
#define HMAC_SHA256_H

#include <stdint.h>
#include <stddef.h>
#include "kernel/crypto/sha256.h"

void hmac_sha256(const uint8_t *key, size_t key_len,
                  const uint8_t *data, size_t data_len,
                  uint8_t out[SHA256_DIGEST_LEN]);

/* RFC 5869 HKDF, instantiated with HMAC-SHA256. SSH key derivation
   uses these two calls in sequence (extract once, then expand per-purpose with a
   different info label each time), which is why they're included
   right alongside the plain HMAC they're built from. */
void hkdf_extract(const uint8_t *salt, size_t salt_len,
                   const uint8_t *ikm, size_t ikm_len,
                   uint8_t prk[SHA256_DIGEST_LEN]);

/* okm_len is capped at 255 * SHA256_DIGEST_LEN, the hard limit RFC
   5869 itself places on HKDF-Expand's output (beyond it the internal
   block counter would wrap past a single byte). Returns 0 on
   success, -1 if okm_len exceeds that cap. */
#define HKDF_MAX_OKM_LEN (255 * SHA256_DIGEST_LEN)
int hkdf_expand(const uint8_t prk[SHA256_DIGEST_LEN],
                const uint8_t *info, size_t info_len,
                uint8_t *okm, size_t okm_len);

#endif