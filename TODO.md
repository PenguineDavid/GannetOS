# GannetOS TODO

## How to use this list

- Pick a task that matches the current priority before starting a new feature.
- Keep changes small enough to review and test independently.
- Update this file when a task is completed or its scope changes.
- Add a host test when a change affects logic that can run outside QEMU.

### Regression tests still to write (the bugs themselves are already fixed)

- [ ] Add a hosttest for `filesys/fs.c`'s `BITMAP_WORDS` sizing: assert it's large enough to cover `FS_TOTAL_SECTORS - FS_DATA_START` bits, so a future change to either constant can't silently reintroduce the out-of-bounds bitmap write.
- [ ] Add a hosttest for `apps/write.c`'s multi-word argument handling (`write file.txt hello world` must write "hello world", not just "hello").
- [ ] Add a hosttest that checks every hand-maintained copy of the filesystem layout agrees with `filesys/fs.h`: `tools/fswrite.c` (all constants and `IMAGE_SECTORS`), `tools/fmtcheck.c` (`FS_SUPER_SECTOR` and `FS_MAGIC`), `FS_TOTAL_SECTORS` in `filesys/fs.c`, `RAMDISK_SECTORS` in `kernel/arch/aarch64/ramdisk.c`, and the Makefile's image size. `tools/fswrite.c` and `tools/fmtcheck.c` each have their own `FS_SUPER_SECTOR` and they silently drifted out of sync once already. `hosttest/test_boot_sector_budget.c` already parses `FS_SUPER_SECTOR` out of `fs.h` and is the natural place to extend. The full list of copies is in the comment at the top of `filesys/fs.h`.

### Networking: documented gaps, not yet fixed

- [ ] Add HTTPS/TLS. `fetch` is HTTP only: it accepts `http://` URLs and nothing else. Most of the primitives it needs already exist in `kernel/crypto/` (SHA-256/384, HMAC/HKDF, RSA verification, X25519, ChaCha20-Poly1305); the handshake and record layer do not.
- [ ] `kernel/drivers/rtl8139/rtl8139.c`: enable and handle the IMR error bits (RXOVW, TER, etc.), so a card-side error is logged instead of going completely unnoticed.
- [ ] `kernel/drivers/rtl8139/rtl8139.c`: check the RX packet status word's ROK bit before trusting a received frame, instead of ignoring it entirely.
- [ ] `kernel/drivers/net/transport_protocols/udp.c`: send an ICMP port-unreachable reply when a datagram arrives for a port nothing is bound to (currently silently dropped).
- [ ] `kernel/drivers/net/internet_layer/icmp.c`: handle at least destination-unreachable and time-exceeded rather than silently dropping every ICMP type except echo request/reply.
- [ ] `kernel/drivers/net/internet_layer/ipv4.c`: no fragmentation or reassembly. Fine on a local QEMU link, worth flagging if this ever talks to a network with a smaller MTU somewhere in the path.
- [ ] `kernel/drivers/net/transport_protocols/tcp.c`: stop-and-wait only, no real sliding window, no TIME_WAIT, no out-of-order reassembly. Documented and intentional for now, but throughput-limiting if anything larger than small local transfers is ever expected.
- [ ] `kernel/drivers/net/application_layer/http.c`: no `Transfer-Encoding: chunked` support. `http_get()` always sends `Connection: close` and reads until the server closes the connection, so it never looks at `Content-Length`, and a chunked response's chunk-size lines currently show up as literal text in the body. Decode chunked bodies.
- [ ] Add NIC support for more devices.
- [ ] Finish SSH. Only the transport groundwork exists: the version exchange, unencrypted packet framing, and one KEXINIT round trip (`ssh_handshake_probe()`, used by the `ssh` app, which reports what the server offers and stops). Still missing: the curve25519-sha256 key exchange and host key check, key derivation, the `chacha20-poly1305@openssh.com` wire format, user authentication, and channels.

### Userland and shell

- [ ] `SYS_EXIT_TASK` takes no exit code: the crt0 stub in `shell/arch/x86/isr_wrappers.S` drops `app_main`'s return value. Add an exit-code argument to the syscall and let the shell see it.
- [ ] `wm stop` exists in `shell/shell.c` but is missing from the `wm` usage message and from `help`. It only prints that no window manager is running (the real way to stop one is F12), so either document it or remove it.
- [ ] Add shell operators like `>`, `<`, `;` and `&&`.
- [ ] None of the bundled apps read piped input through `has_stdin()` / `read_stdin()`. The shell instead appends the previous stage's output as one extra final argument, which is what `docs/USER_GUIDE.md` documents. Decide whether apps should read stdin properly.

### Housekeeping

- [ ] `filesys/fs.c` does a linear `O(FS_MAX_INODES)` scan for most operations (`fs_find`, `fs_mkdir`'s free-slot search, `fs_rmdir`'s child check). Fine at the current `FS_MAX_INODES`, worth revisiting if that number grows.
- [ ] No filesystem consistency checker. An interrupted write mid-allocation currently has no recovery path beyond what the bitmap rebuild in `fs_init()` already does from inode `block_count`/`start_block`.

### Architectures (low priority)

- [ ] Get aarch64 to the latest GV.
- [ ] Add RISC-V (`riscv64`) support. Low priority: do it after the aarch64 port has interrupts, a physical memory manager and networking, because those gaps decide how much of the shared tree a new port can reuse without another hand-picked source list. Follow the recipe in `kernel/arch/README.md` (new `arch/riscv64/` folders under `kernel/`, `shell/` and `boot/`, plus a `riscv64_*` block in the Makefile), give it a GV for the features it really has and an AV of 0.0.1, and add host tests for any new pure logic (page-table entry encoding, for example). QEMU's `virt` machine is the natural first target, since it needs no real hardware.

### Far Future Scope

- [ ] Add a user system, login system and rwx privilege system.

### MISC

- [ ] Add audio drivers.