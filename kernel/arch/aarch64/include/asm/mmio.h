/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef ASM_MMIO_H
#define ASM_MMIO_H

#include <stdint.h>

/* The aarch64 counterpart of asm/io.h. ARM has no port I/O space: every
   device register is a memory address, and the page tables (mmu.c) map the
   peripheral window as Device memory so these accesses are never cached,
   merged or reordered against each other. volatile alone is not enough on
   its own for ordering against normal memory, hence mmio_barrier(). */

static inline void mmio_write32(uintptr_t addr, uint32_t value)
{
    *(volatile uint32_t *)addr = value;
}

static inline uint32_t mmio_read32(uintptr_t addr)
{
    return *(volatile uint32_t *)addr;
}

/* Full-system data barrier: everything before it is observable by devices
   (and by the GPU, for mailbox buffers) before anything after it runs. */
static inline void mmio_barrier(void)
{
    __asm__ volatile("dsb sy" ::: "memory");
}

#endif
