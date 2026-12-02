/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* The initial contents of the RAM disk: a formatted GannetOS filesystem image
   built on the host by the Makefile (a blank 4 MiB image with every app
   written into /bin by tools/fswrite). It lives in the kernel's ordinary data,
   which is RAM, so the filesystem can be written to at run time; the changes
   last until reset. RAMDISK_IMG is defined by the Makefile. */

.section ".data"
.balign 4096
.global ramdisk_image
ramdisk_image:
    .incbin RAMDISK_IMG
.global ramdisk_image_end
ramdisk_image_end: