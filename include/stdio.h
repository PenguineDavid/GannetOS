/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef STDIO_H
#define STDIO_H

#include <stdint.h>
#include <stddef.h>
#include <sys/syscall.h>

#define EOF (-1)

#ifndef NULL
#define NULL ((void *)0)
#endif

// if only we had printf :)

/* Global syscall dispatch table set during process initialization */
extern app_api_t *g_api;

/* C Runtime Initialization */
void stdio_init(app_api_t *api);

/* Standard I/O Functions */
void puts(const char *s);
void putchar(char c);
void puts_col(const char *s, uint32_t attr);

int getchar(void);
int read_line(char *buf, int maxlen);

/* Pipeline Stream I/O */
int has_stdin(void);
int read_stdin(char *buf, int maxlen);

#endif