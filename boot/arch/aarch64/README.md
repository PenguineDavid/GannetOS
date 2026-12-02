# `boot/arch/aarch64/` (Raspberry Pi 4 / 400)

How a Raspberry Pi gets from power-on to `kmain()`. There is no BIOS and no
boot sector. The GPU firmware reads the SD card's FAT partition, applies
`config.txt`, loads `kernel8.img` at `0x80000` and starts the ARM core there.

| File | Purpose |
|---|---|
| `boot.S` | `_start`: parks cores 1 to 3, drops EL3 or EL2 to EL1, sets the stack, enables FP/SIMD, installs the vector table, clears `.bss`, calls `kmain`. |
| `linker.ld` | Image layout: load address `0x80000`, `.text.boot` first, 64 KiB stack after `.bss`, an assert that the image stays below the 16 MiB framebuffer backbuffer. |
| `config.txt` | Firmware options: 64-bit mode, `kernel8.img`, PL011 UART on GPIO14/15, forced HDMI. |

Kernel-side code is in `kernel/arch/aarch64/`, the exception vectors in
`shell/arch/aarch64/vectors.S`.

## Building

```bash
make build-aarch64          # build/aarch64/kernel8.img
make sdcard-aarch64         # also gathers kernel8.img + config.txt in build/aarch64/sdcard/
make hosttests              # includes the aarch64 baud, mailbox and page-table tests
```

Needs an aarch64 cross toolchain. The default prefix is `aarch64-linux-gnu-`
(Arch: `aarch64-linux-gnu-gcc`); override with `AARCH64_PREFIX=aarch64-elf-`.

## Running in QEMU

```bash
make run-aarch64                      # QEMU raspi4b (needs QEMU 9.0 or newer)
make run-aarch64 BOARD=rpi3           # QEMU raspi3b, for older QEMU
```

`BOARD=rpi3` builds the same kernel against the BCM2837 peripheral base
(`0x3F000000`) into `build/aarch64-rpi3/`. It exists only so QEMU 8.x can run
it; the Pi 400 is `BOARD=rpi4`, the default. Serial appears in the terminal
QEMU was started from, HDMI in its window.

## Running on a Pi 400

1. Put a normal Raspberry Pi OS on the SD card (Raspberry Pi Imager, Lite is
   fine). This supplies the firmware files GannetOS does not ship:
   `start4.elf`, `fixup4.dat`, the `.dtb` files and `overlays/`.
2. Mount the card's FAT partition (`bootfs`) and copy over it
   `build/aarch64/sdcard/kernel8.img` and `build/aarch64/sdcard/config.txt`
   (replace the existing ones).
3. Plug HDMI into the port nearest the USB-C power connector (HDMI0).
4. Connect a 3.3 V USB serial adapter to the 40-pin header:

   | Adapter | Pi header |
   |---|---|
   | GND | pin 6 |
   | RX | pin 8 (GPIO14, Pi TX) |
   | TX | pin 10 (GPIO15, Pi RX) |

   Never connect the adapter's 5 V line. Open it at 115200 baud, 8N1.
5. Power on. The serial port prints the banner, the exception level, and the
   framebuffer the GPU allocated; HDMI shows the GannetOS terminal.

## What works, and what does not yet

Works: boot, EL drop, MMU and caches, PL011 serial, the GPU framebuffer, the
PCIe link to the Pi 4's USB controller (VL805), an xHCI driver, USB hub
enumeration and a HID boot-protocol keyboard (the Pi 400's own keyboard), the
real shared `shell.c`, `fs.c`, `pipe.c`, `fb.c` and `terminal.c`, a scheduler
and loader that run the apps in `/bin` as isolated EL0 tasks over `svc` system
calls, and a register dump on any CPU exception. Input comes from the USB
keyboard (US layout, with key repeat) or the serial port; arrow keys, Home,
End, Delete, backspace and history work from either. Shell output appears on
both HDMI and serial. Under QEMU only the serial port can type, because QEMU's
raspi machines do not provide the PCIe USB controller.

The drivers the shared code calls are aarch64 implementations of the existing
x86 headers, all in `kernel/arch/aarch64/`:

| Header | aarch64 implementation | Notes |
|---|---|---|
| `drivers/pit/pit.h` | `timer.c` | ARM generic timer, read on demand, no interrupt yet |
| `drivers/keyboard/keyboard.h` | `keyboard.c` | serial bytes (`ansi_keys.h`) and USB key reports (`xhci.c`, `hid_keys.h`), polled |
| `drivers/rtc/rtc.h` | `rtc.c` | a Pi has no RTC: `$TIME` shows `--:--:--` |
| `filesys/ata.h` | `ramdisk.c` | 4 MiB in RAM, filled from the image embedded in the kernel, lost on reset |

Placeholders that say so when used: window managers (`wm_try_exec()` in
`loader.c` prints that they are not supported yet) and the network (`stubs.c`
and the networking system calls in `app_api.c`; `ip` prints 0.0.0.0 and name
lookups fail).

Does not exist yet: interrupts and so preemption (everything is polled and
scheduling is cooperative), a physical memory manager (each app runs from a
fixed block), a real block device (SD card), networking, window managers, USB
hot plug, and any USB device other than the boot keyboard (it must be present
at boot). See `kernel/arch/aarch64/README.md` for the kernel side in detail.

## Reading boot progress without a serial cable

`config.txt` turns off the firmware's rainbow splash, so anything on screen is
GannetOS. While booting, a bar is painted at the top of the screen for each
stage (`kernel/arch/aarch64/dbgfb.c`), and the bars disappear when the
terminal takes over:

| Bar | Colour | Meaning |
|---|---|---|
| 1 | red | GPU framebuffer allocated |
| 2 | yellow | MMU and caches on |
| 3 | green | UART initialised |
| 9 | red | a CPU exception happened (bottom bar) |

Black screen: the kernel never ran, or died before the framebuffer request
(check that `kernel8.img` is the one from `build/aarch64/`, built with the
default `BOARD=rpi4`, and that `config.txt` was replaced). Bars that stop
partway: the next stage is where it hangs.