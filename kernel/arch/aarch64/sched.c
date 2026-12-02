/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Cooperative task scheduler for EL0 apps. See sched.h. */

#include "kernel/arch/aarch64/sched.h"
#include "kernel/arch/aarch64/mmu.h"
#include "kernel/arch/aarch64/user_layout.h"

#define MAX_TASKS    9              /* slot 0 is the shell, 1 the app's first task, 2..8 spawned */
#define KSTACK_BYTES 32768
#define PRIV_POOL    0x05000000UL   /* one 4 KiB private page per slot, above the app block */

typedef struct
{
    uint64_t ksp;          /* saved kernel stack pointer while not running */
    uint64_t ttbr0;
    uint64_t pc, usp;      /* where and on what stack the task starts at EL0 */
    uint64_t saved_usp;    /* its EL0 stack pointer while another task runs */
    uint64_t x0, x1, x2, x3;
    uint8_t is_main;
    /* q0..q31 (512 bytes), then FPCR and FPSR. The kernel never touches the FP
       registers, so whatever an EL0 task left in them is still there at a
       switch. */
    uint8_t fx[528] __attribute__((aligned(16)));
} task_t;

static task_t tasks[MAX_TASKS];
static uint8_t task_state[MAX_TASKS];
static uint8_t kstacks[MAX_TASKS][KSTACK_BYTES] __attribute__((aligned(16)));
static int current;
static int inited;
static volatile int cancel_flag;
static volatile int app_active;
static int app_status;
static uintptr_t task_start_va;

extern void ctx_switch(uint64_t *old_ksp, uint64_t new_ksp);
extern void enter_el0(uint64_t pc, uint64_t user_sp, uint64_t x0, uint64_t x1, uint64_t x2,
                      uint64_t x3, uint64_t kernel_stack_top);

static void fp_save(uint8_t *b)
{
    __asm__ volatile(
        "stp q0,  q1,  [%0, #0]\n"   "stp q2,  q3,  [%0, #32]\n"
        "stp q4,  q5,  [%0, #64]\n"  "stp q6,  q7,  [%0, #96]\n"
        "stp q8,  q9,  [%0, #128]\n" "stp q10, q11, [%0, #160]\n"
        "stp q12, q13, [%0, #192]\n" "stp q14, q15, [%0, #224]\n"
        "stp q16, q17, [%0, #256]\n" "stp q18, q19, [%0, #288]\n"
        "stp q20, q21, [%0, #320]\n" "stp q22, q23, [%0, #352]\n"
        "stp q24, q25, [%0, #384]\n" "stp q26, q27, [%0, #416]\n"
        "stp q28, q29, [%0, #448]\n" "stp q30, q31, [%0, #480]\n"
        "mrs x1, fpcr\n" "mrs x2, fpsr\n" "add x3, %0, #512\n" "stp x1, x2, [x3]\n"
        :: "r"(b) : "x1", "x2", "x3", "memory");
}

static void fp_restore(const uint8_t *b)
{
    __asm__ volatile(
        "ldp q0,  q1,  [%0, #0]\n"   "ldp q2,  q3,  [%0, #32]\n"
        "ldp q4,  q5,  [%0, #64]\n"  "ldp q6,  q7,  [%0, #96]\n"
        "ldp q8,  q9,  [%0, #128]\n" "ldp q10, q11, [%0, #160]\n"
        "ldp q12, q13, [%0, #192]\n" "ldp q14, q15, [%0, #224]\n"
        "ldp q16, q17, [%0, #256]\n" "ldp q18, q19, [%0, #288]\n"
        "ldp q20, q21, [%0, #320]\n" "ldp q22, q23, [%0, #352]\n"
        "ldp q24, q25, [%0, #384]\n" "ldp q26, q27, [%0, #416]\n"
        "ldp q28, q29, [%0, #448]\n" "ldp q30, q31, [%0, #480]\n"
        "add x3, %0, #512\n" "ldp x1, x2, [x3]\n" "msr fpcr, x1\n" "msr fpsr, x2\n"
        :: "r"(b) : "x1", "x2", "x3", "memory");
}

static void sched_init_once(void)
{
    if (inited)
    {
        return;
    }
    inited = 1;
    current = 0;
    task_state[0] = TASK_RUNNING;
    tasks[0].ttbr0 = mmu_kernel_ttbr0();
}

static uint64_t kstack_top(int idx)
{
    return (uint64_t)(uintptr_t)&kstacks[idx][KSTACK_BYTES];
}

/* The first thing a new task runs, on its own kernel stack, reached by the
   `ret` at the end of ctx_switch. It never returns: it drops to EL0. */
static void task_boot(void) __attribute__((noreturn));
static void task_boot(void)
{
    task_t *t = &tasks[current];
    enter_el0(t->pc, t->usp, t->x0, t->x1, t->x2, t->x3, kstack_top(current));
    for (;;)
    {
    }
}

static void release_slot(int idx)
{
    if (task_state[idx] != TASK_UNUSED)
    {
        mmu_aspace_destroy(tasks[idx].ttbr0);
        task_state[idx] = TASK_UNUSED;
    }
}

/* Builds a task in slot idx that will start at EL0 at `pc` with the given
   registers. Returns 0, or -1 if no address space is left. */
static int make_task(int idx, uint64_t pc, uint64_t usp, uint64_t x0, uint64_t x1,
                     uint64_t x2, uint64_t x3, int is_main)
{
    volatile uint8_t *priv = (volatile uint8_t *)(PRIV_POOL + (uintptr_t)idx * USER_PAGE_BYTES);
    for (unsigned i = 0; i < USER_PAGE_BYTES; i++)
    {
        priv[i] = 0;
    }
    uint64_t ttbr0 = mmu_aspace_create(USER_APP_BASE, (uint64_t)(uintptr_t)priv);
    if (!ttbr0)
    {
        return -1;
    }
    task_t *t = &tasks[idx];
    t->ttbr0 = ttbr0;
    t->pc = pc;
    t->usp = usp;
    t->x0 = x0;
    t->x1 = x1;
    t->x2 = x2;
    t->x3 = x3;
    t->is_main = (uint8_t)is_main;
    for (unsigned i = 0; i < sizeof(t->fx); i++)
    {
        t->fx[i] = 0;
    }
    /* A frame as ctx_switch leaves one, whose return address is task_boot. */
    uint64_t *frame = (uint64_t *)(uintptr_t)(kstack_top(idx) - 112);
    for (int i = 0; i < 14; i++)
    {
        frame[i] = 0;
    }
    frame[11] = (uint64_t)(uintptr_t)task_boot;   /* the saved x30 */
    t->ksp = (uint64_t)(uintptr_t)frame;
    task_state[idx] = TASK_READY;
    return 0;
}

/* Runs task `next`. The caller has already set the state of the task it is
   leaving (READY if it can run again, ZOMBIE if it is finished). */
static void switch_to(int next)
{
    int prev = current;
    task_state[next] = TASK_RUNNING;
    fp_save(tasks[prev].fx);
    /* SP_EL0 is the app's own stack pointer. It is a separate CPU register,
       not part of the exception frame, so it belongs to whichever task last
       ran and would be handed to the next one if not saved here. (A task
       starting for the first time sets its own in enter_el0.) */
    uint64_t usp;
    __asm__ volatile("mrs %0, sp_el0" : "=r"(usp));
    tasks[prev].saved_usp = usp;
    mmu_switch(tasks[next].ttbr0);
    fp_restore(tasks[next].fx);
    current = next;
    ctx_switch(&tasks[prev].ksp, tasks[next].ksp);
    /* Resumed: this task is running again, so give it its stack pointer back. */
    __asm__ volatile("msr sp_el0, %0" :: "r"(tasks[prev].saved_usp) : "memory");
}

int sched_run_app(uintptr_t start_stub, uintptr_t app_entry, int argc, uintptr_t argv,
                  uintptr_t api, uintptr_t stack_top)
{
    sched_init_once();
    task_start_va = start_stub;
    cancel_flag = 0;
    app_status = 0;
    if (make_task(1, start_stub, stack_top, (uint64_t)argc, argv, api, app_entry, 1) != 0)
    {
        return -1;
    }
    app_active = 1;
    task_state[0] = TASK_READY;       /* the shell, waiting here */
    switch_to(1);
    /* Back: the app is over. */
    app_active = 0;
    for (int i = 1; i < MAX_TASKS; i++)
    {
        release_slot(i);
    }
    return app_status;
}

int sched_spawn(uintptr_t entry, uintptr_t arg)
{
    for (int i = 2; i < MAX_TASKS; i++)
    {
        if (task_state[i] == TASK_ZOMBIE)
        {
            release_slot(i);          /* reuse the slot of a finished task */
        }
    }
    for (int i = 2; i < MAX_TASKS; i++)
    {
        if (task_state[i] == TASK_UNUSED)
        {
            if (make_task(i, task_start_va, user_child_stack_top(i - 2), (uint64_t)arg, 0, 0,
                          (uint64_t)entry, 0) != 0)
            {
                return -1;
            }
            return i;
        }
    }
    return -1;
}

void sched_yield(void)
{
    int cur = current;
    task_state[cur] = TASK_READY;
    int next = sched_pick(task_state, MAX_TASKS, cur);
    if (next < 0 || next == cur)
    {
        task_state[cur] = TASK_RUNNING;
        return;
    }
    switch_to(next);
}

void sched_kill_app(int status)
{
    for (int i = 1; i < MAX_TASKS; i++)
    {
        if (task_state[i] != TASK_UNUSED)
        {
            task_state[i] = TASK_ZOMBIE;
        }
    }
    app_status = status;
    switch_to(0);
    for (;;)
    {
        __asm__ volatile("wfe");
    }
}

void sched_exit(int status)
{
    if (tasks[current].is_main)
    {
        sched_kill_app(status);
    }
    task_state[current] = TASK_ZOMBIE;
    int next = sched_pick(task_state, MAX_TASKS, current);
    if (next < 0)
    {
        sched_kill_app(0);
    }
    switch_to(next);
    for (;;)
    {
        __asm__ volatile("wfe");
    }
}

void task_request_cancel(void)
{
    if (app_active)
    {
        cancel_flag = 1;
    }
}

int sched_cancel_pending(void)
{
    int f = cancel_flag;
    cancel_flag = 0;
    return f;
}