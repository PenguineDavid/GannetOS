/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* aarch64 implementation of filesys/ata.h backed by RAM. The filesystem asks
   for sectors by absolute LBA and its layout starts at sector 512, so the
   disk covers everything up to FS_TOTAL_SECTORS (8192, defined in fs.c).
   The initial contents are the image the Makefile builds (ramdisk_data.S):
   a formatted filesystem with the apps already in /bin. Changes are lost on
   reset; this stands in until the SD card driver exists. */

#include "filesys/ata.h"

#define RAMDISK_SECTORS 8192u   /* must be >= FS_TOTAL_SECTORS in filesys/fs.c */

extern uint8_t ramdisk_image[];
extern uint8_t ramdisk_image_end[];

#define disk ramdisk_image

int ata_read_sector(uint32_t lba, uint8_t *buf)
{
    if (lba >= RAMDISK_SECTORS)
    {
        return -1;
    }
    const uint8_t *src = &disk[lba * 512u];
    for (int i = 0; i < 512; i++)
    {
        buf[i] = src[i];
    }
    return 0;
}

int ata_write_sector(uint32_t lba, const uint8_t *buf)
{
    if (lba >= RAMDISK_SECTORS)
    {
        return -1;
    }
    uint8_t *dst = &disk[lba * 512u];
    for (int i = 0; i < 512; i++)
    {
        dst[i] = buf[i];
    }
    return 0;
}