/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef ARCH_CPUID_H
#define ARCH_CPUID_H

/* CPUID is architecturally guaranteed in long mode, and the 32-bit
   EFLAGS.ID probe uses pushfl/popl forms that do not exist there. */
static inline int arch_cpu_has_cpuid(void)
{
    return 1;
}

#endif