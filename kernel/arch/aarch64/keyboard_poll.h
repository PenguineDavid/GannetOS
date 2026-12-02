/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef AARCH64_KEYBOARD_POLL_H
#define AARCH64_KEYBOARD_POLL_H

/* Drains the serial port into the shell (or the raw key buffer). Call from
   the main loop until keyboard input is interrupt driven. */
void keyboard_poll(void);

/* Delivered by the USB keyboard driver; act exactly as the same key typed on
   the serial port. */
void keyboard_feed_char(char c);
void keyboard_feed_key(int shell_key);

/* Copies terminal output to the serial port; install as terminal_mirror. */
void serial_console_mirror(char c);

#endif