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
 *
 * 64-BIT SUPPORT: input may now also be a real 64-bit LE ELF (as produced
 * by `ld -m elf_x86_64` for the x86_64 target). The two layouts are read in
 * their own packed form (the Elf32 and Elf64 structs below) and widened into common
 * structures; output.elf is identical in format either way, because every
 * address inside an app lives below 4 GiB.
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../include/elf.h"

#define PT_LOAD 1
#define ELFCLASS32 1
#define ELFCLASS64 2
#define ELFDATA2LSB 1

/* The two on-disk layouts differ in field widths and order, so each is read
   in its own packed form and then widened into the common structures below. */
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

typedef struct
{
    uint8_t e_ident[16];
    uint16_t e_type, e_machine;
    uint32_t e_version;
    uint64_t e_entry, e_phoff, e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize, e_phentsize, e_phnum;
    uint16_t e_shentsize, e_shnum, e_shstrndx;
} Elf64_Ehdr;

typedef struct
{
    uint32_t p_type, p_flags;
    uint64_t p_offset, p_vaddr, p_paddr;
    uint64_t p_filesz, p_memsz, p_align;
} Elf64_Phdr;

typedef struct
{
    int is64;
    uint64_t entry, phoff;
    unsigned phentsize, phnum;
} Header;

typedef struct
{
    uint32_t type;
    uint64_t offset, vaddr, filesz, memsz;
} Segment;

static int read_header(FILE *f, Header *h)
{
    uint8_t ident[16];
    if (fread(ident, sizeof(ident), 1, f) != 1 ||
        memcmp(ident, "\x7f"
                      "ELF",
               4) != 0 ||
        ident[5] != ELFDATA2LSB)
    {
        return -1;
    }
    rewind(f);

    if (ident[4] == ELFCLASS32)
    {
        Elf32_Ehdr eh;
        if (fread(&eh, sizeof(eh), 1, f) != 1)
            return -1;
        h->is64 = 0;
        h->entry = eh.e_entry;
        h->phoff = eh.e_phoff;
        h->phentsize = eh.e_phentsize;
        h->phnum = eh.e_phnum;
        return 0;
    }
    if (ident[4] == ELFCLASS64)
    {
        Elf64_Ehdr eh;
        if (fread(&eh, sizeof(eh), 1, f) != 1)
            return -1;
        h->is64 = 1;
        h->entry = eh.e_entry;
        h->phoff = eh.e_phoff;
        h->phentsize = eh.e_phentsize;
        h->phnum = eh.e_phnum;
        return 0;
    }
    return -1;
}

static int read_phdr(FILE *f, const Header *h, unsigned i, Segment *out)
{
    if (fseek(f, (long)(h->phoff + (uint64_t)i * h->phentsize), SEEK_SET))
        return -1;

    if (h->is64)
    {
        Elf64_Phdr ph;
        if (fread(&ph, sizeof(ph), 1, f) != 1)
            return -1;
        out->type = ph.p_type;
        out->offset = ph.p_offset;
        out->vaddr = ph.p_vaddr;
        out->filesz = ph.p_filesz;
        out->memsz = ph.p_memsz;
        return 0;
    }

    Elf32_Phdr ph;
    if (fread(&ph, sizeof(ph), 1, f) != 1)
        return -1;
    out->type = ph.p_type;
    out->offset = ph.p_offset;
    out->vaddr = ph.p_vaddr;
    out->filesz = ph.p_filesz;
    out->memsz = ph.p_memsz;
    return 0;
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

    Header eh;
    if (read_header(elf, &eh) != 0)
    {
        fprintf(stderr, "mkelf: %s: not a valid 32-bit or 64-bit LE ELF\n", argv[1]);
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
    uint64_t load_base = 0;
    int found_load = 0;
    for (unsigned i = 0; i < eh.phnum; i++)
    {
        Segment ph;
        if (read_phdr(elf, &eh, i, &ph))
            continue;
        if (ph.type != PT_LOAD)
            continue;
        if (eh.entry >= ph.vaddr && eh.entry < ph.vaddr + ph.memsz)
        {
            load_base = ph.vaddr;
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

    uint32_t entry_offset = (uint32_t)(eh.entry - load_base);

    /* Compute flat binary extent across all PT_LOAD segments at or above
       load_base -- file-backed content only (.text/.rodata/.data).
       Segments entirely below load_base (the header-only one noted
       above) are intentionally skipped: the app's code never references
       its own ELF header at runtime, so there's nothing there worth
       keeping, and including it would require a negative offset. */
    uint64_t bin_end = load_base;
    /* Compute the FULL memory extent including .bss (p_memsz, not just
       p_filesz). The kernel loader needs this to zero-fill .bss itself,
       since that space has no file content to read in the first place. */
    uint64_t mem_end = load_base;
    for (unsigned i = 0; i < eh.phnum; i++)
    {
        Segment ph;
        if (read_phdr(elf, &eh, i, &ph))
            continue;
        if (ph.type != PT_LOAD)
            continue;
        if (ph.vaddr < load_base)
            continue;
        uint64_t fend = ph.vaddr + ph.filesz;
        if (fend > bin_end)
            bin_end = fend;
        uint64_t mend = ph.vaddr + ph.memsz;
        if (mend > mem_end)
            mem_end = mend;
    }
    uint32_t bin_size = (uint32_t)(bin_end - load_base);
    uint32_t mem_size = (uint32_t)(mem_end - load_base);

    uint8_t *body = (uint8_t *)calloc(1, bin_size ? bin_size : 1);
    if (!body)
    {
        fprintf(stderr, "mkelf: out of memory\n");
        fclose(elf);
        return 1;
    }

    /* Copy each PT_LOAD's file content into the flat buffer, again
       skipping anything below load_base for the same reason as above. */
    for (unsigned i = 0; i < eh.phnum; i++)
    {
        Segment ph;
        if (read_phdr(elf, &eh, i, &ph))
            continue;
        if (ph.type != PT_LOAD || ph.filesz == 0)
            continue;
        if (ph.vaddr < load_base)
            continue;
        if (fseek(elf, (long)ph.offset, SEEK_SET))
            continue;
        if (fread(body + (ph.vaddr - load_base), 1, (size_t)ph.filesz, elf) != ph.filesz)
        {
            fprintf(stderr, "mkelf: %s: short read of a PT_LOAD segment\n", argv[1]);
            free(body);
            fclose(elf);
            return 1;
        }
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

    printf("mkelf: %s -> %s  entry_offset=0x%x  body=%u bytes  mem_size=%u bytes\n",
           argv[1], argv[2], entry_offset, bin_size, mem_size);
    return 0;
}