/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "kernel/arch/x86_64/isr.h"
#include "kernel/ui/terminal.h"
#include "kernel/proc/task.h"
#include "asm/dbg.h"

extern void terminal_update(void);

static const char *const exception_names[32] = {
    "divide error",           "debug",                  "NMI",
    "breakpoint",             "overflow",               "bound range exceeded",
    "invalid opcode",         "device not available",   "double fault",
    "coprocessor overrun",    "invalid TSS",            "segment not present",
    "stack-segment fault",    "general protection",     "page fault",
    "reserved",               "x87 floating point",     "alignment check",
    "machine check",          "SIMD floating point",    "virtualization",
    "control protection",     "reserved",               "reserved",
    "reserved",               "reserved",               "reserved",
    "reserved",               "hypervisor injection",   "VMM communication",
    "security exception",     "reserved",
};

static void put_hex64(uint64_t v)
{
    static const char hex[] = "0123456789ABCDEF";
    terminal_puts("0x", TERMINAL_WHITE);
    for (int i = 60; i >= 0; i -= 4)
    {
        terminal_putchar(hex[(v >> i) & 0xF], TERMINAL_WHITE);
    }
}

void exception_handler(struct isr_frame *f)
{
    if (f->vector == 14)
    {
        page_fault_handler(f);
        return;
    }

    int from_ring3 = (f->cs & 3) == 3;
    const char *name = f->vector < 32 ? exception_names[f->vector] : "unknown";

    dbg_str("EXCEPTION ");
    dbg_str(name);
    dbg_line(" vec=", (uint32_t)f->vector);
    dbg_line("  rip(lo)=", (uint32_t)f->rip);
    dbg_line("  err=", (uint32_t)f->error_code);

    terminal_puts(from_ring3 ? "\n*** ring3 task killed: " : "\n*** KERNEL EXCEPTION: ",
                  TERMINAL_LIGHT_RED);
    terminal_puts(name, TERMINAL_LIGHT_RED);
    terminal_puts("\nvector ", TERMINAL_WHITE);
    put_hex64(f->vector);
    terminal_puts("  error ", TERMINAL_WHITE);
    put_hex64(f->error_code);
    terminal_puts("\nRIP ", TERMINAL_WHITE);
    put_hex64(f->rip);
    terminal_puts("  CS ", TERMINAL_WHITE);
    put_hex64(f->cs);
    terminal_puts("\nRSP ", TERMINAL_WHITE);
    put_hex64(f->rsp);
    terminal_puts("  RFLAGS ", TERMINAL_WHITE);
    put_hex64(f->rflags);
    terminal_puts("\nRAX ", TERMINAL_WHITE);
    put_hex64(f->rax);
    terminal_puts("  RBX ", TERMINAL_WHITE);
    put_hex64(f->rbx);
    terminal_puts("\nRCX ", TERMINAL_WHITE);
    put_hex64(f->rcx);
    terminal_puts("  RDX ", TERMINAL_WHITE);
    put_hex64(f->rdx);
    terminal_puts(" ***\n", TERMINAL_LIGHT_RED);
    terminal_update();

    if (from_ring3)
    {
        task_exit();
    }

    for (;;)
    {
        asm volatile("cli; hlt");
    }
}