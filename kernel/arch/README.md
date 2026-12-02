# `kernel/arch/`

The CPU-level code of each architecture: descriptor tables, paging, exception
handling, and the small headers shared code uses to reach them.

GannetOS has no default or "main" architecture. `x86` (32-bit protected mode)
and `x86_64` (long mode) are siblings, built from the same shared sources, and
every artifact is named per architecture (`build/x86/`, `build/x86_64/`,
`os-x86.img`, `os-x86_64.img`).

## Where architecture-specific files live

Architecture-specific code is kept next to whoever **owns** it, each owner
using the same `arch/<arch>/` sub-folder convention:

```
kernel/arch/<arch>/   CPU setup and the headers shared code includes
    gdt.c idt.c paging.c            segmentation, interrupt table, page tables
    exceptions.c isr.h              (x86_64 only: CPU exception reporting)
    console.c console.h keyboard.h  (x86_64 only)
    include/
        arch/   gdt.h idt.h paging.h   the interface shared code is allowed to use
                context.h              ARCH_SWITCH_SAVED_REGS (see task.c)
                cpuid.h                arch_cpu_has_cpuid()
                info.h                 ARCH_NAME, ARCH_TITLE, ARCH_GV, ARCH_VERSION (the AV), shown by `ver`
        asm/    io.h dbg.h             port I/O, debug-console tracing

shell/arch/<arch>/    the ring0/ring3 boundary
    isr_wrappers.S      interrupt and exception entry points, syscall gate,
                        task switch, ring3 entry (see shell/README.md)

boot/arch/<arch>/     how the machine gets from power-on to kernel_main
    boot.asm            BIOS boot sector: loads the kernel, sets up VBE, enters it
    linker.ld           kernel image layout (load address, .usertramp, .bss,
                        app regions); must agree with boot.asm (see boot/README.md)
```

Everything else (`kernel/proc`, `kernel/mem`, `kernel/drivers`, `filesys`,
`apps`, ...) is shared by both architectures.

## How shared code reaches an architecture

Shared code never names an architecture. It includes `"arch/gdt.h"`,
`"arch/paging.h"`, `"asm/io.h"` and so on, and the Makefile puts exactly one
`-I kernel/arch/<arch>/include` on the compiler's include path for that
architecture's build. No `#if defined(__x86_64__)` belongs in shared code: if
shared code needs something that differs, add it to the `arch/` interface
above and implement it once per architecture.

## Adding a new architecture

1. Create `kernel/arch/<newarch>/`, `shell/arch/<newarch>/` and
   `boot/arch/<newarch>/` with the same files as above.
2. In the Makefile, add the name to `ARCHES` and define its per-architecture
   variables next to the existing ones (`<arch>_SHORT`, `<arch>_LDM`,
   `<arch>_KLDFLAGS`, `<arch>_KERNEL_ARCHFLAGS`, `<arch>_APP_ARCHFLAGS`).
   The build, image, inject, run and clean targets are generated from the one
   `ARCH_TARGETS` template, which finds each architecture's sources in all
   three owner folders.
3. Nothing in shared code should need to change.

## aarch64 is the exception so far

`aarch64` (Raspberry Pi) lives in the same three `arch/aarch64/` folders but
is not yet built from the Makefile's `ARCH_TARGETS` template, and step 3 above
does not hold for it yet. It compiles every `kernel/arch/aarch64/*.c` file plus
an explicit short list of shared files (`kernel/ui/fb.c`, `kernel/ui/terminal.c`,
`kernel/lib/string.c`, `kernel/proc/pipe.c`, `filesys/fs.c` and
`shell/shell.c`), and uses its own `kmain.c` instead of `kernel/kernel.c`. The
task, syscall and loader layer (`kernel/proc/`) is not shared either: aarch64
has its own `sched.c`, `loader.c` and `app_api.c`, because it runs apps at EL0
with `svc` system calls rather than through the `int 0x80` gate.

The rest of the shared tree (PIC, PIT, PS/2, PCI, RTL8139, ATA, RTC) still
talks to PC hardware directly. Where shared code needs one of those headers,
aarch64 provides its own implementation of it (`timer.c` for `pit.h`,
`keyboard.c`, `rtc.c`, and `ramdisk.c` for `ata.h`); the remaining drivers need
an `arch`-level seam, or a per-board driver folder, before the list can grow.
Its MMIO primitives are `asm/mmio.h`, the counterpart of `asm/io.h`. See
`boot/arch/aarch64/README.md` for booting and `kernel/arch/aarch64/README.md`
for the kernel side.

## Versions: GV and AV

GannetOS has two kinds of version number, and both live in each architecture's
`info.h`, so each architecture states its own.

The **GV** (general version, `ARCH_GV`) is the OS feature set that
architecture has. Because an architecture can lack features the others already
have, the GV can differ between architectures: x86 and x86_64 are at 0.2.0,
aarch64 is at 0.0.1. A release such as 0.1.1 (the string fix update) is a GV.

The **AV** (architecture version, `ARCH_VERSION`) is the semantic version of
that architecture's own implementation and is separate from the GV. It starts
at 0.0.1 with the architecture's first release. When the GV's major or minor
digit goes up and the architecture adopts that feature set, the same digit of
its AV is incremented. The patch digit is independent and covers fixes confined
to that architecture. `ver` prints both.