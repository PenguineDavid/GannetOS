/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "kernel/arch/x86_64/console.h"
#include "asm/io.h"
#include <stdint.h>

#define VGA_WIDTH 80u
#define VGA_HEIGHT 25u
#define VGA_ATTRIBUTE 0x0fu

static volatile uint16_t *const vga = (volatile uint16_t *)0xb8000;
static uint32_t cursor_x;
static uint32_t cursor_y;

static void serial_init(void)
{
    outb(0x3f9, 0x00);
    outb(0x3fb, 0x80);
    outb(0x3f8, 0x01);
    outb(0x3f9, 0x00);
    outb(0x3fb, 0x03);
    outb(0x3fa, 0xc7);
    outb(0x3fc, 0x0b);
}

static void serial_putc(char character)
{
    while (!(inb(0x3fd) & 0x20))
    {
    }
    outb(0x3f8, (uint8_t)character);
}

void console_clear(void)
{
    for (uint32_t cell = 0; cell < VGA_WIDTH * VGA_HEIGHT; cell++)
    {
        vga[cell] = (uint16_t)((VGA_ATTRIBUTE << 8) | ' ');
    }
    cursor_x = 0;
    cursor_y = 0;
}

static void console_scroll(void)
{
    for (uint32_t row = 1; row < VGA_HEIGHT; row++)
    {
        for (uint32_t column = 0; column < VGA_WIDTH; column++)
        {
            vga[(row - 1) * VGA_WIDTH + column] =
                vga[row * VGA_WIDTH + column];
        }
    }
    for (uint32_t column = 0; column < VGA_WIDTH; column++)
    {
        vga[(VGA_HEIGHT - 1) * VGA_WIDTH + column] =
            (uint16_t)((VGA_ATTRIBUTE << 8) | ' ');
    }
    cursor_y = VGA_HEIGHT - 1;
}

void console_init(void)
{
    serial_init();
    console_clear();
}

void console_putc(char character)
{
    serial_putc(character);
    if (character == '\r')
    {
        cursor_x = 0;
        return;
    }
    if (character == '\n')
    {
        cursor_x = 0;
        cursor_y++;
    }
    else if (character == '\b')
    {
        if (cursor_x > 0)
        {
            cursor_x--;
            vga[cursor_y * VGA_WIDTH + cursor_x] =
                (uint16_t)((VGA_ATTRIBUTE << 8) | ' ');
        }
    }
    else
    {
        vga[cursor_y * VGA_WIDTH + cursor_x] =
            (uint16_t)((VGA_ATTRIBUTE << 8) | (uint8_t)character);
        cursor_x++;
        if (cursor_x >= VGA_WIDTH)
        {
            cursor_x = 0;
            cursor_y++;
        }
    }
    if (cursor_y >= VGA_HEIGHT)
    {
        console_scroll();
    }
}

void console_puts(const char *text)
{
    while (*text)
    {
        console_putc(*text++);
    }
}