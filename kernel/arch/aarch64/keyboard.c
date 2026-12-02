/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* aarch64 implementation of kernel/drivers/keyboard/keyboard.h. There is no
   PS/2 controller on a Pi, and the Pi 400's own keyboard is USB, so for now
   "the keyboard" is the serial port: bytes from the PL011 are decoded
   (ansi_keys.h) and handed to the shell exactly as the x86 driver hands it
   scancodes. A USB HID driver will replace the source of bytes, not this
   interface. Polled, not interrupt driven, so keyboard_poll() must be called
   from the main loop. */

#include "kernel/drivers/keyboard/keyboard.h"
#include "kernel/arch/aarch64/keyboard_poll.h"
#include "kernel/arch/aarch64/ansi_keys.h"
#include "kernel/arch/aarch64/uart.h"
#include "kernel/arch/aarch64/usb.h"
#include "kernel/arch/aarch64/sched.h"
#include "kernel/ui/terminal.h"
#include "shell/shell.h"

#define RAW_BUF_SIZE 256

static ansi_state_t ansi;
static volatile uint8_t raw_mode;
static char raw_buf[RAW_BUF_SIZE];
static volatile int raw_head, raw_tail;
static int last_was_cr;
static int in_edit;      /* inside shell_handle_*: the shell is redrawing its line */

volatile int wm_stop_requested = 0;

void wm_stop_ack(void)
{
    wm_stop_requested = 0;
}

static void raw_push(char c)
{
    int next = (raw_tail + 1) % RAW_BUF_SIZE;
    if (next != raw_head)
    {
        raw_buf[raw_tail] = c;
        raw_tail = next;
    }
}

/* The shell edits its command line by repositioning the terminal cursor and
   reprinting the whole line, which a serial terminal cannot follow
   character by character. So while a key is being handled the mirror stays
   quiet, and afterwards the one terminal row holding the line is repainted
   on the serial port: return to column 0, print the row, clear what is left
   of the old line, put the cursor where the shell's is. This one mechanism
   covers typing, backspace, history, Home/End and editing mid-line. */
static void serial_repaint_line(void)
{
    uint8_t cx, cy;
    terminal_get_cursor(&cx, &cy);
    int last = TERMINAL_COLS - 1;
    while (last >= 0 && terminal_get_char((uint8_t)last, cy) == ' ')
    {
        last--;
    }
    uart_putc('\r');
    for (int x = 0; x <= last; x++)
    {
        uart_putc(terminal_get_char((uint8_t)x, cy));
    }
    uart_puts("\x1b[K");
    uart_puts("\x1b[");
    uart_putdec((uint64_t)cx + 1);
    uart_putc('G');
}

/* Copies shell and command output to the serial port. Installed as
   terminal_mirror. */
void serial_console_mirror(char c)
{
    if (in_edit)
    {
        return;
    }
    if (c == '\n')
    {
        uart_putc('\r');
        uart_putc('\n');
    }
    else if (c == '\b')
    {
        uart_putc('\b');
        uart_putc(' ');
        uart_putc('\b');
    }
    else
    {
        uart_putc(c);
    }
}

void keyboard_init(void)
{
    ansi.state = 0;
    raw_mode = 0;
    raw_head = raw_tail = 0;
    last_was_cr = 0;
    in_edit = 0;
}

void keyboard_handler(void)
{
    keyboard_poll();
}

/* Where a character from any keyboard (serial or USB) enters the shell. */
void keyboard_feed_char(char c)
{
    /* Ctrl+C (0x03): cancels a running app, as on x86. At the shell prompt
       there is nothing to cancel, so it is ignored. */
    if (c == 0x03)
    {
        if (raw_mode)
        {
            task_request_cancel();
        }
        return;
    }
    if (raw_mode)
    {
        raw_push(c);
        return;
    }

    in_edit = 1;
    shell_handle_char(c);
    in_edit = 0;
    if (c == '\n')
    {
        /* The shell printed its own newline while in_edit, so the mirror
           skipped it; the line itself is already on screen. */
        uart_putc('\r');
        uart_putc('\n');
    }
    else
    {
        serial_repaint_line();
    }
}

void keyboard_feed_key(int shell_key)
{
    if (raw_mode)
    {
        return;
    }
    in_edit = 1;
    shell_handle_key(shell_key);
    in_edit = 0;
    serial_repaint_line();
}

void keyboard_poll(void)
{
    int b;
    while ((b = uart_getc_nonblocking()) >= 0)
    {
        int out = 0;
        int ev = ansi_feed(&ansi, (uint8_t)b, &out);
        if (ev == ANSI_KEY)
        {
            keyboard_feed_key(out);
            continue;
        }
        if (ev != ANSI_CHAR)
        {
            continue;
        }

        char c = (char)out;
        if (c == '\r' || c == '\n')
        {
            /* Terminals send CR, some send CR LF: count the pair once. */
            if (c == '\n' && last_was_cr)
            {
                last_was_cr = 0;
                continue;
            }
            last_was_cr = (c == '\r');
            c = '\n';
        }
        else
        {
            last_was_cr = 0;
            if (c == 0x7F)
            {
                c = '\b';
            }
            else if ((unsigned char)c < 0x20 && c != '\b' && c != 0x03)
            {
                continue;                   /* other control characters */
            }
            else if ((unsigned char)c > 0x7E)
            {
                continue;
            }
        }

        keyboard_feed_char(c);
    }
    usb_poll();
}

void kb_set_raw_mode(int on)
{
    raw_mode = on ? 1 : 0;
    raw_head = raw_tail = 0;
}

int kb_raw_getchar_nonblocking(void)
{
    keyboard_poll();
    if (raw_head == raw_tail)
    {
        return -1;
    }
    char c = raw_buf[raw_head];
    raw_head = (raw_head + 1) % RAW_BUF_SIZE;
    return (unsigned char)c;
}

int kb_raw_getchar(void)
{
    int c;
    while ((c = kb_raw_getchar_nonblocking()) < 0)
    {
    }
    return c;
}