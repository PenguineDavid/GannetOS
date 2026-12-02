/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Host-testable check of apps/ssh.c's parse_target() - the one piece
   of that app with actual logic worth getting wrong (splitting
   [user@]host[:port] into its three parts). Duplicates it rather
   than #including ssh.c, since apps/ssh.c pulls in sys/syscall.h's
   freestanding app_api_t - same reasoning as
   test_fetch_url_parse.c/test_gdt_encoding.c. */

#include <stdio.h>
#include <string.h>

#define HOST_MAX 128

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
        user[0] = '\0';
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

static int fails = 0;

static void check(const char *name, int ok)
{
    printf("%s: %s\n", ok ? "PASS" : "FAIL", name);
    fails += !ok;
}

int main(void)
{
    char user[HOST_MAX], host[HOST_MAX];
    int port;

    parse_target("example.com", user, host, &port);
    check("bare host defaults port to 22 and leaves user empty",
          strcmp(host, "example.com") == 0 && port == 22 && user[0] == '\0');

    parse_target("example.com:2222", user, host, &port);
    check("host:port with no user",
          strcmp(host, "example.com") == 0 && port == 2222 && user[0] == '\0');

    parse_target("david@example.com", user, host, &port);
    check("user@host with no port",
          strcmp(user, "david") == 0 && strcmp(host, "example.com") == 0 && port == 22);

    parse_target("david@example.com:2222", user, host, &port);
    check("user@host:port, all three parts",
          strcmp(user, "david") == 0 && strcmp(host, "example.com") == 0 && port == 2222);

    check("empty target is rejected", parse_target("", user, host, &port) == 0);

    check("target that's just \"user@\" with no host is rejected", parse_target("david@", user, host, &port) == 0);

    parse_target("example.com:notaport", user, host, &port);
    check("a non-numeric port falls back to 22", port == 22);

    parse_target("example.com:0", user, host, &port);
    check("port 0 (out of range) falls back to 22", port == 22);

    parse_target("example.com:99999", user, host, &port);
    check("a port above 65535 falls back to 22", port == 22);

    parse_target("example.com:", user, host, &port);
    check("a trailing colon with nothing after it falls back to 22", port == 22);

    printf("\n%d failure(s)\n", fails);
    return fails ? 1 : 0;
}