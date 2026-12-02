/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <sys/syscall.h>

/* ssh: usage: ssh [user@]host[:port]

   This does NOT give you a shell on the remote machine yet. What
   this kernel has so far is transport-layer plumbing: the SSH
   version exchange and one KEXINIT (algorithm negotiation) round
   trip - see kernel/drivers/net/application_layer/ssh.h's own doc
   comment on ssh_handshake_probe() for exactly why it's safe to go
   that far with no authentication or encryption wired up at all.
   Past that point - the actual curve25519-sha256 key exchange, key
   derivation, the chacha20-poly1305@openssh.com wire format,
   userauth, and channels - none of it exists yet, so this command
   connects, negotiates, reports what the peer offered, and stops.

   <user> is accepted and parsed (SSH's usual user@host shape) but
   not yet used for anything - there's no userauth implementation to
   hand it to. It's parsed now so the command's usage matches what
   people expect and so callers don't need to change their command
   line once auth actually exists. */

#define HOST_MAX 128

static int string_length(const char *text)
{
    int length = 0;
    while (text[length])
    {
        length++;
    }
    return length;
}

static int parse_unsigned_integer(const char *text, int *value)
{
    if (!*text)
    {
        return 0;
    }
    int parsed_value = 0;
    while (*text)
    {
        if (*text < '0' || *text > '9')
        {
            return 0;
        }
        parsed_value = parsed_value * 10 + (*text - '0');
        text++;
    }
    *value = parsed_value;
    return 1;
}

static void print_unsigned_integer(app_api_t *api, uint32_t value)
{
    if (value == 0)
    {
        api->putchar('0');
        return;
    }
    char digits[10];
    int digit_count = 0;
    while (value > 0)
    {
        digits[digit_count++] = (char)('0' + (value % 10));
        value /= 10;
    }
    for (int digit_index = digit_count - 1; digit_index >= 0; digit_index--)
    {
        api->putchar(digits[digit_index]);
    }
}

/* Splits target ("[user@]host[:port]") into user (may end up empty -
   not every target names one), host, and port (defaults to 22 if not
   given or invalid). Returns 0 on a malformed target (empty host),
   1 on success. */
static int parse_target(const char *target, char *user, char *host, int *port)
{
    const char *at = target;
    const char *host_start = target;
    while (*at)
    {
        if (*at == '@')
        {
            int user_length = 0;
            while (target + user_length < at && user_length < HOST_MAX - 1)
            {
                user[user_length] = target[user_length];
                user_length++;
            }
            user[user_length] = '\0';
            host_start = at + 1;
            break;
        }
        at++;
    }
    if (host_start == target)
    {
        user[0] = '\0'; /* no '@' found - the whole thing is just a host */
    }

    const char *cursor = host_start;
    int host_length = 0;
    char port_text[16];
    int port_length = 0;
    int reading_port = 0;
    while (*cursor)
    {
        if (*cursor == ':')
        {
            reading_port = 1;
        }
        else if (reading_port)
        {
            if (port_length < (int)sizeof(port_text) - 1)
            {
                port_text[port_length++] = *cursor;
            }
        }
        else if (host_length < HOST_MAX - 1)
        {
            host[host_length++] = *cursor;
        }
        cursor++;
    }
    host[host_length] = '\0';
    port_text[port_length] = '\0';
    if (host_length == 0)
    {
        return 0;
    }

    *port = 22;
    if (port_length > 0)
    {
        int parsed_port;
        if (parse_unsigned_integer(port_text, &parsed_port) && parsed_port > 0 && parsed_port <= 65535)
        {
            *port = parsed_port;
        }
    }
    return 1;
}

int app_main(int argc, char **argv, app_api_t *api)
{
    if (argc < 2)
    {
        api->puts("usage: ssh [user@]host[:port]\n");
        return 1;
    }

    char user[HOST_MAX];
    char host[HOST_MAX];
    int port;
    if (!parse_target(argv[1], user, host, &port))
    {
        api->puts_col("could not parse target\n", api->col_red);
        return 1;
    }

    api->puts("Connecting to ");
    api->puts(host);
    api->putchar(':');
    print_unsigned_integer(api, (uint32_t)port);
    api->puts(" ...\n");

    uint32_t ip;
    if (!api->dns_resolve(host, &ip))
    {
        api->puts_col("could not resolve host\n", api->col_red);
        return 1;
    }

    app_ssh_probe_result_t result;
    int status = api->ssh_probe(ip, (uint16_t)port, &result);

    if (status != APP_SSH_PROBE_OK)
    {
        switch (status)
        {
            case APP_SSH_PROBE_ERR_CONNECT:
                api->puts_col("connection failed or was refused\n", api->col_red);
                break;
            case APP_SSH_PROBE_ERR_NO_IDENT:
                api->puts_col("no valid SSH identification line received\n", api->col_red);
                break;
            case APP_SSH_PROBE_ERR_KEXINIT_SEND:
                api->puts_col("failed to build/send our own KEXINIT\n", api->col_red);
                break;
            case APP_SSH_PROBE_ERR_KEXINIT_RECV:
                api->puts_col("no valid KEXINIT received back from the peer\n", api->col_red);
                break;
            default:
                api->puts_col("handshake probe failed\n", api->col_red);
                break;
        }
        if (result.peer_ident[0])
        {
            api->puts("peer identified as: ");
            api->puts(result.peer_ident);
            api->putchar('\n');
        }
        return 1;
    }

    api->puts_col("Version exchange and KEXINIT round trip succeeded.\n", api->col_green);
    api->puts("  peer identification: ");
    api->puts(result.peer_ident);
    api->putchar('\n');
    api->puts("  peer's kex_algorithms offer: ");
    api->puts(result.peer_kex_algorithms);
    api->putchar('\n');
    if (string_length(user) > 0)
    {
        api->puts("  (user \"");
        api->puts(user);
        api->puts_col("\" parsed but not used - no authentication implemented yet)\n", api->col_yellow);
    }
    api->puts_col("This is as far as this kernel's SSH support goes right now - no key exchange, encryption, or authentication has happened. No shell session was opened.\n", api->col_yellow);

    return 0;
}