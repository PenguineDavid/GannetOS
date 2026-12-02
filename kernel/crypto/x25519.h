/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef X25519_H
#define X25519_H

#include <stdint.h>

#define X25519_KEY_LEN 32

/* Curve25519's standard base point (u=9, RFC 7748 section 4.1), for
   deriving a public key from a private scalar: x25519(pub, priv, x25519_basepoint). */
extern const uint8_t x25519_basepoint[X25519_KEY_LEN];

/* RFC 7748 X25519. scalar is clamped internally (bits per section 5:
   the low 3 bits of scalar[0] and the top bit of scalar[31] are
   fixed, the second-highest bit of scalar[31] is set) - the caller
   does not need to pre-clamp a randomly generated private scalar.
   point is used as-is (not validated against small-subgroup/
   low-order points - that check belongs in the TLS/SSH handshake
   code that calls this, not here, since what counts as an
   acceptable point differs slightly between protocols).
   out may alias scalar or point. */
void x25519(uint8_t out[X25519_KEY_LEN], const uint8_t scalar[X25519_KEY_LEN], const uint8_t point[X25519_KEY_LEN]);

#endif