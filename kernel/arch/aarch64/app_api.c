/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* System calls for aarch64 apps. An app runs at EL0 and calls the functions
   in its app_api_t table; each is a stub that traps here with a number in x8.
   The behaviour matches the x86 syscalls in kernel/proc/syscall.c: output
   goes to the pipe while the shell is capturing a pipeline stage and to the
   terminal otherwise. The network entries exist so apps link and run, but
   report failure: this port has no network driver yet. */

#include "kernel/arch/aarch64/app_api.h"
#include "kernel/arch/aarch64/user_layout.h"
#include "kernel/arch/aarch64/user_sys.h"
#include "kernel/arch/aarch64/sched.h"
#include "kernel/arch/aarch64/keyboard_poll.h"
#include "filesys/fs.h"
#include "kernel/proc/pipe.h"
#include "kernel/ui/terminal.h"
#include "kernel/drivers/keyboard/keyboard.h"
#include "kernel/drivers/rtc/rtc.h"

/* What an app may give the kernel a pointer into. */
static const uwin_t windows[2] = {
    {USER_APP_BASE, USER_BLOCK_BYTES},
    {USER_PRIVATE_VADDR, USER_PAGE_BYTES},
};

static int ok_range(uint64_t addr, uint64_t len)
{
    return uwin_contains(windows, 2, (uintptr_t)addr, (size_t)len);
}

/* A NUL-terminated string within the app's memory, at most 1 KiB. */
static int ok_str(uint64_t addr)
{
    return uwin_strlen(windows, 2, (uintptr_t)addr, 1024) >= 0;
}

static void out_str(const char *s, uint32_t attr)
{
    if (pipe_active())
    {
        while (*s)
        {
            pipe_putchar(*s++);
        }
    }
    else
    {
        terminal_puts(s, attr);
    }
}

static void out_char(char c)
{
    if (pipe_active())
    {
        pipe_putchar(c);
    }
    else
    {
        terminal_putchar(c, TERMINAL_WHITE);
    }
}

/* Ctrl+C: noticed at the next system call. */
static void check_cancel(void)
{
    if (sched_cancel_pending())
    {
        terminal_puts("^C\n", TERMINAL_LIGHT_GREY);
        sched_kill_app(130);
    }
}

/* Waits for a key without hogging the CPU from other tasks of the app, and
   without ignoring Ctrl+C. */
static int wait_key(void)
{
    for (;;)
    {
        int c = kb_raw_getchar_nonblocking();
        if (c >= 0)
        {
            return c;
        }
        check_cancel();
        sched_yield();
    }
}

static long read_line(char *buf, int maxlen)
{
    int len = 0;
    for (;;)
    {
        int c = wait_key();
        if (c == '\n' || c == '\r')
        {
            out_char('\n');
            break;
        }
        else if (c == '\b')
        {
            if (len > 0)
            {
                len--;
                out_char('\b');
            }
        }
        else if (len < maxlen - 1)
        {
            buf[len++] = (char)c;
            out_char((char)c);
        }
    }
    buf[len] = '\0';
    return len;
}

long usys_dispatch(uint64_t nr, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4,
                   uint64_t a5)
{
    (void)a3;
    (void)a4;
    (void)a5;

    /* Every system call is a chance to read the keyboard and notice Ctrl+C,
       even for an app that never asks for input. */
    keyboard_poll();
    check_cancel();

    switch (nr)
    {
    case SYS_PUTS:
        if (!ok_str(a0))
        {
            return -1;
        }
        out_str((const char *)a0, TERMINAL_WHITE);
        return 0;

    case SYS_PUTCHAR:
        out_char((char)a0);
        return 0;

    case SYS_PUTS_COL:
        if (!ok_str(a0))
        {
            return -1;
        }
        out_str((const char *)a0, (uint32_t)a1);
        return 0;

    case SYS_FS_OPEN:
        if (!ok_str(a0))
        {
            return -1;
        }
        return fs_open((const char *)a0, (int)a1);

    case SYS_FS_READ:
        if (!ok_range(a1, (uint32_t)a2))
        {
            return -1;
        }
        return fs_read((int)a0, (void *)a1, (uint32_t)a2);

    case SYS_FS_WRITE:
        if (!ok_range(a1, (uint32_t)a2))
        {
            return -1;
        }
        return fs_write((int)a0, (const void *)a1, (uint32_t)a2);

    case SYS_FS_CLOSE:
        fs_close((int)a0);
        return 0;

    case SYS_FS_STAT:
        if (!ok_range(a1, FS_NAME_MAX) || !ok_range(a2, 4) || !ok_range(a3, 1))
        {
            return -1;
        }
        return fs_stat((int)a0, (char *)a1, (uint32_t *)a2, (uint8_t *)a3);

    case SYS_FS_INODE_COUNT:
        return fs_inode_count();

    case SYS_FS_GET_PARENT:
        if (!ok_str(a0) || !ok_range(a1, FS_NAME_MAX))
        {
            return -1;
        }
        fs_get_parent((const char *)a0, (char *)a1);
        return 0;

    case SYS_FS_DELETE:
        return ok_str(a0) ? fs_delete((const char *)a0) : -1;
    case SYS_FS_MKDIR:
        return ok_str(a0) ? fs_mkdir((const char *)a0) : -1;
    case SYS_FS_RMDIR:
        return ok_str(a0) ? fs_rmdir((const char *)a0) : -1;
    case SYS_FS_RRMDR:
        return ok_str(a0) ? fs_rrmdr((const char *)a0) : -1;
    case SYS_FS_ISDIR:
        return ok_str(a0) ? fs_isdir((const char *)a0) : 0;

    case SYS_GETCHAR:
        return wait_key();

    case SYS_READ_LINE:
        if ((int)a1 <= 0 || !ok_range(a0, (uint32_t)(int)a1))
        {
            return -1;
        }
        return read_line((char *)a0, (int)a1);

    case SYS_GET_TIME:
        if (!ok_range(a0, 9))
        {
            return -1;
        }
        rtc_format_time((char *)a0);
        return 0;

    case SYS_HAS_STDIN:
        return pipe_has_stdin();

    case SYS_READ_STDIN:
        if ((int)a1 <= 0 || !ok_range(a0, (uint32_t)(int)a1))
        {
            return -1;
        }
        return pipe_read_stdin((char *)a0, (int)a1);

    case SYS_SPAWN_TASK:
        /* The entry point must be inside the app's own code. */
        if (a0 < USER_APP_BASE || a0 >= USER_APP_BASE + USER_IMAGE_MAX)
        {
            return -1;
        }
        return sched_spawn((uintptr_t)a0, (uintptr_t)a1);

    case SYS_TASK_YIELD:
        sched_yield();
        return 0;

    case SYS_EXIT_TASK:
        sched_exit((int)a0);

    /* No network driver yet. dns_resolve and icmp_ping follow the kernel's
       convention of 1 for success and 0 for failure (apps test them as
       booleans); the rest return -1 or "closed". */
    case SYS_DNS_RESOLVE:
        return 0;
    case SYS_ICMP_PING:
        return 0;
    case SYS_HTTP_GET:
        return -1;
    case SYS_TCP_CONNECT:
        return -1;
    case SYS_TCP_SEND:
        return -1;
    case SYS_TCP_RECV:
        return 0;
    case SYS_TCP_CLOSE:
        return 0;
    case SYS_TCP_STATE:
        return (long)APP_TCP_CLOSED;
    case SYS_SSH_PROBE:
        return APP_SSH_PROBE_ERR_CONNECT;

    default:
        return -1;
    }
}

#define STUB(field, number) \
    dst->field = (__typeof__(dst->field))(stub_base + (uintptr_t)(number) * USER_STUB_SIZE)

void usys_fill_api(app_api_t *dst, uintptr_t stub_base)
{
    STUB(puts, SYS_PUTS);
    STUB(putchar, SYS_PUTCHAR);
    STUB(puts_col, SYS_PUTS_COL);
    STUB(fs_open, SYS_FS_OPEN);
    STUB(fs_read, SYS_FS_READ);
    STUB(fs_write, SYS_FS_WRITE);
    STUB(fs_close, SYS_FS_CLOSE);
    STUB(fs_stat, SYS_FS_STAT);
    STUB(fs_inode_count, SYS_FS_INODE_COUNT);
    STUB(fs_get_parent, SYS_FS_GET_PARENT);
    STUB(fs_delete, SYS_FS_DELETE);
    STUB(fs_mkdir, SYS_FS_MKDIR);
    STUB(fs_rmdir, SYS_FS_RMDIR);
    STUB(fs_rrmdr, SYS_FS_RRMDR);
    STUB(fs_isdir, SYS_FS_ISDIR);
    STUB(getchar, SYS_GETCHAR);
    STUB(read_line, SYS_READ_LINE);
    STUB(get_time, SYS_GET_TIME);
    STUB(has_stdin, SYS_HAS_STDIN);
    STUB(read_stdin, SYS_READ_STDIN);
    STUB(spawn_task, SYS_SPAWN_TASK);
    STUB(task_yield, SYS_TASK_YIELD);
    STUB(exit_task, SYS_EXIT_TASK);
    STUB(dns_resolve, SYS_DNS_RESOLVE);
    STUB(icmp_ping, SYS_ICMP_PING);
    STUB(http_get, SYS_HTTP_GET);
    STUB(tcp_connect, SYS_TCP_CONNECT);
    STUB(tcp_send, SYS_TCP_SEND);
    STUB(tcp_recv, SYS_TCP_RECV);
    STUB(tcp_close, SYS_TCP_CLOSE);
    STUB(tcp_state, SYS_TCP_STATE);
    STUB(ssh_probe, SYS_SSH_PROBE);

    dst->col_white = TERMINAL_WHITE;
    dst->col_green = TERMINAL_LIGHT_GREEN;
    dst->col_red = TERMINAL_LIGHT_RED;
    dst->col_blue = TERMINAL_LIGHT_BLUE;
    dst->col_grey = TERMINAL_LIGHT_GREY;
    dst->col_yellow = TERMINAL_YELLOW;
}