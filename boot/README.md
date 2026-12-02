# `boot/`

How the machine gets from power-on to `kernel_main()`. Everything here is
per-architecture, in `boot/arch/<arch>/`:

| File | Purpose |
|---|---|
| `boot.asm` | The 512-byte BIOS boot sector (NASM, flat binary). |
| `linker.ld` | Layout of the kernel image the boot sector loads. |

The two files are one contract and must be changed together.

## `boot.asm`

- Loads sectors 1 to 511 of the disk (`SECTORS_TO_LOAD`) to `0x8000` with INT 13h
  extended reads, 64 sectors per call. Sector 512 is `FS_SUPER_SECTOR`
  (`filesys/fs.h`), so the kernel image must never grow past 511 sectors.
  `hosttest/test_boot_sector_budget.c` checks this for every architecture, and
  `make check32` / `make check64` print the current margin.
- Sets a 1024x768x32 VBE linear framebuffer and publishes its description as
  eleven dwords at `0x5000` (the layout `kernel/ui/fb.c` reads).
- Enables the A20 line and leaves the BIOS behind, then calls `0x8000`, which is
  `kernel_main` (it is the first thing in the image, see below).
- `x86`: switches to 32-bit protected mode with a flat GDT and jumps to the kernel.
- `x86_64`: also builds a bootstrap identity map of the first 4 GiB (2 MiB
  pages at `0x70000`), enables PAE and long mode, and calls the kernel in 64-bit
  mode. The kernel replaces these tables in `paging_init()`.

## `linker.ld`

- `kernel_main` must be the very first code: the boot sector calls the raw load
  address. It lives in the `.text.kentry` input section.
- `.usertramp` is page-aligned, user-accessible, and holds the syscall
  trampolines and ring3 landing pads (`kernel_main` marks it `PAGE_USER` at
  boot through the arch paging API).
- `.bss` starts at 1 MiB. `x86` asserts it ends by `0x200000` (the app
  buffer); `x86_64` asserts `0x1E0000`, leaving the boot stack that grows down
  from `0x1F0000` a 64 KiB margin, because its page tables are heavier.
- `.appbuf` (the app staging buffer) is fixed at `0x200000` and `.appstack` at
  `0x210000`, matching `APP_LOAD_ADDR` in the Makefile and the constants in
  `kernel/proc/loader.c`. `tools/check_link_regions.c` verifies these regions
  after every build.