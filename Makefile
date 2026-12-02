# ======================================================================
# GannetOS Makefile
#
# GannetOS builds for three CPU targets: x86 (32-bit protected mode) and
# x86_64 (long mode), generated from ONE template (ARCH_TARGETS below) so they
# can never drift apart, plus aarch64 (Raspberry Pi), which has its own rules
# further down. None is the default (a bare make only creates build/x86):
# every per-architecture directory, file and target is named for its
# architecture.
#
#   make build32  | build64      build kernel + apps, inject them into the image
#   make flash32  | flash64      clean rebuild of that architecture, then inject
#   make run32    | run64        boot the image in QEMU
#   make check32  | check64      kernel size + linker-region sanity checks
#   make clean32  | clean64      remove that architecture's build output and image
#
#   (the same targets also exist spelled out: build-x86, run-x86_64, ...)
#
#   make build-aarch64 | flash-aarch64 | run-aarch64 | check-aarch64 |
#        clean-aarch64 | sdcard-aarch64     the aarch64 equivalents (see below)
#
#   make build-all | flash      do the above for BOTH x86 architectures
#                               (aarch64 is not included, build it explicitly)
#   make clean | fullclean      remove all build output (fullclean: and images)
#   make hosttests              run the host-side unit tests
#
# Output:  build/x86/     os-x86.img
#          build/x86_64/  os-x86_64.img
#          build/aarch64/ kernel8.img (no disk image, the filesystem is embedded)
#
# Architecture-specific files sit next to their owner, each under its own
# <owner>/arch/<arch>/ folder: kernel/arch/<arch>/ (CPU setup), shell/arch/<arch>/
# (interrupt and syscall stubs) and boot/arch/<arch>/ (boot sector, linker
# script). See kernel/arch/README.md.
# ======================================================================

# ======================================================================
# Toolchain
# ======================================================================
# Both targets use the x86_64-elf toolchain; the x86 target just asks it for
# 32-bit output (-m32 / -m elf_i386).
CROSS_PREFIX ?= x86_64-elf-
CC       = $(CROSS_PREFIX)gcc
CXX      = $(CROSS_PREFIX)g++
LD       = $(CROSS_PREFIX)ld
NASM     = nasm
OBJCOPY  = $(CROSS_PREFIX)objcopy
NM       = $(CROSS_PREFIX)nm
HOSTCC   ?= gcc
QEMU     ?= qemu-system-x86_64

# Git Bash runs recipes through sh.exe; a normal Windows prompt uses cmd.exe.
ifeq ($(OS),Windows_NT)
	POSIX_SHELL := $(MSYSTEM)
else
	POSIX_SHELL := 1
endif
ifeq ($(POSIX_SHELL),)
	DD = C:\msys64\usr\bin\dd.exe
	DU = C:\msys64\usr\bin\du.exe
define MAKE_DIR
@if not exist "$(subst /,\,$(1))" mkdir "$(subst /,\,$(1))"
endef
else
	DD = dd
	DU = du
define MAKE_DIR
@mkdir -p "$(1)"
endef
endif

# A newline, for expanding one recipe line per list element.
define NL


endef

# ======================================================================
# Architectures
# ======================================================================
ARCHES := x86 x86_64

# Architectures that are not built from the ARCH_TARGETS template (they have
# no BIOS boot sector or disk image, see the aarch64 section below). Listed
# so the template still keeps their kernel/arch/<arch>/ sources out of the
# x86 and x86_64 builds.
EXTRA_ARCHES := aarch64

# Short names used for the build32/run64-style aliases.
x86_SHORT    := 32
x86_64_SHORT := 64

# Linker emulation for each architecture (kernel and apps).
x86_LDM    := elf_i386
x86_64_LDM := elf_x86_64

# Kernel linker flags beyond -T.
x86_KLDFLAGS    :=
x86_64_KLDFLAGS := -z noexecstack

# Code-generation flags. The x86_64 kernel uses -mgeneral-regs-only so
# compiler-generated code (struct copies, memset expansion, vectorized
# loops) never touches SSE registers behind an interrupt handler's back;
# only files that genuinely need floating point (kernel/bsp.c) are built
# without it, see the per-file override in ARCH_TARGETS. The x86 kernel
# keeps SSE off entirely. Ring3 apps may use SSE freely on x86_64.
x86_KERNEL_ARCHFLAGS    := -m32 -mno-sse -mno-mmx -fno-pie
x86_64_KERNEL_ARCHFLAGS := -m64 -mcmodel=small -mno-red-zone -mgeneral-regs-only -fno-pie -fno-pic \
                           -fno-builtin -fno-asynchronous-unwind-tables -fno-unwind-tables
x86_APP_ARCHFLAGS       := -m32 -mno-sse -mno-mmx -fno-pie
x86_64_APP_ARCHFLAGS    := -m64 -mno-red-zone -fno-pie -fno-pic \
                           -fno-asynchronous-unwind-tables -fno-unwind-tables

COMMON_FLAGS = -ffreestanding -fno-stack-protector -O2 -nostdlib -nostartfiles

# Each architecture sees exactly one kernel/arch/<arch>/include directory,
# which is where shared code finds "arch/*.h" and "asm/*.h".
define ARCH_FLAGS
$(1)_CFLAGS   = $$(COMMON_FLAGS) -Wall -Wextra $$($(1)_KERNEL_ARCHFLAGS) \
                -I include -I . -I kernel/arch/$(1)/include
$(1)_CXXFLAGS = $$($(1)_CFLAGS) -fno-rtti -fno-exceptions
$(1)_APPFLAGS = $$(COMMON_FLAGS) $$($(1)_APP_ARCHFLAGS) \
                -I include -I . -I kernel/arch/$(1)/include
endef
$(foreach a,$(ARCHES),$(eval $(call ARCH_FLAGS,$(a))))

APP_LOAD_ADDR = 0x200000

# ======================================================================
# Directories
# ======================================================================
KERNEL_DIR  = kernel
SHELL_DIR   = shell
BOOT_DIR    = boot
FILESYS_DIR = filesys
APPS_DIR    = apps
WM_DIR      = wm
TOOLS_DIR   = tools
BUILD_DIR   = build
HOSTTEST_DIR = hosttest

# Who owns architecture-specific code. Each owner keeps its per-architecture
# files under <owner>/arch/<arch>/ (nothing arch-specific is ever shared).
ARCH_OWNERS := $(KERNEL_DIR) $(SHELL_DIR) $(BOOT_DIR)

# ======================================================================
# Sources
# ======================================================================
# kernel/ is now nested (kernel/arch/x86, kernel/mem, kernel/proc,
# kernel/ui, kernel/drivers/...), so a plain $(wildcard DIR/*.c) would
# miss everything below the top level. rwildcard recurses into
# subdirectories; $1 is the directory (with trailing /), $2 the pattern.
rwildcard = $(wildcard $1$2) $(foreach d,$(wildcard $1*),$(call rwildcard,$d/,$2))

KERNEL_C_ALL   := $(call rwildcard,$(KERNEL_DIR)/,*.c)
KERNEL_CPP_ALL := $(call rwildcard,$(KERNEL_DIR)/,*.cpp)
SHARED_C_SRCS   := $(wildcard $(SHELL_DIR)/*.c $(FILESYS_DIR)/*.c)
SHARED_CPP_SRCS := $(wildcard $(SHELL_DIR)/*.cpp $(FILESYS_DIR)/*.cpp)

APP_SRCS  := $(wildcard $(APPS_DIR)/*.c)
APP_NAMES := $(patsubst $(APPS_DIR)/%.c, %, $(APP_SRCS))
WM_SRCS   := $(wildcard $(WM_DIR)/*.c)
WM_NAMES  := $(patsubst $(WM_DIR)/%.c, %, $(WM_SRCS))

# Host tools are shared by both architectures.
MKELF     = $(BUILD_DIR)/tools/mkelf.exe
FSWRITE   = $(BUILD_DIR)/tools/fswrite.exe
FMTCHECK  = $(BUILD_DIR)/tools/fmtcheck.exe
CHECK_LINK_REGIONS = $(BUILD_DIR)/tools/check_link_regions.exe

# A zero-byte test file (a truncated checkout or download) has no main() and
# only produces a confusing linker error. Skip it and say so (POSIX shells).
HOSTTEST_EMPTY := $(if $(POSIX_SHELL),$(shell find $(HOSTTEST_DIR) -name '*.c' -size 0 2>/dev/null))
HOSTTEST_SRCS := $(filter-out $(HOSTTEST_EMPTY),$(wildcard $(HOSTTEST_DIR)/*.c))
HOSTTEST_BINS := $(patsubst $(HOSTTEST_DIR)/%.c, $(BUILD_DIR)/$(HOSTTEST_DIR)/%.exe, $(HOSTTEST_SRCS))

# ======================================================================
# Per-architecture targets
# ======================================================================
# Instantiated once per entry in ARCHES. $(1) is the architecture name.
# Everything that is not a template parameter is escaped with $$ so it is
# expanded when the generated rules are read, not when the template is
# defined.
define ARCH_TARGETS

$(1)_BUILD      := $$(BUILD_DIR)/$(1)
$(1)_IMG        := os-$(1).img
$(1)_BOOT_BIN   := $$($(1)_BUILD)/boot.bin
$(1)_KERNEL_ELF := $$($(1)_BUILD)/kernel.elf
$(1)_KERNEL_BIN := $$($(1)_BUILD)/kernel.bin

# Shared sources, plus this architecture's own - never another's.
$(1)_OTHER_ARCH_PATTERNS := $$(foreach o,$$(filter-out $(1),$$(ARCHES) $$(EXTRA_ARCHES)),$$(KERNEL_DIR)/arch/$$(o)/%)
$(1)_ARCH_DIRS := $$(foreach o,$$(ARCH_OWNERS),$$(o)/arch/$(1))
# kernel/arch/<arch>/*.c is already part of KERNEL_C_ALL; the other owners'
# per-arch folders are added explicitly.
$(1)_C_SRCS   := $$(filter-out $$($(1)_OTHER_ARCH_PATTERNS),$$(KERNEL_C_ALL)) $$(SHARED_C_SRCS) \
                 $$(foreach d,$$(filter-out $$(KERNEL_DIR)/arch/$(1),$$($(1)_ARCH_DIRS)),$$(wildcard $$(d)/*.c))
$(1)_CPP_SRCS := $$(filter-out $$($(1)_OTHER_ARCH_PATTERNS),$$(KERNEL_CPP_ALL)) $$(SHARED_CPP_SRCS)
$(1)_S_SRCS   := $$(foreach d,$$($(1)_ARCH_DIRS),$$(wildcard $$(d)/*.s $$(d)/*.S))
$(1)_OBJS     := $$(patsubst %.c,$$($(1)_BUILD)/%.o,$$($(1)_C_SRCS)) \
                 $$(patsubst %.cpp,$$($(1)_BUILD)/%.o,$$($(1)_CPP_SRCS)) \
                 $$(patsubst %.s,$$($(1)_BUILD)/%.o,$$(filter %.s,$$($(1)_S_SRCS))) \
                 $$(patsubst %.S,$$($(1)_BUILD)/%.o,$$(filter %.S,$$($(1)_S_SRCS)))

$(1)_APP_ELFS := $$(patsubst %,$$($(1)_BUILD)/apps/%.elf,$$(APP_NAMES))
$(1)_WM_ELFS  := $$(patsubst %,$$($(1)_BUILD)/wm/%.elf,$$(WM_NAMES))

.PHONY: all-$(1) build-$(1) flash-$(1) run-$(1) clean-$(1) check-$(1) \
        inject-$(1) apps-$(1) wms-$(1) boot_format-$(1) \
        build$$($(1)_SHORT) flash$$($(1)_SHORT) run$$($(1)_SHORT) \
        clean$$($(1)_SHORT) check$$($(1)_SHORT)

# Keep intermediate, real-linked .link.elf files so inject does not force a
# relink. These are distinct from the final, GannetOS-format .elf files
# mkelf produces from them - see the app/wm rules below.
.SECONDARY: $$(patsubst %.elf,%.link.elf,$$($(1)_APP_ELFS) $$($(1)_WM_ELFS))

$$($(1)_BUILD):
	$$(call MAKE_DIR,$$@)

# ---- Boot sector -------------------------------------------------------
$$($(1)_BOOT_BIN): $$(BOOT_DIR)/arch/$(1)/boot.asm | $$($(1)_BUILD)
	$$(NASM) -f bin $$< -o $$@

# ---- Kernel objects ----------------------------------------------------
$$($(1)_BUILD)/%.o: %.c | $$($(1)_BUILD)
	$$(call MAKE_DIR,$$(dir $$@))
	$$(CC) $$($(1)_CFLAGS) -c $$< -o $$@

$$($(1)_BUILD)/%.o: %.cpp | $$($(1)_BUILD)
	$$(call MAKE_DIR,$$(dir $$@))
	$$(CXX) $$($(1)_CXXFLAGS) -c $$< -o $$@

$$($(1)_BUILD)/%.o: %.s | $$($(1)_BUILD)
	$$(call MAKE_DIR,$$(dir $$@))
	$$(CC) $$($(1)_CFLAGS) -x assembler -c $$< -o $$@

$$($(1)_BUILD)/%.o: %.S | $$($(1)_BUILD)
	$$(call MAKE_DIR,$$(dir $$@))
	$$(CC) $$($(1)_CFLAGS) -x assembler-with-cpp -c $$< -o $$@

# bsp.c (the tiling-WM tree) uses float, which the x86_64 ABI passes in SSE
# registers, so it is built without -mgeneral-regs-only. It only ever runs
# in ordinary task context, never from an interrupt. (No-op on x86.)
$$($(1)_BUILD)/$$(KERNEL_DIR)/bsp.o: $(1)_CFLAGS := $$(filter-out -mgeneral-regs-only,$$($(1)_CFLAGS))

# ---- Link kernel -------------------------------------------------------
$$($(1)_KERNEL_ELF): $$($(1)_OBJS) $$(BOOT_DIR)/arch/$(1)/linker.ld | $$($(1)_BUILD)
	$$(LD) -m $$($(1)_LDM) $$($(1)_KLDFLAGS) -T $$(BOOT_DIR)/arch/$(1)/linker.ld -o $$@ $$($(1)_OBJS)

$$($(1)_KERNEL_BIN): $$($(1)_KERNEL_ELF)
	$$(OBJCOPY) -O binary --remove-section=.appbuf --remove-section=.appstack $$< $$@
	$$(if $$(POSIX_SHELL),@$$(DU) -b $$@ 2>/dev/null || ls -l $$@,@$$(DU) -b $$@ 2>nul || dir $$@)

# ---- Apps --------------------------------------------------------------
$$($(1)_BUILD)/apps/%.o: $$(APPS_DIR)/%.c | $$($(1)_BUILD)
	$$(call MAKE_DIR,$$($(1)_BUILD)/apps)
	$$(CC) $$($(1)_APPFLAGS) -c $$< -o $$@

# %.link.elf is the real, standard ELF the cross linker produces - mkelf's
# INPUT. %.elf (below) is GannetOS's own flattened format - mkelf's OUTPUT,
# and what actually gets injected into the OS image. Kept as two different
# extensions in the same directory since both are genuinely "an elf" now -
# see tools/mkelf.c's own doc comment.
$$($(1)_BUILD)/apps/%.link.elf: $$($(1)_BUILD)/apps/%.o
	$$(LD) -m $$($(1)_LDM) -z noseparate-code -Ttext-segment $$(APP_LOAD_ADDR) --entry=app_main -o $$@ $$^

# mkelf reads e_entry from the linked ELF directly - no .bin intermediate.
$$($(1)_BUILD)/apps/%.elf: $$($(1)_BUILD)/apps/%.link.elf $$(MKELF)
	$$(MKELF) $$< $$@

apps-$(1): $$($(1)_APP_ELFS)

# ---- Window managers ---------------------------------------------------
# Same elf format, entry symbol and load address as a normal app - only the
# syscall table (wm_api_t vs app_api_t) and install directory (/wm vs /bin)
# differ. See kernel/ui/wm_api.h.
$$($(1)_BUILD)/wm/%.o: $$(WM_DIR)/%.c | $$($(1)_BUILD)
	$$(call MAKE_DIR,$$($(1)_BUILD)/wm)
	$$(CC) $$($(1)_APPFLAGS) -c $$< -o $$@

$$($(1)_BUILD)/wm/%.link.elf: $$($(1)_BUILD)/wm/%.o
	$$(LD) -m $$($(1)_LDM) -z noseparate-code -Ttext-segment $$(APP_LOAD_ADDR) --entry=app_main -o $$@ $$^

$$($(1)_BUILD)/wm/%.elf: $$($(1)_BUILD)/wm/%.link.elf $$(MKELF)
	$$(MKELF) $$< $$@

wms-$(1): $$($(1)_WM_ELFS)

# ---- OS image ----------------------------------------------------------
$$($(1)_IMG): $$($(1)_BOOT_BIN) $$($(1)_KERNEL_BIN)
# Create the image if it is missing OR too small to hold the filesystem (an old,
# truncated image would otherwise be kept, and fswrite then fails with
# "read superblock failed"). An image that is already full size is kept as-is.
	$$(if $$(POSIX_SHELL),@test "$$$$(wc -c < $$($(1)_IMG) 2>/dev/null || echo 0)" -ge 4194304 || $$(DD) if=/dev/zero of=$$($(1)_IMG) bs=512 count=8192 2>/dev/null,@if not exist $$($(1)_IMG) $$(DD) if=/dev/zero of=$$($(1)_IMG) bs=512 count=8192 2>nul)
	$$(if $$(POSIX_SHELL),$$(DD) if=$$($(1)_BOOT_BIN) of=$$($(1)_IMG) bs=512 seek=0 conv=notrunc 2>/dev/null,$$(DD) if=$$($(1)_BOOT_BIN) of=$$($(1)_IMG) bs=512 seek=0 conv=notrunc 2>nul)
	$$(if $$(POSIX_SHELL),$$(DD) if=$$($(1)_KERNEL_BIN) of=$$($(1)_IMG) bs=512 seek=1 conv=notrunc 2>/dev/null,$$(DD) if=$$($(1)_KERNEL_BIN) of=$$($(1)_IMG) bs=512 seek=1 conv=notrunc 2>nul)

# ---- inject: put the apps and the window manager into the filesystem ---
inject-$(1): $$($(1)_IMG) apps-$(1) wms-$(1) $$(FSWRITE)
	$$(foreach a,$$(APP_NAMES),$$(FSWRITE) $$($(1)_IMG) /bin/$$(a) $$($(1)_BUILD)/apps/$$(a).elf$$(NL))
	$$(foreach w,$$(WM_NAMES),$$(FSWRITE) $$($(1)_IMG) /wm/$$(w).elf $$($(1)_BUILD)/wm/$$(w).elf$$(NL))
	@echo Apps injected. Run 'make run$$($(1)_SHORT)' to boot.

# ---- boot_format: report whether the filesystem is already formatted ---
# (fswrite formats an unformatted image on first use, so this is only
# informational.)
boot_format-$(1): $$($(1)_IMG) $$(FMTCHECK)
	@echo Checking if filesystem is already formatted...
	@$$(FMTCHECK) $$($(1)_IMG) && echo Already formatted, skipping boot_format. || ( \
		echo Not formatted. Booting to format... && \
		echo Close QEMU once you see the prompt, then make inject-$(1) will run. \
	)

# ---- convenience targets -----------------------------------------------
all-$(1): $$($(1)_IMG) apps-$(1) wms-$(1)

build-$(1): inject-$(1)

flash-$(1): clean-$(1)
	$$(MAKE) build-$(1)

clean-$(1):
	$$(if $$(POSIX_SHELL),-rm -rf "$$($(1)_BUILD)" "$$($(1)_IMG)",-if exist "$$($(1)_BUILD)" rmdir /s /q "$$($(1)_BUILD)" & if exist "$$($(1)_IMG)" del /q "$$($(1)_IMG)")

# nm's output is redirected to a file and re-read by check_link_regions
# rather than piped directly (`nm ... | check_link_regions`) - GNU
# Make's native Windows port doesn't reliably forward a `|` through
# cmd.exe from inside a recipe, so a pipe here works under Git Bash/
# POSIX_SHELL but can fail under a plain cmd.exe prompt with a
# confusing "'...' is not recognized" error that has nothing to do with
# either program actually being missing.
check-$(1): $$($(1)_KERNEL_ELF) $$($(1)_KERNEL_BIN) $$(CHECK_LINK_REGIONS)
	@$$(DU) -b $$($(1)_KERNEL_BIN)
	@echo Max safe size: 261632 bytes - 511 sectors, stops before FS_SUPER_SECTOR 512
	@$$(call MAKE_DIR,$$(BUILD_DIR)/tools)
	@$$(NM) $$($(1)_KERNEL_ELF) > $$(BUILD_DIR)/tools/kernel_symbols_$(1).txt
	@$$(CHECK_LINK_REGIONS) $$(BUILD_DIR)/tools/kernel_symbols_$(1).txt

# "run" intentionally does NOT depend on the build, so re-running QEMU after
# an inject does not re-dd the kernel over the filesystem sectors fswrite
# wrote. Build first (build-$(1)), then run.
run-$(1):
	$$(QEMU) -cpu qemu64,+rdrand -drive file=$$($(1)_IMG),format=raw -m 64 -nic user,model=rtl8139,hostfwd=tcp::2222-:22

build$$($(1)_SHORT): build-$(1)
flash$$($(1)_SHORT): flash-$(1)
run$$($(1)_SHORT): run-$(1)
clean$$($(1)_SHORT): clean-$(1)
check$$($(1)_SHORT): check-$(1)

endef

$(foreach a,$(ARCHES),$(eval $(call ARCH_TARGETS,$(a))))

# ======================================================================
# aarch64 (Raspberry Pi 4 / 400)
# ======================================================================
# Built outside the ARCH_TARGETS template because it has no BIOS boot sector
# and no disk image: the Pi firmware loads kernel8.img from an SD card's FAT
# partition. It also builds a deliberately short, explicit source list for
# now. The shell, filesystem and pipes are the real shared sources; the drivers
# they call (timer, keyboard, rtc, block device) are aarch64 implementations of
# the same headers in kernel/arch/aarch64/. Apps run at EL0 under the port's own
# scheduler, loader and system calls (sched.c, loader.c, app_api.c). Networking
# is not ported yet (see kernel/arch/aarch64/stubs.c).
#
#   make build-aarch64       kernel8.img
#   make sdcard-aarch64      kernel8.img + config.txt, ready to copy to the SD card
#   make run-aarch64         boot in QEMU (raspi4b, or BOARD=rpi3 for raspi3b)
#   make check-aarch64       image size
#   make clean-aarch64
#
# Toolchain: any aarch64 gcc/binutils, default aarch64-linux-gnu-
# (Arch: aarch64-linux-gnu-gcc; override with AARCH64_PREFIX=aarch64-elf-).
AARCH64_PREFIX  ?= aarch64-linux-gnu-
AARCH64_CC       = $(AARCH64_PREFIX)gcc
AARCH64_LD       = $(AARCH64_PREFIX)ld
AARCH64_OBJCOPY  = $(AARCH64_PREFIX)objcopy
QEMU_AARCH64    ?= qemu-system-aarch64
BOARD           ?= rpi4
QEMU_MACHINE    ?= $(if $(filter rpi3,$(BOARD)),raspi3b,raspi4b)

# The rpi3 layout (QEMU 8.x testing only) gets its own directory so objects
# built for one board are never linked into the other.
aarch64_BUILD  := $(BUILD_DIR)/aarch64$(if $(filter rpi3,$(BOARD)),-rpi3)
aarch64_RAMDISK := $(aarch64_BUILD)/ramdisk.img

# Where apps are linked and where the loader (kernel/arch/aarch64/loader.c)
# copies them to run. One definition, passed to both.
AARCH64_APP_LOAD_ADDR = 0x04000000
aarch64_ELF    := $(aarch64_BUILD)/kernel.elf
aarch64_IMG    := $(aarch64_BUILD)/kernel8.img
aarch64_SDCARD := $(aarch64_BUILD)/sdcard

# -mstrict-align: early boot runs with the MMU off, where an unaligned access
# faults. -mgeneral-regs-only keeps compiler-generated code off the FP/SIMD
# registers, as on x86_64.
# -MMD -MP: write a .d file next to each object listing the headers it used,
# so changing a header rebuilds what includes it (the rest of this Makefile
# does not track headers, and a stale object is a miserable thing to debug).
aarch64_CFLAGS := $(COMMON_FLAGS) -MMD -MP -Wall -Wextra -march=armv8-a -mgeneral-regs-only \
                  -mstrict-align -fno-pic -fno-pie -fno-builtin \
                  -fno-tree-loop-distribute-patterns \
                  -fno-asynchronous-unwind-tables -fno-unwind-tables \
                  $(if $(filter rpi3,$(BOARD)),-DBOARD_RPI3,-DBOARD_RPI4) \
                  -DAARCH64_APP_LOAD_ADDR=$(AARCH64_APP_LOAD_ADDR)u \
                  -DRAMDISK_IMG='"$(aarch64_RAMDISK)"' \
                  -I include -I . -I kernel/arch/aarch64/include

# Apps are the same C sources as on x86, built for aarch64. Unlike the kernel
# they may use floating point, so no -mgeneral-regs-only.
aarch64_APPFLAGS := $(COMMON_FLAGS) -MMD -MP -march=armv8-a -fno-pic -fno-pie \
                    -fno-asynchronous-unwind-tables -fno-unwind-tables \
                    -I include -I . -I kernel/arch/aarch64/include
aarch64_APP_ELFS := $(patsubst %,$(aarch64_BUILD)/apps/%.elf,$(APP_NAMES))

aarch64_C_SRCS := $(wildcard $(KERNEL_DIR)/arch/aarch64/*.c) \
                  $(KERNEL_DIR)/ui/fb.c $(KERNEL_DIR)/ui/terminal.c \
                  $(KERNEL_DIR)/lib/string.c $(KERNEL_DIR)/proc/pipe.c \
                  filesys/fs.c $(SHELL_DIR)/shell.c
aarch64_S_SRCS := $(BOOT_DIR)/arch/aarch64/boot.S $(SHELL_DIR)/arch/aarch64/vectors.S \
                  $(wildcard $(KERNEL_DIR)/arch/aarch64/*.S)
aarch64_OBJS   := $(patsubst %.c,$(aarch64_BUILD)/%.o,$(aarch64_C_SRCS)) \
                  $(patsubst %.S,$(aarch64_BUILD)/%.o,$(aarch64_S_SRCS))

.PHONY: build-aarch64 flash-aarch64 run-aarch64 clean-aarch64 check-aarch64 sdcard-aarch64 apps-aarch64

# ---- apps, and the filesystem image they live in ---------------------------
$(aarch64_BUILD)/apps/%.o: $(APPS_DIR)/%.c
	$(call MAKE_DIR,$(dir $@))
	$(AARCH64_CC) $(aarch64_APPFLAGS) -c $< -o $@

# %.link.elf is the real ELF the cross linker makes (mkelf's input); %.elf is
# GannetOS's own flat format (mkelf's output), as in the x86 build.
$(aarch64_BUILD)/apps/%.link.elf: $(aarch64_BUILD)/apps/%.o
	$(AARCH64_LD) -z noseparate-code -Ttext-segment $(AARCH64_APP_LOAD_ADDR) --entry=app_main -o $@ $^

$(aarch64_BUILD)/apps/%.elf: $(aarch64_BUILD)/apps/%.link.elf $(MKELF)
	$(MKELF) $< $@

apps-aarch64: $(aarch64_APP_ELFS)

# A blank 4 MiB image (8192 sectors, what fs.c expects), formatted and filled
# by fswrite: every app lands in /bin. Embedded in the kernel as the RAM disk.
$(aarch64_RAMDISK): $(aarch64_APP_ELFS) $(FSWRITE)
	$(call MAKE_DIR,$(dir $@))
	$(if $(POSIX_SHELL),$(DD) if=/dev/zero of=$@ bs=512 count=8192 2>/dev/null,fsutil file createnew $(subst /,\\,$@) 4194304)
	$(foreach a,$(APP_NAMES),$(FSWRITE) $@ /bin/$(a) $(aarch64_BUILD)/apps/$(a).elf$(NL))

$(aarch64_BUILD)/kernel/arch/aarch64/ramdisk_data.o: $(aarch64_RAMDISK)

$(aarch64_BUILD)/%.o: %.c
	$(call MAKE_DIR,$(dir $@))
	$(AARCH64_CC) $(aarch64_CFLAGS) -c $< -o $@

$(aarch64_BUILD)/%.o: %.S
	$(call MAKE_DIR,$(dir $@))
	$(AARCH64_CC) $(aarch64_CFLAGS) -c $< -o $@

$(aarch64_ELF): $(aarch64_OBJS) $(BOOT_DIR)/arch/aarch64/linker.ld
	$(AARCH64_LD) -T $(BOOT_DIR)/arch/aarch64/linker.ld -z max-page-size=4096 -o $@ $(aarch64_OBJS)

$(aarch64_IMG): $(aarch64_ELF)
	$(AARCH64_OBJCOPY) -O binary $< $@

build-aarch64: $(aarch64_IMG)

-include $(aarch64_OBJS:.o=.d)
-include $(patsubst %,$(aarch64_BUILD)/apps/%.d,$(APP_NAMES))

flash-aarch64: clean-aarch64
	$(MAKE) build-aarch64

sdcard-aarch64: $(aarch64_IMG) $(BOOT_DIR)/arch/aarch64/config.txt
	$(call MAKE_DIR,$(aarch64_SDCARD))
	$(if $(POSIX_SHELL),cp $(aarch64_IMG) $(aarch64_SDCARD)/kernel8.img,copy /y $(subst /,\,$(aarch64_IMG)) $(subst /,\,$(aarch64_SDCARD))\kernel8.img)
	$(if $(POSIX_SHELL),cp $(BOOT_DIR)/arch/aarch64/config.txt $(aarch64_SDCARD)/config.txt,copy /y $(subst /,\,$(BOOT_DIR))\arch\aarch64\config.txt $(subst /,\,$(aarch64_SDCARD))\config.txt)
	@echo Copy kernel8.img and config.txt from $(aarch64_SDCARD) onto the SD card, see boot/arch/aarch64/README.md

# QEMU boots the ELF directly (it knows the load address from it); the real
# Pi boots kernel8.img. Serial goes to this terminal, HDMI to the window.
run-aarch64: $(aarch64_ELF)
	$(QEMU_AARCH64) -M $(QEMU_MACHINE) -kernel $(aarch64_ELF) -serial stdio

check-aarch64: $(aarch64_IMG)
	@$(DU) -b $(aarch64_IMG)

clean-aarch64:
	$(if $(POSIX_SHELL),-rm -rf "$(BUILD_DIR)/aarch64" "$(BUILD_DIR)/aarch64-rpi3",-if exist "$(BUILD_DIR)\\aarch64" rmdir /s /q "$(BUILD_DIR)\\aarch64" & if exist "$(BUILD_DIR)\\aarch64-rpi3" rmdir /s /q "$(BUILD_DIR)\\aarch64-rpi3")

# ======================================================================
# Targets that span both architectures
# ======================================================================
.PHONY: all build-all flash run clean fullclean hosttests run-hosttests

all: $(foreach a,$(ARCHES),all-$(a))

build-all: $(foreach a,$(ARCHES),build-$(a))

# Fresh build of every architecture, one after the other.
flash: fullclean
	$(foreach a,$(ARCHES),$(MAKE) build-$(a)$(NL))

# There is deliberately no default architecture to run.
run:
	@echo Pick an architecture: make run32, make run64 or make run-aarch64
	@exit 1

# ---- Host tools ------------------------------------------------------
# mkelf.exe includes GannetOS's own include/elf.h by relative path
# ("../include/elf.h", not -I include) - -I include would put our own
# freestanding <stdio.h> ahead of the host's real one and break this
# hosted build. elf_header/ELF_MAGIC live there as the single source of
# truth, shared with the kernel loader that reads mkelf's output back.
$(BUILD_DIR)/tools/mkelf.exe: $(TOOLS_DIR)/mkelf.c | $(BUILD_DIR)
	$(call MAKE_DIR,$(BUILD_DIR)/tools)
	$(HOSTCC) -O2 -o $@ $<

$(BUILD_DIR)/tools/fswrite.exe: $(TOOLS_DIR)/fswrite.c | $(BUILD_DIR)
	$(call MAKE_DIR,$(BUILD_DIR)/tools)
	$(HOSTCC) -O2 -o $@ $<

# fmtcheck: exits 0 if the given os-<arch>.img is already formatted, 1 if not
$(BUILD_DIR)/tools/fmtcheck.exe: $(TOOLS_DIR)/fmtcheck.c | $(BUILD_DIR)
	$(call MAKE_DIR,$(BUILD_DIR)/tools)
	$(HOSTCC) -O2 -o $@ $<

# check_link_regions: reads `nm kernel.elf` output, fails if a fixed
# boot/arch/<arch>/linker.ld region (.appbuf/.appstack/.usertramp) has silently collapsed
# to zero width - see the tool's own header comment for the real bug
# this exists because of.
$(BUILD_DIR)/tools/check_link_regions.exe: $(TOOLS_DIR)/check_link_regions.c | $(BUILD_DIR)
	$(call MAKE_DIR,$(BUILD_DIR)/tools)
	$(HOSTCC) -O2 -Wall -Wextra -o $@ $<

# ---- Host tests --------------------------------------------------------
# Pure-logic checks that run directly on the host, not in QEMU - see
# each hosttest/*.c file's own header comment for exactly what it
# duplicates and why (freestanding-only kernel headers can't be pulled
# into a normal hosted build, so these intentionally re-derive just the
# logic under test rather than #including the real kernel .c files).
$(BUILD_DIR)/$(HOSTTEST_DIR)/%.exe: $(HOSTTEST_DIR)/%.c | $(BUILD_DIR)
	$(call MAKE_DIR,$(BUILD_DIR)/$(HOSTTEST_DIR))
	$(HOSTCC) -O2 -Wall -Wextra -o $@ $<

# Exercise the actual RSA public operation and SHA-256/SHA-384-backed
# signature verification code rather than a test-only implementation.
$(BUILD_DIR)/$(HOSTTEST_DIR)/test_rsa_public.exe: \
		$(HOSTTEST_DIR)/test_rsa_public.c \
		$(KERNEL_DIR)/crypto/rsa.c \
		$(KERNEL_DIR)/crypto/sha256.c \
		$(KERNEL_DIR)/crypto/sha384.c | $(BUILD_DIR)
	$(call MAKE_DIR,$(BUILD_DIR)/$(HOSTTEST_DIR))
	$(HOSTCC) -O2 -Wall -Wextra -I . -o $@ $^

# make hosttests     - build and run every hosttest/*.c, stopping at the
#                      first failure. Each test's own main() returns the
#                      number of FAILs (0 on success).
# make run-hosttests - compatibility alias for make hosttests.
hosttests: $(HOSTTEST_BINS)
	$(if $(HOSTTEST_EMPTY),@echo SKIPPED empty test files - restore them from git: $(HOSTTEST_EMPTY))
	$(if $(POSIX_SHELL),@for test in $(HOSTTEST_BINS); do echo "=== $$test ==="; "./$$test" || exit 1; done,@for %%f in ($(subst /,\,$(HOSTTEST_BINS))) do (echo === %%f === & %%f || exit /b 1))
	@echo All hosttests passed.

run-hosttests: hosttests

# ---- Utilities -------------------------------------------------------
$(BUILD_DIR):
	$(call MAKE_DIR,$(BUILD_DIR))

# Removes the build output of every architecture and the host tools.
clean:
	$(if $(POSIX_SHELL),-rm -rf "$(BUILD_DIR)",-if exist "$(BUILD_DIR)" rmdir /s /q "$(BUILD_DIR)")

# ...and every disk image too.
fullclean: clean
	$(if $(POSIX_SHELL),-rm -f $(foreach a,$(ARCHES),"os-$(a).img"),$(foreach a,$(ARCHES),-if exist "os-$(a).img" del /q "os-$(a).img" &) rem)