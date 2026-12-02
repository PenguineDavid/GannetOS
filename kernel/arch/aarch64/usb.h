/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef AARCH64_USB_H
#define AARCH64_USB_H

#include <stdint.h>

/* USB host stack for the Pi 400: an xHCI driver for the VL805, hub
   enumeration, and a HID boot-protocol keyboard whose key presses are fed to
   the shell exactly as the serial port's are. Polled; no interrupts.

   usb_init() takes the physical address of the xHCI registers (from
   pcie_usb_bringup()), resets and starts the controller, and enumerates
   whatever is plugged in, reporting each step through `say`. Returns 1 if a
   keyboard was found and is being polled, else 0. */
int usb_init(uint64_t xhci_base, void (*say)(const char *message));

/* Services the controller: reads key reports and applies key repeat. Call
   from the main loop (keyboard_poll() does). Does nothing before usb_init()
   has found a keyboard. */
void usb_poll(void);

#endif