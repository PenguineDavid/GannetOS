/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef EXEC_PATH_H
#define EXEC_PATH_H

#include <stdint.h>
#include <stddef.h>
#include "../../../include/elf.h"

/* Pure logic of the aarch64 program loader, kept free of the filesystem and
   the CPU so hosttest/test_aarch64_exec_path.c includes this header. It
   decides WHERE to look for a command and WHETHER a file is a loadable app,
   which are the two parts that go wrong quietly: a wrong search order runs
   the wrong program, and a bad header check lets a corrupt file overwrite
   memory. */

#define EXEC_PATH_MAX   128   /* longest candidate path, including the NUL */
#define EXEC_MAX_CANDIDATES 16

/* Joins dir and name with exactly one '/'. Returns 0, or -1 if it does not
   fit (out is then an empty string). */
static inline int exec_join_path(char *out, size_t size, const char *dir, const char *name)
{
    size_t n = 0;
    while (dir[n])
    {
        if (n + 1 >= size)
        {
            out[0] = '\0';
            return -1;
        }
        out[n] = dir[n];
        n++;
    }
    if (n == 0 || out[n - 1] != '/')
    {
        if (n + 1 >= size)
        {
            out[0] = '\0';
            return -1;
        }
        out[n++] = '/';
    }
    for (size_t i = 0; name[i]; i++)
    {
        if (n + 1 >= size)
        {
            out[0] = '\0';
            return -1;
        }
        out[n++] = name[i];
    }
    out[n] = '\0';
    return 0;
}

/* The directory `entry` of a ':'-separated list starts at *p: copies it to
   `dir` and advances *p past it and its ':'. Returns 0 at the end of the
   list. An empty entry is returned as an empty string. */
static inline int exec_next_dir(const char **p, char *dir, size_t size)
{
    if (!**p)
    {
        return 0;
    }
    size_t n = 0;
    while (**p && **p != ':')
    {
        if (n + 1 < size)
        {
            dir[n++] = **p;
        }
        (*p)++;
    }
    dir[n] = '\0';
    if (**p == ':')
    {
        (*p)++;
    }
    return 1;
}

static inline int exec_dir_equals(const char *a, const char *b)
{
    while (*a && *a == *b)
    {
        a++;
        b++;
    }
    return *a == *b;
}

/* Fills `out` with the paths to try for `name`, in order, and returns how
   many. A name containing '/' is used exactly as given. Otherwise the
   working directory comes first, unless it is itself listed in PATH (then
   PATH's own ordering decides, and it is not tried twice), then each PATH
   entry in turn; empty PATH entries are skipped. */
static inline int exec_candidates(const char *name, const char *cwd, const char *path_env,
                                  char out[][EXEC_PATH_MAX], int max)
{
    int count = 0;
    for (int i = 0; name[i]; i++)
    {
        if (name[i] == '/')
        {
            if (max > 0)
            {
                size_t n = 0;
                while (name[n] && n + 1 < EXEC_PATH_MAX)
                {
                    out[0][n] = name[n];
                    n++;
                }
                out[0][n] = '\0';
                return 1;
            }
            return 0;
        }
    }

    char dir[EXEC_PATH_MAX];
    if (cwd && cwd[0])
    {
        int in_path = 0;
        const char *p = path_env ? path_env : "";
        while (exec_next_dir(&p, dir, sizeof(dir)))
        {
            if (exec_dir_equals(dir, cwd))
            {
                in_path = 1;
            }
        }
        if (!in_path && count < max &&
            exec_join_path(out[count], EXEC_PATH_MAX, cwd, name) == 0)
        {
            count++;
        }
    }
    const char *p = path_env ? path_env : "";
    while (exec_next_dir(&p, dir, sizeof(dir)) && count < max)
    {
        if (dir[0] == '\0')
        {
            continue;
        }
        if (exec_join_path(out[count], EXEC_PATH_MAX, dir, name) == 0)
        {
            count++;
        }
    }
    return count;
}

/* Is a loaded GannetOS flat executable (include/elf.h) safe to run?
   `body_bytes` is how much of it followed the 16-byte header in the file and
   `region` is the room available at the load address. The image is mem_size
   bytes in memory (file bytes plus zeroed bss), so every size must agree. */
static inline int exec_header_ok(const struct elf_header *h, int32_t body_bytes, uint32_t region)
{
    if (h->magic != ELF_MAGIC)
    {
        return 0;
    }
    if (body_bytes <= 0)
    {
        return 0;
    }
    if (h->mem_size == 0 || h->mem_size > region)
    {
        return 0;
    }
    if ((uint32_t)body_bytes > h->mem_size)
    {
        return 0;
    }
    if (h->entry_offset >= h->mem_size)
    {
        return 0;
    }
    return 1;
}

#endif