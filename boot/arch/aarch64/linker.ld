/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Kernel image layout for the Raspberry Pi. The firmware loads kernel8.img
   at 0x80000 and jumps there, so _start (the .text.boot section) must come
   first. There is no BIOS and no boot sector: unlike x86 there is nothing
   here that must agree with a hardcoded constant elsewhere except the load
   address, which the firmware fixes. */

ENTRY(_start)

/* Code and read-only data in one segment (read, execute), everything
   writable in another, so the linker does not warn about, and nothing
   depends on, a single read-write-execute segment. */
PHDRS
{
    text PT_LOAD FLAGS(5);
    data PT_LOAD FLAGS(6);
}

SECTIONS
{
    . = 0x80000;
    __kernel_start = .;

    .text : {
        KEEP(*(.text.boot))
        *(.text .text.*)
    } :text

    .rodata : ALIGN(16) { *(.rodata .rodata.*) } :text
    .data   : ALIGN(4096) { *(.data .data.*) } :data

    .bss (NOLOAD) : ALIGN(4096) {
        __bss_start = .;
        *(.bss .bss.* COMMON)
        . = ALIGN(16);
        __bss_end = .;
    } :data

    /* 64 KiB boot stack, growing down from __stack_top. Past the end of the
       file image, so it costs nothing in kernel8.img. */
    . = ALIGN(4096);
    __stack_bottom = .;
    . += 0x10000;
    __stack_top = .;
    __kernel_end = .;

    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.ARM.attributes) }
}

/* kernel/ui/fb.c keeps its backbuffer at the fixed address 0x01000000. */
ASSERT(__kernel_end <= 0x01000000, "kernel image runs into the framebuffer backbuffer at 16 MiB")
