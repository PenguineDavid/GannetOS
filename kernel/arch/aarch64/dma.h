/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef AARCH64_DMA_H
#define AARCH64_DMA_H

#include <stdint.h>
#include <stddef.h>

/* Bump allocator over the non-cacheable DMA pool (mmu.h). Memory is zeroed,
   never freed (the USB controller's structures live for the whole run), and
   its physical address equals its pointer value: the MMU is an identity map
   and the PCIe inbound window passes CPU addresses straight through. */
void *dma_alloc(size_t bytes, size_t align);

#endif