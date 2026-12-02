/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef RNG_H
#define RNG_H

#include <stddef.h>
#include <stdint.h>

/* Fills out with bytes from the CPU's RDRAND instruction.
   Returns 1 on success. If RDRAND is unavailable or fails repeatedly,
   returns 0 and clears the entire output buffer when out is non-NULL.
   A NULL out pointer is accepted only when len is zero. There is
   deliberately no predictable fallback: callers must abort
   security-sensitive operations if this function fails. */
int rng_fill_secure(uint8_t *out, size_t len);

#endif
