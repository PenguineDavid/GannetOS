/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef MMU_DESC_H
#define MMU_DESC_H

#include <stdint.h>

/* AArch64 stage-1 translation table descriptors, 4 KiB granule, 39-bit
   virtual addresses (so translation starts at level 1). Pure bit packing,
   no hardware access: hosttest/test_aarch64_mmu_desc.c checks it.

   The attribute indices select entries of MAIR_EL1, which mmu.c programs
   with MMU_MAIR_VALUE below. */

#define MMU_ATTR_DEVICE 0u  /* Device-nGnRnE: peripherals */
#define MMU_ATTR_NORMAL 1u  /* Normal, write-back cacheable: RAM */
#define MMU_ATTR_NC     2u  /* Normal, non-cacheable: the framebuffer */

#define MMU_MAIR_VALUE ((0x00ull << (8 * MMU_ATTR_DEVICE)) | \
                        (0xFFull << (8 * MMU_ATTR_NORMAL)) | \
                        (0x44ull << (8 * MMU_ATTR_NC)))

#define MMU_DESC_VALID (1ull << 0)
#define MMU_DESC_AP_EL0 (1ull << 6)   /* AP[2:1] = 01: readable and writable from EL0 as well as EL1 */
#define MMU_DESC_TABLE (1ull << 1)   /* set: table at L1/L2, clear: block */
#define MMU_DESC_AF    (1ull << 10)  /* access flag, else first use faults */
#define MMU_DESC_PXN   (1ull << 53)
#define MMU_DESC_UXN   (1ull << 54)

#define MMU_L1_BLOCK_BYTES (1ull << 30)
#define MMU_L2_BLOCK_BYTES (1ull << 21)

static inline uint64_t mmu_attr_bits(unsigned attr)
{
    uint64_t d = (uint64_t)attr << 2;
    if (attr == MMU_ATTR_NORMAL)
    {
        d |= 3ull << 8;                          /* inner shareable */
        /* Kernel RAM may be executed by the kernel (EL1) but never by an app
           (EL0), whatever the access permissions say: unprivileged execute
           never. mmu_l2_block_user() clears it again for an app's own block. */
        d |= MMU_DESC_UXN;
    }
    else
    {
        d |= 2ull << 8;                          /* outer shareable */
        d |= MMU_DESC_PXN | MMU_DESC_UXN;        /* never execute from it */
    }
    return d | MMU_DESC_AF;
}

/* 1 GiB block. `pa` is truncated to 1 GiB alignment, as the hardware does. */
static inline uint64_t mmu_l1_block(uint64_t pa, unsigned attr)
{
    return (pa & 0x0000FFFFC0000000ull) | mmu_attr_bits(attr) | MMU_DESC_VALID;
}

/* 2 MiB block. `pa` is truncated to 2 MiB alignment. */
static inline uint64_t mmu_l2_block(uint64_t pa, unsigned attr)
{
    return (pa & 0x0000FFFFFFE00000ull) | mmu_attr_bits(attr) | MMU_DESC_VALID;
}

/* 2 MiB block an EL0 app may use: Normal cacheable, read/write for EL0 and
   EL1, executable from EL0 but never from EL1 (PXN), so the kernel cannot be
   tricked into running app-supplied code. (The one Normal mapping where UXN
   is clear.) */
static inline uint64_t mmu_l2_block_user(uint64_t pa)
{
    return (pa & 0x0000FFFFFFE00000ull) | (mmu_attr_bits(MMU_ATTR_NORMAL) & ~MMU_DESC_UXN) |
           MMU_DESC_AP_EL0 | MMU_DESC_PXN | MMU_DESC_VALID;
}

/* 4 KiB page of private app data: like the block above but never executable
   by anyone (UXN and PXN). Level 3 descriptors have bits 1:0 = 0b11. */
static inline uint64_t mmu_l3_page_user_data(uint64_t pa)
{
    return (pa & 0x0000FFFFFFFFF000ull) | mmu_attr_bits(MMU_ATTR_NORMAL) | MMU_DESC_AP_EL0 |
           MMU_DESC_PXN | MMU_DESC_UXN | MMU_DESC_TABLE | MMU_DESC_VALID;
}

/* Pointer to the next-level table, which must be 4 KiB aligned. */
static inline uint64_t mmu_table_desc(uint64_t next_table_pa)
{
    return (next_table_pa & 0x0000FFFFFFFFF000ull) | MMU_DESC_TABLE | MMU_DESC_VALID;
}

#endif