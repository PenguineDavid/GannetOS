/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef RSA_H
#define RSA_H

#include <stddef.h>
#include <stdint.h>

#define RSA_MAX_MODULUS_BYTES 512u

/* Computes signature^public_exponent mod modulus. All integer byte
   strings are unsigned, big-endian, and modulus_bytes long. The output
   is unchanged on invalid input. */
int rsa_public_operation(const uint8_t *modulus, size_t modulus_bytes,
                         uint32_t public_exponent,
                         const uint8_t *signature, uint8_t *out);

/* Verifies an already-computed SHA-256 digest using RSASSA-PSS with
   SHA-256, MGF1-SHA-256, and the TLS-required 32-byte salt. */
int rsa_pss_sha256_verify(const uint8_t *modulus, size_t modulus_bytes,
                          uint32_t public_exponent,
                          const uint8_t *signature,
                          const uint8_t digest[32]);

/* Verifies an already-computed SHA-384 digest using RSASSA-PSS with
   SHA-384, MGF1-SHA-384, and the TLS-required 48-byte salt. */
int rsa_pss_sha384_verify(const uint8_t *modulus, size_t modulus_bytes,
                          uint32_t public_exponent,
                          const uint8_t *signature,
                          const uint8_t digest[48]);

/* Verifies an already-computed SHA-256 digest using the
   RSASSA-PKCS1-v1_5 SHA-256 DigestInfo encoding. */
int rsa_pkcs1_v15_sha256_verify(const uint8_t *modulus,
                                size_t modulus_bytes,
                                uint32_t public_exponent,
                                const uint8_t *signature,
                                const uint8_t digest[32]);

/* Verifies an already-computed SHA-384 digest using the
   RSASSA-PKCS1-v1_5 SHA-384 DigestInfo encoding. */
int rsa_pkcs1_v15_sha384_verify(const uint8_t *modulus,
                                size_t modulus_bytes,
                                uint32_t public_exponent,
                                const uint8_t *signature,
                                const uint8_t digest[48]);

#endif
