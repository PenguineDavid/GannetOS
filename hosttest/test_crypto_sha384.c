/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Host-test the actual kernel SHA-384 implementation against the FIPS
   180-4 "abc" known-answer vector, both one-shot and incrementally. */

#include <stdio.h>
#include <string.h>
#include "../kernel/crypto/sha384.c"

static int check_digest(const char *label, const uint8_t got[SHA384_DIGEST_LEN])
{
    static const uint8_t expected[SHA384_DIGEST_LEN] = {
        0xcb, 0x00, 0x75, 0x3f, 0x45, 0xa3, 0x5e, 0x8b,
        0xb5, 0xa0, 0x3d, 0x69, 0x9a, 0xc6, 0x50, 0x07,
        0x27, 0x2c, 0x32, 0xab, 0x0e, 0xde, 0xd1, 0x63,
        0x1a, 0x8b, 0x60, 0x5a, 0x43, 0xff, 0x5b, 0xed,
        0x80, 0x86, 0x07, 0x2b, 0xa1, 0xe7, 0xcc, 0x23,
        0x58, 0xba, 0xec, 0xa1, 0x34, 0xc8, 0x25, 0xa7
    };

    if (memcmp(got, expected, sizeof(expected)) != 0)
    {
        fprintf(stderr, "FAIL: SHA-384 %s vector mismatch\n", label);
        return 1;
    }
    printf("PASS: SHA-384 %s vector\n", label);
    return 0;
}

static int check_empty_digest(const uint8_t got[SHA384_DIGEST_LEN])
{
    static const uint8_t expected[SHA384_DIGEST_LEN] = {
        0x38, 0xb0, 0x60, 0xa7, 0x51, 0xac, 0x96, 0x38,
        0x4c, 0xd9, 0x32, 0x7e, 0xb1, 0xb1, 0xe3, 0x6a,
        0x21, 0xfd, 0xb7, 0x11, 0x14, 0xbe, 0x07, 0x43,
        0x4c, 0x0c, 0xc7, 0xbf, 0x63, 0xf6, 0xe1, 0xda,
        0x27, 0x4e, 0xde, 0xbf, 0xe7, 0x6f, 0x65, 0xfb,
        0xd5, 0x1a, 0xd2, 0xf1, 0x48, 0x98, 0xb9, 0x5b
    };

    if (memcmp(got, expected, sizeof(expected)) != 0)
    {
        fprintf(stderr, "FAIL: SHA-384 empty vector mismatch\n");
        return 1;
    }
    printf("PASS: SHA-384 empty vector\n");
    return 0;
}

int main(void)
{
    static const uint8_t message[] = "abc";
    uint8_t digest[SHA384_DIGEST_LEN];
    int failures = 0;

    sha384(NULL, 0, digest);
    failures += check_empty_digest(digest);
    sha384(message, sizeof(message) - 1, digest);
    failures += check_digest("one-shot", digest);

    struct sha384_ctx ctx;
    sha384_init(&ctx);
    sha384_update(&ctx, message, 1);
    sha384_update(&ctx, message + 1, 2);
    sha384_final(&ctx, digest);
    failures += check_digest("streaming", digest);

    return failures;
}
