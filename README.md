# GannetOS

GannetOS is an OS based on making a stable and customizable user experience and being very separate from things like linux and macOS but taking note of their mistakes.

The project is early-stage. It builds for **32-bit x86**, **x86_64** and **aarch64** (aka arm64) targets, they can all be run directly in QEMU though for the **aarch64** port there isn't full QEMU keyboard support as it is designed to be run on the Raspberry Pi 400.

## Build requirements

You need:

- GNU Make
- NASM (x86 and x86_64 boot sectors)
- QEMU (`qemu-system-i386` or `qemu-system-x86_64` for the x86 targets, `qemu-system-aarch64` for aarch64)
- A freestanding x86 cross-compiler and binutils toolchain (x86 and x86_64)
- An aarch64 cross-compiler and binutils toolchain (aarch64 only)
- A hosted C compiler for host tests

The x86 cross tools are expected to use the `x86_64-elf-` prefix by default:

```text
x86_64-elf-gcc
x86_64-elf-g++
x86_64-elf-ld
x86_64-elf-objcopy
```

The same toolchain builds both x86 targets: the 32-bit one with `-m32` and `elf_i386`, the 64-bit one with `-m64` and `elf_x86_64`. The optional Raspberry Pi (aarch64) target needs an aarch64 cross toolchain instead, `aarch64-linux-gnu-` by default; see [boot/arch/aarch64/README.md](boot/arch/aarch64/README.md).

The aarch64 tools are expected to use the `aarch64-linux-gnu-` prefix by default:

```text
aarch64-linux-gnu-gcc
aarch64-linux-gnu-ld
aarch64-linux-gnu-objcopy
```

On Arch Linux the `aarch64-linux-gnu-gcc` package provides these. A bare-metal toolchain works as well; select it with `make AARCH64_PREFIX=aarch64-elf- build-aarch64`. QEMU's `raspi4b` machine needs QEMU 9.0 or newer; on older QEMU use `BOARD=rpi3` (see below).

On Linux, install the packages available for your distribution and make sure these commands are on `PATH`. Cross-compiler package names vary by distribution, so building or installing an `x86_64-elf` toolchain may be necessary. You only need the toolchain for the targets you actually build: the aarch64 toolchain is not required for x86 builds, and the x86 toolchain is not required for aarch64.

## Building

Always name a target. A bare `make` builds nothing useful (its default goal only
creates `build/x86/`), because no architecture is the default.

GannetOS builds for three CPU targets: `x86` (32-bit protected mode),
`x86_64` (long mode) and `aarch64` (Raspberry Pi 4 and 400). The two x86
targets are generated from the same Makefile template and shared sources;
aarch64 is built by its own rules because it has no BIOS boot sector and no
disk image (the apps and filesystem are embedded in `kernel8.img` as a RAM
disk). Every target, build directory and output is named for its architecture.

| | x86 | x86_64 | aarch64 |
|---|---|---|---|
| clean rebuild + apps | `make flash32` | `make flash64` | `make flash-aarch64` |
| rebuild + apps | `make build32` | `make build64` | `make build-aarch64` |
| boot in QEMU | `make run32` | `make run64` | `make run-aarch64` |
| size checks | `make check32` | `make check64` | `make check-aarch64` |
| remove build output | `make clean32` | `make clean64` | `make clean-aarch64` |
| files for a real SD card | n/a | n/a | `make sdcard-aarch64` |
| build directory | `build/x86/` | `build/x86_64/` | `build/aarch64/` |
| output | `os-x86.img` | `os-x86_64.img` | `build/aarch64/kernel8.img` |

Notes:

- The x86 and x86_64 targets also exist spelled out (`make build-x86`, `make run-x86_64`, ...). aarch64 only has the spelled-out form.
- `make check32` and `make check64` run the kernel size and linker-region checks; `make check-aarch64` only prints the size of `kernel8.img`.
- `make build-all`, `make all` and `make flash` cover x86 and x86_64 only. Build aarch64 explicitly.
- `make run` refuses to guess an architecture; use one of the run targets above.
- `make clean` removes every build directory, aarch64 included. `make fullclean` also removes the x86 disk images.
- `make BOARD=rpi3 run-aarch64` builds for QEMU's older `raspi3b` machine into `build/aarch64-rpi3/`.
- `make hosttests` is separate from all of the above and builds and runs the host tests with your normal compiler.

```bash
make flash32 && make run32
make flash64 && make run64
make flash-aarch64 && make run-aarch64
make hosttests
```

Everything under `kernel/`, `shell/`, `filesys/`, `apps/` and `wm/` is shared
between the x86 targets. Everything specific to one architecture (boot sector,
linker script, interrupt stubs, descriptor tables, paging) lives in that
architecture's own `arch/<arch>/` folder inside whichever directory owns it
(`kernel/arch/`, `shell/arch/` or `boot/arch/`); see
[kernel/arch/README.md](kernel/arch/README.md) for the layout and the rule that
keeps shared code architecture-free. aarch64 shares only part of that tree; the
same document explains which part and why.

Inside the OS, run `tests` to execute the self-test suite on any target. The shell, every command, the environment variables, pipes, networking and per-architecture support are documented in [docs/USER_GUIDE.md](docs/USER_GUIDE.md).

### Versions

GannetOS uses two version numbers, and each architecture states both in its own
`kernel/arch/<arch>/include/arch/info.h`. The **GV** (general version) is the
feature set that architecture has, so it can differ between architectures:
x86 and x86_64 are at GV 0.2.0, aarch64 is at GV 0.0.1. The **AV**
(architecture version) is the semantic version of that architecture's own
implementation and is separate from the GV. It starts at 0.0.1 with the
architecture's first release; when the GV's major or minor digit goes up and
the architecture adopts that feature set, the same digit of its AV is
incremented, while the patch digit is independent. Run `ver` to see both.
Releases that predate GV 0.2.0 used a single version number for the whole OS,
before there were several architectures.

### Raspberry Pi (aarch64), work in progress

A third target, `aarch64`, runs on the Raspberry Pi 4 and Pi 400. It is not
built from the same template as the two above; it boots to a shell on HDMI,
serial and the Pi 400's own USB keyboard, runs the apps in isolated EL0
tasks, and does not have networking or an SD card driver yet. See [boot/arch/aarch64/README.md](boot/arch/aarch64/README.md)
for the SD card steps and the serial wiring, and
[kernel/arch/aarch64/README.md](kernel/arch/aarch64/README.md) for what the
kernel side does and does not support.

```bash
make build-aarch64     # build/aarch64/kernel8.img (also builds the apps and the filesystem image)
make run-aarch64       # QEMU raspi4b (needs QEMU 9.0 or newer)
make run-aarch64 BOARD=rpi3   # QEMU raspi3b, for older QEMU
make sdcard-aarch64    # gather kernel8.img and config.txt in build/aarch64/sdcard/
```

Under QEMU, keyboard input comes through the serial console (the terminal you
started QEMU from) because the Pi 400's built-in keyboard is a USB device behind
a PCIe controller that QEMU's raspi machines do not provide. On real hardware
the USB keyboard works. The aarch64 build uses `AARCH64_PREFIX` (default
`aarch64-linux-gnu-`) for its tools.

### Maintenance

```bash
make clean       # remove all build output
make fullclean   # ...and every disk image
make check32     # or check64, or check-aarch64
```

The Makefile supports Linux/POSIX shells, Git Bash, and Windows `cmd.exe`. Tool names can be overridden without editing the file:

```bash
make CROSS_PREFIX=i686-elf- HOSTCC=gcc
make QEMU=qemu-system-i386 run32
make AARCH64_PREFIX=aarch64-elf- build-aarch64
```

## Testing

`make hosttests` builds and runs the host-side tests. These cover selected logic such as syscall dispatch, user-pointer validation, task reaping, GDT encoding, network wire formats, the boot sector size budget, and the aarch64 helpers (page-table descriptors, mailbox and xHCI definitions, key decoding, the user address layout).

---

`tests` is an application that can be run via the shell and is installed as `/bin/tests` (every app lands in `/bin` under its own name). It runs on every target, including aarch64, and checks the filesystem, per-task private memory, stack separation across task switches, and floating-point state across switches. This is what the output looks like:

<img width="248" height="203" alt="Screenshot 2026-09-12 211811" src="https://github.com/user-attachments/assets/4b463e06-83b9-45c9-9dbe-700f8e1f28dc" />

---

## Current scope

The current implementation includes:

- 32-bit x86 and x86_64 (long mode) boot and kernel startup
- Paging and physical memory foundations
- Ring-3 applications and system calls
- Task scheduling and cleanup
- Filesystem, shell, pipes, and environment support
- Framebuffer, terminal, keyboard, mouse, and window-manager foundations
- RTL8139 networking with ARP, IPv4, ICMP, UDP, TCP, DNS, and HTTP work
- A work-in-progress aarch64 port for the Raspberry Pi 4 and 400: boot to a shell, USB and serial keyboard, and isolated EL0 apps (no networking, SD card driver or interrupts yet)

Future work includes broader hardware support, audio, and a complete SSH client (only the version exchange and algorithm negotiation exist so far).
HTTPS has been removed; `fetch` currently supports HTTP only.

## Project layout

```text
apps/       userland .elf applications (echo, ls, ping, fetch, ...)
boot/       boot sector and kernel linker script, per architecture - see boot/README.md
docs/       the user guide: shell, commands, environment, networking, architecture support
filesys/    the on-disk filesystem and ATA driver
hosttest/   host-side (plain gcc, no QEMU) tests for host-testable logic
include/    headers shared by the kernel and the apps (syscall ABI and app_api_t,
            the .elf format, a freestanding string.h)
kernel/     the kernel itself - see kernel/README.md
  arch/     per-architecture CPU setup (GDT, IDT, paging on x86; MMU, exceptions,
            USB on aarch64) - see kernel/arch/README.md
shell/      the interactive shell and the per-architecture interrupt and
            syscall stubs - see shell/README.md
tools/      build-time host tools: mkelf (elf packaging), fswrite (disk image writing),
            fmtcheck (is an image formatted?), check_link_regions (linker-region check)
wm/         the tiled window manager
```

`kernel/README.md` and `shell/README.md` index those directories'
headers by subsystem, with a one-line summary of each function - useful
for finding the right file before diving into its own, more detailed
comments.

## License

GannetOS is licensed under the [GNU General Public License v3.0](LICENSE).
See [CONTRIBUTING.md](CONTRIBUTING.md) for what that means for
contributions.

## Contributing

Before proposing a feature, read the [CONTRIBUTING.md](CONTRIBUTING.md).