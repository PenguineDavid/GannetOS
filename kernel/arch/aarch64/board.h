/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef BOARD_H
#define BOARD_H

/* Which Raspberry Pi SoC family this build targets. Chosen by the Makefile
   (BOARD=rpi4, the default, or BOARD=rpi3) and passed as -DBOARD_RPI4 or
   -DBOARD_RPI3.

   rpi4: BCM2711 (Pi 4, Pi 400, CM4). The peripheral window sits above 3 GiB
         and does not overlap RAM. This is the real target.
   rpi3: BCM2837. Only here because QEMU 8.x ships a raspi3b machine and not
         a raspi4b one; the peripherals GannetOS touches so far (PL011 UART,
         VideoCore mailbox, GPIO) are the same IP at a different base. */

#if defined(BOARD_RPI4)
#define BOARD_NAME "rpi4"
#define PERIPH_BASE 0xFE000000UL
/* First physical address inside the first GiB that is NOT RAM. The BCM2711
   keeps all peripherals above 3 GiB, so nothing in the first GiB is device
   memory. */
#define BOARD_LOW_DEVICE_BASE 0x40000000UL
#elif defined(BOARD_RPI3)
#define BOARD_NAME "rpi3"
#define PERIPH_BASE 0x3F000000UL
#define BOARD_LOW_DEVICE_BASE 0x3F000000UL
#else
#error "Define BOARD_RPI4 or BOARD_RPI3 (the Makefile does this from BOARD=)"
#endif

#define GPIO_BASE  (PERIPH_BASE + 0x200000UL)
#define UART0_BASE (PERIPH_BASE + 0x201000UL)
#define MBOX_BASE  (PERIPH_BASE + 0x00B880UL)

#endif
