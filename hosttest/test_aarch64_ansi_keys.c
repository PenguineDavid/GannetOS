/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Checks the serial escape-sequence decoder in
   kernel/arch/aarch64/ansi_keys.h, #included directly. The failure it guards
   against is a stray ESC, '[' or 'A' reaching the command line when an arrow
   key is pressed, or a real character being swallowed after a lone ESC. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/arch/aarch64/ansi_keys.h"

static int failures = 0;

static void check(const char *name, int condition)
{
    printf("%s: %s\n", condition ? "PASS" : "FAIL", name);
    if (!condition)
    {
        failures++;
    }
}

/* Feeds `bytes` and returns "C<char>" / "K<code>" tokens joined, so one
   string describes everything the decoder reported. */
static const char *run(const char *bytes, size_t n)
{
    static char text[256];
    ansi_state_t st;
    memset(&st, 0, sizeof(st));
    text[0] = '\0';
    for (size_t i = 0; i < n; i++)
    {
        int out = 0;
        int ev = ansi_feed(&st, (uint8_t)bytes[i], &out);
        char tok[16];
        if (ev == ANSI_CHAR)
        {
            snprintf(tok, sizeof(tok), "C%c", out);
        }
        else if (ev == ANSI_KEY)
        {
            snprintf(tok, sizeof(tok), "K%d", out);
        }
        else
        {
            continue;
        }
        strcat(text, tok);
    }
    return text;
}

#define RUN(lit) run(lit, sizeof(lit) - 1)

static int is(const char *got, const char *want)
{
    return strcmp(got, want) == 0;
}

int main(void)
{
    char want[64];

    check("plain text passes through", is(RUN("ls"), "ClCs"));
    snprintf(want, sizeof(want), "K%d", SHELL_KEY_UP);
    check("ESC [ A is Up", is(RUN("\x1b[A"), want));
    snprintf(want, sizeof(want), "K%d", SHELL_KEY_DOWN);
    check("ESC [ B is Down", is(RUN("\x1b[B"), want));
    snprintf(want, sizeof(want), "K%d", SHELL_KEY_RIGHT);
    check("ESC [ C is Right", is(RUN("\x1b[C"), want));
    snprintf(want, sizeof(want), "K%d", SHELL_KEY_LEFT);
    check("ESC [ D is Left", is(RUN("\x1b[D"), want));
    snprintf(want, sizeof(want), "K%d", SHELL_KEY_UP);
    check("ESC O A (application mode) is Up", is(RUN("\x1bOA"), want));
    snprintf(want, sizeof(want), "K%d", SHELL_KEY_HOME);
    check("ESC [ H is Home", is(RUN("\x1b[H"), want));
    check("ESC [ 1 ~ is Home", is(RUN("\x1b[1~"), want));
    check("ESC [ 7 ~ is Home", is(RUN("\x1b[7~"), want));
    snprintf(want, sizeof(want), "K%d", SHELL_KEY_END);
    check("ESC [ F is End", is(RUN("\x1b[F"), want));
    check("ESC [ 4 ~ is End", is(RUN("\x1b[4~"), want));
    check("ESC [ 8 ~ is End", is(RUN("\x1b[8~"), want));
    snprintf(want, sizeof(want), "K%d", SHELL_KEY_DEL);
    check("ESC [ 3 ~ is Delete", is(RUN("\x1b[3~"), want));

    snprintf(want, sizeof(want), "K%d", SHELL_KEY_UP);
    check("modifier parameters after ';' do not change the key (Ctrl+Up)",
          is(RUN("\x1b[1;5A"), want));
    snprintf(want, sizeof(want), "K%d", SHELL_KEY_DEL);
    check("a ';' parameter does not corrupt the first parameter", is(RUN("\x1b[3;2~"), want));

    check("unknown sequence (F5, ESC [ 15 ~) is swallowed whole", is(RUN("\x1b[15~"), ""));
    check("unknown final byte is swallowed", is(RUN("\x1b[Z"), ""));
    check("text after an unknown sequence still arrives", is(RUN("\x1b[15~x"), "Cx"));
    check("lone ESC then a letter keeps the letter", is(RUN("\x1bq"), "Cq"));
    snprintf(want, sizeof(want), "K%d", SHELL_KEY_UP);
    check("ESC ESC [ A still ends up as Up", is(RUN("\x1b\x1b[A"), want));
    check("a malformed sequence aborts and does not wedge the decoder",
          is(RUN("\x1b[\x01" "ab"), "CaCb"));
    check("huge numeric parameter does not overflow into a valid key",
          is(RUN("\x1b[99999999999~"), ""));
    /* 65539 wraps to 3 (Delete) in a 16-bit parameter if it is not capped. */
    check("a parameter that would wrap to 3 is not taken as Delete",
          is(RUN("\x1b[65539~"), ""));

    snprintf(want, sizeof(want), "CaK%dCb", SHELL_KEY_LEFT);
    check("keys and characters interleave correctly", is(RUN("a\x1b[Db"), want));

    return failures;
}