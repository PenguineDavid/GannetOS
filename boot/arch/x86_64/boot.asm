; Copyright (C) 2026 David S
; SPDX-License-Identifier: GPL-3.0-only

; boot/arch/x86_64/boot.asm - BIOS boot sector for the x86_64 target.
;
; Same job as ../x86/boot.asm (load the kernel, set a VBE linear framebuffer and
; publish its description at VBE_INFO_ADDR), but instead of stopping in
; 32-bit protected mode it continues into long mode and calls the flat
; kernel image at KERNEL_OFFSET with a 64-bit identity map covering the
; first 4 GiB (enough for RAM, the kernel, and a PCI-assigned framebuffer).
[org 0x7c00]
[bits 16]

KERNEL_OFFSET   equ 0x8000
; Same budget and reasoning as ../x86/boot.asm: sectors 1..511 hold the kernel,
; sector 512 is FS_SUPER_SECTOR in filesys/fs.h.
SECTORS_TO_LOAD equ 511

VBE_INFO_ADDR   equ 0x5000
VBE_MODE_BUF    equ 0x7E00

; Bootstrap page tables. The kernel builds and switches to its own tables in
; paging_init(), so these only need to survive until then. 0x70000..0x75FFF
; sits above the kernel image (ends by 0x47E00) and below the BIOS area.
PML4_ADDR       equ 0x70000
PDPT_ADDR       equ 0x71000
PD_ADDR         equ 0x72000          ; four consecutive 4 KiB page directories

BOOT_STACK_TOP  equ 0x1F0000         ; same address ../x86/boot.asm uses

start:
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov sp, 0x0600
    mov ss, ax
    mov [BOOT_DRIVE], dl

    mov dl, [BOOT_DRIVE]
    call disk_load

    ; ---- VBE: 1024x768x32 linear framebuffer (identical to ../x86/boot.asm) ----
    mov ax, 0x4F01
    mov cx, 0x4118
    mov di, VBE_MODE_BUF
    int 0x10
    cmp ax, 0x004F
    jne vbe_error

    mov ax, 0x4F02
    mov bx, 0x4118
    int 0x10
    cmp ax, 0x004F
    jne vbe_error

    ; Publish the mode description at VBE_INFO_ADDR in the layout fb.c
    ; expects: 11 dwords, each a zero-extended copy of one ModeInfoBlock
    ; field. vbe_table lists (offset, size-in-bytes) per field.
    mov di, VBE_INFO_ADDR
    mov cx, 11
    xor eax, eax
    rep stosd
    mov bx, vbe_table
    mov dx, VBE_INFO_ADDR
.vbe_field:
    mov di, dx
    movzx si, byte [bx]
    add si, VBE_MODE_BUF
    movzx cx, byte [bx + 1]
    rep movsb
    add dx, 4
    add bx, 2
    cmp bx, vbe_table_end
    jb .vbe_field
    jmp vbe_done

vbe_error:
    cli
    hlt
    jmp $

vbe_done:
    in al, 0x92                     ; fast A20
    or al, 2
    out 0x92, al

    cli
    lgdt [gdt_descriptor]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    jmp CODE32_SEG:init_pm

; ------------------------------------------------------------------
; disk_load: LBA read using INT 13h AH=42h, 64 sectors per call
; ------------------------------------------------------------------
disk_load:
    pusha
    xor edi, edi

.read_loop:
    mov eax, SECTORS_TO_LOAD
    sub eax, edi
    je  .done
    cmp eax, 64
    jbe .chunk_size_ok
    mov eax, 64
.chunk_size_ok:
    mov [dap_count], ax

    mov eax, edi
    inc eax
    mov [dap_lba], eax
    mov dword [dap_lba + 4], 0

    mov eax, edi
    shl eax, 9
    add eax, KERNEL_OFFSET
    shr eax, 4
    mov [dap_seg], ax
    mov word [dap_off], 0

    mov dl, [BOOT_DRIVE]
    mov si, dap
    mov ah, 0x42
    int 0x13
    jc  disk_error

    movzx eax, word [dap_count]
    add edi, eax
    jmp .read_loop

.done:
    popa
    ret

disk_error:
    jmp $

dap:
    db 0x10
    db 0
dap_count: dw 0
dap_off:   dw 0
dap_seg:   dw 0
dap_lba:   dq 0

; ------------------------------------------------------------------
; Protected mode: build the identity map and switch to long mode
; ------------------------------------------------------------------
[bits 32]
init_pm:
    mov ax, DATA_SEG
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov esp, BOOT_STACK_TOP

    ; zero PML4, PDPT and the four PDs (6 pages = 1536 dwords)
    mov edi, PML4_ADDR
    xor eax, eax
    mov ecx, 6 * 1024
    rep stosd

    mov dword [PML4_ADDR], PDPT_ADDR | 0x03
    mov edi, PDPT_ADDR
    mov eax, PD_ADDR | 0x03
    mov ecx, 4
.pdpt:
    mov [edi], eax
    add eax, 0x1000
    add edi, 8
    loop .pdpt

    ; 4 * 512 entries of 2 MiB pages: identity map of 0..4 GiB
    mov edi, PD_ADDR
    xor ebx, ebx
    mov ecx, 2048
.map_pages:
    mov eax, ebx
    or eax, 0x83                    ; present | writable | 2 MiB page
    mov [edi], eax
    mov dword [edi + 4], 0
    add ebx, 0x200000
    add edi, 8
    loop .map_pages

    mov eax, cr4
    or eax, (1 << 5) | (1 << 9) | (1 << 10)   ; PAE | OSFXSR | OSXMMEXCPT
    mov cr4, eax
    mov eax, PML4_ADDR
    mov cr3, eax

    mov ecx, 0xC0000080             ; EFER
    rdmsr
    or eax, 1 << 8                  ; LME
    wrmsr

    mov eax, cr0
    and eax, ~(1 << 2)              ; EM off
    or  eax, (1 << 1) | (1 << 31) | (1 << 16)  ; MP | PG | WP
    mov cr0, eax
    jmp CODE64_SEG:long_mode_entry

[bits 64]
long_mode_entry:
    mov ax, DATA_SEG
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov rsp, BOOT_STACK_TOP
    fninit                          ; MXCSR keeps its reset default (0x1F80)
    mov rax, KERNEL_OFFSET
    call rax
.halt:
    hlt
    jmp .halt

; ------------------------------------------------------------------
; GDT (boot only - gdt_init() installs the real one)
; ------------------------------------------------------------------
align 8
gdt_start:
    dq 0
gdt_code32:
    dw 0xffff, 0x0000
    db 0x00, 0x9a, 0xcf, 0x00
gdt_data:
    dw 0xffff, 0x0000
    db 0x00, 0x92, 0xcf, 0x00
gdt_code64:
    dw 0xffff, 0x0000
    db 0x00, 0x9a, 0xaf, 0x00
gdt_end:

gdt_descriptor:
    dw gdt_end - gdt_start - 1
    dd gdt_start

CODE32_SEG equ gdt_code32 - gdt_start
DATA_SEG   equ gdt_data - gdt_start
CODE64_SEG equ gdt_code64 - gdt_start

; (offset in ModeInfoBlock, size in bytes), in fb_info_t field order:
; physbase, width, height, bpp, pitch, then red/green/blue size and position.
; The colour fields start at 0x1F per the VBE 2.0 spec (see ../x86/boot.asm).
vbe_table:
    db 0x28, 4,  0x12, 2,  0x14, 2,  0x19, 1,  0x10, 2
    db 0x1F, 1,  0x20, 1,  0x21, 1,  0x22, 1,  0x23, 1,  0x24, 1
vbe_table_end:

BOOT_DRIVE db 0

times 510-($-$$) db 0
dw 0xaa55