/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef AARCH64_PCIE_H
#define AARCH64_PCIE_H

#include <stdint.h>

/* The Pi 4 / Pi 400 USB ports, including the keyboard, hang off a VIA VL805
   xHCI controller that sits on the SoC's one PCIe lane. Nothing on the board
   can be reached over USB until this link is brought up by hand.

   pcie_usb_bringup() performs, in order:
     1. resets and configures the BCM2711 PCIe root complex,
     2. waits for the link to the VL805,
     3. tells the VideoCore firmware to load the VL805's own firmware
        (it has none of its own),
     4. finds the VL805 on bus 1, gives it a memory BAR, and enables it.
   Every step is reported through `say`, because on a Pi without a serial
   cable the screen is the only way to see how far it got. Returns the
   physical address of the xHCI register block, or 0 on failure. */
uint64_t pcie_usb_bringup(void (*say)(const char *message));

#endif