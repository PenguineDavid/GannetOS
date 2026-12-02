/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef POLY1305_H
#define POLY1305_H

#include <stdint.h>
#include <stddef.h>

#define POLY1305_KEY_LEN 32
#define POLY1305_TAG_LEN 16

/* Incremental one-time-key MAC (RFC 8439 section 2.5). "One-time"
   because each key must only ever authenticate a single message -
   chacha20poly1305.c derives a fresh key per message via
   chacha20_block(), never reusing one. buffer/buffer_len hold
   whatever's left over between poly1305_update() calls that don't
   land on a 16-byte boundary, same pattern as struct sha256_ctx. */
struct poly1305_ctx
{
    uint32_t r[5];
    uint32_t h[5];
    uint32_t pad[4];
    uint8_t  buffer[16];
    uint32_t buffer_len;
    int      final;
};

void poly1305_init(struct poly1305_ctx *ctx, const uint8_t key[POLY1305_KEY_LEN]);
void poly1305_update(struct poly1305_ctx *ctx, const uint8_t *data, size_t len);
void poly1305_final(struct poly1305_ctx *ctx, uint8_t tag[POLY1305_TAG_LEN]);

/* One-shot convenience wrapper around init/update/final. */
void poly1305_mac(const uint8_t key[POLY1305_KEY_LEN],
                   const uint8_t *data, size_t len,
                   uint8_t tag[POLY1305_TAG_LEN]);

#endif