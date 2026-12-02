# Copyright (C) 2026 David S
# SPDX-License-Identifier: GPL-3.0-only
#
# x86_64 interrupt entry points, syscall gate, task switching and the ring3
# entry stubs. The 32-bit equivalent is shell/arch/x86/isr_wrappers.S.
#
# Stack alignment: in 64-bit mode the CPU aligns RSP to 16 bytes before
# pushing an interrupt frame (5 qwords, plus an error code for some
# vectors). Every stub below adds up to a multiple of 16 bytes on top of
# that (15 saved registers = 120 bytes, +8 for the fake/real error code,
# +8 for the vector number where there is one), so RSP is already 16-byte
# aligned at each `call` and no fix-up is needed.

.code64

.macro PUSH_REGS
    pushq %rax
    pushq %rbx
    pushq %rcx
    pushq %rdx
    pushq %rsi
    pushq %rdi
    pushq %rbp
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
.endm

.macro POP_REGS
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rbp
    popq %rdi
    popq %rsi
    popq %rdx
    popq %rcx
    popq %rbx
    popq %rax
.endm

.section .text

# ---------------------------------------------------------------------
# Unclaimed vectors: acknowledge on both PICs and return.
# ---------------------------------------------------------------------
.global isr_default
.type isr_default, @function
isr_default:
    pushq %rax
    movb $0x20, %al
    outb %al, $0xA0
    outb %al, $0x20
    popq %rax
    iretq

# ---------------------------------------------------------------------
# CPU exceptions 0-31. Vectors where the CPU pushes an error code:
# 8, 10-14, 17, 21, 29, 30. Others get a fake 0 so exception_common always
# sees the same frame (see struct isr_frame in isr.h).
# ---------------------------------------------------------------------
.macro EXC_NOERR n
exc_stub_\n:
    pushq $0
    pushq $\n
    jmp exception_common
.endm

.macro EXC_ERR n
exc_stub_\n:
    pushq $\n
    jmp exception_common
.endm

EXC_NOERR 0
EXC_NOERR 1
EXC_NOERR 2
EXC_NOERR 3
EXC_NOERR 4
EXC_NOERR 5
EXC_NOERR 6
EXC_NOERR 7
EXC_ERR   8
EXC_NOERR 9
EXC_ERR   10
EXC_ERR   11
EXC_ERR   12
EXC_ERR   13
EXC_ERR   14
EXC_NOERR 15
EXC_NOERR 16
EXC_ERR   17
EXC_NOERR 18
EXC_NOERR 19
EXC_NOERR 20
EXC_ERR   21
EXC_NOERR 22
EXC_NOERR 23
EXC_NOERR 24
EXC_NOERR 25
EXC_NOERR 26
EXC_NOERR 27
EXC_NOERR 28
EXC_ERR   29
EXC_ERR   30
EXC_NOERR 31

exception_common:
    PUSH_REGS
    cld
    movq %rsp, %rdi
    call exception_handler
    POP_REGS
    addq $16, %rsp          # vector + error code
    iretq

.section .rodata
.align 8
.global exception_stubs
exception_stubs:
    .quad exc_stub_0,  exc_stub_1,  exc_stub_2,  exc_stub_3
    .quad exc_stub_4,  exc_stub_5,  exc_stub_6,  exc_stub_7
    .quad exc_stub_8,  exc_stub_9,  exc_stub_10, exc_stub_11
    .quad exc_stub_12, exc_stub_13, exc_stub_14, exc_stub_15
    .quad exc_stub_16, exc_stub_17, exc_stub_18, exc_stub_19
    .quad exc_stub_20, exc_stub_21, exc_stub_22, exc_stub_23
    .quad exc_stub_24, exc_stub_25, exc_stub_26, exc_stub_27
    .quad exc_stub_28, exc_stub_29, exc_stub_30, exc_stub_31

.section .text

# #DF runs on IST1 (a dedicated stack). After the CPU's alignment and its
# six pushed qwords RSP is 16-byte aligned, as `call` requires.
.global isr_df_stub
.type isr_df_stub, @function
isr_df_stub:
    cli
    cld
    call df_fault_handler
1:  hlt
    jmp 1b

# ---------------------------------------------------------------------
# int 0x80. Register convention (unchanged from the 32-bit ABI, applied to
# the low halves of the 64-bit registers): rax = syscall number, rbx, rcx,
# rdx, rsi, rdi = arguments 1-5. The result comes back in rax. Every other
# register is preserved: the trampolines declare no clobbers beyond rax.
# ---------------------------------------------------------------------
.global syscall_isr
.type syscall_isr, @function
syscall_isr:
    PUSH_REGS
    cld
    # Saved layout from RSP: r15 0, r14 8, r13 16, r12 24, r11 32, r10 40,
    # r9 48, r8 56, rbp 64, rdi 72, rsi 80, rdx 88, rcx 96, rbx 104, rax 112
    movq 112(%rsp), %rdi    # syscall number
    movq 104(%rsp), %rsi    # a1 = rbx
    movq  96(%rsp), %rdx    # a2 = rcx
    movq  88(%rsp), %rcx    # a3 = rdx
    movq  80(%rsp), %r8     # a4 = rsi
    movq  72(%rsp), %r9     # a5 = rdi
    call syscall_dispatch
    movq %rax, 112(%rsp)    # result replaces the caller's rax
    POP_REGS
    iretq

# ---------------------------------------------------------------------
# Hardware IRQs
# ---------------------------------------------------------------------
.global keyboard_isr
.type keyboard_isr, @function
keyboard_isr:
    PUSH_REGS
    cld
    call keyboard_handler
    movb $0x20, %al
    outb %al, $0x20
    POP_REGS
    iretq

.global mouse_isr
.type mouse_isr, @function
mouse_isr:
    PUSH_REGS
    cld
    call mouse_handler
    movb $0x20, %al
    outb %al, $0xA0
    outb %al, $0x20
    POP_REGS
    iretq

.global rtl8139_isr
.type rtl8139_isr, @function
rtl8139_isr:
    PUSH_REGS
    cld
    call rtl8139_irq_handler
    POP_REGS
    iretq

# EOI first, then the handler: pit_handler can call task_tick(), which
# switches to another task, and the PIC must already be able to deliver the
# next tick by then (same ordering as the 32-bit pit_isr).
.global pit_isr
.type pit_isr, @function
pit_isr:
    PUSH_REGS
    cld
    movb $0x20, %al
    outb %al, $0x20
    call pit_handler
    POP_REGS
    iretq

# ---------------------------------------------------------------------
# Context switch: void task_switch_asm(uintptr_t *old_sp, uintptr_t new_sp)
# Saves the callee-saved registers and flags on the old stack, stores the
# resulting RSP through old_sp, then restores the same set from new_sp.
# A brand-new task's stack is fabricated to look exactly like this (see
# task.c), so the final `ret` lands in its trampoline.
# ---------------------------------------------------------------------
.global task_switch_asm
.type task_switch_asm, @function
task_switch_asm:
    pushq %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    pushfq
    movq %rsp, (%rdi)
    movq %rsi, %rsp
    popfq
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbx
    popq %rbp
    ret

# First run of a kernel task. Stack on arrival: [entry][arg]
.global task_trampoline
.type task_trampoline, @function
task_trampoline:
    movq (%rsp), %rax       # entry
    movq 8(%rsp), %rdi      # arg
    andq $-16, %rsp         # SysV: RSP 16-byte aligned at the call
    sti
    call *%rax
    call task_exit
1:  hlt
    jmp 1b

# First run of a ring3 task. Stack on arrival: [entry][user_stack_top]
.global ring3_entry_trampoline
.type ring3_entry_trampoline, @function
ring3_entry_trampoline:
    movq (%rsp), %rax       # entry
    movq 8(%rsp), %rcx      # user stack top
    pushq $0x23             # SS  = GDT_USER_DATA_SEL
    pushq %rcx              # RSP
    pushq $0x202            # RFLAGS: IF set
    pushq $0x1B             # CS  = GDT_USER_CODE_SEL
    pushq %rax              # RIP
    iretq

# First run of a spawned ring3 child. Stack: [entry][arg][user_stack_top]
.global ring3_entry_arg_trampoline
.type ring3_entry_arg_trampoline, @function
ring3_entry_arg_trampoline:
    movq 0(%rsp), %rax      # entry
    movq 8(%rsp), %rbx      # arg
    movq 16(%rsp), %rsi     # user stack top
    pushq $0x23
    pushq %rsi
    pushq $0x202
    pushq $0x1B
    pushq $user_task_arg_crt0
    iretq

# First run of an app. Stack: [app_main][argc][argv][api][user_stack_top]
.global app_entry_trampoline
.type app_entry_trampoline, @function
app_entry_trampoline:
    movq 0(%rsp), %rax      # app_main
    movq 8(%rsp), %rbx      # argc
    movq 16(%rsp), %rcx     # argv
    movq 24(%rsp), %rdx     # api
    movq 32(%rsp), %rsi     # user stack top
    pushq $0x23
    pushq %rsi
    pushq $0x202
    pushq $0x1B
    pushq $user_app_crt0
    iretq

# ---------------------------------------------------------------------
# Ring3 landing pads. These must be user-accessible, so they live in
# .usertramp (the page the kernel marks PAGE_USER at boot).
# ---------------------------------------------------------------------
.section .usertramp

.global user_task_arg_crt0
.type user_task_arg_crt0, @function
user_task_arg_crt0:
    movq %rbx, %rdi         # arg
    call *%rax              # entry(arg); RSP is the 16-aligned stack top
    movl $6, %eax           # SYS_EXIT_TASK
    int $0x80
1:  hlt
    jmp 1b

.global user_app_crt0
.type user_app_crt0, @function
user_app_crt0:
    movl %ebx, %edi         # argc
    movq %rcx, %rsi         # argv
                            # rdx already holds api
    call *%rax              # app_main(argc, argv, api)
    movl $6, %eax           # SYS_EXIT_TASK
    int $0x80
1:  hlt
    jmp 1b

.section .text