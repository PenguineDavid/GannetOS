/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef CHACHA20_H
#define CHACHA20_H

#include <stdint.h>
#include <stddef.h>

#define CHACHA20_KEY_LEN   32
#define CHACHA20_NONCE_LEN 12 /* RFC 8439's 96-bit-nonce/32-bit-counter IETF variant, not Bernstein's original 64-bit nonce */

/* Generates one 64-byte keystream block (RFC 8439 section 2.3). */
void chacha20_block(const uint8_t key[CHACHA20_KEY_LEN], uint32_t counter,
                     const uint8_t nonce[CHACHA20_NONCE_LEN],
                     uint8_t out[64]);

/* XORs len bytes of in with the ChaCha20 keystream starting at block
   counter, writing len bytes to out. in == out works (in-place).
   Encryption and decryption are the same operation - there's no
   separate decrypt entry point. */
void chacha20_crypt(const uint8_t key[CHACHA20_KEY_LEN], uint32_t counter,
                     const uint8_t nonce[CHACHA20_NONCE_LEN],
                     const uint8_t *in, uint8_t *out, size_t len);

#endif