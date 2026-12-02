/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "kernel/crypto/rng.h"
#include "arch/cpuid.h"

#define CPUID_RDRAND  (1u << 30)
#define RDRAND_RETRIES 10

static void clear_bytes(uint8_t *out, size_t len)
{
    volatile uint8_t *p = out;
    while (len--)
    {
        *p++ = 0;
    }
}

static int cpu_has_rdrand(void)
{
    uint32_t eax = 0, ebx, ecx, edx;
    if (!arch_cpu_has_cpuid())
    {
        return 0;
    }

    __asm__ volatile("cpuid"
                     : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx));
    if (eax < 1)
    {
        return 0;
    }

    eax = 1;
    __asm__ volatile("cpuid"
                     : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx));
    (void)ebx;
    (void)edx;
    return (ecx & CPUID_RDRAND) != 0;
}

static int rdrand32(uint32_t *value)
{
    uint8_t success;
    uint32_t result;
    __asm__ volatile("rdrand %0\n\tsetc %1"
                     : "=&r"(result), "=qm"(success)
                     :
                     : "cc");
    if (!success)
    {
        return 0;
    }
    *value = result;
    return 1;
}

int rng_fill_secure(uint8_t *out, size_t len)
{
    if (len == 0)
    {
        return 1;
    }
    if (!out || !cpu_has_rdrand())
    {
        if (out)
        {
            clear_bytes(out, len);
        }
        return 0;
    }

    size_t offset = 0;
    while (offset < len)
    {
        uint32_t word = 0;
        int generated = 0;
        for (int attempt = 0; attempt < RDRAND_RETRIES; attempt++)
        {
            if (rdrand32(&word))
            {
                generated = 1;
                break;
            }
        }
        if (!generated)
        {
            clear_bytes(out, len);
            return 0;
        }

        for (size_t byte = 0; byte < sizeof(word) && offset < len; byte++, offset++)
        {
            out[offset] = (uint8_t)(word >> (byte * 8));
        }
    }
    return 1;
}