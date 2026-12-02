/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef USER_LAYOUT_H
#define USER_LAYOUT_H

#include <stdint.h>
#include <stddef.h>

/* What an app can see. Every app runs at EL0 in a 2 MiB block at USER_APP_BASE
   plus one private 4 KiB page; everything else, the kernel included, is
   invisible to it (the page tables mark it EL1-only). All of the checks the
   kernel makes on pointers an app hands it are here and take the windows as a
   parameter, so hosttest/test_aarch64_user_layout.c can exercise them on
   ordinary host memory.

   Block layout (offsets from USER_APP_BASE):
     0x000000  app image (code, data, bss), up to USER_IMAGE_MAX
     0x0FF000  stub page: the system-call stubs and the app_api_t table
     0x100000  stack area, 1 MiB: argv strings at the bottom, seven 64 KiB
               stacks for spawned tasks above that, the main task's stack
               growing down from the top of the block. */

#ifndef AARCH64_APP_LOAD_ADDR
#define AARCH64_APP_LOAD_ADDR 0x04000000u
#endif
#define USER_APP_BASE        ((uintptr_t)AARCH64_APP_LOAD_ADDR)
#define USER_BLOCK_BYTES     0x200000u
#define USER_IMAGE_MAX       0xFF000u
#define USER_STUB_OFFSET     0xFF000u
#define USER_STUB_BYTES      0x1000u
#define USER_STACK_OFFSET    0x100000u
#define USER_ARGV_BYTES      0x1000u
#define USER_CHILD_STACK_BYTES 0x10000u
#define USER_MAX_CHILDREN    7

/* Every task has its own page here, backed by different memory per task. The
   same address as TASK_PRIVATE_VADDR on x86 and APP_PRIVATE_VADDR in
   sys/syscall.h, which apps use. */
#define USER_PRIVATE_VADDR   0x40000000u
#define USER_PAGE_BYTES      0x1000u

typedef struct
{
    uintptr_t base;
    size_t size;
} uwin_t;

/* Is [addr, addr + len) entirely inside one window? A zero-length range
   touches nothing and is always fine. Rejects ranges that wrap around the
   address space. */
static inline int uwin_contains(const uwin_t *w, int n, uintptr_t addr, size_t len)
{
    if (len == 0)
    {
        return 1;
    }
    if (addr + len < addr)
    {
        return 0;
    }
    for (int i = 0; i < n; i++)
    {
        if (addr >= w[i].base && addr + len <= w[i].base + w[i].size)
        {
            return 1;
        }
    }
    return 0;
}

/* Length of the NUL-terminated string at addr, or -1 if it runs out of the
   windows or is not terminated within `max` bytes (so a string cannot be
   used to walk the kernel off the end of the app's memory). */
static inline long uwin_strlen(const uwin_t *w, int n, uintptr_t addr, size_t max)
{
    for (size_t len = 0; len < max; len++)
    {
        if (!uwin_contains(w, n, addr + len, 1))
        {
            return -1;
        }
        if (((const char *)addr)[len] == '\0')
        {
            return (long)len;
        }
    }
    return -1;
}

/* One page short of the end of the block, so even a buffer on the very first
   stack frame can be validated for the full length the kernel might write
   to it (fs_stat writes up to FS_NAME_MAX bytes into the caller's buffer). */
static inline uintptr_t user_main_stack_top(void)
{
    return USER_APP_BASE + USER_BLOCK_BYTES - 0x1000u;
}

/* Top of the stack for spawned task number `child` (0 to 6). They sit in 64
   KiB slots above the argv area, below where the main stack can grow to. */
static inline uintptr_t user_child_stack_top(int child)
{
    return USER_APP_BASE + USER_STACK_OFFSET + (uintptr_t)USER_CHILD_STACK_BYTES * (uintptr_t)(child + 2);
}

/* Round-robin choice of the next task to run. state[] holds one entry per
   task slot; slot 0 is the shell and never competes. Returns the first READY
   slot after `cur`, wrapping, with `cur` itself considered last (so a task
   that yields alone gets itself back), or -1 if nothing is ready. */
#define TASK_UNUSED  0
#define TASK_READY   1
#define TASK_RUNNING 2
#define TASK_ZOMBIE  3

static inline int sched_pick(const uint8_t *state, int n, int cur)
{
    int m = n - 1;
    if (m < 1)
    {
        return -1;
    }
    for (int k = 1; k <= m; k++)
    {
        int idx = (cur >= 1) ? ((cur - 1 + k) % m) + 1 : k;
        if (state[idx] == TASK_READY)
        {
            return idx;
        }
    }
    return -1;
}

#endif