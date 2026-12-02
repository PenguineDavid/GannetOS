/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "kernel/crypto/rsa.h"

static int check(int condition, const char *message)
{
    if (!condition)
    {
        fprintf(stderr, "FAIL: %s\n", message);
        return 1;
    }
    return 0;
}

int main(void)
{
    int failures = 0;
    const uint8_t modulus[] = {0x0c, 0xa1}; /* 3233 */
    const uint8_t input[] = {0x00, 0x41};   /* 65 */
    uint8_t output[] = {0xaa, 0xbb};
    failures += check(rsa_public_operation(modulus, sizeof(modulus), 17,
                                          input, output) &&
                      output[0] == 0x0a && output[1] == 0xe6,
                      "RSA public exponentiation matches textbook modular vector");
    uint8_t invalid_signature[] = {0x0c, 0xa1};
    output[0] = 0xaa;
    output[1] = 0xbb;
    failures += check(!rsa_public_operation(
                          modulus, sizeof(modulus), 17,
                          invalid_signature, output) &&
                      output[0] == 0xaa && output[1] == 0xbb,
                      "RSA rejects representative equal to modulus without changing output");
    failures += check(!rsa_public_operation(modulus, sizeof(modulus), 2,
                                           input, output),
                      "RSA rejects an even public exponent");
    if (failures == 0)
    {
        puts("RSA public tests passed.");
    }
    return failures;
}
