/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef SYS_SYSCALL_H
#define SYS_SYSCALL_H

#include <stdint.h>
#include <sys/types.h>

/* Stage 3 (actual isolation): every task - including whichever task is
   running the currently-loaded app - has its own 4KB page mapped at this
   SAME virtual address, backed by a DIFFERENT physical frame per task.
   Just dereference it directly, e.g.
     volatile uint32_t *p = (volatile uint32_t *)APP_PRIVATE_VADDR;
   No syscall needed to use it - the mapping is already live for whichever
   task is currently executing. MUST match TASK_PRIVATE_VADDR in
   kernel/task.h. */
#define APP_PRIVATE_VADDR 0x40000000u

/* Mirrors kernel/drivers/net/transport_protocols/tcp.h's tcp_state_t
   exactly, position for position - that header is kernel-internal
   and not something ring3 app code can include, so this is a
   deliberate duplicate, not an independent definition. If
   tcp_state_t ever gains, loses, or reorders a value, this enum must
   be updated to match or app_api_t's tcp_state() will silently
   report the wrong state to every app that calls it. */
typedef enum
{
    APP_TCP_CLOSED = 0,
    APP_TCP_LISTEN,
    APP_TCP_SYN_SENT,
    APP_TCP_SYN_RECEIVED,
    APP_TCP_ESTABLISHED,
    APP_TCP_FIN_WAIT_1,
    APP_TCP_FIN_WAIT_2,
    APP_TCP_CLOSE_WAIT,
    APP_TCP_LAST_ACK
} app_tcp_state_t;

/* Mirrors kernel/drivers/net/application_layer/ssh.h's struct
   ssh_probe_result and SSH_PROBE_* codes exactly, for the same
   reason app_tcp_state_t mirrors tcp_state_t above - that header is
   kernel-internal. Keep both directions in sync. */
#define APP_SSH_PROBE_OK                0
#define APP_SSH_PROBE_ERR_CONNECT      -1
#define APP_SSH_PROBE_ERR_NO_IDENT     -2
#define APP_SSH_PROBE_ERR_KEXINIT_SEND -3
#define APP_SSH_PROBE_ERR_KEXINIT_RECV -4

typedef struct
{
    char peer_ident[256];
    char peer_kex_algorithms[64];
} app_ssh_probe_result_t;

typedef struct
{
    void (*puts)(const char *s);
    void (*putchar)(char c);
    void (*puts_col)(const char *s, uint32_t attr);

    int (*fs_open)(const char *path, int create);
    ssize_t (*fs_read)(int fd, void *buf, uint32_t len);
    ssize_t (*fs_write)(int fd, const void *buf, uint32_t len);
    void (*fs_close)(int fd);
    int (*fs_stat)(int idx, char *name, uint32_t *size, uint8_t *type);
    int (*fs_inode_count)(void);
    void (*fs_get_parent)(const char *path, char *parent);
    int (*fs_delete)(const char *path);
    int (*fs_mkdir)(const char *path);
    int (*fs_rmdir)(const char *path);
    int (*fs_rrmdr)(const char *path);
    int (*fs_isdir)(const char *path);

    int (*getchar)(void);
    int (*read_line)(char *buf, int maxlen);
    void (*get_time)(char *buf);

    // ---- Piping ----
    // True if this app is running as a non-first stage of a shell
    // pipeline (e.g. "producer | thisapp") and has piped-in input
    // waiting - check this before read_stdin() if the app wants to
    // behave differently depending on whether anything was piped in at
    // all (versus just getting an empty read right away).
    int (*has_stdin)(void);
    // Reads up to maxlen-1 bytes of the piped-in data into buf,
    // null-terminated, continuing from wherever the last call to this
    // left off (so repeated calls drain it incrementally, not re-read
    // from the start). Returns the number of bytes written - 0 once
    // the piped input is exhausted, or immediately if has_stdin() is
    // false. This is the previous pipeline stage's own output, captured
    // via the SAME pipe_active()/pipe_putchar() mechanism that
    // puts/putchar/puts_col already check - see kernel/pipe.c.
    int (*read_stdin)(char *buf, int maxlen);

    // Colors are now 32-bit RGB values
    uint32_t col_white;
    uint32_t col_green;
    uint32_t col_red;
    uint32_t col_blue;
    uint32_t col_grey;
    uint32_t col_yellow;

    // ---- Stage 3: actual isolation ----
    // Creates a new task running entry(arg), same as the kernel's own
    // task_create - see APP_PRIVATE_VADDR above for how to actually
    // observe it having its own private memory. Returns the task id
    // (>= 0), or -1 if the task/directory/frame pool is exhausted.
    pid_t (*spawn_task)(void (*entry)(void *arg), void *arg);
    // Voluntarily gives up the CPU to another READY task, if any.
    void (*task_yield)(void);
    // Ends the CALLING task. Never returns. Call this from a spawned
    // task's entry function once it's done - not from the main app
    // (returning from app_main ends the app normally instead).
    void (*exit_task)(void);

    // ---- Networking ----
    // Resolves hostname (a dotted-decimal IPv4 literal, e.g.
    // "10.0.2.2", or a real DNS name, e.g. "google.com") to an IPv4
    // address in *ip_out (host byte order - e.g. print it as
    // (ip>>24)&0xFF . (ip>>16)&0xFF . (ip>>8)&0xFF . ip&0xFF). Blocks
    // for up to a few seconds if an actual DNS query is needed.
    // Returns 1 on success, 0 on failure/timeout/NXDOMAIN.
    int (*dns_resolve)(const char *hostname, uint32_t *ip_out);
    // Sends one ICMP echo request to dest_ip and blocks for up to a
    // couple of seconds for a matching reply. seq distinguishes
    // successive pings in the same session (see apps/ping.c). On
    // success, rtt_ticks_out (if non-NULL) receives the round-trip
    // time in PIT ticks - kernel.c's pit_init() call sets ticks per
    // second (100 as of this writing, so multiply by 10 for ms).
    // Returns 1 on a reply, 0 on timeout.
    int (*icmp_ping)(uint32_t dest_ip, uint16_t seq, uint32_t *rtt_ticks_out);
    // Performs one blocking HTTP/1.1 GET request for path on host (a
    // hostname or a dotted-decimal literal - resolved via dns_resolve())
    // at port, and copies up to body_buf_len-1 bytes of the RESPONSE
    // BODY (headers stripped) into body_buf, null-terminated (pass
    // NULL/0 to discard the body and just get the status code). See
    // kernel/drivers/net/application_layer/http.h's own doc comment for
    // the full behaviour (Connection: close, no chunked-encoding
    // decoding, etc). Returns the HTTP status code (e.g. 200, 404) on
    // success. Negative on failure before any status line was received:
    // -1 DNS resolution failed, -2 the TCP connection failed or was
    // refused, -3 no valid HTTP response arrived before the connection
    // closed or the overall timeout was reached.
    int (*http_get)(const char *host, uint16_t port, const char *path,
                    char *body_buf, uint32_t body_buf_len);
    // Actively opens a TCP connection to remote_ip:remote_port,
    // blocking (internally pumping the network stack and yielding,
    // same as icmp_ping()/http_get() above) for up to a few seconds
    // for the handshake to finish. Returns a handle >= 0 on success,
    // or -1 on timeout or an explicit refusal (a RST came back). Raw
    // TCP, not HTTP - this is what a protocol like SSH needs that
    // http_get()'s all-in-one request/response wrapper doesn't fit.
    int (*tcp_connect)(uint32_t remote_ip, uint16_t remote_port);
    // Sends len bytes on handle, blocking until they're acknowledged
    // (see kernel/drivers/net/transport_protocols/tcp.h's tcp_send()
    // for exactly what that means - one segment in flight at a time).
    // Returns the number of bytes actually sent; less than len only
    // means the connection died or a send timed out partway through.
    int (*tcp_send)(int handle, const void *data, uint16_t len);
    // Non-blocking: copies up to buf_len bytes of whatever's arrived
    // on handle into buf and returns how many bytes were copied - 0
    // means nothing is waiting right now, not that the connection is
    // dead (check tcp_state() for that).
    uint16_t (*tcp_recv)(int handle, void *buf, uint16_t buf_len);
    // Starts closing handle (sends a FIN). Does not free the handle
    // immediately - poll tcp_state() for APP_TCP_CLOSED to know the
    // close actually finished.
    void (*tcp_close)(int handle);
    // Returns handle's current connection state - see app_tcp_state_t
    // below.
    app_tcp_state_t (*tcp_state)(int handle);

    // Connects to remote_ip:port and performs the SSH version
    // exchange plus one KEXINIT round trip (this kernel's own
    // KEXINIT out, the peer's KEXINIT parsed back) - then closes the
    // connection. This is transport-layer plumbing ONLY: no key
    // exchange, no encryption, no authentication happens, and none
    // of that is implemented yet - don't mistake a successful probe
    // for a working SSH session. Returns APP_SSH_PROBE_OK on a clean
    // round trip (out is filled with whatever was received along
    // the way regardless of the return value - check the return
    // value, not whether out looks empty), or one of the
    // APP_SSH_PROBE_ERR_* codes above.
    int (*ssh_probe)(uint32_t remote_ip, uint16_t port, app_ssh_probe_result_t *out);
} app_api_t;

typedef int (*app_entry_t)(int argc, char **argv, app_api_t *api);

#endif