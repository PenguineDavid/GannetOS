/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Entry point of the aarch64 kernel (Raspberry Pi 3/4/400).

   The Pi firmware loads kernel8.img at 0x80000 and starts every core there,
   or on a Pi 4 parks cores 1 to 3 and starts only core 0. x0 holds the
   address of the device tree blob. The kernel is entered in EL2 (the
   hypervisor level) on real hardware, in EL3 under QEMU's raspi machines,
   and may be entered in EL1 elsewhere. GannetOS runs at EL1, leaving EL0
   free for user programs later, so this file drops down to EL1. */

.section ".text.boot"
.global _start
_start:
    /* Only core 0 boots. The rest sleep forever for now. */
    mrs     x1, mpidr_el1
    and     x1, x1, #3
    cbnz    x1, park

    mov     x19, x0                 /* dtb pointer, kept across everything below */

    mrs     x0, CurrentEL
    lsr     x0, x0, #2
    cmp     x0, #3
    b.eq    drop_to_el2
    cmp     x0, #2
    b.eq    drop_to_el1
    cmp     x0, #1
    b.eq    at_el1
park:
    wfe
    b       park

/* Only QEMU's raspi machines start in EL3. On real hardware the firmware's
   stub has already dropped to EL2, so this path never runs there. */
drop_to_el2:
    mov     x0, #((1 << 10) | (1 << 8) | (1 << 0))  /* SCR_EL3: lower ELs AArch64, HVC on, non-secure */
    msr     scr_el3, x0
    msr     cptr_el3, xzr                           /* do not trap FP/SIMD */
    ldr     x0, =0x30c50830                         /* SCTLR_EL2: reset value, MMU off */
    msr     sctlr_el2, x0
    mov     x0, #0x3c9                              /* SPSR_EL3: EL2h, D A I F masked */
    msr     spsr_el3, x0
    adr     x0, drop_to_el1
    msr     elr_el3, x0
    eret

drop_to_el1:
    mov     x0, #(1 << 31)          /* HCR_EL2.RW: EL1 is AArch64 */
    msr     hcr_el2, x0
    mrs     x0, midr_el1            /* EL1 reads the real ID registers */
    msr     vpidr_el2, x0
    mrs     x0, mpidr_el1
    msr     vmpidr_el2, x0
    mov     x0, #0x33ff             /* CPTR_EL2: do not trap FP/SIMD */
    msr     cptr_el2, x0
    mov     x0, #3                  /* CNTHCTL_EL2: EL1 may use the timers */
    msr     cnthctl_el2, x0
    msr     cntvoff_el2, xzr
    ldr     x0, =0x30d00800         /* SCTLR_EL1: reset value, MMU and caches off */
    msr     sctlr_el1, x0
    mov     x0, #0x3c5              /* SPSR_EL2: EL1h, D A I F masked */
    msr     spsr_el2, x0
    adr     x0, at_el1
    msr     elr_el2, x0
    eret

at_el1:
    ldr     x0, =__stack_top
    mov     sp, x0

    mov     x0, #(3 << 20)          /* CPACR_EL1.FPEN: FP/SIMD allowed at EL1, EL0 */
    msr     cpacr_el1, x0

    ldr     x0, =vectors
    msr     vbar_el1, x0
    isb

    /* Unmask SError (PSTATE.A) at EL1. The drop above leaves D A I F all
       masked, and nothing else ever clears A, so an asynchronous external
       abort caused by an earlier device access (PCIe, xHCI) stays pending
       and is only delivered at the first eret to EL0, where it is
       misreported as coming from the app. With A clear here it is taken
       at EL1 (vector 7) close to the access that caused it. IRQ and FIQ
       stay masked: only bit 2 of daifclr's immediate is set. This needs
       the vector table installed first, which is why it follows vbar_el1. */
    msr     daifclr, #4
    isb

    ldr     x0, =__bss_start        /* zero .bss, both ends are 16-byte aligned */
    ldr     x1, =__bss_end
1:  cmp     x0, x1
    b.hs    2f
    stp     xzr, xzr, [x0], #16
    b       1b
2:
    ldr     x0, =boot_dtb_ptr       /* after the clear, or it would be wiped */
    str     x19, [x0]

    bl      kmain
halt:
    wfe
    b       halt