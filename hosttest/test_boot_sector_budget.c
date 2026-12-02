/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Regression test for the "every non-builtin app dies with a page fault at
   the end of the .usertramp page" bug.
   Root cause: the boot sector (boot/arch/x86/boot.asm) read a fixed SECTORS_TO_LOAD (200) sectors of
   kernel, but kernel.bin had grown to 242 sectors. Everything past
   0x8000 + 200*512 = 0x21000 was never loaded and read back as zeros -
   including .usertramp (user_app_crt0, g_ring3_api) at 0x26000. Ring3 then
   iret'd into a zero page, executing `add [eax], al` until it ran off the
   end of the page into supervisor-only 0x27000.
   This checks, without booting QEMU:
     1. boot.asm's SECTORS_TO_LOAD covers the whole kernel image, if a built
        build/<arch>/kernel.bin is available;
     2. SECTORS_TO_LOAD never reaches FS_SUPER_SECTOR (fs.h), which would
        load filesystem data on top of kernel RAM and, worse, mean the
        kernel image overlaps the filesystem on disk;
     3. the pure budget arithmetic, including the exact numbers from the
        crash this was written for.
   Run from the repository root (make hosttests does). Checks every
   architecture: reads boot/arch/<arch>/boot.asm and filesys/fs.h as text rather than #including anything freestanding. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SECTOR_SIZE 512u

static int failures = 0;

static void check(const char *name, int condition)
{
    printf("%s: %s\n", condition ? "PASS" : "FAIL", name);
    if (!condition)
    {
        failures++;
    }
}

/* Number of 512-byte sectors needed to hold `bytes` bytes. */
static uint32_t sectors_for(uint32_t bytes)
{
    return (bytes + SECTOR_SIZE - 1) / SECTOR_SIZE;
}

/* The kernel image is fully loaded iff the bootloader reads at least as
   many sectors as the image occupies. */
static int image_fully_loaded(uint32_t image_bytes, uint32_t sectors_loaded)
{
    return sectors_loaded >= sectors_for(image_bytes);
}

/* Kernel occupies sectors 1..sectors_loaded (sector 0 is the boot sector),
   so the last kernel sector index is sectors_loaded; it must stay below the
   filesystem superblock sector. */
static int clear_of_filesystem(uint32_t sectors_loaded, uint32_t fs_super_sector)
{
    return sectors_loaded < fs_super_sector;
}

/* Finds `name` followed by whitespace, optional "equ"/"define", whitespace,
   then a decimal number, anywhere in `text`. Returns 1 and sets *out on
   success. Handles the asm form "SECTORS_TO_LOAD equ 255" and the C form
   "#define FS_SUPER_SECTOR 256". */
static int find_constant(const char *text, const char *name, uint32_t *out)
{
    size_t nlen = strlen(name);
    const char *p = text;
    while ((p = strstr(p, name)) != NULL)
    {
        const char *q = p + nlen;
        int word_start_ok = (p == text) || !(
            (p[-1] >= 'A' && p[-1] <= 'Z') || (p[-1] >= 'a' && p[-1] <= 'z') ||
            (p[-1] >= '0' && p[-1] <= '9') || p[-1] == '_');
        if (word_start_ok && (*q == ' ' || *q == '\t'))
        {
            while (*q == ' ' || *q == '\t')
            {
                q++;
            }
            if (strncmp(q, "equ", 3) == 0)
            {
                q += 3;
                while (*q == ' ' || *q == '\t')
                {
                    q++;
                }
            }
            if (*q >= '0' && *q <= '9')
            {
                *out = (uint32_t)strtoul(q, NULL, 10);
                return 1;
            }
        }
        p += nlen;
    }
    return 0;
}

static char *slurp(const char *path, size_t *len_out)
{
    FILE *f = fopen(path, "rb");
    if (!f)
    {
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = (char *)malloc((size_t)n + 1);
    if (!buf)
    {
        fclose(f);
        return NULL;
    }
    size_t got = fread(buf, 1, (size_t)n, f);
    buf[got] = '\0';
    fclose(f);
    if (len_out)
    {
        *len_out = got;
    }
    return buf;
}

int main(void)
{
    /* ---- Pure arithmetic, including the exact crash numbers ---------- */
    check("sectors_for(0) == 0", sectors_for(0) == 0);
    check("sectors_for(1) == 1", sectors_for(1) == 1);
    check("sectors_for(512) == 1", sectors_for(512) == 1);
    check("sectors_for(513) == 2", sectors_for(513) == 2);
    check("sectors_for(123900) == 242 (kernel.bin that crashed)",
          sectors_for(123900) == 242);

    check("REGRESSION: 200 sectors does NOT cover a 123900-byte kernel",
          !image_fully_loaded(123900, 200));
    check("255 sectors covers a 123900-byte kernel",
          image_fully_loaded(123900, 255));
    check("exact fit is loaded", image_fully_loaded(255 * SECTOR_SIZE, 255));
    check("one byte over the budget is not loaded",
          !image_fully_loaded(255 * SECTOR_SIZE + 1, 255));

    check("255 sectors stays clear of superblock sector 256",
          clear_of_filesystem(255, 256));
    check("256 sectors would collide with superblock sector 256",
          !clear_of_filesystem(256, 256));

    /* The unloaded tail must have contained .usertramp: 200 sectors reach
       RAM 0x21000, usertramp starts at 0x26000. */
    {
        uint32_t loaded_end = 0x8000u + 200u * SECTOR_SIZE;
        check("REGRESSION: old 200-sector load ended before .usertramp (0x26000)",
              loaded_end < 0x26000u);
        check("old 200-sector load ended at 0x21000", loaded_end == 0x21000u);
    }

    /* ---- Real files: every architecture ------------------------------- */
    /* Each architecture has its own boot sector and its own kernel image;
       both must stay inside the same filesystem-safe budget. */
    static const char *const arches[] = {"x86", "x86_64"};
    size_t fs_len = 0;
    char *fs_h = slurp("filesys/fs.h", &fs_len);
    uint32_t fs_super = 0;
    int have_fs = fs_h && find_constant(fs_h, "FS_SUPER_SECTOR", &fs_super);
    if (!fs_h)
    {
        printf("SKIP: filesys/fs.h not found (run from repo root)\n");
    }
    else
    {
        check("parsed FS_SUPER_SECTOR from filesys/fs.h", have_fs);
    }

    for (size_t i = 0; fs_h && have_fs && i < sizeof(arches) / sizeof(arches[0]); i++)
    {
        char boot_path[128], kernel_path[128];
        snprintf(boot_path, sizeof(boot_path), "boot/arch/%s/boot.asm", arches[i]);
        snprintf(kernel_path, sizeof(kernel_path), "build/%s/kernel.bin", arches[i]);

        size_t boot_len = 0;
        char *boot_asm = slurp(boot_path, &boot_len);
        if (!boot_asm)
        {
            printf("SKIP: %s not found (run from repo root)\n", boot_path);
            continue;
        }

        uint32_t sectors_to_load = 0;
        int have_boot = find_constant(boot_asm, "SECTORS_TO_LOAD", &sectors_to_load);
        printf("[%s] ", arches[i]);
        check("parsed SECTORS_TO_LOAD from its boot.asm", have_boot);
        if (have_boot)
        {
            printf("INFO: [%s] SECTORS_TO_LOAD=%u FS_SUPER_SECTOR=%u\n", arches[i],
                   sectors_to_load, fs_super);
            printf("[%s] ", arches[i]);
            check("boot.asm SECTORS_TO_LOAD stays clear of the filesystem",
                  clear_of_filesystem(sectors_to_load, fs_super));

            size_t kbytes = 0;
            char *kbin = slurp(kernel_path, &kbytes);
            if (!kbin)
            {
                printf("SKIP: %s not built; skipping real-image size check "
                       "(run `make build-%s` first)\n", kernel_path, arches[i]);
            }
            else
            {
                printf("INFO: %s is %zu bytes = %u sectors\n", kernel_path, kbytes,
                       sectors_for((uint32_t)kbytes));
                printf("[%s] ", arches[i]);
                check("boot.asm loads the ENTIRE built kernel.bin",
                      image_fully_loaded((uint32_t)kbytes, sectors_to_load));
                free(kbin);
            }
        }
        free(boot_asm);
    }

    free(fs_h);
    return failures;
}