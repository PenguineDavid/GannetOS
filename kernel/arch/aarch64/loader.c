/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* aarch64 program loader: implements kernel/proc/loader.h's loader_exec().

   Apps are GannetOS flat executables (include/elf.h, made by tools/mkelf)
   linked at USER_APP_BASE. Running one means: find the file, copy it into the
   app's 2 MiB block (user_layout.h), zero its bss, put the system-call stubs
   and the app_api_t table in the block's stub page, lay out argv, make the
   instruction cache see the new code, and hand the block to the scheduler,
   which runs the app at EL0 in its own address space and returns when the
   app, and every task it spawned, has ended. */

#include "kernel/proc/loader.h"
#include "kernel/arch/aarch64/app_api.h"
#include "kernel/arch/aarch64/exec_path.h"
#include "kernel/arch/aarch64/sched.h"
#include "kernel/arch/aarch64/user_layout.h"
#include "kernel/arch/aarch64/user_sys.h"
#include "kernel/drivers/keyboard/keyboard.h"
#include "kernel/ui/terminal.h"
#include "filesys/fs.h"
#include "elf.h"

#define APP_BASE         USER_APP_BASE
#define APP_STACK_BASE   (USER_APP_BASE + USER_STACK_OFFSET)
#define APP_STUB_PAGE    (USER_APP_BASE + USER_STUB_OFFSET)
#define APP_API_OFFSET   0x400u          /* the app_api_t sits after the stubs in the stub page */
#define CACHE_LINE       64u

extern const uint8_t user_stubs_start[];
extern const uint8_t user_stubs_end[];

/* Debug aid for the Pi SError hunt (printed by exceptions.c in the register
   dump). An SError is asynchronous: the CPU reports it some time after the
   access that caused it, usually at the next barrier. sync_aborts() forces
   everything outstanding to complete and any pending abort to be taken right
   there, and only then records the stage number. So if the dump says
   "loader stage N", markers 1 to N passed cleanly and the culprit is the
   code between marker N and marker N+1. Stage 0 means the abort was already
   pending when try_exec() began, i.e. it predates the loader (the shell, the
   keyboard poll, the xHCI driver). */
volatile int loader_dbg_stage;

static inline void sync_aborts(int stage)
{
    __asm__ volatile("dsb sy\n isb" ::: "memory");
    loader_dbg_stage = stage;
}

/* Makes freshly written code executable: the CPU's data cache holds the new
   bytes but the instruction cache may still hold whatever ran here before. */
static void sync_code(uintptr_t start, uintptr_t bytes)
{
    uintptr_t end = start + bytes;
    for (uintptr_t p = start & ~(uintptr_t)(CACHE_LINE - 1); p < end; p += CACHE_LINE)
    {
        __asm__ volatile("dc cvau, %0" :: "r"(p) : "memory");
    }
    __asm__ volatile("dsb ish" ::: "memory");
    sync_aborts(5);                 /* after the data cache clean */
    __asm__ volatile("ic iallu" ::: "memory");
    __asm__ volatile("dsb ish\n isb" ::: "memory");
    sync_aborts(6);                 /* after the instruction cache invalidate */
}

/* Copies argv to the bottom of the stack area. Returns the new argc
   (arguments that do not fit are dropped) and points *out at the vector. */
static int stage_argv(int argc, char **argv, char ***out)
{
    uint8_t *area = (uint8_t *)APP_STACK_BASE;
    char **vec = (char **)area;
    size_t strings_at = ((size_t)(argc + 1) * sizeof(char *));
    int staged = 0;
    if (strings_at >= USER_ARGV_BYTES)
    {
        argc = 0;
    }
    for (int i = 0; i < argc; i++)
    {
        size_t len = 0;
        while (argv[i][len])
        {
            len++;
        }
        if (strings_at + len + 1 > USER_ARGV_BYTES)
        {
            break;
        }
        char *dst = (char *)(area + strings_at);
        for (size_t j = 0; j <= len; j++)
        {
            dst[j] = argv[i][j];
        }
        vec[i] = dst;
        strings_at += len + 1;
        staged++;
    }
    vec[staged] = 0;
    *out = vec;
    return staged;
}

static int try_exec(const char *path, int argc, char **argv)
{
    loader_dbg_stage = 0;
    sync_aborts(1);                 /* anything still pending here predates the loader */
    int fd = fs_open(path, 0);
    if (fd < 0)
    {
        return -1;
    }
    struct elf_header hdr;
    if (fs_read(fd, &hdr, sizeof(hdr)) != (int)sizeof(hdr) || hdr.magic != ELF_MAGIC)
    {
        fs_close(fd);
        return -1;
    }
    uint8_t *image = (uint8_t *)(uintptr_t)APP_BASE;
    int n = (int)fs_read(fd, image, USER_IMAGE_MAX);
    fs_close(fd);
    sync_aborts(2);                 /* after copying the image into the app block */
    if (!exec_header_ok(&hdr, n, USER_IMAGE_MAX))
    {
        terminal_puts("app too large or corrupt to load\n", TERMINAL_LIGHT_RED);
        return -1;
    }
    for (uint32_t i = (uint32_t)n; i < hdr.mem_size; i++)
    {
        image[i] = 0;
    }
    sync_aborts(3);                 /* after zeroing the bss */

    /* The stub page: the system-call stubs, then the api table pointing at them. */
    uint8_t *stub_page = (uint8_t *)APP_STUB_PAGE;
    size_t stub_bytes = (size_t)(user_stubs_end - user_stubs_start);
    for (size_t i = 0; i < stub_bytes; i++)
    {
        stub_page[i] = user_stubs_start[i];
    }
    app_api_t *api = (app_api_t *)(APP_STUB_PAGE + APP_API_OFFSET);
    usys_fill_api(api, APP_STUB_PAGE);
    sync_aborts(4);                 /* after writing the stub page and api table */
    sync_code(APP_BASE, USER_IMAGE_MAX + USER_STUB_BYTES);

    char **staged_argv;
    int staged_argc = stage_argv(argc, argv, &staged_argv);
    sync_aborts(7);                 /* after staging argv, just before the app starts */

    uintptr_t entry = APP_BASE + hdr.entry_offset;
    uintptr_t start_stub = APP_STUB_PAGE + (uintptr_t)SYS_COUNT * USER_STUB_SIZE;
    kb_set_raw_mode(1);
    int result = sched_run_app(start_stub, entry, staged_argc, (uintptr_t)staged_argv,
                               (uintptr_t)api, user_main_stack_top());
    kb_set_raw_mode(0);
    return result;
}

int loader_exec(const char *name, int argc, char **argv, const char *path_env, const char *cwd)
{
    static char candidates[EXEC_MAX_CANDIDATES][EXEC_PATH_MAX];
    int n = exec_candidates(name, cwd, path_env, candidates, EXEC_MAX_CANDIDATES);
    for (int i = 0; i < n; i++)
    {
        int r = try_exec(candidates[i], argc, argv);
        if (r != -1)
        {
            return r;
        }
    }
    return -1;
}

int wm_try_exec(const char *path, int argc, char **argv)
{
    (void)path;
    (void)argc;
    (void)argv;
    terminal_puts("window managers are not supported on aarch64 yet\n", TERMINAL_LIGHT_RED);
    return -1;
}

void loader_debug_inodes(void)
{
}