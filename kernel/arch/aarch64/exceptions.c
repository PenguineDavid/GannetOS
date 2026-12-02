/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "kernel/arch/aarch64/exceptions.h"
#include "kernel/arch/aarch64/uart.h"
#include "kernel/arch/aarch64/dbgfb.h"
#include "kernel/arch/aarch64/exc_guard.h"
#include "kernel/arch/aarch64/dbg_stage.h"
#include "kernel/arch/aarch64/app_api.h"
#include "kernel/arch/aarch64/sched.h"
#include "kernel/arch/aarch64/app_api.h"
#include "kernel/ui/terminal.h"

static const char *const vector_names[16] = {
    "sync, EL1 using SP0",  "IRQ, EL1 using SP0",  "FIQ, EL1 using SP0",  "SError, EL1 using SP0",
    "sync, EL1",            "IRQ, EL1",            "FIQ, EL1",            "SError, EL1",
    "sync, EL0 (64-bit)",   "IRQ, EL0 (64-bit)",   "FIQ, EL0 (64-bit)",   "SError, EL0 (64-bit)",
    "sync, EL0 (32-bit)",   "IRQ, EL0 (32-bit)",   "FIQ, EL0 (32-bit)",   "SError, EL0 (32-bit)",
};

/* ESR_EL1 bits 31:26, the exception class. Only the ones this kernel can
   plausibly hit so far; anything else prints as its number. */
static const char *class_name(uint32_t ec)
{
    switch (ec)
    {
    case 0x00: return "unknown";
    case 0x07: return "FP/SIMD access trapped";
    case 0x15: return "SVC (AArch64)";
    case 0x20: return "instruction abort, lower EL";
    case 0x21: return "instruction abort, same EL";
    case 0x22: return "PC alignment";
    case 0x24: return "data abort, lower EL";
    case 0x25: return "data abort, same EL";
    case 0x26: return "SP alignment";
    case 0x2F: return "SError";
    default:   return "other";
    }
}

static int in_handler;

/* Appends text and a 0x-prefixed hex number to a message buffer. */
static int put_text(char *buf, int n, const char *s)
{
    while (*s && n < 150)
    {
        buf[n++] = *s++;
    }
    return n;
}

static int put_hex(char *buf, int n, uint64_t v)
{
    n = put_text(buf, n, "0x");
    int started = 0;
    for (int shift = 60; shift >= 0; shift -= 4)
    {
        int d = (int)((v >> shift) & 0xF);
        if (d || started || shift == 0)
        {
            started = 1;
            if (n < 150)
            {
                buf[n++] = "0123456789abcdef"[d];
            }
        }
    }
    return n;
}
/* Last DBG_STAGE() marker that passed cleanly, see dbg_stage.h. */
volatile int dbg_stage;

static int put_dec(char *buf, int n, uint64_t v)
{
    char tmp[21];
    int t = 0;
    do
    {
        tmp[t++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (t--)
    {
        if (n < 150)
        {
            buf[n++] = tmp[t];
        }
    }
    return n;
}

static volatile int guard_active;
static volatile int guard_faulted;

void exc_guard_begin(void)
{
    guard_faulted = 0;
    guard_active = 1;
    __asm__ volatile("dsb sy" ::: "memory");
}

int exc_guard_end(void)
{
    guard_active = 0;
    return guard_faulted;
}

/* Defined in kmain.c: nonzero once the HDMI terminal can be written to. */
extern int console_terminal_ready;

/* Defined in loader.c: the last loader marker that passed cleanly. Debug aid
   for tracking down an SError, see sync_aborts() there. */
extern volatile int loader_dbg_stage;

int exception_handler(exc_frame_t *f)
{
    /* Vector 8 is a synchronous exception taken from EL0, i.e. from an app.
       An SVC is a system call; anything else is the app misbehaving (touching
       memory it does not own, a bad instruction), and it is ended and the
       shell carries on. That is the isolation: the kernel and every other
       task are out of its reach, and it cannot take them down with it. */
    if (f->index == 8)
    {
        uint32_t ec = (uint32_t)(f->esr >> 26) & 0x3F;
        if (ec == 0x15)
        {
            f->x[0] = (uint64_t)usys_dispatch(f->x[8], f->x[0], f->x[1], f->x[2], f->x[3],
                                              f->x[4], f->x[5]);
            return 0;
        }
        char msg[160];
        int n = put_text(msg, 0, "\napp crashed: ");
        n = put_text(msg, n, class_name(ec));
        n = put_text(msg, n, ", address ");
        n = put_hex(msg, n, f->far);
        n = put_text(msg, n, ", pc ");
        n = put_hex(msg, n, f->elr);
        n = put_text(msg, n, "\n");
        msg[n] = '\0';
        if (console_terminal_ready)
        {
            terminal_puts(msg, TERMINAL_LIGHT_RED);
        }
        else if (uart_ready())
        {
            uart_puts(msg);
        }
        sched_kill_app(139);
    }

    /* ESR_EL1 exception class 0x25 is a data abort without a change of EL. */
    if (guard_active && ((f->esr >> 26) & 0x3F) == 0x25)
    {
        guard_faulted = 1;
        f->elr += 4;          /* skip the single load or store that faulted */
        return 0;
    }

    /* A fault while reporting a fault (say the terminal itself is what
       crashed) must not recurse forever. */
    if (in_handler == 0)
    {
        /* Works before the UART or terminal exist: a solid red bar on the
           bottom bar row means "the kernel took an exception". */
        dbgfb_bar(8, 0xFF0000);
    }
    if (in_handler++ == 0 && uart_ready())
    {
        uint32_t ec = (uint32_t)(f->esr >> 26) & 0x3F;
        uart_puts("\n*** EXCEPTION: ");
        uart_puts(vector_names[f->index & 15]);
        uart_puts("\n  class ");
        uart_puthex(ec);
        uart_puts(" (");
        uart_puts(class_name(ec));
        uart_puts(")\n  ESR  ");  uart_puthex(f->esr);
        uart_puts("\n  ELR  ");   uart_puthex(f->elr);
        uart_puts("\n  FAR  ");   uart_puthex(f->far);
        uart_puts("\n  SPSR ");   uart_puthex(f->spsr);
        uart_puts("\n  SP   ");   uart_puthex(f->sp);
        uart_puts("\n  stage ");
        uart_putdec((uint64_t)dbg_stage);
        uart_puts("\n  loader stage ");
        uart_putdec((uint64_t)loader_dbg_stage);
        uart_puts("\n");
        for (int i = 0; i < 31; i++)
        {
            uart_puts(i < 10 ? "  x" : " x");
            uart_putdec((uint64_t)i);
            uart_puts(" ");
            uart_puthex(f->x[i]);
            uart_puts((i % 2) ? "\n" : "   ");
        }
        uart_puts("\n");

        if (console_terminal_ready)
        {
            terminal_puts("\n*** EXCEPTION: ", TERMINAL_LIGHT_RED);
            terminal_puts(vector_names[f->index & 15], TERMINAL_LIGHT_RED);
            char rb[160];
            int rn = put_text(rb, 0, "\nESR ");
            rn = put_hex(rb, rn, f->esr);
            rn = put_text(rb, rn, "\nELR ");
            rn = put_hex(rb, rn, f->elr);
            rn = put_text(rb, rn, "\nFAR ");
            rn = put_hex(rb, rn, f->far);
            rn = put_text(rb, rn, "\nSTAGE ");
            rn = put_dec(rb, rn, (uint64_t)dbg_stage);
            rn = put_text(rb, rn, "\n");
            rb[rn] = '\0';
            terminal_puts(rb, TERMINAL_LIGHT_RED);
            terminal_render();
        }
    }
    return 1;
}