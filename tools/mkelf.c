/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/*
 * mkelf.c  --  host-side build tool
 * Usage: mkelf input.elf output.elf
 *
 * NOTE ON NAMING: "input.elf" here is a REAL 32-bit LE ELF binary
 * produced by the cross linker (the Elf32_Ehdr/Elf32_Phdr structs below
 * describe that real, standard ELF format). "output.elf" is GannetOS's
 * OWN much simpler on-disk format - a 16-byte header (see include/elf.h's
 * struct elf_header / ELF_MAGIC) followed by a flat, already-relocated
 * body - which the kernel loader (load_elf_blob in kernel/proc/loader.c)
 * reads directly into a page-sized buffer and jumps into. It is not a
 * real ELF file itself; it just shares the name and the "\x7fELF" magic
 * with include/elf.h's struct now that GannetOS calls its own executable
 * format ELF too. The Makefile keeps the two apart on disk by building
 * the real linked ELF as %.link.elf and only naming mkelf's own output
 * %.elf - see the Makefile's app/wm build rules. This file includes
 * include/elf.h by relative path ("../include/elf.h"), not -I include,
 * since -I include would shadow the host's real <stdio.h> with
 * GannetOS's own freestanding one and break this hosted build.
 *
 * Reads the real ELF, extracts e_entry to compute the correct
 * entry_offset for GannetOS's own elf_header, then flattens all
 * PT_LOAD segments into a raw binary and prepends that header.
 *
 * The linker MUST be invoked with --entry=app_main so that e_entry points
 * at app_main rather than the default (_start / first symbol).
 *
 * entry_offset = e_entry - first_PT_LOAD.p_vaddr
 *
 * For apps linked with -Ttext 0x200000 this is e_entry - 0x200000, which
 * gives the byte offset from the start of the binary at which app_main sits.
 * The kernel loader jumps to exec_buf + entry_offset, which is exact.
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../include/elf.h"

#define PT_LOAD 1
#define ELFCLASS32 1
#define ELFDATA2LSB 1

typedef struct
{
    uint8_t e_ident[16];
    uint16_t e_type, e_machine;
    uint32_t e_version, e_entry, e_phoff, e_shoff, e_flags;
    uint16_t e_ehsize, e_phentsize, e_phnum;
    uint16_t e_shentsize, e_shnum, e_shstrndx;
} Elf32_Ehdr;

typedef struct
{
    uint32_t p_type, p_offset, p_vaddr, p_paddr;
    uint32_t p_filesz, p_memsz, p_flags, p_align;
} Elf32_Phdr;

static int read_phdr(FILE *f, const Elf32_Ehdr *eh, int i, Elf32_Phdr *out)
{
    if (fseek(f, (long)(eh->e_phoff + (unsigned)i * eh->e_phentsize), SEEK_SET))
        return -1;
    return fread(out, sizeof(*out), 1, f) == 1 ? 0 : -1;
}

int main(int argc, char **argv)
{
    if (argc != 3)
    {
        fprintf(stderr, "usage: mkelf input.elf output.elf\n");
        return 1;
    }

    FILE *elf = fopen(argv[1], "rb");
    if (!elf)
    {
        perror(argv[1]);
        return 1;
    }

    Elf32_Ehdr eh;
    if (fread(&eh, sizeof(eh), 1, elf) != 1 ||
        memcmp(eh.e_ident, "\x7f"
                           "ELF",
               4) != 0 ||
        eh.e_ident[4] != ELFCLASS32 ||
        eh.e_ident[5] != ELFDATA2LSB)
    {
        fprintf(stderr, "mkelf: %s: not a valid 32-bit LE ELF\n", argv[1]);
        fclose(elf);
        return 1;
    }

    /* Locate the PT_LOAD segment that actually CONTAINS the entry point,
       and use ITS p_vaddr as load_base -- not just the first PT_LOAD
       found. ld routinely inserts a small extra LOAD segment before the
       real .text segment purely to cover the ELF header itself; using
       that as load_base silently shifts every offset computed below by
       the gap between the two segments, corrupting every absolute
       address the app's own code relies on. */
    uint32_t load_base = 0;
    int found_load = 0;
    for (int i = 0; i < eh.e_phnum; i++)
    {
        Elf32_Phdr ph;
        if (read_phdr(elf, &eh, i, &ph))
            continue;
        if (ph.p_type != PT_LOAD)
            continue;
        if (eh.e_entry >= ph.p_vaddr && eh.e_entry < ph.p_vaddr + ph.p_memsz)
        {
            load_base = ph.p_vaddr;
            found_load = 1;
            break;
        }
    }
    if (!found_load)
    {
        fprintf(stderr, "mkelf: %s: no PT_LOAD segment contains the entry point\n", argv[1]);
        fclose(elf);
        return 1;
    }

    uint32_t entry_offset = eh.e_entry - load_base;

    /* Compute flat binary extent across all PT_LOAD segments at or above
       load_base -- file-backed content only (.text/.rodata/.data).
       Segments entirely below load_base (the header-only one noted
       above) are intentionally skipped: the app's code never references
       its own ELF header at runtime, so there's nothing there worth
       keeping, and including it would require a negative offset. */
    uint32_t bin_end = load_base;
    /* Compute the FULL memory extent including .bss (p_memsz, not just
       p_filesz). The kernel loader needs this to zero-fill .bss itself,
       since that space has no file content to read in the first place. */
    uint32_t mem_end = load_base;
    for (int i = 0; i < eh.e_phnum; i++)
    {
        Elf32_Phdr ph;
        if (read_phdr(elf, &eh, i, &ph))
            continue;
        if (ph.p_type != PT_LOAD)
            continue;
        if (ph.p_vaddr < load_base)
            continue;
        uint32_t fend = ph.p_vaddr + ph.p_filesz;
        if (fend > bin_end)
            bin_end = fend;
        uint32_t mend = ph.p_vaddr + ph.p_memsz;
        if (mend > mem_end)
            mem_end = mend;
    }
    uint32_t bin_size = bin_end - load_base;
    uint32_t mem_size = mem_end - load_base;

    uint8_t *body = (uint8_t *)calloc(1, bin_size ? bin_size : 1);
    if (!body)
    {
        fprintf(stderr, "mkelf: out of memory\n");
        fclose(elf);
        return 1;
    }

    /* Copy each PT_LOAD's file content into the flat buffer, again
       skipping anything below load_base for the same reason as above. */
    for (int i = 0; i < eh.e_phnum; i++)
    {
        Elf32_Phdr ph;
        if (read_phdr(elf, &eh, i, &ph))
            continue;
        if (ph.p_type != PT_LOAD || ph.p_filesz == 0)
            continue;
        if (ph.p_vaddr < load_base)
            continue;
        if (fseek(elf, (long)ph.p_offset, SEEK_SET))
            continue;
        fread(body + (ph.p_vaddr - load_base), 1, ph.p_filesz, elf);
    }
    fclose(elf);

    FILE *out = fopen(argv[2], "wb");
    if (!out)
    {
        perror(argv[2]);
        free(body);
        return 1;
    }

    /* GannetOS's own elf_header (include/elf.h) - the single source of
       truth for this on-disk layout, shared with the kernel loader that
       reads it back. */
    struct elf_header hdr = {ELF_MAGIC, entry_offset, mem_size, 0};
    fwrite(&hdr, sizeof(hdr), 1, out);
    fwrite(body, 1, bin_size, out);
    fclose(out);
    free(body);

    printf("mkelf: %s -> %s  entry_offset=0x%x  body=%u bytes  mem_size=%u bytes\n",
           argv[1], argv[2], entry_offset, bin_size, mem_size);
    return 0;
}