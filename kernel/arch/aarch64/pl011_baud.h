/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef PL011_BAUD_H
#define PL011_BAUD_H

#include <stdint.h>

/* Pure arithmetic, no hardware access, so hosttest/test_aarch64_pl011_baud.c
   includes this very header.

   The PL011 divides its reference clock by 16 * (IBRD + FBRD/64):

       baud = clk / (16 * (IBRD + FBRD / 64))

   so the 22.6 fixed-point divisor is clk / (16 * baud), and multiplied by 64
   that is clk * 4 / baud. Rounding that to the nearest integer and splitting
   it at bit 6 gives IBRD (integer part) and FBRD (six fractional bits).

   Returns 0 and fills the outputs, or -1 if the divisor cannot be encoded
   (IBRD is a 16-bit field, must be nonzero, and FBRD is ignored by the
   hardware when IBRD is 65535). */
static inline int pl011_baud_divisors(uint32_t clk_hz, uint32_t baud,
                                      uint32_t *ibrd_out, uint32_t *fbrd_out)
{
    if (baud == 0 || clk_hz == 0)
    {
        return -1;
    }
    uint64_t scaled = ((uint64_t)clk_hz * 4u + baud / 2u) / baud;
    uint64_t ibrd = scaled >> 6;
    uint64_t fbrd = scaled & 63u;
    if (ibrd == 0 || ibrd > 65535u || (ibrd == 65535u && fbrd != 0))
    {
        return -1;
    }
    *ibrd_out = (uint32_t)ibrd;
    *fbrd_out = (uint32_t)fbrd;
    return 0;
}

#endif
