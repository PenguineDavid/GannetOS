/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef SHA256_H
#define SHA256_H

#include <stdint.h>
#include <stddef.h>

#define SHA256_DIGEST_LEN 32
#define SHA256_BLOCK_LEN  64

/* Incremental SHA-256 (FIPS 180-4). bit_len is tracked as two 32-bit
   halves instead of a uint64_t: this kernel is built -m32 -nostdlib
   with no libgcc linked in, and a real uint64_t divide/mod would
   pull in __udivdi3/__umoddi3, which nothing here provides (this was
   checked directly against the host compiler - see hmac_sha256.h and
   x25519.h for the same constraint showing up again). Addition and
   comparison of the two 32-bit halves need no such helper, so that's
   all sha256_update()/sha256_final() ever do with the length. */
struct sha256_ctx
{
    uint32_t state[8];
    uint32_t bit_len_lo;
    uint32_t bit_len_hi;
    uint8_t  buffer[SHA256_BLOCK_LEN];
    uint32_t buffer_len;
};

void sha256_init(struct sha256_ctx *ctx);

/* len is assumed < 2^29 bytes in a single call (so len*8 doesn't
   overflow a uint32_t); current kernel callers stay well below that. */
void sha256_update(struct sha256_ctx *ctx, const uint8_t *data, size_t len);
void sha256_final(struct sha256_ctx *ctx, uint8_t digest[SHA256_DIGEST_LEN]);

/* One-shot convenience wrapper around init/update/final. */
void sha256(const uint8_t *data, size_t len, uint8_t digest[SHA256_DIGEST_LEN]);

#endif