/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Host-testable checks for kernel/lib/string.c. Same duplication
   rationale as every other hosttest file (no -I search path into
   kernel/), but with one extra wrinkle specific to this file: the
   functions under test share names with well-known standard library
   functions (memcpy, memset, ...), and GCC treats those names as
   compiler-known builtins by default - it will happily replace a
   call to a function literally named "memcpy" with its own inlined
   builtin, even when a real definition with that name exists in the
   same translation unit, unless -fno-builtin is passed. The
   project's hosttest build rule doesn't pass -fno-builtin (and
   changing that rule for every hosttest file over one file's needs
   didn't seem worth it), so testing under the real names risks
   silently checking GCC's builtin instead of the code actually being
   tested - a false pass. To sidestep that entirely rather than
   depend on a compiler flag, this file's copies are named with a
   gos_ prefix; there's then no ambiguity regardless of build flags.
   Where it's safe to do so, expected results are cross-checked
   against the real libc functions (under their real names, which are
   fine to call normally here) as a second oracle beyond the
   hand-written expected values below. */

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>

static void *gos_memcpy(void *dest, const void *src, size_t n)
{
    uint8_t *d = (uint8_t *)dest;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0; i < n; i++)
    {
        d[i] = s[i];
    }
    return dest;
}

static void *gos_memset(void *s, int c, size_t n)
{
    uint8_t *p = (uint8_t *)s;
    uint8_t v = (uint8_t)c;
    for (size_t i = 0; i < n; i++)
    {
        p[i] = v;
    }
    return s;
}

static void *gos_memmove(void *dest, const void *src, size_t n)
{
    uint8_t *d = (uint8_t *)dest;
    const uint8_t *s = (const uint8_t *)src;

    if (d == s || n == 0)
    {
        return dest;
    }

    if (d < s)
    {
        for (size_t i = 0; i < n; i++)
        {
            d[i] = s[i];
        }
    }
    else
    {
        for (size_t i = n; i > 0; i--)
        {
            d[i - 1] = s[i - 1];
        }
    }
    return dest;
}

static int gos_memcmp(const void *s1, const void *s2, size_t n)
{
    const uint8_t *a = (const uint8_t *)s1;
    const uint8_t *b = (const uint8_t *)s2;
    for (size_t i = 0; i < n; i++)
    {
        if (a[i] != b[i])
        {
            return (int)a[i] - (int)b[i];
        }
    }
    return 0;
}

static size_t gos_strlen(const char *s)
{
    size_t n = 0;
    while (s[n])
    {
        n++;
    }
    return n;
}

static size_t gos_strnlen(const char *s, size_t maxlen)
{
    size_t n = 0;
    while (n < maxlen && s[n])
    {
        n++;
    }
    return n;
}

static char *gos_strcpy(char *dest, const char *src)
{
    size_t i = 0;
    while (src[i])
    {
        dest[i] = src[i];
        i++;
    }
    dest[i] = '\0';
    return dest;
}

static char *gos_strncpy(char *dest, const char *src, size_t n)
{
    size_t i = 0;
    while (i < n && src[i])
    {
        dest[i] = src[i];
        i++;
    }
    while (i < n)
    {
        dest[i] = '\0';
        i++;
    }
    return dest;
}

static int gos_strcmp(const char *s1, const char *s2)
{
    size_t i = 0;
    while (s1[i] && s1[i] == s2[i])
    {
        i++;
    }
    return (int)(unsigned char)s1[i] - (int)(unsigned char)s2[i];
}

static int gos_strncmp(const char *s1, const char *s2, size_t n)
{
    size_t i = 0;
    while (i < n && s1[i] && s1[i] == s2[i])
    {
        i++;
    }
    if (i == n)
    {
        return 0;
    }
    return (int)(unsigned char)s1[i] - (int)(unsigned char)s2[i];
}

static int fails = 0;

static void check(const char *name, int ok)
{
    printf("%s: %s\n", ok ? "PASS" : "FAIL", name);
    fails += !ok;
}

/* Same sign-of-difference contract as the real memcmp/strcmp: only
   the SIGN is part of the contract, not the exact magnitude, so
   compare sign against sign rather than value against value. */
static int same_sign(int a, int b)
{
    if (a == 0 || b == 0)
    {
        return a == 0 && b == 0;
    }
    return (a < 0) == (b < 0);
}

int main(void)
{
    /* --- memcpy: differential test against the real libc, several sizes/patterns --- */
    {
        uint8_t src[64], expected[64], got[64];
        for (int i = 0; i < 64; i++)
        {
            src[i] = (uint8_t)(i * 31 + 7);
        }
        size_t sizes[] = {0, 1, 7, 8, 15, 16, 31, 64};
        for (size_t si = 0; si < sizeof(sizes) / sizeof(sizes[0]); si++)
        {
            size_t n = sizes[si];
            memset(expected, 0xAA, 64);
            memset(got, 0xAA, 64);
            memcpy(expected, src, n);
            gos_memcpy(got, src, n);
            char label[64];
            snprintf(label, sizeof(label), "memcpy matches libc for n=%zu", n);
            check(label, memcmp(expected, got, 64) == 0);
        }
    }

    /* --- memset: differential test --- */
    {
        uint8_t expected[32], got[32];
        memset(expected, 0x00, 32);
        memset(expected, 0x5A, 20);
        memset(got, 0x00, 32);
        gos_memset(got, 0x5A, 20);
        check("memset matches libc", memcmp(expected, got, 32) == 0);
    }

    /* --- memmove: the whole reason this function exists is correct
       behavior on OVERLAPPING regions, so that's what actually needs
       covering (non-overlapping is just memcpy). --- */
    {
        /* dest starts after src, ranges overlap: forward copy would
           clobber src bytes before they're read - must copy backward. */
        uint8_t buf1[10] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
        gos_memmove(buf1 + 2, buf1, 6); /* shift [0..6) right by 2, into [2..8) */
        uint8_t expected1[10] = {0, 1, 0, 1, 2, 3, 4, 5, 8, 9};
        check("memmove shifting right through an overlap", memcmp(buf1, expected1, 10) == 0);

        /* dest starts before src, ranges overlap: forward copy is safe. */
        uint8_t buf2[10] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
        gos_memmove(buf2, buf2 + 2, 6); /* shift [2..8) left by 2, into [0..6) */
        uint8_t expected2[10] = {2, 3, 4, 5, 6, 7, 6, 7, 8, 9};
        check("memmove shifting left through an overlap", memcmp(buf2, expected2, 10) == 0);

        /* cross-check the overlap cases against real memmove too, since
           the hand-derived expected arrays above are exactly the kind
           of thing worth a second, independent check. */
        uint8_t buf3[10] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
        uint8_t buf4[10] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
        memmove(buf3 + 2, buf3, 6);
        gos_memmove(buf4 + 2, buf4, 6);
        check("memmove right-shift matches libc", memcmp(buf3, buf4, 10) == 0);

        memcpy(buf3, (uint8_t[10]){0,1,2,3,4,5,6,7,8,9}, 10);
        memcpy(buf4, (uint8_t[10]){0,1,2,3,4,5,6,7,8,9}, 10);
        memmove(buf3, buf3 + 2, 6);
        gos_memmove(buf4, buf4 + 2, 6);
        check("memmove left-shift matches libc", memcmp(buf3, buf4, 10) == 0);

        /* dest == src must be a safe no-op */
        uint8_t buf5[5] = {1, 2, 3, 4, 5};
        gos_memmove(buf5, buf5, 5);
        uint8_t expected5[5] = {1, 2, 3, 4, 5};
        check("memmove with dest == src is a no-op", memcmp(buf5, expected5, 5) == 0);
    }

    /* --- memcmp: differential test plus the sign-only contract --- */
    {
        check("memcmp equal buffers returns 0", gos_memcmp("abc", "abc", 3) == 0);
        check("memcmp matches libc's sign for a>b", same_sign(gos_memcmp("b", "a", 1), memcmp("b", "a", 1)));
        check("memcmp matches libc's sign for a<b", same_sign(gos_memcmp("a", "b", 1), memcmp("a", "b", 1)));
        /* bytes above 0x7F must compare as unsigned (0xFF > 0x01), the
           classic memcmp footgun if implemented with plain `char` */
        uint8_t hi[1] = {0xFF}, lo[1] = {0x01};
        check("memcmp treats bytes as unsigned", gos_memcmp(hi, lo, 1) > 0);
    }

    /* --- strlen / strnlen --- */
    {
        check("strlen matches libc on a normal string", gos_strlen("hello") == strlen("hello"));
        check("strlen of empty string is 0", gos_strlen("") == 0);
        check("strnlen stops at maxlen before any NUL", gos_strnlen("hello world", 5) == 5);
        check("strnlen finds a NUL before maxlen", gos_strnlen("hi", 100) == 2);
    }

    /* --- strcpy / strncpy --- */
    {
        char buf[16];
        gos_strcpy(buf, "hello");
        check("strcpy copies the string and NUL-terminates", strcmp(buf, "hello") == 0);

        char buf2[8];
        memset(buf2, 0x7E, 8);
        gos_strncpy(buf2, "hi", 8);
        char expected2[8] = {'h', 'i', 0, 0, 0, 0, 0, 0};
        check("strncpy zero-pads the remainder when src is shorter than n",
              memcmp(buf2, expected2, 8) == 0);

        /* the classic strncpy surprise: when src is >= n bytes, dest is
           NOT NUL-terminated at all - every byte of dest is just a
           copied source byte. */
        char buf3[5];
        memset(buf3, 0x7E, 5);
        gos_strncpy(buf3, "abcdefgh", 5);
        char expected3[5] = {'a', 'b', 'c', 'd', 'e'};
        check("strncpy does not NUL-terminate when src is >= n bytes",
              memcmp(buf3, expected3, 5) == 0);
    }

    /* --- strcmp / strncmp --- */
    {
        check("strcmp equal strings returns 0", gos_strcmp("abc", "abc") == 0);
        check("strcmp matches libc's sign for a<b", same_sign(gos_strcmp("abc", "abd"), strcmp("abc", "abd")));
        check("strcmp matches libc's sign for a>b", same_sign(gos_strcmp("abd", "abc"), strcmp("abd", "abc")));
        check("strcmp treats a prefix as less than the longer string",
              same_sign(gos_strcmp("ab", "abc"), strcmp("ab", "abc")));

        check("strncmp equal within n returns 0", gos_strncmp("abcXX", "abcYY", 3) == 0);
        check("strncmp does not look past n even if strings differ there",
              gos_strncmp("abcXX", "abcYY", 3) == 0);
        check("strncmp matches libc's sign when strings differ within n",
              same_sign(gos_strncmp("abc", "abd", 3), strncmp("abc", "abd", 3)));
    }

    printf("\n%d failure(s)\n", fails);
    return fails ? 1 : 0;
}