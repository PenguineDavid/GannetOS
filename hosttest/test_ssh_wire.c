/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Host-testable checks for kernel/drivers/net/application_layer/ssh.c.
   Same duplication rationale as test_net_wire.c and the
   test_crypto_*.c files: no -I search path into kernel/ in the
   hosttest build, so this is a standalone copy, not an #include. */

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>

#define SSH_MAX_IDENT_LINE 255

static int ssh_scan_ident_line(const uint8_t *buf, size_t len, int *is_ident_line)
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
            return -1;
        }
    }
    return 0;
}

typedef void (*ssh_random_fill_fn)(uint8_t *out_buf, size_t len);

static size_t ssh_pack_plain(const uint8_t *payload, size_t payload_len,
                              uint8_t *out_buf, size_t out_buf_len,
                              size_t block_size, ssh_random_fill_fn random_fill)
{
    size_t align = block_size > 8 ? block_size : 8;
    size_t before_pad = 4 + 1 + payload_len;

    size_t padding_len = align - (before_pad % align);
    if (padding_len < 4)
    {
        padding_len += align;
    }
    if (padding_len > 255)
    {
        return 0;
    }

    size_t total_len = before_pad + padding_len;
    size_t min_total = block_size > 16 ? block_size : 16;
    if (total_len < min_total)
    {
        return 0;
    }
    if (total_len > out_buf_len)
    {
        return 0;
    }

    uint32_t packet_length = (uint32_t)(1 + payload_len + padding_len);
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
            out_buf[5 + payload_len + i] = 0;
        }
    }

    return total_len;
}

static const uint8_t *ssh_unpack_plain(const uint8_t *packet_buf, size_t packet_buf_len,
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
        return NULL;
    }

    uint8_t padding_len = packet_buf[4];
    if (padding_len < 4)
    {
        return NULL;
    }
    if ((size_t)padding_len + 1 > packet_length)
    {
        return NULL;
    }

    *payload_len = packet_length - 1 - padding_len;
    return packet_buf + 5;
}

static size_t ssh_encode_string(uint8_t *out_buf, size_t out_buf_len, const uint8_t *data, size_t data_len)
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

static const uint8_t *ssh_decode_string(const uint8_t *buf, size_t buf_len, size_t *out_len, size_t *consumed)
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

static size_t ssh_encode_mpint_unsigned(uint8_t *out_buf, size_t out_buf_len, const uint8_t *data, size_t data_len)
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

/* --- RFC 4253 section 7.1 SSH_MSG_KEXINIT --- */

#define SSH_MSG_KEXINIT 20

struct ssh_kexinit_lists
{
    const char *kex_algorithms;
    const char *server_host_key_algorithms;
    const char *encryption_algorithms_client_to_server;
    const char *encryption_algorithms_server_to_client;
    const char *mac_algorithms_client_to_server;
    const char *mac_algorithms_server_to_client;
    const char *compression_algorithms_client_to_server;
    const char *compression_algorithms_server_to_client;
    const char *languages_client_to_server;
    const char *languages_server_to_client;
};

struct ssh_kexinit_field
{
    const uint8_t *data;
    size_t len;
};

struct ssh_kexinit_parsed
{
    uint8_t cookie[16];
    struct ssh_kexinit_field kex_algorithms;
    struct ssh_kexinit_field server_host_key_algorithms;
    struct ssh_kexinit_field encryption_algorithms_client_to_server;
    struct ssh_kexinit_field encryption_algorithms_server_to_client;
    struct ssh_kexinit_field mac_algorithms_client_to_server;
    struct ssh_kexinit_field mac_algorithms_server_to_client;
    struct ssh_kexinit_field compression_algorithms_client_to_server;
    struct ssh_kexinit_field compression_algorithms_server_to_client;
    struct ssh_kexinit_field languages_client_to_server;
    struct ssh_kexinit_field languages_server_to_client;
    int first_kex_packet_follows;
};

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

static size_t ssh_build_kexinit(const uint8_t cookie[16], const struct ssh_kexinit_lists *lists,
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
    out_buf[pos++] = 0;
    out_buf[pos++] = 0;
    out_buf[pos++] = 0;
    out_buf[pos++] = 0;

    return pos;
}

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

static int ssh_parse_kexinit(const uint8_t *payload, size_t payload_len, struct ssh_kexinit_parsed *out)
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

    return 1;
}

static int fails = 0;

static void check(const char *name, int ok)
{
    printf("%s: %s\n", ok ? "PASS" : "FAIL", name);
    fails += !ok;
}

int main(void)
{
    /* --- version-exchange line scanning --- */
    int is_ident;

    check("incomplete line (no LF yet) returns 0",
          ssh_scan_ident_line((const uint8_t *)"SSH-2.0-Open", 12, &is_ident) == 0);

    {
        const char *line = "SSH-2.0-OpenSSH_9.7\r\n";
        int n = ssh_scan_ident_line((const uint8_t *)line, strlen(line), &is_ident);
        check("identification line length matches", n == (int)strlen(line));
        check("identification line is recognised as such", is_ident);
    }

    {
        const char *line = "Some banner text before the real line\n";
        int n = ssh_scan_ident_line((const uint8_t *)line, strlen(line), &is_ident);
        check("banner line length matches", n == (int)strlen(line));
        check("banner line is NOT mistaken for the identification line", !is_ident);
    }

    {
        const char *line = "a\n"; /* shorter than "SSH-" itself - must not read past the buffer to check */
        int n = ssh_scan_ident_line((const uint8_t *)line, strlen(line), &is_ident);
        check("a 2-byte line is still handled without over-reading", n == (int)strlen(line));
        check("a too-short line is not the identification line", !is_ident);
    }

    {
        uint8_t overlong[300];
        memset(overlong, 'x', sizeof(overlong)); /* no '\n' anywhere in this buffer */
        check("a line past SSH_MAX_IDENT_LINE with no terminator is rejected",
              ssh_scan_ident_line(overlong, sizeof(overlong), &is_ident) == -1);
    }

    /* --- binary packet framing round-trips, at several block sizes --- */
    size_t block_sizes[] = {8, 16, 64};
    size_t payload_sizes[] = {0, 1, 5, 32, 255};

    for (size_t bi = 0; bi < sizeof(block_sizes) / sizeof(block_sizes[0]); bi++)
    {
        size_t block_size = block_sizes[bi];
        for (size_t pi = 0; pi < sizeof(payload_sizes) / sizeof(payload_sizes[0]); pi++)
        {
            size_t payload_len = payload_sizes[pi];
            uint8_t payload[255];
            for (size_t i = 0; i < payload_len; i++)
            {
                payload[i] = (uint8_t)(i * 7 + 3); /* arbitrary but reproducible pattern */
            }

            uint8_t packet[512];
            size_t total = ssh_pack_plain(payload, payload_len, packet, sizeof(packet), block_size, NULL);

            char label[128];
            snprintf(label, sizeof(label), "pack succeeds (block_size=%zu, payload_len=%zu)", block_size, payload_len);
            check(label, total > 0);
            if (total == 0)
            {
                continue;
            }

            size_t align = block_size > 8 ? block_size : 8;
            snprintf(label, sizeof(label), "total length is a multiple of align (block_size=%zu, payload_len=%zu)", block_size, payload_len);
            check(label, total % align == 0);

            uint8_t padding_len = packet[4];
            snprintf(label, sizeof(label), "padding_length is at least the RFC 4253 minimum of 4 (block_size=%zu, payload_len=%zu)", block_size, payload_len);
            check(label, padding_len >= 4); /* padding_len is a uint8_t, so it can never exceed the spec's other bound of 255 - nothing to check there */

            size_t min_total = block_size > 16 ? block_size : 16;
            snprintf(label, sizeof(label), "total length meets the minimum packet size (block_size=%zu, payload_len=%zu)", block_size, payload_len);
            check(label, total >= min_total);

            size_t got_len;
            const uint8_t *got_payload = ssh_unpack_plain(packet, total, block_size, &got_len);
            snprintf(label, sizeof(label), "unpack succeeds on a packet pack just built (block_size=%zu, payload_len=%zu)", block_size, payload_len);
            check(label, got_payload != NULL);
            if (got_payload)
            {
                snprintf(label, sizeof(label), "recovered payload length matches (block_size=%zu, payload_len=%zu)", block_size, payload_len);
                check(label, got_len == payload_len);
                snprintf(label, sizeof(label), "recovered payload bytes match (block_size=%zu, payload_len=%zu)", block_size, payload_len);
                check(label, memcmp(got_payload, payload, payload_len) == 0);
            }
        }
    }

    /* --- unpack must reject malformed framing, not guess --- */
    {
        uint8_t payload[10] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
        uint8_t packet[64];
        size_t total = ssh_pack_plain(payload, sizeof(payload), packet, sizeof(packet), 8, NULL);
        check("setup: a valid packet was built to corrupt", total > 0);

        uint8_t corrupt[64];
        size_t got_len;

        memcpy(corrupt, packet, total);
        corrupt[3] ^= 0x01; /* flip a bit in packet_length */
        check("unpack rejects a packet_length that disagrees with the actual buffer size",
              ssh_unpack_plain(corrupt, total, 8, &got_len) == NULL);

        memcpy(corrupt, packet, total);
        corrupt[4] = 2; /* padding_length below the RFC 4253 minimum of 4 */
        check("unpack rejects padding_length < 4",
              ssh_unpack_plain(corrupt, total, 8, &got_len) == NULL);

        check("unpack rejects a buffer whose length isn't a multiple of the block size",
              ssh_unpack_plain(packet, total - 1, 8, &got_len) == NULL);

        check("unpack rejects a buffer shorter than the minimum packet size",
              ssh_unpack_plain(packet, 8, 8, &got_len) == NULL);
    }

    /* --- RFC 4251 string encoding --- */
    {
        uint8_t buf[512];
        const char *s = "curve25519-sha256";
        size_t n = ssh_encode_string(buf, sizeof(buf), (const uint8_t *)s, strlen(s));
        check("encode_string length is 4 + data length", n == 4 + strlen(s));
        uint8_t expected_prefix[4] = {0, 0, 0, (uint8_t)strlen(s)};
        check("encode_string length prefix is big-endian", memcmp(buf, expected_prefix, 4) == 0);

        size_t out_len = 0, consumed = 0;
        const uint8_t *p = ssh_decode_string(buf, n, &out_len, &consumed);
        check("decode_string recovers the original bytes",
              p != NULL && out_len == strlen(s) && memcmp(p, s, out_len) == 0);
        check("decode_string reports the same length encode_string wrote", consumed == n);

        uint8_t truncated[4] = {0, 0, 0, 10}; /* claims 10 bytes follow but none do */
        check("decode_string rejects a declared length that overruns the buffer",
              ssh_decode_string(truncated, sizeof(truncated), &out_len, &consumed) == NULL);

        uint8_t too_short[3] = {0, 0, 0}; /* not even a full length prefix */
        check("decode_string rejects a buffer too short to hold the length prefix",
              ssh_decode_string(too_short, sizeof(too_short), &out_len, &consumed) == NULL);
    }

    /* --- RFC 4251 mpint encoding (unsigned values only) --- */
    {
        uint8_t buf[64];

        uint8_t zero[4] = {0, 0, 0, 0};
        size_t n = ssh_encode_mpint_unsigned(buf, sizeof(buf), zero, 4);
        check("mpint(0) is a zero-length content, not a single 0x00 byte", n == 4 && memcmp(buf, zero, 4) == 0);

        uint8_t high_bit[1] = {0x80};
        n = ssh_encode_mpint_unsigned(buf, sizeof(buf), high_bit, 1);
        uint8_t expected_padded[6] = {0, 0, 0, 2, 0x00, 0x80};
        check("mpint of a value with the top bit set gets a 0x00 sign-pad byte",
              n == 6 && memcmp(buf, expected_padded, 6) == 0);

        uint8_t no_high_bit[1] = {0x7f};
        n = ssh_encode_mpint_unsigned(buf, sizeof(buf), no_high_bit, 1);
        uint8_t expected_unpadded[5] = {0, 0, 0, 1, 0x7f};
        check("mpint of a value with the top bit clear needs no sign pad",
              n == 5 && memcmp(buf, expected_unpadded, 5) == 0);

        uint8_t leading_zeros[4] = {0x00, 0x00, 0x01, 0x23};
        n = ssh_encode_mpint_unsigned(buf, sizeof(buf), leading_zeros, 4);
        uint8_t expected_minimal[6] = {0, 0, 0, 2, 0x01, 0x23};
        check("mpint strips leading zero bytes down to the minimal representation",
              n == 6 && memcmp(buf, expected_minimal, 6) == 0);

        uint8_t x25519_worst_case[32];
        memset(x25519_worst_case, 0xff, 32); /* every bit set - the actual shape of a real 32-byte shared secret's worst case */
        n = ssh_encode_mpint_unsigned(buf, sizeof(buf), x25519_worst_case, 32);
        check("mpint of a 32-byte all-0xff shared secret pads by exactly one byte",
              n == 4 + 33 && buf[4] == 0x00 && buf[5] == 0xff);
    }

    /* --- RFC 4253 section 7.1 SSH_MSG_KEXINIT --- */
    {
        uint8_t cookie[16];
        for (int i = 0; i < 16; i++)
        {
            cookie[i] = (uint8_t)(i * 17 + 3);
        }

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

        uint8_t buf[512];
        size_t n = ssh_build_kexinit(cookie, &lists, 0, buf, sizeof(buf));
        check("kexinit build succeeds", n > 0);
        check("kexinit first byte is SSH_MSG_KEXINIT", buf[0] == SSH_MSG_KEXINIT);
        check("kexinit cookie bytes match what was passed in", memcmp(buf + 1, cookie, 16) == 0);

        struct ssh_kexinit_parsed parsed;
        int ok = ssh_parse_kexinit(buf, n, &parsed);
        check("kexinit parse succeeds on a packet build just built", ok);
        if (ok)
        {
            check("kexinit parsed cookie matches", memcmp(parsed.cookie, cookie, 16) == 0);
            check("kexinit kex_algorithms round-trips",
                  parsed.kex_algorithms.len == strlen("curve25519-sha256") &&
                  memcmp(parsed.kex_algorithms.data, "curve25519-sha256", parsed.kex_algorithms.len) == 0);
            check("kexinit server_host_key_algorithms round-trips",
                  parsed.server_host_key_algorithms.len == strlen("ssh-ed25519") &&
                  memcmp(parsed.server_host_key_algorithms.data, "ssh-ed25519", parsed.server_host_key_algorithms.len) == 0);
            check("kexinit encryption_algorithms_client_to_server round-trips",
                  parsed.encryption_algorithms_client_to_server.len == strlen("chacha20-poly1305@openssh.com") &&
                  memcmp(parsed.encryption_algorithms_client_to_server.data, "chacha20-poly1305@openssh.com",
                         parsed.encryption_algorithms_client_to_server.len) == 0);
            check("kexinit mac_algorithms_client_to_server round-trips as empty", parsed.mac_algorithms_client_to_server.len == 0);
            check("kexinit compression_algorithms_client_to_server round-trips",
                  parsed.compression_algorithms_client_to_server.len == strlen("none") &&
                  memcmp(parsed.compression_algorithms_client_to_server.data, "none", parsed.compression_algorithms_client_to_server.len) == 0);
            check("kexinit languages_server_to_client round-trips as empty", parsed.languages_server_to_client.len == 0);
            check("kexinit first_kex_packet_follows is false when built false", parsed.first_kex_packet_follows == 0);
        }

        n = ssh_build_kexinit(cookie, &lists, 1, buf, sizeof(buf));
        ssh_parse_kexinit(buf, n, &parsed);
        check("kexinit first_kex_packet_follows is true when built true", parsed.first_kex_packet_follows == 1);

        uint8_t wrong_type[32];
        memset(wrong_type, 0, sizeof(wrong_type));
        wrong_type[0] = 21; /* SSH_MSG_KEXINIT is 20, not 21 */
        check("kexinit parse rejects the wrong message type", ssh_parse_kexinit(wrong_type, sizeof(wrong_type), &parsed) == 0);

        check("kexinit parse rejects a buffer too short for even the cookie", ssh_parse_kexinit(buf, 10, &parsed) == 0);
        check("kexinit parse rejects a buffer truncated mid name-list", ssh_parse_kexinit(buf, 20, &parsed) == 0);

        uint8_t tiny[5];
        check("kexinit build rejects an undersized output buffer", ssh_build_kexinit(cookie, &lists, 0, tiny, sizeof(tiny)) == 0);
    }

    printf("\n%d failure(s)\n", fails);
    return fails ? 1 : 0;
}