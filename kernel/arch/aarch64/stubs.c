/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Placeholders for subsystems the shell reaches but that are not ported to
   aarch64 yet; delete a stub when its real implementation joins the build. */

#include "kernel/drivers/net/internet_layer/ipv4.h"

/* Needs a network driver; the Pi 4's Ethernet is a Broadcom GENET MAC. */
uint32_t ipv4_get_address(void)
{
    return 0;
}