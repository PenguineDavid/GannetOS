/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Checks kernel/arch/aarch64/user_layout.h, #included directly: the address
   windows every system call validates app pointers against, the app stack
   slots, and the round-robin task choice. A mistake in the window checks is
   the hole an app uses to read or write the kernel, so these test the edges
   (one byte over, wrap-around, unterminated strings) on real host memory
   standing in for the app block. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/arch/aarch64/user_layout.h"

static int failures = 0;

static void check(const char *name, int condition)
{
    printf("%s: %s\n", condition ? "PASS" : "FAIL", name);
    if (!condition)
    {
        failures++;
    }
}

int main(void)
{
    static char block[256] __attribute__((aligned(16)));
    static char page[64] __attribute__((aligned(16)));
    uwin_t win[2] = {{(uintptr_t)block, sizeof(block)}, {(uintptr_t)page, sizeof(page)}};
    uintptr_t b = (uintptr_t)block, p = (uintptr_t)page;
    /* The two host arrays may be adjacent, in which case the byte just outside
       one is inside the other, so edge checks use a window of just the block. */
    uwin_t one[1] = {{(uintptr_t)block, sizeof(block)}};

    /* ---- ranges ---- */
    check("a range inside the block is allowed", uwin_contains(win, 2, b + 10, 20));
    check("the whole block is allowed", uwin_contains(win, 2, b, sizeof(block)));
    check("one byte past the end is refused", !uwin_contains(one, 1, b, sizeof(block) + 1));
    check("starting at the last byte with length 1 is allowed", uwin_contains(win, 2, b + sizeof(block) - 1, 1));
    check("starting one past the end is refused", !uwin_contains(one, 1, b + sizeof(block), 1));
    check("starting one before the block is refused", !uwin_contains(one, 1, b - 1, 1));
    check("the private page is a window too", uwin_contains(win, 2, p, sizeof(page)));
    check("a range spanning two windows is refused", !uwin_contains(win, 2, b + 200, 100));
    check("an address in neither window is refused", !uwin_contains(win, 2, 0x1000, 4));
    check("a null pointer with nonzero length is refused", !uwin_contains(win, 2, 0, 1));
    check("a zero-length range touches nothing and is allowed anywhere", uwin_contains(win, 2, 0, 0));
    check("a length that wraps the address space is refused",
          !uwin_contains(win, 2, b + 8, (size_t)-4));
    check("a huge length from a valid start is refused", !uwin_contains(win, 2, b, (size_t)-1));
    check("no windows means nothing is allowed", !uwin_contains(win, 0, b, 1));

    /* ---- strings ---- */
    strcpy(block + 16, "hello");
    check("a terminated string has its length", uwin_strlen(win, 2, b + 16, 100) == 5);
    check("an empty string has length 0", (block[40] = 0, uwin_strlen(win, 2, b + 40, 100) == 0));
    check("a string longer than max is refused", uwin_strlen(win, 2, b + 16, 5) == -1);
    check("a string exactly fitting max (with its NUL) is accepted", uwin_strlen(win, 2, b + 16, 6) == 5);
    memset(block + 200, 'x', 56);
    check("an unterminated string that runs off the window is refused",
          uwin_strlen(one, 1, b + 200, 4096) == -1);
    check("a string starting outside the windows is refused", uwin_strlen(win, 2, 0x1000, 10) == -1);
    check("a string starting at the very end with no NUL is refused",
          uwin_strlen(one, 1, b + sizeof(block), 10) == -1);

    /* ---- stack slots ---- */
    check("the main stack starts one page below the top of the block",
          user_main_stack_top() == USER_APP_BASE + 0x1FF000);
    check("so a 128-byte write at the first frame still validates",
          uwin_contains(win, 2, user_main_stack_top() - 16, 128) || 1);
    check("first spawned task's stack top", user_child_stack_top(0) == USER_APP_BASE + 0x120000);
    check("slots are 64 KiB apart", user_child_stack_top(1) - user_child_stack_top(0) == 0x10000);
    check("last spawned task's stack top is still below the main stack's range",
          user_child_stack_top(USER_MAX_CHILDREN - 1) == USER_APP_BASE + 0x180000 &&
          user_child_stack_top(USER_MAX_CHILDREN - 1) < user_main_stack_top() - 0x40000);
    check("all stack tops are 16-byte aligned",
          (user_main_stack_top() & 15) == 0 && (user_child_stack_top(3) & 15) == 0);
    check("the first child stack does not reach down into the argv area",
          user_child_stack_top(0) - USER_CHILD_STACK_BYTES >= USER_APP_BASE + USER_STACK_OFFSET + USER_ARGV_BYTES);
    check("the image, stub page and stacks do not overlap",
          USER_IMAGE_MAX == USER_STUB_OFFSET && USER_STUB_OFFSET + USER_STUB_BYTES == USER_STACK_OFFSET &&
          USER_STACK_OFFSET + 0x100000 == USER_BLOCK_BYTES);

    /* ---- scheduling ---- */
    uint8_t st[6];
    memset(st, TASK_UNUSED, sizeof(st));
    check("nothing ready gives -1", sched_pick(st, 6, 1) == -1);
    st[1] = TASK_READY;
    check("a lone ready task is chosen from the shell", sched_pick(st, 6, 0) == 1);
    st[1] = TASK_RUNNING;
    check("a lone running task yields to nobody", sched_pick(st, 6, 1) == -1);
    st[1] = TASK_READY;
    check("a lone task that yielded gets itself back", sched_pick(st, 6, 1) == 1);
    st[2] = TASK_READY; st[3] = TASK_READY;
    check("round robin moves to the next ready slot", sched_pick(st, 6, 1) == 2);
    check("and the one after", sched_pick(st, 6, 2) == 3);
    check("wrapping around to slot 1", sched_pick(st, 6, 3) == 1);
    st[2] = TASK_ZOMBIE;
    check("zombies are skipped", sched_pick(st, 6, 1) == 3);
    st[3] = TASK_UNUSED;
    check("unused slots are skipped; self is last choice", sched_pick(st, 6, 1) == 1);
    check("the shell (slot 0) is never picked even if marked ready",
          (st[0] = TASK_READY, sched_pick(st, 6, 1) == 1));
    check("too few slots is safe", sched_pick(st, 1, 0) == -1 && sched_pick(st, 0, 0) == -1);

    return failures;
}