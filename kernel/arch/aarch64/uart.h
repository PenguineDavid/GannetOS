/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef AARCH64_UART_H
#define AARCH64_UART_H

#include <stdint.h>

/* PL011 UART0 on GPIO14 (TXD) and GPIO15 (RXD), 115200 8N1. This is the
   Pi's primary debug channel and, until a USB stack exists, the only way to
   type into the machine: the Pi 400's keyboard is a USB device. */

/* Pins the reference clock to 48 MHz through the mailbox, routes the pins,
   and enables the UART. Safe to call once, early, with the MMU still off. */
void uart_init(void);

/* Nonzero once uart_init() has finished. Fault handlers check this so they
   never poll a UART that was never enabled (its FIFO would never drain). */
int uart_ready(void);

void uart_putc(char c);
void uart_puts(const char *s);
void uart_puthex(uint64_t value);   /* 0x + 16 digits */
void uart_putdec(uint64_t value);

/* Returns the next received byte, or -1 if none is waiting. */
int uart_getc_nonblocking(void);

#endif
