/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Checks the AArch64 translation-table descriptor packing in
   kernel/arch/aarch64/mmu_desc.h, #included directly. A wrong bit in a page
   table does not fail loudly: the CPU takes an access-flag fault, or
   silently treats RAM as Device memory, or makes a peripheral cacheable.
   Expected values are worked out by hand from the Arm ARM field layout
   (valid bit 0, table/block bit 1, AttrIndx 4:2, SH 9:8, AF 10, PXN 53,
   UXN 54) and written as literals so they are independent of the code. */
#include <stdint.h>
#include <stdio.h>
#include "../kernel/arch/aarch64/mmu_desc.h"

static int failures = 0;

static void check(const char *name, int condition)
{
    printf("%s: %s\n", condition ? "PASS" : "FAIL", name);
    if (!condition)
    {
        failures++;
    }
}

int main(void)
{
    /* Kernel RAM, 2 MiB block at 2 MiB: valid | attr1<<2 | SH=3<<8 | AF
       = 1 + 4 + 0x300 + 0x400 = 0x705, plus UXN (bit 54) so no app can ever
       execute it. The kernel itself can (PXN clear). */
    check("L2 normal block", mmu_l2_block(0x200000, MMU_ATTR_NORMAL) == 0x0040000000200705ull);

    /* Device, 1 GiB block at 3 GiB: valid | attr0 | SH=2<<8 | AF | PXN | UXN
       = 0x601 plus bits 53 and 54. */
    check("L1 device block", mmu_l1_block(0xC0000000ull, MMU_ATTR_DEVICE) == 0x00600000C0000601ull);

    /* Framebuffer: Normal non-cacheable, attr2<<2 = 8, outer shareable,
       never executable: 1 + 8 + 0x200 + 0x400 = 0x609 plus PXN/UXN. */
    check("L2 non-cacheable block", mmu_l2_block(0x3C000000ull, MMU_ATTR_NC) == 0x006000003C000609ull);

    check("blocks have bit 1 clear so they are not read as tables",
          (mmu_l2_block(0x200000, MMU_ATTR_NORMAL) & 3) == 1 &&
          (mmu_l1_block(0x40000000ull, MMU_ATTR_NORMAL) & 3) == 1);

    check("table descriptor is address | 0b11", mmu_table_desc(0x12345000ull) == 0x12345003ull);
    check("table descriptor drops address bits below 4 KiB", mmu_table_desc(0x12345FFFull) == 0x12345003ull);

    check("L2 block address is truncated to 2 MiB",
          (mmu_l2_block(0x2FFFFFull, MMU_ATTR_NORMAL) & 0x0000FFFFFFE00000ull) == 0x200000ull);
    check("L1 block address is truncated to 1 GiB",
          (mmu_l1_block(0x7FFFFFFFull, MMU_ATTR_NORMAL) & 0x0000FFFFC0000000ull) == 0x40000000ull);

    check("only Normal kernel memory may be executed, and only by the kernel",
          !(mmu_l2_block(0, MMU_ATTR_NORMAL) & MMU_DESC_PXN) &&
          (mmu_l2_block(0, MMU_ATTR_NORMAL) & MMU_DESC_UXN) &&
          (mmu_l2_block(0, MMU_ATTR_DEVICE) & MMU_DESC_PXN) &&
          (mmu_l2_block(0, MMU_ATTR_NC) & MMU_DESC_UXN));
    check("no kernel mapping of any kind is executable from EL0",
          (mmu_l1_block(0x40000000ull, MMU_ATTR_NORMAL) & MMU_DESC_UXN) &&
          (mmu_l1_block(0xC0000000ull, MMU_ATTR_DEVICE) & MMU_DESC_UXN) &&
          (mmu_l2_block(0, MMU_ATTR_NC) & MMU_DESC_UXN));

    check("every block sets the access flag",
          (mmu_l2_block(0, MMU_ATTR_NORMAL) & MMU_DESC_AF) &&
          (mmu_l2_block(0, MMU_ATTR_DEVICE) & MMU_DESC_AF) &&
          (mmu_l2_block(0, MMU_ATTR_NC) & MMU_DESC_AF));

    /* MAIR: attr0 Device-nGnRnE 0x00, attr1 Normal WB 0xFF, attr2 Normal NC 0x44. */
    check("MAIR_EL1 value", MMU_MAIR_VALUE == 0x000000000044FF00ull);

    /* ---- user (EL0) mappings ---- */
    /* Block: valid 1 | attr1<<2 = 4 | AP=01 -> 0x40 | SH=3<<8 = 0x300 | AF 0x400
       = 0x745, plus PXN (bit 53) so EL1 never executes it; UXN clear. */
    check("user 2 MiB block", mmu_l2_block_user(0x04000000ull) == 0x0020000004000745ull);
    /* Page: the same plus type bits 11 (0x747) and both execute-never bits. */
    check("user 4 KiB data page", mmu_l3_page_user_data(0x05001000ull) == 0x0060000005001747ull);
    check("a user block can be executed from EL0 but not EL1",
          !(mmu_l2_block_user(0) & MMU_DESC_UXN) && (mmu_l2_block_user(0) & MMU_DESC_PXN));
    check("the user block differs from a kernel block only in AP, PXN and UXN",
          (mmu_l2_block_user(0x200000) ^ mmu_l2_block(0x200000, MMU_ATTR_NORMAL)) ==
          (MMU_DESC_AP_EL0 | MMU_DESC_PXN | MMU_DESC_UXN));
    check("a user data page can be executed by neither",
          (mmu_l3_page_user_data(0) & MMU_DESC_UXN) && (mmu_l3_page_user_data(0) & MMU_DESC_PXN));
    check("kernel blocks are NOT accessible from EL0 (AP bit clear)",
          !(mmu_l2_block(0x200000, MMU_ATTR_NORMAL) & MMU_DESC_AP_EL0) &&
          !(mmu_l1_block(0xC0000000ull, MMU_ATTR_DEVICE) & MMU_DESC_AP_EL0));
    check("a level 3 page is marked as a page (bits 1:0 = 11)",
          (mmu_l3_page_user_data(0x1000) & 3) == 3 && (mmu_l2_block_user(0x200000) & 3) == 1);
    check("a page address is truncated to 4 KiB",
          (mmu_l3_page_user_data(0x05001FFFull) & 0x0000FFFFFFFFF000ull) == 0x05001000ull);

    return failures;
}