/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef CHACHA20POLY1305_H
#define CHACHA20POLY1305_H

#include <stdint.h>
#include <stddef.h>

#define CHACHA20POLY1305_KEY_LEN   32
#define CHACHA20POLY1305_NONCE_LEN 12
#define CHACHA20POLY1305_TAG_LEN   16

/* AEAD_CHACHA20_POLY1305 (RFC 8439 section 2.8), intended for SSH
   transport via chacha20-poly1305@openssh.com. The SHA-256, HMAC,
   ChaCha20, Poly1305, and X25519 primitives are also independently
   useful to the transport implementation. This file wires three of
   them together per the RFC's construction:
   block-counter-0 keystream -> one-time Poly1305 key, then
   ciphertext = plaintext XOR keystream from counter 1, then
   tag = Poly1305(otk, aad || pad16 || ciphertext || pad16 || len(aad) || len(ciphertext)).
   ciphertext_out/plaintext_out may alias plaintext/ciphertext (same
   pointer) for in-place operation - chacha20_crypt() already
   supports that and this just passes it through. */

void chacha20poly1305_encrypt(const uint8_t key[CHACHA20POLY1305_KEY_LEN],
                               const uint8_t nonce[CHACHA20POLY1305_NONCE_LEN],
                               const uint8_t *aad, size_t aad_len,
                               const uint8_t *plaintext, size_t pt_len,
                               uint8_t *ciphertext_out,
                               uint8_t tag_out[CHACHA20POLY1305_TAG_LEN]);

/* Returns 1 and writes pt_len bytes to plaintext_out if the tag
   verifies, or 0 if it doesn't - in which case plaintext_out is left
   untouched. Never act on plaintext_out without checking this return
   value; that's the entire point of an AEAD over a plain cipher. */
int chacha20poly1305_decrypt(const uint8_t key[CHACHA20POLY1305_KEY_LEN],
                              const uint8_t nonce[CHACHA20POLY1305_NONCE_LEN],
                              const uint8_t *aad, size_t aad_len,
                              const uint8_t *ciphertext, size_t ct_len,
                              const uint8_t tag[CHACHA20POLY1305_TAG_LEN],
                              uint8_t *plaintext_out);

#endif