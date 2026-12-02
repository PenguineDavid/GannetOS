/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Checks the program search order and executable-header validation in
   kernel/arch/aarch64/exec_path.h, #included directly. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/arch/aarch64/exec_path.h"

static int failures = 0;

static void check(const char *name, int condition)
{
    printf("%s: %s\n", condition ? "PASS" : "FAIL", name);
    if (!condition)
    {
        failures++;
    }
}

static char cand[EXEC_MAX_CANDIDATES][EXEC_PATH_MAX];

/* Joins the candidates with '|' so one string describes the whole search. */
static const char *search(const char *name, const char *cwd, const char *path_env)
{
    static char text[1024];
    int n = exec_candidates(name, cwd, path_env, cand, EXEC_MAX_CANDIDATES);
    text[0] = '\0';
    for (int i = 0; i < n; i++)
    {
        if (i)
        {
            strcat(text, "|");
        }
        strcat(text, cand[i]);
    }
    return text;
}

static int is(const char *got, const char *want) { return strcmp(got, want) == 0; }

int main(void)
{
    char buf[EXEC_PATH_MAX];

    /* ---- joining ---- */
    check("join adds one slash", exec_join_path(buf, sizeof(buf), "/bin", "ls") == 0 && is(buf, "/bin/ls"));
    check("join does not double the slash", exec_join_path(buf, sizeof(buf), "/bin/", "ls") == 0 && is(buf, "/bin/ls"));
    check("join under the root directory", exec_join_path(buf, sizeof(buf), "/", "ls") == 0 && is(buf, "/ls"));
    check("join with an empty directory still makes a rooted-relative path",
          exec_join_path(buf, sizeof(buf), "", "ls") == 0 && is(buf, "/ls"));
    char small[8];
    check("a result that does not fit is rejected and left empty",
          exec_join_path(small, sizeof(small), "/usr/bin", "echo") == -1 && small[0] == '\0');
    check("exactly fitting is accepted", exec_join_path(small, 8, "/bin", "ls") == 0 && is(small, "/bin/ls"));
    check("one byte too long is rejected", exec_join_path(small, 7, "/bin", "ls") == -1);

    /* ---- search order ---- */
    check("a name with a slash is used as given and nothing else is tried",
          is(search("/bin/ls", "/home", "/bin:/usr/bin"), "/bin/ls"));
    check("a relative path with a slash is also used as given",
          is(search("tools/x", "/home", "/bin"), "tools/x"));
    check("cwd is tried first, then PATH in order",
          is(search("ls", "/home", "/bin:/usr/bin"), "/home/ls|/bin/ls|/usr/bin/ls"));
    check("cwd that is the root directory",
          is(search("ls", "/", "/bin:/usr/bin"), "/ls|/bin/ls|/usr/bin/ls"));
    check("cwd already listed in PATH is not tried first or twice",
          is(search("ls", "/usr/bin", "/bin:/usr/bin"), "/bin/ls|/usr/bin/ls"));
    check("cwd listed first in PATH keeps PATH's order",
          is(search("ls", "/bin", "/bin:/usr/bin"), "/bin/ls|/usr/bin/ls"));
    check("a PATH entry that only starts like cwd does not count as cwd",
          is(search("ls", "/usr", "/usr/bin"), "/usr/ls|/usr/bin/ls"));
    check("empty PATH entries are skipped",
          is(search("ls", "/h", "/bin::/usr/bin:"), "/h/ls|/bin/ls|/usr/bin/ls"));
    check("no PATH at all leaves just the working directory",
          is(search("ls", "/h", ""), "/h/ls") && is(search("ls", "/h", NULL), "/h/ls"));
    check("no working directory and no PATH leaves nothing", is(search("ls", NULL, NULL), ""));
    check("no working directory uses PATH only", is(search("ls", NULL, "/bin"), "/bin/ls"));

    int n = exec_candidates("ls", "/h", "/a:/b:/c:/d", cand, 2);
    check("the candidate list never exceeds max", n == 2);
    check("max of zero is safe", exec_candidates("ls", "/h", "/a", cand, 0) == 0);

    /* ---- header validation ---- */
    struct elf_header h = {ELF_MAGIC, 0x10, 0x2000, 0};
    check("a sound header is accepted", exec_header_ok(&h, 0x1800, 0x100000));
    check("wrong magic is rejected", (h.magic = 0x12345678, !exec_header_ok(&h, 0x1800, 0x100000)));
    h.magic = ELF_MAGIC;
    check("zero mem_size is rejected", (h.mem_size = 0, !exec_header_ok(&h, 0x1800, 0x100000)));
    h.mem_size = 0x2000;
    check("mem_size larger than the region is rejected", !exec_header_ok(&h, 0x1800, 0x1000));
    check("mem_size exactly the region is accepted", exec_header_ok(&h, 0x1800, 0x2000));
    check("file body larger than mem_size is rejected", !exec_header_ok(&h, 0x2001, 0x100000));
    check("file body exactly mem_size is accepted (no bss)", exec_header_ok(&h, 0x2000, 0x100000));
    check("an empty body is rejected", !exec_header_ok(&h, 0, 0x100000) && !exec_header_ok(&h, -1, 0x100000));
    check("entry at mem_size is outside the image", (h.entry_offset = 0x2000, !exec_header_ok(&h, 0x1800, 0x100000)));
    check("entry at the last byte is inside it", (h.entry_offset = 0x1FFF, exec_header_ok(&h, 0x1800, 0x100000)));

    return failures;
}