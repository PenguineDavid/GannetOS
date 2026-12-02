/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "kernel/arch/aarch64/board.h"
#include "kernel/arch/aarch64/uart.h"
#include "kernel/arch/aarch64/mbox.h"
#include "kernel/arch/aarch64/mmu.h"
#include "kernel/arch/aarch64/dbgfb.h"
#include "kernel/arch/aarch64/keyboard_poll.h"
#include "kernel/arch/aarch64/pcie.h"
#include "kernel/arch/aarch64/usb.h"
#include "kernel/arch/aarch64/dbg_stage.h"
#include "kernel/drivers/keyboard/keyboard.h"
#include "kernel/drivers/pit/pit.h"
#include "filesys/fs.h"
#include "shell/shell.h"
#include "kernel/ui/fb.h"
#include "kernel/ui/terminal.h"
#include "arch/info.h"
#include <stdint.h>

/* Set by boot.S: the pointer the firmware passed in x0, a flattened device
   tree describing the board. Unused until the memory map and peripherals are
   read from it instead of hardcoded. */
uint64_t boot_dtb_ptr;

#ifndef DISPLAY_WIDTH
#define DISPLAY_WIDTH  1024u
#define DISPLAY_HEIGHT 768u
#endif

/* Nonzero once the terminal can be written to. exceptions.c reads it. */
int console_terminal_ready;

static int have_display_for_say;

/* Progress messages from the USB bring-up: onto the terminal (and serial
   through the mirror), and redrawn at once, since the main loop that
   normally does that has not started. */
static void say(const char *message)
{
    terminal_puts(message, TERMINAL_WHITE);
    terminal_putchar('\n', TERMINAL_WHITE);
    if (have_display_for_say)
    {
        terminal_update();
    }
}

/* The directory tree the shell expects (PATH is /bin:/usr/bin). /bin comes
   from the image the apps were written into; the rest are created here if
   missing, so a fresh or older image still ends up with the full layout. */
static void make_standard_dirs(void)
{
    static const char *const dirs[] = {"/bin", "/usr", "/usr/bin", "/etc", "/home", "/tmp"};
    for (unsigned i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++)
    {
        if (!fs_isdir(dirs[i]))
        {
            (void)fs_mkdir(dirs[i]);
        }
    }
}

static unsigned current_el(void)
{
    uint64_t el;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(el));
    return (unsigned)(el >> 2) & 3;
}

void kmain(void)
{
    /* Order matters when there is no serial cable to read: get the display
       first and mark each stage on screen, so a hang is visible as "the bars
       stop here". Bar 0 red: framebuffer allocated. Bar 1 yellow: MMU and
       caches on. Bar 2 green: UART initialised. All of them vanish when the
       terminal starts. */
    const char *note = 0;
    mbox_fb_result_t fb;
    int have_fb = (mbox_framebuffer(DISPLAY_WIDTH, DISPLAY_HEIGHT, &fb) == 0);
    if (!have_fb)
    {
        note = "no framebuffer (no HDMI display?), serial only";
    }
    else if (fb.pitch != fb.width * 4)
    {
        /* fb.c copies whole rows linearly, so it needs rows to be exactly
           width * 4 bytes. */
        note = "framebuffer pitch is padded; not supported yet, serial only";
        have_fb = 0;
    }
    if (have_fb)
    {
        dbgfb_init(fb.base, fb.pitch, fb.width, fb.height);
        dbgfb_bar(0, 0xFF0000);
    }

    if (mmu_enable(have_fb ? fb.base : 0, have_fb ? fb.size : 0) != 0)
    {
        note = "framebuffer outside the first GiB, cannot map it; serial only";
        have_fb = 0;
        dbgfb_disable();
        (void)mmu_enable(0, 0);
    }
    dbgfb_bar(1, 0xFFFF00);

    uart_init();
    dbgfb_bar(2, 0x00FF00);

    uart_puts("\n\nGannetOS " ARCH_GV " " ARCH_NAME " AV " ARCH_VERSION " (" BOARD_NAME ")\n");
    uart_puts("EL");  uart_putdec(current_el());
    uart_puts(", dtb "); uart_puthex(boot_dtb_ptr);
    uart_puts("\n");
    if (note)
    {
        uart_puts(note);
        uart_puts("\n");
    }
    if (have_fb)
    {
        uart_puts("framebuffer ");   uart_putdec(fb.width);
        uart_puts("x");              uart_putdec(fb.height);
        uart_puts("x");              uart_putdec(fb.depth);
        uart_puts(" pitch ");        uart_putdec(fb.pitch);
        uart_puts(" at ");           uart_puthex(fb.base);
        uart_puts("\n");
    }
    uart_puts("MMU and caches on\n");

    /* The terminal is 640x640 pixels; on a smaller display it would draw
       past the bottom, so leave the boot bars up and run serial only. */
    int have_display = have_fb && fb.width >= 640 && fb.height >= 640;
    if (have_fb && !have_display)
    {
        uart_puts("display too small for the terminal, serial only\n");
    }
    if (have_display)
    {
        fb_info_t info;
        info.phys_base = fb.base;
        info.width = fb.width;
        info.height = fb.height;
        info.bpp = fb.depth;
        info.pitch = fb.pitch;
        info.red_mask_size = 8;   info.red_field_pos = 16;     /* BGR order: 0xAARRGGBB */
        info.green_mask_size = 8; info.green_field_pos = 8;
        info.blue_mask_size = 8;  info.blue_field_pos = 0;
        dbgfb_disable();
        fb_init_with_info(&info);
    }

    /* The terminal and shell work with or without a display: with none, all
       output reaches the serial port through the mirror. */
    terminal_init();
    terminal_mirror = serial_console_mirror;
    console_terminal_ready = 1;
    DBG_STAGE(1);

    pit_init(100);
    DBG_STAGE(2);
    keyboard_init();
    DBG_STAGE(3);
    fs_init();
    DBG_STAGE(4);
    make_standard_dirs();
    DBG_STAGE(5);

    have_display_for_say = have_display;
    uint64_t xhci = pcie_usb_bringup(say);
    DBG_STAGE(30);                  /* PCIe bring-up returned */
    if (xhci)
    {
        (void)usb_init(xhci, say);
        DBG_STAGE(31);              /* USB init returned */
    }

    shell_init();

    for (;;)
    {
        keyboard_poll();
        if (shell_has_pending_command())
        {
            shell_run_pending_command();
        }
        if (have_display)
        {
            terminal_update();
        }
    }
}