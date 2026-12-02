/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef AARCH64_MMU_H
#define AARCH64_MMU_H

#include <stdint.h>

/* A 2 MiB region of RAM kept Normal non-cacheable, for memory that devices
   read and write by DMA (USB controller rings and buffers). The Pi 4's PCIe
   is not cache coherent with the CPU, and mapping the region uncached means
   no cache maintenance is needed anywhere. See dma.h. Sits above the 16 MiB
   framebuffer backbuffer (fb.c) and below the 1 GiB boundary. */
#define DMA_POOL_BASE  0x02000000UL
#define DMA_POOL_BYTES 0x00200000UL

/* Turns the MMU and caches on with a flat identity map:
     0 .. 1 GiB                 Normal, write-back cacheable (RAM), except any
                                2 MiB block that is peripheral space on the
                                rpi3 board layout, which is Device
     3 GiB .. 4 GiB             Device (BCM2711 peripherals, GIC, ARM-local)
     24 GiB .. 25 GiB          Device, BCM2711 only: the PCIe memory window
   plus one optional range remapped Normal non-cacheable for the framebuffer
   the GPU allocated. RAM above 1 GiB is deliberately left unmapped until the
   physical memory manager learns about it.

   Without this, every access is Device memory: slow, and unaligned accesses
   fault, which the compiler is free to generate. Returns 0 on success, -1 if
   the framebuffer range does not fit the first GiB (nothing is changed). */
int mmu_enable(uintptr_t nc_start, uintptr_t nc_bytes);

/* ---- per-task address spaces (for EL0 apps) ----
   An address space is a copy of the kernel's map, which no EL0 code can
   touch, with two additions: the 2 MiB app block at `app_block_pa` becomes
   readable, writable and executable from EL0, and a private 4 KiB page is
   mapped at USER_PRIVATE_VADDR (user_layout.h), backed by `private_pa`. Tasks
   of one app share the block and each get a different private page, which is
   what makes the page private. Returns the TTBR0 value to switch to, or 0 if
   all address spaces are in use. */
uint64_t mmu_aspace_create(uint64_t app_block_pa, uint64_t private_pa);
void mmu_aspace_destroy(uint64_t ttbr0);

/* The kernel's own TTBR0, which the shell and the kernel run on. */
uint64_t mmu_kernel_ttbr0(void);

/* Makes `ttbr0` the active translation table and flushes stale entries. */
void mmu_switch(uint64_t ttbr0);

#endif