/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef SHA384_H
#define SHA384_H

#include <stdint.h>
#include <stddef.h>

#define SHA384_DIGEST_LEN 48
#define SHA384_BLOCK_LEN  128

/* Incremental SHA-384 (FIPS 180-4). bit_len is a 128-bit big-endian
   bit count represented as four 32-bit words, avoiding arithmetic
   helpers on 32-bit freestanding builds. */
struct sha384_ctx
{
    uint64_t state[8];
    uint32_t bit_len[4];
    uint8_t buffer[SHA384_BLOCK_LEN];
    uint32_t buffer_len;
};

void sha384_init(struct sha384_ctx *ctx);
void sha384_update(struct sha384_ctx *ctx, const uint8_t *data, size_t len);
void sha384_final(struct sha384_ctx *ctx, uint8_t digest[SHA384_DIGEST_LEN]);

/* One-shot convenience wrapper around init/update/final. */
void sha384(const uint8_t *data, size_t len, uint8_t digest[SHA384_DIGEST_LEN]);

#endif
