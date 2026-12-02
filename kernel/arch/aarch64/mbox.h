/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef AARCH64_MBOX_H
#define AARCH64_MBOX_H

#include <stdint.h>
#include "kernel/arch/aarch64/mbox_fb.h"

/* The VideoCore mailbox is how the ARM cores ask the GPU firmware for
   anything it owns: the framebuffer, clock rates, board info, and later the
   USB controller reset the Pi 400's keyboard needs. */

#define MBOX_CH_PROP 8u   /* property tags, ARM to VideoCore */

/* Sends `msg` (16-byte aligned, first word = its byte size) on `channel` and
   waits for the reply, which the GPU writes back into the same buffer.
   Returns 1 if the GPU marked the whole message successful, else 0 (also on
   timeout). Cleans and invalidates the buffer's cache lines around the
   exchange, so it works with the MMU and data cache either off or on. */
int mbox_call(volatile uint32_t *msg, uint32_t channel);

/* Asks the GPU for a width x height x 32bpp BGR display and fills `out`.
   Returns 0 on success, -1 on any failure (typically: no HDMI display). */
int mbox_framebuffer(uint32_t width, uint32_t height, mbox_fb_result_t *out);

#endif
