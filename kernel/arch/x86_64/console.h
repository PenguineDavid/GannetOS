/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef GANNETOS_X86_64_CONSOLE_H
#define GANNETOS_X86_64_CONSOLE_H

void console_init(void);
void console_clear(void);
void console_putc(char character);
void console_puts(const char *text);

#endif