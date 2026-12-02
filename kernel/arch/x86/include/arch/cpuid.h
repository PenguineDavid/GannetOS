/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef ARCH_CPUID_H
#define ARCH_CPUID_H

#include <stdint.h>

#define ARCH_EFLAGS_ID (1u << 21)

/* The CPUID instruction only exists if software can toggle EFLAGS.ID, so
   that is the architectural probe on 32-bit x86 (very old 486s lack it). */
static inline int arch_cpu_has_cpuid(void)
{
    uint32_t before, after;
    __asm__ volatile("pushfl\n\tpopl %0" : "=r"(before));
    uint32_t toggled = before ^ ARCH_EFLAGS_ID;
    __asm__ volatile("pushl %0\n\tpopfl" : : "r"(toggled) : "cc");
    __asm__ volatile("pushfl\n\tpopl %0" : "=r"(after));
    __asm__ volatile("pushl %0\n\tpopfl" : : "r"(before) : "cc");
    return ((before ^ after) & ARCH_EFLAGS_ID) != 0;
}

#endif