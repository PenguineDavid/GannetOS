/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* x86_64 kernel image layout. Same shape as ../x86/linker.ld (flat binary loaded
   by boot.asm at 0x8000, user-accessible trampoline page, .bss from 1 MiB,
   fixed app staging buffer at 2 MiB), see that file for the long-form
   rationale behind each region. */

OUTPUT_FORMAT(elf64-x86-64)
ENTRY(kernel_main)

SECTIONS
{
    . = 0x8000;

    .text : {
        /* kernel_main must be the very first bytes: boot.asm calls the
           raw load address. */
        *(.text.kentry)
        *(.text*)
    }

    .rodata : ALIGN(16) {
        *(.rodata*)
    }

    .data : ALIGN(16) {
        *(.data*)
    }

    . = ALIGN(0x1000);
    .usertramp : {
        __usertramp_start = .;
        *(.usertramp)
        *(.usertramp.data)
        __usertramp_end = .;
    }

    . = MAX(., 0x100000);
    .bss : ALIGN(16) {
        __bss_start = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(16);
        __bss_end = .;
    }

    /DISCARD/ : {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
    }

    /* boot.asm leaves the boot stack growing down from 0x1F0000, so .bss
       must stop well short of it (64 KiB of stack margin). */
    ASSERT(__bss_end <= 0x1E0000, "kernel .bss runs into the boot stack")
    ASSERT(__usertramp_end <= 0x8000 + 511 * 512,
           "kernel.bin exceeds the 511-sector boot budget (boot.asm / fs.h)")

    . = 0x200000;
    .appbuf : {
        __appbuf_start = .;
        *(.appbuf)
        __appbuf_end = .;
    }

    . = 0x210000;
    .appstack : {
        __appstack_start = .;
        *(.appstack)
        . = . + 0x4000; /* APP_STACK_SIZE - keep in sync with loader.c */
        __appstack_end = .;
    }
}

