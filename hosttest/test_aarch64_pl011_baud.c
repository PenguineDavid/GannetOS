/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Checks the PL011 baud divisor arithmetic in
   kernel/arch/aarch64/pl011_baud.h, which is #included directly (it is pure
   integer maths). A wrong divisor does not crash anything: the UART just
   prints garbage at the wrong speed, which is a miserable thing to debug on
   a Pi with no other output, so the known values come from the PL011 TRM and
   from exact hand calculation rather than from the code under test. */
#include <stdint.h>
#include <stdio.h>
#include "../kernel/arch/aarch64/pl011_baud.h"

static int failures = 0;

static void check(const char *name, int condition)
{
    printf("%s: %s\n", condition ? "PASS" : "FAIL", name);
    if (!condition)
    {
        failures++;
    }
}

static int divisors_are(uint32_t clk, uint32_t baud, uint32_t want_i, uint32_t want_f)
{
    uint32_t i = 0xDEAD, f = 0xBEEF;
    return pl011_baud_divisors(clk, baud, &i, &f) == 0 && i == want_i && f == want_f;
}

int main(void)
{
    /* The configuration GannetOS uses: 48 MHz at 115200 is 26.0417, and
       0.0417 * 64 = 2.67 rounds to 3. */
    check("48 MHz, 115200 baud -> 26 + 3/64", divisors_are(48000000, 115200, 26, 3));
    /* The worked example in the PL011 TRM: 3 MHz at 115200. */
    check("3 MHz, 115200 baud -> 1 + 40/64", divisors_are(3000000, 115200, 1, 40));
    /* Exact division with a half: 312.5 = 312 + 32/64. */
    check("48 MHz, 9600 baud -> 312 + 32/64", divisors_are(48000000, 9600, 312, 32));
    /* Rounds down: 833.33 -> 833 = 13 + 1/64. */
    check("24 MHz, 115200 baud -> 13 + 1/64", divisors_are(24000000, 115200, 13, 1));

    /* The achieved baud rate stays within 1 percent for the speeds we use. */
    static const uint32_t bauds[] = {9600, 19200, 38400, 57600, 115200, 230400};
    int all_close = 1;
    for (unsigned n = 0; n < sizeof(bauds) / sizeof(bauds[0]); n++)
    {
        uint32_t i, f;
        if (pl011_baud_divisors(48000000, bauds[n], &i, &f) != 0)
        {
            all_close = 0;
            continue;
        }
        double actual = 48000000.0 / (16.0 * (i + f / 64.0));
        double err = (actual - bauds[n]) / bauds[n];
        if (err > 0.01 || err < -0.01)
        {
            all_close = 0;
        }
    }
    check("48 MHz stays within 1 percent of every common baud rate", all_close);

    uint32_t i = 0, f = 0;
    check("zero baud is rejected", pl011_baud_divisors(48000000, 0, &i, &f) == -1);
    check("zero clock is rejected", pl011_baud_divisors(0, 115200, &i, &f) == -1);
    check("a clock too slow for the baud (integer part 0) is rejected",
          pl011_baud_divisors(1000, 115200, &i, &f) == -1);
    check("a divisor that overflows the 16-bit field is rejected",
          pl011_baud_divisors(48000000, 1, &i, &f) == -1);

    return failures;
}
