/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "kernel/arch/aarch64/dma.h"
#include "kernel/arch/aarch64/mmu.h"

static uintptr_t next = DMA_POOL_BASE;

void *dma_alloc(size_t bytes, size_t align)
{
    if (align == 0)
    {
        align = 16;
    }
    uintptr_t start = (next + align - 1) & ~(uintptr_t)(align - 1);
    if (start + bytes > DMA_POOL_BASE + DMA_POOL_BYTES)
    {
        return 0;
    }
    next = start + bytes;
    volatile uint8_t *p = (volatile uint8_t *)start;
    for (size_t i = 0; i < bytes; i++)
    {
        p[i] = 0;
    }
    return (void *)start;
}