# `kernel/arch/aarch64/` (Raspberry Pi 4 / 400)

The kernel side of the aarch64 port: what runs after `boot.S` hands over to
`kmain()`. Booting, building, running in QEMU, flashing an SD card for a Pi 400
and the on-screen boot progress bars are in `boot/arch/aarch64/README.md`; the
exception vectors are in `shell/arch/aarch64/vectors.S`. Which shared files this
port compiles, and why it is not built from the Makefile's architecture
template, is in `kernel/arch/README.md`.

## Programs and the filesystem

`make build-aarch64` compiles every app in `apps/` for aarch64 (same C sources
as x86), flattens each with `tools/mkelf`, and uses `tools/fswrite` to format a
blank 4 MiB image and write them into `/bin`. That image is embedded in the
kernel (`ramdisk_data.S`) as the RAM disk, so `/bin/ls`, `/bin/echo` and the
rest exist from the first prompt. At boot `/usr/bin`, `/etc`, `/home` and
`/tmp` are created if missing. Anything you write is lost at reset.

Running a command (`kernel/arch/aarch64/loader.c`): the loader looks in the
working directory, then each `PATH` entry (`/bin:/usr/bin`), and copies the flat
executable into the app's 2 MiB block at `0x04000000`. It also writes a page of
system-call stubs and the `app_api_t` table there, lays out `argv`, and hands
the block to the scheduler (`sched.c`).

## Isolation

Apps run at **EL0**, the unprivileged level, in their own address space:

- The kernel, device registers, the DMA pool and every other part of RAM are
  mapped EL1-only (and never executable from EL0), so an app that reads,
  writes or jumps into any of it is stopped by the CPU, killed with
  `app crashed: ...`, and the shell carries on.
- An app reaches the kernel only by system call (`svc #0`, numbers in
  `user_sys.h`). Every pointer it passes is checked against its own memory
  (`user_layout.h`) before the kernel touches it.
- Each task has its own page tables (`mmu.c`). Tasks of one app share its code
  and globals; each gets a private 4 KiB page at `0x40000000` backed by
  different memory, its own kernel stack, saved FP registers and saved stack
  pointer. `spawn_task` creates one; scheduling is cooperative
  (`task_yield`, waiting for a key, exiting), with the shell waiting while an
  app runs.
- **Ctrl+C** cancels the running app, from the serial port or the USB
  keyboard, as on x86. It is noticed at the app's next system call, so it
  stops anything that prints, reads input or yields, but not a loop that never
  calls the kernel: that needs a timer interrupt, which this port does not
  have yet.

The apps' `tests` command checks all of this, including the private page and
the floating-point state across switches.

## What works, and what does not yet

Works: boot, EL drop, MMU and caches, PL011 serial, the GPU framebuffer, the
PCIe link to the Pi 4's USB controller (VL805), an xHCI driver, USB hub
enumeration and a HID boot-protocol keyboard (the Pi 400's own keyboard),
the
real shared `shell.c`, `fs.c`, `pipe.c`, `fb.c` and `terminal.c`, a register
dump on any CPU exception. Input comes from the USB keyboard (US layout, with key repeat)
or the serial port; arrow keys, Home, End, Delete, backspace and history work
from either. Shell output appears on both HDMI and serial. USB bring-up
progress is printed on screen at boot, so a failure shows where it stopped.

The drivers the shared code calls are aarch64 implementations of the existing
x86 headers, all in `kernel/arch/aarch64/`:

| Header | aarch64 implementation | Notes |
|---|---|---|
| `drivers/pit/pit.h` | `timer.c` | ARM generic timer, read on demand, no interrupt yet |
| `drivers/keyboard/keyboard.h` | `keyboard.c` | serial bytes (`ansi_keys.h`) and USB key reports (`xhci.c`, `hid_keys.h`), polled |
| `drivers/rtc/rtc.h` | `rtc.c` | a Pi has no RTC: `$TIME` shows `--:--:--` |
| `filesys/ata.h` | `ramdisk.c` | 4 MiB in RAM, formatted at boot, lost on reset |

Placeholders that say so when used: window managers (`wm_try_exec()` in
`loader.c` prints that they are not supported yet) and the network (`stubs.c`;
`ip` prints 0.0.0.0).

Does not exist yet: interrupts and so preemption (everything is polled and
scheduling is cooperative), a physical memory manager (each app runs from a
fixed block, see above), a real block device (SD card), networking, window
managers, USB hot plug and any USB device other than the boot keyboard (it
must be present at boot).