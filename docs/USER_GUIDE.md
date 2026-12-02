# GannetOS User Guide

How to use a running GannetOS: the shell, every command, environment
variables, pipes, loops, the filesystem, window managers, networking, and what
each architecture supports. For building and booting, see the top-level
[README.md](../README.md). For the kernel's internal APIs, see
[kernel/README.md](../kernel/README.md) and [shell/README.md](../shell/README.md).

Everything here was written from the source. Where a behaviour is a known gap
rather than a design choice, it is marked as such and tracked in
[TODO.md](../TODO.md).

## Contents

1. [Architecture support](#architecture-support)
2. [The shell](#the-shell)
3. [Built-in commands](#built-in-commands)
4. [Programs in /bin](#programs-in-bin)
5. [Environment variables](#environment-variables)
6. [Pipes](#pipes)
7. [The for loop](#the-for-loop)
8. [Arithmetic](#arithmetic)
9. [The filesystem](#the-filesystem)
10. [Window managers](#window-managers)
11. [Networking](#networking)
12. [Self tests](#self-tests)

## Architecture support

GannetOS builds for three targets. `ver` prints the GV (general version, the
feature set that architecture has) and the AV (that architecture's own
implementation version). See the README for how the two relate.

| | x86 | x86_64 | aarch64 |
|---|---|---|---|
| Target | PC, 32-bit protected mode | PC, long mode | Raspberry Pi 4 and 400 |
| GV | 0.2.0 | 0.2.0 | 0.0.1 |
| AV | 0.2.0 | 0.0.1 | 0.0.1 |
| Boots from | BIOS boot sector, `os-x86.img` | BIOS boot sector, `os-x86_64.img` | Pi firmware, `kernel8.img` on an SD card |
| Display | 1024x768 VBE framebuffer | 1024x768 VBE framebuffer | HDMI framebuffer from the GPU |
| Keyboard | PS/2 | PS/2 | USB keyboard (the Pi 400's own) or serial |
| Storage | ATA disk image, persists | ATA disk image, persists | 4 MiB RAM disk, lost at reset |
| Apps run in | ring 3, `int 0x80` system calls | ring 3, `int 0x80` system calls | EL0, `svc` system calls |
| Scheduling | timer interrupt | timer interrupt | cooperative, no interrupts yet |
| Networking | RTL8139 | RTL8139 | not ported |
| Window managers | yes | yes | not ported |
| Wall clock (`$TIME`) | CMOS RTC | CMOS RTC | none, shows `--:--:--` |

On aarch64, `ip` prints `0.0.0.0` and anything that needs the network
(`ping`, `fetch`, `ssh`) cannot work. Under QEMU the aarch64 port takes
keyboard input from the serial console, because QEMU's raspi machines do not
provide the Pi 400's USB controller.

## The shell

Type a command and press Enter. A command is looked up first among the
[built-ins](#built-in-commands), then as a program, first in the current
directory and then in each directory of `PATH` (default `/bin:/usr/bin`).
Nothing found prints `<name>: command not found`.

Line editing:

| Key | Effect |
|---|---|
| Left, Right, Home, End | move the cursor |
| Backspace, Delete | delete before or at the cursor |
| Up, Down | step through the last 16 command lines |
| Ctrl+C | cancel the running app (noticed when the app next yields or makes a system call; on aarch64 only at its next system call, since there is no timer interrupt) |
| F12 | stop a running window manager |

Limits and parsing rules:

- A command line is at most 256 characters, with at most 16 arguments and at
  most 8 stages in a pipeline.
- Arguments are separated by spaces. Double quotes group words into one
  argument (`write notes.txt "two words"`). Double quotes are the only
  quoting, and there are no escape characters.
- `$NAME` is replaced by the variable's value before the command runs
  (see [Environment variables](#environment-variables)).
- `|` connects commands, see [Pipes](#pipes). There is no `>` or `<`
  redirection, and no `;` or `&&` command chaining outside a `for` header.
- For these commands the shell resolves a relative path against the current
  directory before the program sees it: `ls`, `read`, `rm`, `mkdir`, `rmdir`,
  `write`, and the output argument of `fetch`.

## Built-in commands

| Command | What it does |
|---|---|
| `help` | list the built-ins |
| `clear` | clear the screen |
| `pwd` | print the current directory |
| `cd DIR` | change the current directory |
| `ver` | print the GV and AV of this architecture, with an explanation |
| `ip` | print this machine's IPv4 address (`10.0.2.15` under QEMU on x86 and x86_64) |
| `setenv NAME [VALUE]` | set a variable, or unset it if VALUE is omitted |
| `getenv NAME` | print one variable (empty if unset) |
| `printenv` | print every variable as `NAME=VALUE` |
| `for ((i=A; i OP B; i++)) do CMD done` | repeat a command, see [The for loop](#the-for-loop) |
| `inodes` | dump the raw filesystem inode table (debugging) |
| `wm list`, `wm start [NAME]`, `wm default [NAME]`, `wm stop` | window managers, see [Window managers](#window-managers) |

## Programs in /bin

Every app in `apps/` is installed as `/bin/<name>`. Each prints its own usage
line when run wrongly.

| Program | Usage | What it does |
|---|---|---|
| `echo` | `echo [words...]` | prints its arguments separated by spaces, and evaluates `$((...))` arithmetic |
| `ls` | `ls [path]` | lists the entries under a directory; with no argument, the current directory |
| `read` | `read <file>` | prints a file |
| `write` | `write <file> <text...>` | writes the remaining words, joined by single spaces, into the file (up to 512 bytes), creating it if needed |
| `rm` | `rm <file>` | deletes a file |
| `mkdir` | `mkdir <path>` | creates a directory |
| `rmdir` | `rmdir [-r] <path>` | removes a directory; `-r` removes it and everything inside |
| `ping` | `ping <host> [count]` | ICMP echo to a hostname or dotted address. `count` defaults to 4 and must be 1 to 100 |
| `fetch` | `fetch <url> [output]` | downloads one file over HTTP, see [Networking](#networking) |
| `ssh` | `ssh [user@]host[:port]` | connects, exchanges version strings and algorithm lists, prints what the server offers, and stops. It does not give you a remote shell yet |
| `trig` | `trig <value> -sin\|-cos\|-tan\|-asin\|-acos\|-atan`, or `trig <x> <y> -atan2` | prints the result with six fractional digits. `-atan2` computes `atan2(y, x)`. The leading dash on the function name is optional. Mostly exists to exercise the FPU setup |
| `tests` | `tests` | the self-test suite, see [Self tests](#self-tests) |

## Environment variables

| Variable | Meaning |
|---|---|
| `PATH` | colon-separated program directories, default `/bin:/usr/bin` |
| `CWD` | the current directory. Read-only: change it with `cd` |
| `VER` | one-line version, for example `GannetOS 0.2.0 x86_64 AV 0.0.1`. Read-only |
| `TIME` | the wall-clock time as `HH:MM:SS`, read live from the RTC each time it is expanded. It is not stored, so it does not appear in `printenv`, and `setenv` cannot change it. Shows `--:--:--` on aarch64 |

You can set your own variables with `setenv`. There is room for 32 variables,
with names under 32 characters and values under 128. Names start with a letter
or underscore and continue with letters, digits or underscores.

```text
setenv GREETING hello
echo $GREETING from $CWD at $TIME
```

## Pipes

`a | b | c` runs the stages in order. The output `a` prints is captured (up to
4096 bytes) instead of going to the screen, and handed to `b`. The last stage
prints normally.

The captured text reaches the next command as **one extra final argument**.
It is not a byte stream on standard input. `app_api_t` does offer
`has_stdin()` and `read_stdin()` for apps that want to read it, but none of
the bundled apps use them yet (tracked in [TODO.md](../TODO.md)). In practice
a pipe works best into a command that prints or writes its arguments:

```text
echo hello world | write /tmp/note.txt
```

## The for loop

```text
for ((i=A; i OP B; i++)) do CMD done
```

Runs `CMD` once per iteration with `$i` set to the current value. `A` and `B`
are integers, `OP` is one of `<`, `>`, `<=`, `>=`, `==`, `!=`, and the step is
`i++` or `i--`. The loop variable can have any name.

```text
for ((n=1; n<=3; n++)) do echo line $n done
```

## Arithmetic

`echo` evaluates `$((expression))`. It uses floating point, so `$((10/3))` is
`3.333...` and `$((1/2))` is `0.5`. Supported: `+ - * / %`, parentheses, unary
minus, and decimal literals.

A bare name inside the expression is not expanded. Put a `$` in front of
variables: `echo $(($i + 5))`, not `echo $((i + 5))`. This is deliberate.

## The filesystem

A small flat-inode filesystem. Every entry stores its full absolute path (at
most 128 characters), there are at most 512 entries, and directories are
entries of their own type. Paths are absolute; the shell turns relative paths
into absolute ones using the current directory for the commands listed under
[The shell](#the-shell).

Apps are installed in `/bin`. Window managers live in `/wm`. The default
window manager name is kept in `/etc/wm_default`.

On x86 and x86_64 the filesystem is in the disk image, so files survive a
reboot. On aarch64 it is a 4 MiB RAM disk filled from an image built into the
kernel, so everything you write is lost at reset. At boot aarch64 also creates
`/usr`, `/usr/bin`, `/etc`, `/home` and `/tmp` if they are missing.

## Window managers

A window manager is a userland program in `/wm` that draws through the
kernel's window API. Boot always starts in text mode. `tiled` is the bundled
reference tiling manager.

| Command | Effect |
|---|---|
| `wm list` | list the window managers installed in `/wm` |
| `wm start [NAME]` | switch to graphics mode and run that manager, or the default one if NAME is omitted |
| `wm default [NAME]` | with a name, set the default; with none, print the current default |
| `wm stop` | only prints that nothing is running. Press F12 to stop a running manager |

Window managers are not available on aarch64.

## Networking

Available on x86 and x86_64 only, through the RTL8139 network card, which is
the only supported NIC. The stack has Ethernet, ARP, IPv4, ICMP echo, UDP,
TCP, DNS and an HTTP client.

`make run32` and `make run64` start QEMU with `-nic user,model=rtl8139`.
Under that setup:

| | Address |
|---|---|
| This machine | 10.0.2.15 |
| Gateway | 10.0.2.2 |
| DNS | 10.0.2.3 (QEMU's built-in resolver) |

The run targets also forward host TCP port 2222 to guest port 22, but nothing
in GannetOS listens on a port yet, so that forward is unused for now.

What works from the shell:

- `ping <host> [count]` for reachability.
- `fetch <url> [output]` for HTTP downloads. The URL is
  `[http://]host[:port][/path]`, port defaults to 80, the path to `/`. If
  `output` is omitted or names a directory, the file is saved there (the
  current directory when omitted) under the URL's last path segment, or
  `index.html` if the path is empty or ends in `/`. HTTPS is not supported.
  Responses are buffered up to about 8 KiB, and chunked transfer encoding is
  not decoded.
- `ssh [user@]host[:port]` as a protocol probe only.

Known limits, all tracked in [TODO.md](../TODO.md): no IP fragmentation, TCP
is stop-and-wait with no out-of-order reassembly and at most 4 connections,
and ICMP errors other than echo are ignored.

## Self tests

`tests` runs inside the OS on every architecture. It checks the filesystem,
per-task private memory, stack separation across task switches, and
floating-point state across switches, and prints a pass or fail line for each.

The host-side tests are separate: run `make hosttests` on your development
machine. See [CONTRIBUTING.md](../CONTRIBUTING.md) for what to run before
sending a change.