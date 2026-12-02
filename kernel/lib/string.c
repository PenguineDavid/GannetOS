/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* include/string.h has declared this whole function set from the
   start, but until kernel/crypto's files, nothing in this kernel
   actually called any of them - every existing driver hand-rolls its
   own byte-at-a-time loop instead (see, for instance, ethernet.c
   copying MAC addresses and payload bytes one at a time rather than
   calling memcpy). That's why the link error surfaced here first:
   this is genuinely the first file providing bodies for these
   declarations, not a regression in an existing one.
   These are straightforward byte-at-a-time implementations - correct
   and simple first, matching this codebase's general preference (see
   x25519.c's schoolbook field multiply for the same tradeoff made
   explicitly elsewhere) rather than word-at-a-time or SIMD-accelerated.
   They're on the hot path for every crypto primitive that copies a
   block, so revisit this file first if crypto ever needs to be
   faster, per the note on kernel/crypto's own limits. */

#include <string.h>
#include <stdint.h>

void *memcpy(void *dest, const void *src, size_t n)
{
    uint8_t *d = (uint8_t *)dest;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0; i < n; i++)
    {
        d[i] = s[i];
    }
    return dest;
}

void *memset(void *s, int c, size_t n)
{
    uint8_t *p = (uint8_t *)s;
    uint8_t v = (uint8_t)c;
    for (size_t i = 0; i < n; i++)
    {
        p[i] = v;
    }
    return s;
}

void *memmove(void *dest, const void *src, size_t n)
{
    uint8_t *d = (uint8_t *)dest;
    const uint8_t *s = (const uint8_t *)src;

    if (d == s || n == 0)
    {
        return dest;
    }

    if (d < s)
    {
        /* dest starts before src, so copying forward never catches up
           to bytes copying is about to overwrite. */
        for (size_t i = 0; i < n; i++)
        {
            d[i] = s[i];
        }
    }
    else
    {
        /* dest starts at or after src (and they overlap, or this
           branch wouldn't matter) - copying forward would overwrite
           src bytes before they're read, so copy backward instead. */
        for (size_t i = n; i > 0; i--)
        {
            d[i - 1] = s[i - 1];
        }
    }
    return dest;
}

int memcmp(const void *s1, const void *s2, size_t n)
{
    const uint8_t *a = (const uint8_t *)s1;
    const uint8_t *b = (const uint8_t *)s2;
    for (size_t i = 0; i < n; i++)
    {
        if (a[i] != b[i])
        {
            return (int)a[i] - (int)b[i]; /* unsigned byte values, so this can't produce a false zero via signed overflow */
        }
    }
    return 0;
}

size_t strlen(const char *s)
{
    size_t n = 0;
    while (s[n])
    {
        n++;
    }
    return n;
}

size_t strnlen(const char *s, size_t maxlen)
{
    size_t n = 0;
    while (n < maxlen && s[n])
    {
        n++;
    }
    return n;
}

char *strcpy(char *dest, const char *src)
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

char *strncpy(char *dest, const char *src, size_t n)
{
    size_t i = 0;
    while (i < n && src[i])
    {
        dest[i] = src[i];
        i++;
    }
    /* POSIX strncpy's actual (widely-surprising) contract: if src is
       shorter than n, every remaining byte up to n is zero-padded; if
       src is n bytes or longer, dest is NOT NUL-terminated at all.
       Callers relying on this needing its own NUL must ensure src fits
       with room to spare, exactly as with real strncpy. */
    while (i < n)
    {
        dest[i] = '\0';
        i++;
    }
    return dest;
}

int strcmp(const char *s1, const char *s2)
{
    size_t i = 0;
    while (s1[i] && s1[i] == s2[i])
    {
        i++;
    }
    return (int)(unsigned char)s1[i] - (int)(unsigned char)s2[i];
}

int strncmp(const char *s1, const char *s2, size_t n)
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