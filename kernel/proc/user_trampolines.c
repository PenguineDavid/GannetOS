/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Ring3-callable syscall trampolines. Everything in this file is placed
   in the .usertramp section (see linker.ld) and marked PAGE_USER at
   boot (kernel.c calls paging_mark_kernel_region_user over it) - it is
   the ONLY kernel-authored code a ring3 app is allowed to reach with a
   plain `call` instead of `int $0x80`, and it exists purely to turn
   that plain call into the real trap. Nothing here runs any differently
   whether it happens to execute at CPL0 or CPL3 - `int $0x80` works
   from either - so there is no ring3-specific logic to get wrong here,
   just argument marshalling from cdecl into the syscall register ABI
   (see kernel/proc/syscall.h).

   This is the ring3 app's ENTIRE view of the kernel: it never sees a
   real kernel function pointer, only these stubs - see loader.c's
   g_ring3_api, which is this file's other job. */

#include <sys/syscall.h>
#include "kernel/proc/syscall.h"
#include "kernel/ui/terminal.h"
#include <stdint.h>

#define USERTRAMP __attribute__((section(".usertramp")))

USERTRAMP static void t_puts(const char *s)
{
    asm volatile("int $0x80" : : "a"((uint32_t)(uintptr_t)SYS_PUTS), "b"((uint32_t)(uintptr_t)s) : "memory");
}

USERTRAMP static void t_putchar(char c)
{
    asm volatile("int $0x80" : : "a"((uint32_t)(uintptr_t)SYS_PUTCHAR), "b"((uint32_t)(uintptr_t)(uint8_t)c) : "memory");
}

USERTRAMP static void t_puts_col(const char *s, uint32_t attr)
{
    asm volatile("int $0x80" : : "a"((uint32_t)(uintptr_t)SYS_PUTS_COL), "b"((uint32_t)(uintptr_t)s), "c"(attr) : "memory");
}

USERTRAMP static int t_getchar(void)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_GETCHAR) : "memory");
    return (int)rc;
}

USERTRAMP static void t_task_yield(void)
{
    asm volatile("int $0x80" : : "a"((uint32_t)(uintptr_t)SYS_TASK_YIELD) : "memory");
}

USERTRAMP static void t_exit_task(void)
{
    asm volatile("int $0x80" : : "a"((uint32_t)(uintptr_t)SYS_EXIT_TASK) : "memory");
    for (;;)
    {
    } /* SYS_EXIT_TASK never returns; this is unreachable */
}

USERTRAMP static pid_t t_spawn_task(void (*entry)(void *arg), void *arg)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_SPAWN_TASK), "b"((uint32_t)(uintptr_t)entry), "c"((uint32_t)(uintptr_t)arg) : "memory");
    return (pid_t)rc;
}

/* ------------------------------------------------------------------ */
/* Filesystem/misc trampolines. Real syscalls now (kernel/proc/syscall.c), */
/* not stubs - each one just marshals cdecl args into the register ABI  */
/* and traps, same shape as the six above. */
/* ------------------------------------------------------------------ */

USERTRAMP static int t_fs_open(const char *path, int create)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_FS_OPEN), "b"((uint32_t)(uintptr_t)path), "c"((uint32_t)(uintptr_t)create) : "memory");
    return (int)rc;
}

USERTRAMP static ssize_t t_fs_read(int fd, void *buf, uint32_t len)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_FS_READ), "b"((uint32_t)(uintptr_t)fd), "c"((uint32_t)(uintptr_t)buf), "d"(len) : "memory");
    return (ssize_t)rc;
}

USERTRAMP static ssize_t t_fs_write(int fd, const void *buf, uint32_t len)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_FS_WRITE), "b"((uint32_t)(uintptr_t)fd), "c"((uint32_t)(uintptr_t)buf), "d"(len) : "memory");
    return (ssize_t)rc;
}

USERTRAMP static void t_fs_close(int fd)
{
    asm volatile("int $0x80" : : "a"((uint32_t)(uintptr_t)SYS_FS_CLOSE), "b"((uint32_t)(uintptr_t)fd) : "memory");
}

USERTRAMP static int t_fs_stat(int idx, char *name, uint32_t *size, uint8_t *type)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_FS_STAT), "b"((uint32_t)(uintptr_t)idx), "c"((uint32_t)(uintptr_t)name), "d"((uint32_t)(uintptr_t)size), "S"((uint32_t)(uintptr_t)type) : "memory");
    return (int)rc;
}

USERTRAMP static int t_fs_inode_count(void)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_FS_INODE_COUNT) : "memory");
    return (int)rc;
}

USERTRAMP static void t_fs_get_parent(const char *path, char *parent)
{
    asm volatile("int $0x80" : : "a"((uint32_t)(uintptr_t)SYS_FS_GET_PARENT), "b"((uint32_t)(uintptr_t)path), "c"((uint32_t)(uintptr_t)parent) : "memory");
}

USERTRAMP static int t_fs_delete(const char *path)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_FS_DELETE), "b"((uint32_t)(uintptr_t)path) : "memory");
    return (int)rc;
}

USERTRAMP static int t_fs_mkdir(const char *path)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_FS_MKDIR), "b"((uint32_t)(uintptr_t)path) : "memory");
    return (int)rc;
}

USERTRAMP static int t_fs_rmdir(const char *path)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_FS_RMDIR), "b"((uint32_t)(uintptr_t)path) : "memory");
    return (int)rc;
}

USERTRAMP static int t_fs_rrmdr(const char *path)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_FS_RRMDR), "b"((uint32_t)(uintptr_t)path) : "memory");
    return (int)rc;
}

USERTRAMP static int t_fs_isdir(const char *path)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_FS_ISDIR), "b"((uint32_t)(uintptr_t)path) : "memory");
    return (int)rc;
}

USERTRAMP static int t_read_line(char *buf, int maxlen)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_READ_LINE), "b"((uint32_t)(uintptr_t)buf), "c"((uint32_t)(uintptr_t)maxlen) : "memory");
    return (int)rc;
}

USERTRAMP static void t_get_time(char *buf)
{
    asm volatile("int $0x80" : : "a"((uint32_t)(uintptr_t)SYS_GET_TIME), "b"((uint32_t)(uintptr_t)buf) : "memory");
}

USERTRAMP static int t_has_stdin(void)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_HAS_STDIN) : "memory");
    return (int)rc;
}

USERTRAMP static int t_read_stdin(char *buf, int maxlen)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_READ_STDIN), "b"((uint32_t)(uintptr_t)buf), "c"((uint32_t)(uintptr_t)maxlen) : "memory");
    return (int)rc;
}

/* ------------------------------------------------------------------ */
/* Networking trampolines - same shape as everything above.            */
/* ------------------------------------------------------------------ */

USERTRAMP static int t_dns_resolve(const char *hostname, uint32_t *ip_out)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_DNS_RESOLVE), "b"((uint32_t)(uintptr_t)hostname), "c"((uint32_t)(uintptr_t)ip_out) : "memory");
    return (int)rc;
}

USERTRAMP static int t_icmp_ping(uint32_t dest_ip, uint16_t seq, uint32_t *rtt_ticks_out)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_ICMP_PING), "b"(dest_ip), "c"((uint32_t)(uintptr_t)seq), "d"((uint32_t)(uintptr_t)rtt_ticks_out) : "memory");
    return (int)rc;
}

USERTRAMP static int t_http_get(const char *host, uint16_t port, const char *path,
                                 char *body_buf, uint32_t body_buf_len)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_HTTP_GET), "b"((uint32_t)(uintptr_t)host),
                 "c"((uint32_t)(uintptr_t)port), "d"((uint32_t)(uintptr_t)path), "S"((uint32_t)(uintptr_t)body_buf),
                 "D"(body_buf_len) : "memory");
    return (int)rc;
}

USERTRAMP static int t_tcp_connect(uint32_t remote_ip, uint16_t remote_port)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_TCP_CONNECT), "b"(remote_ip),
                 "c"((uint32_t)(uintptr_t)remote_port) : "memory");
    return (int)rc;
}

USERTRAMP static int t_tcp_send(int handle, const void *data, uint16_t len)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_TCP_SEND), "b"((uint32_t)(uintptr_t)handle),
                 "c"((uint32_t)(uintptr_t)data), "d"((uint32_t)(uintptr_t)len) : "memory");
    return (int)rc;
}

USERTRAMP static uint16_t t_tcp_recv(int handle, void *buf, uint16_t buf_len)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_TCP_RECV), "b"((uint32_t)(uintptr_t)handle),
                 "c"((uint32_t)(uintptr_t)buf), "d"((uint32_t)(uintptr_t)buf_len) : "memory");
    return (uint16_t)rc;
}

USERTRAMP static void t_tcp_close(int handle)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_TCP_CLOSE), "b"((uint32_t)(uintptr_t)handle) : "memory");
    (void)rc;
}

USERTRAMP static app_tcp_state_t t_tcp_state(int handle)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_TCP_STATE), "b"((uint32_t)(uintptr_t)handle) : "memory");
    return (app_tcp_state_t)rc;
}

USERTRAMP static int t_ssh_probe(uint32_t remote_ip, uint16_t port, app_ssh_probe_result_t *out)
{
    uint32_t rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"((uint32_t)(uintptr_t)SYS_SSH_PROBE), "b"(remote_ip),
                 "c"((uint32_t)(uintptr_t)port), "d"((uint32_t)(uintptr_t)out) : "memory");
    return (int)rc;
}

/* This table and its function pointers are in the ring3-readable
   trampoline region; its entries are syscall stubs, not kernel APIs. */
app_api_t g_ring3_api __attribute__((section(".usertramp.data"))) = {
    .puts = t_puts,
    .putchar = t_putchar,
    .puts_col = t_puts_col,
    .fs_open = t_fs_open,
    .fs_read = t_fs_read,
    .fs_write = t_fs_write,
    .fs_close = t_fs_close,
    .fs_stat = t_fs_stat,
    .fs_inode_count = t_fs_inode_count,
    .fs_get_parent = t_fs_get_parent,
    .fs_delete = t_fs_delete,
    .fs_mkdir = t_fs_mkdir,
    .fs_rmdir = t_fs_rmdir,
    .fs_rrmdr = t_fs_rrmdr,
    .fs_isdir = t_fs_isdir,
    .getchar = t_getchar,
    .read_line = t_read_line,
    .get_time = t_get_time,
    .has_stdin = t_has_stdin,
    .read_stdin = t_read_stdin,
    .col_white = TERMINAL_WHITE,
    .col_green = TERMINAL_LIGHT_GREEN,
    .col_red = TERMINAL_LIGHT_RED,
    .col_blue = TERMINAL_LIGHT_BLUE,
    .col_grey = TERMINAL_LIGHT_GREY,
    .col_yellow = TERMINAL_YELLOW,
    .spawn_task = t_spawn_task,
    .task_yield = t_task_yield,
    .exit_task = t_exit_task,
    .dns_resolve = t_dns_resolve,
    .icmp_ping = t_icmp_ping,
    .http_get = t_http_get,
    .tcp_connect = t_tcp_connect,
    .tcp_send = t_tcp_send,
    .tcp_recv = t_tcp_recv,
    .tcp_close = t_tcp_close,
    .tcp_state = t_tcp_state,
    .ssh_probe = t_ssh_probe,
};