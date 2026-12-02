/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* See ssh.h for what this file does and does not cover yet. Tested
   structurally (padding-length bounds, total-length alignment,
   round-trip through pack/unpack) rather than against RFC test
   vectors, since RFC 4253 doesn't publish any for the framing itself
   - there's no fixed "correct answer" to check against the way
     there was for the crypto primitives, only invariants the spec
     requires. See hosttest/test_ssh_wire.c. */

#include "kernel/drivers/net/application_layer/ssh.h"
#include <string.h>
#include "kernel/drivers/net/transport_protocols/tcp.h"
#include "kernel/drivers/net/link_layer/ethernet.h"
#include "kernel/proc/task.h"
#include "kernel/drivers/pit/pit.h"

int ssh_scan_ident_line(const uint8_t *buf, size_t len, int *is_ident_line)
{
    size_t i;
    for (i = 0; i < len; i++)
    {
        if (buf[i] == '\n')
        {
            size_t line_len = i + 1;
            *is_ident_line = (line_len >= 4 && buf[0] == 'S' && buf[1] == 'S' && buf[2] == 'H' && buf[3] == '-');
            return (int)line_len;
        }
        if (i + 1 >= SSH_MAX_IDENT_LINE)
        {
            return -1; /* line has run past the RFC 4253 section 4.2 limit with no terminator - peer is malformed */
        }
    }
    return 0; /* no complete line yet - not an error, just need more bytes */
}

size_t ssh_pack_plain(const uint8_t *payload, size_t payload_len,
                       uint8_t *out_buf, size_t out_buf_len,
                       size_t block_size, ssh_random_fill_fn random_fill)
{
    size_t align = block_size > 8 ? block_size : 8; /* RFC 4253 section 6: multiple of cipher block size or 8, whichever is larger */

    /* Bytes before padding: the 4-byte packet_length field, the
       1-byte padding_length field, and the payload itself. */
    size_t before_pad = 4 + 1 + payload_len;

    size_t padding_len = align - (before_pad % align);
    if (padding_len < 4)
    {
        padding_len += align; /* RFC 4253 section 6: at least 4 bytes of padding, always */
    }
    if (padding_len > 255)
    {
        return 0; /* only possible with an unreasonably large block_size - not a case any negotiated cipher here produces */
    }

    size_t total_len = before_pad + padding_len;
    size_t min_total = block_size > 16 ? block_size : 16; /* RFC 4253 section 6: minimum packet size is 16 bytes or the cipher block size, whichever is larger */
    if (total_len < min_total)
    {
        /* Can't happen with the formula above (padding_len is always
           >= 4 and total_len is always >= before_pad + 4 >= 9, and
           the alignment step only ever grows it further toward
           min_total), but checked explicitly rather than assumed. */
        return 0;
    }
    if (total_len > out_buf_len)
    {
        return 0;
    }

    uint32_t packet_length = (uint32_t)(1 + payload_len + padding_len); /* everything except the packet_length field itself */
    out_buf[0] = (uint8_t)(packet_length >> 24);
    out_buf[1] = (uint8_t)(packet_length >> 16);
    out_buf[2] = (uint8_t)(packet_length >> 8);
    out_buf[3] = (uint8_t)(packet_length);
    out_buf[4] = (uint8_t)padding_len;

    for (size_t i = 0; i < payload_len; i++)
    {
        out_buf[5 + i] = payload[i];
    }

    if (random_fill)
    {
        random_fill(out_buf + 5 + payload_len, padding_len);
    }
    else
    {
        for (size_t i = 0; i < padding_len; i++)
        {
            out_buf[5 + payload_len + i] = 0; /* caller declined to supply entropy - zero padding is wrong per spec (SHOULD be random) but still parses correctly; not acceptable for real traffic-analysis resistance */
        }
    }

    return total_len;
}

const uint8_t *ssh_unpack_plain(const uint8_t *packet_buf, size_t packet_buf_len,
                                 size_t block_size, size_t *payload_len)
{
    size_t align = block_size > 8 ? block_size : 8;
    size_t min_total = block_size > 16 ? block_size : 16;

    if (packet_buf_len < min_total || packet_buf_len < 5)
    {
        return NULL;
    }
    if (packet_buf_len % align != 0)
    {
        return NULL;
    }

    uint32_t packet_length = ((uint32_t)packet_buf[0] << 24) | ((uint32_t)packet_buf[1] << 16) |
                              ((uint32_t)packet_buf[2] << 8) | (uint32_t)packet_buf[3];
    if (packet_length + 4 != packet_buf_len)
    {
        return NULL; /* declared length disagrees with what actually arrived - reject rather than guess */
    }

    uint8_t padding_len = packet_buf[4];
    if (padding_len < 4)
    {
        return NULL; /* RFC 4253 section 6 hard minimum */
    }
    if ((size_t)padding_len + 1 > packet_length)
    {
        return NULL; /* padding_length plus its own byte can't exceed packet_length, or the payload length below would underflow */
    }

    *payload_len = packet_length - 1 - padding_len;
    return packet_buf + 5;
}

size_t ssh_encode_string(uint8_t *out_buf, size_t out_buf_len, const uint8_t *data, size_t data_len)
{
    if (out_buf_len < 4 + data_len)
    {
        return 0;
    }
    out_buf[0] = (uint8_t)(data_len >> 24);
    out_buf[1] = (uint8_t)(data_len >> 16);
    out_buf[2] = (uint8_t)(data_len >> 8);
    out_buf[3] = (uint8_t)(data_len);
    for (size_t i = 0; i < data_len; i++)
    {
        out_buf[4 + i] = data[i];
    }
    return 4 + data_len;
}

const uint8_t *ssh_decode_string(const uint8_t *buf, size_t buf_len, size_t *out_len, size_t *consumed)
{
    if (buf_len < 4)
    {
        return NULL;
    }
    uint32_t len = ((uint32_t)buf[0] << 24) | ((uint32_t)buf[1] << 16) | ((uint32_t)buf[2] << 8) | (uint32_t)buf[3];
    if (buf_len - 4 < len)
    {
        return NULL;
    }
    *out_len = len;
    *consumed = 4 + len;
    return buf + 4;
}

size_t ssh_encode_mpint_unsigned(uint8_t *out_buf, size_t out_buf_len, const uint8_t *data, size_t data_len)
{
    size_t start = 0;
    while (start < data_len && data[start] == 0)
    {
        start++;
    }
    size_t sig_len = data_len - start;
    int needs_zero_pad = (sig_len > 0 && (data[start] & 0x80));
    size_t mpint_len = sig_len + (size_t)(needs_zero_pad ? 1 : 0);

    if (out_buf_len < 4 + mpint_len)
    {
        return 0;
    }
    out_buf[0] = (uint8_t)(mpint_len >> 24);
    out_buf[1] = (uint8_t)(mpint_len >> 16);
    out_buf[2] = (uint8_t)(mpint_len >> 8);
    out_buf[3] = (uint8_t)(mpint_len);
    size_t pos = 4;
    if (needs_zero_pad)
    {
        out_buf[pos++] = 0;
    }
    for (size_t i = 0; i < sig_len; i++)
    {
        out_buf[pos + i] = data[start + i];
    }
    return 4 + mpint_len;
}

/* Writes one name-list (an ssh_encode_string() of the given C
   string's bytes) at *pos, advancing *pos by however much was
   written. Returns 0 (leaving *pos unchanged) if it wouldn't fit,
   matching every other encode function here. */
static int write_name_list(uint8_t *out_buf, size_t out_buf_len, size_t *pos, const char *names)
{
    size_t n = ssh_encode_string(out_buf + *pos, out_buf_len - *pos, (const uint8_t *)names, strlen(names));
    if (n == 0)
    {
        return 0;
    }
    *pos += n;
    return 1;
}

size_t ssh_build_kexinit(const uint8_t cookie[16], const struct ssh_kexinit_lists *lists,
                          int first_kex_packet_follows, uint8_t *out_buf, size_t out_buf_len)
{
    if (out_buf_len < 1 + 16)
    {
        return 0;
    }
    size_t pos = 0;
    out_buf[pos++] = SSH_MSG_KEXINIT;
    for (int i = 0; i < 16; i++)
    {
        out_buf[pos + (size_t)i] = cookie[i];
    }
    pos += 16;

    const char *name_lists[10] = {
        lists->kex_algorithms,
        lists->server_host_key_algorithms,
        lists->encryption_algorithms_client_to_server,
        lists->encryption_algorithms_server_to_client,
        lists->mac_algorithms_client_to_server,
        lists->mac_algorithms_server_to_client,
        lists->compression_algorithms_client_to_server,
        lists->compression_algorithms_server_to_client,
        lists->languages_client_to_server,
        lists->languages_server_to_client,
    };
    for (int i = 0; i < 10; i++)
    {
        if (!write_name_list(out_buf, out_buf_len, &pos, name_lists[i]))
        {
            return 0;
        }
    }

    if (pos + 1 + 4 > out_buf_len)
    {
        return 0;
    }
    out_buf[pos++] = first_kex_packet_follows ? 1 : 0;
    out_buf[pos++] = 0; /* reserved uint32, always 0 - RFC 4253 section 7.1 */
    out_buf[pos++] = 0;
    out_buf[pos++] = 0;
    out_buf[pos++] = 0;

    return pos;
}

/* Reads one name-list field at *pos, advancing *pos past it and
   filling out. Returns 0 (leaving out and *pos untouched) if the
   buffer runs out first. */
static int read_name_list(const uint8_t *payload, size_t payload_len, size_t *pos, struct ssh_kexinit_field *out)
{
    size_t len, consumed;
    const uint8_t *p = ssh_decode_string(payload + *pos, payload_len - *pos, &len, &consumed);
    if (!p)
    {
        return 0;
    }
    out->data = p;
    out->len = len;
    *pos += consumed;
    return 1;
}

int ssh_parse_kexinit(const uint8_t *payload, size_t payload_len, struct ssh_kexinit_parsed *out)
{
    if (payload_len < 1 + 16 || payload[0] != SSH_MSG_KEXINIT)
    {
        return 0;
    }
    size_t pos = 1;
    for (int i = 0; i < 16; i++)
    {
        out->cookie[i] = payload[pos + (size_t)i];
    }
    pos += 16;

    struct ssh_kexinit_field *fields[10] = {
        &out->kex_algorithms,
        &out->server_host_key_algorithms,
        &out->encryption_algorithms_client_to_server,
        &out->encryption_algorithms_server_to_client,
        &out->mac_algorithms_client_to_server,
        &out->mac_algorithms_server_to_client,
        &out->compression_algorithms_client_to_server,
        &out->compression_algorithms_server_to_client,
        &out->languages_client_to_server,
        &out->languages_server_to_client,
    };
    for (int i = 0; i < 10; i++)
    {
        if (!read_name_list(payload, payload_len, &pos, fields[i]))
        {
            return 0;
        }
    }

    if (pos + 1 + 4 > payload_len)
    {
        return 0;
    }
    out->first_kex_packet_follows = payload[pos] != 0;
    /* the trailing 4-byte reserved field is read past but never
       inspected - RFC 4253 section 7.1 defines no meaning for it yet */

    return 1;
}

#define SSH_PROBE_RECV_BUF 1024
#define SSH_PROBE_TOTAL_TIMEOUT_TICKS 500 /* 5s at pit_init(100) - shorter than http_get's 10s since there's no response body to wait on, just two small protocol messages */

static void probe_cookie_fill(uint8_t cookie[16])
{
    /* NOT cryptographically random - the identical honesty tradeoff
       tcp.c's initial_seq() already makes, for the identical reason:
       this kernel has no CSPRNG yet. It's only acceptable here
       because ssh_handshake_probe() stops at KEXINIT and never
       proceeds to an actual encrypted session - RFC 4253 section
       7.1's reason for wanting a random cookie (so a passive
       observer can't recognise repeated key exchanges as the same
       pair of endpoints talking again) only matters once real
       sessions exist to be distinguished from each other, which
       isn't yet true of anything this kernel does. Revisit this
       the moment KEXINIT is used for anything beyond a probe. */
    uint32_t seed = pit_ticks();
    for (int i = 0; i < 16; i++)
    {
        seed = seed * 1103515245u + 12345u; /* simple LCG - just needs to look different byte to byte, not resist analysis */
        cookie[i] = (uint8_t)(seed >> 24);
    }
}

int ssh_handshake_probe(uint32_t remote_ip, uint16_t port, struct ssh_probe_result *out)
{
    out->peer_ident[0] = '\0';
    out->peer_kex_algorithms[0] = '\0';

    int handle = tcp_connect(remote_ip, port);
    if (handle < 0)
    {
        return SSH_PROBE_ERR_CONNECT;
    }

    tcp_send(handle, SSH_IDENT_STRING, (uint16_t)strlen(SSH_IDENT_STRING));

    uint8_t buf[SSH_PROBE_RECV_BUF];
    uint32_t buf_len = 0;
    uint32_t start = pit_ticks();
    int got_ident = 0;

    /* Phase 1: version exchange. Skip any pre-identification banner
       lines (RFC 4253 section 4.2 explicitly allows a server to send
       some) until the real "SSH-..." line arrives. */
    while (!got_ident)
    {
        if (buf_len < sizeof(buf))
        {
            buf_len += tcp_recv(handle, buf + buf_len, (uint16_t)(sizeof(buf) - buf_len));
        }

        int is_ident;
        int line_len = ssh_scan_ident_line(buf, buf_len, &is_ident);
        if (line_len > 0)
        {
            if (is_ident)
            {
                size_t save_len = (size_t)line_len;
                while (save_len > 0 && (buf[save_len - 1] == '\n' || buf[save_len - 1] == '\r'))
                {
                    save_len--;
                }
                if (save_len >= SSH_PROBE_IDENT_MAX)
                {
                    save_len = SSH_PROBE_IDENT_MAX - 1;
                }
                memcpy(out->peer_ident, buf, save_len);
                out->peer_ident[save_len] = '\0';
                got_ident = 1;
            }

            /* Shift out this line (banner or the real one) - anything
               after it already belongs to the next protocol message
               (the peer's own KEXINIT) and must be kept, not discarded. */
            uint32_t remaining = buf_len - (uint32_t)line_len;
            memmove(buf, buf + line_len, remaining);
            buf_len = remaining;
        }
        else if (line_len < 0)
        {
            tcp_close(handle);
            return SSH_PROBE_ERR_NO_IDENT;
        }

        if (!got_ident && buf_len == sizeof(buf))
        {
            tcp_close(handle); /* buffer exhausted with no complete line ever found - an unreasonably chatty or malformed peer */
            return SSH_PROBE_ERR_NO_IDENT;
        }

        tcp_state_t state = tcp_state(handle);
        if (!got_ident && (state == TCP_CLOSE_WAIT || state == TCP_CLOSED))
        {
            tcp_close(handle);
            return SSH_PROBE_ERR_NO_IDENT;
        }

        ethernet_poll();
        task_yield();
        if (!got_ident && pit_ticks() - start > SSH_PROBE_TOTAL_TIMEOUT_TICKS)
        {
            tcp_close(handle);
            return SSH_PROBE_ERR_NO_IDENT;
        }
    }

    /* Phase 2: send this kernel's own KEXINIT. */
    uint8_t cookie[16];
    probe_cookie_fill(cookie);
    struct ssh_kexinit_lists lists = {
        .kex_algorithms = "curve25519-sha256",
        .server_host_key_algorithms = "ssh-ed25519",
        .encryption_algorithms_client_to_server = "chacha20-poly1305@openssh.com",
        .encryption_algorithms_server_to_client = "chacha20-poly1305@openssh.com",
        .mac_algorithms_client_to_server = "",
        .mac_algorithms_server_to_client = "",
        .compression_algorithms_client_to_server = "none",
        .compression_algorithms_server_to_client = "none",
        .languages_client_to_server = "",
        .languages_server_to_client = "",
    };

    uint8_t kexinit_payload[512];
    size_t kexinit_len = ssh_build_kexinit(cookie, &lists, 0, kexinit_payload, sizeof(kexinit_payload));
    if (kexinit_len == 0)
    {
        tcp_close(handle);
        return SSH_PROBE_ERR_KEXINIT_SEND;
    }

    uint8_t packet[600];
    /* random_fill is NULL (zero-padded, not truly random) for the
       same reason probe_cookie_fill() above isn't a real CSPRNG -
       this never reaches an actual encrypted session, so the
       traffic-analysis resistance ssh_pack_plain()'s own doc comment
       flags as missing without real random padding doesn't apply yet. */
    size_t packet_len = ssh_pack_plain(kexinit_payload, kexinit_len, packet, sizeof(packet), 8, NULL);
    if (packet_len == 0)
    {
        tcp_close(handle);
        return SSH_PROBE_ERR_KEXINIT_SEND;
    }
    tcp_send(handle, packet, (uint16_t)packet_len);

    /* Phase 3: receive and parse the peer's KEXINIT. buf may already
       hold some or all of it - whatever arrived past the
       identification line was already shifted to the front of buf
       in phase 1 and is still sitting there. */
    start = pit_ticks();
    int got_kexinit = 0;
    while (!got_kexinit)
    {
        if (buf_len < sizeof(buf))
        {
            buf_len += tcp_recv(handle, buf + buf_len, (uint16_t)(sizeof(buf) - buf_len));
        }

        if (buf_len >= 5)
        {
            uint32_t declared = ((uint32_t)buf[0] << 24) | ((uint32_t)buf[1] << 16) | ((uint32_t)buf[2] << 8) | (uint32_t)buf[3];
            uint32_t total_needed = declared + 4;
            if (total_needed <= sizeof(buf) && buf_len >= total_needed)
            {
                size_t payload_len;
                const uint8_t *payload = ssh_unpack_plain(buf, total_needed, 8, &payload_len);
                if (!payload || payload_len < 1 || payload[0] != SSH_MSG_KEXINIT)
                {
                    tcp_close(handle);
                    return SSH_PROBE_ERR_KEXINIT_RECV;
                }
                struct ssh_kexinit_parsed parsed;
                if (!ssh_parse_kexinit(payload, payload_len, &parsed))
                {
                    tcp_close(handle);
                    return SSH_PROBE_ERR_KEXINIT_RECV;
                }
                size_t n = parsed.kex_algorithms.len;
                if (n >= SSH_PROBE_ALG_MAX)
                {
                    n = SSH_PROBE_ALG_MAX - 1;
                }
                memcpy(out->peer_kex_algorithms, parsed.kex_algorithms.data, n);
                out->peer_kex_algorithms[n] = '\0';
                got_kexinit = 1;
            }
        }

        if (!got_kexinit && buf_len == sizeof(buf))
        {
            tcp_close(handle); /* the peer's KEXINIT either never fully arrived or is larger than this probe can buffer */
            return SSH_PROBE_ERR_KEXINIT_RECV;
        }

        tcp_state_t state = tcp_state(handle);
        if (!got_kexinit && (state == TCP_CLOSE_WAIT || state == TCP_CLOSED))
        {
            tcp_close(handle);
            return SSH_PROBE_ERR_KEXINIT_RECV;
        }

        ethernet_poll();
        task_yield();
        if (!got_kexinit && pit_ticks() - start > SSH_PROBE_TOTAL_TIMEOUT_TICKS)
        {
            tcp_close(handle);
            return SSH_PROBE_ERR_KEXINIT_RECV;
        }
    }

    tcp_close(handle);
    return SSH_PROBE_OK;
}