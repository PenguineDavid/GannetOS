/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef ELF_H
#define ELF_H

#include <stdint.h>

#define ELF_MAGIC 0x464C457Fu /* "\x7fELF" in little-endian */

struct elf_header 
{
    uint32_t magic;
    uint32_t entry_offset;
    uint32_t mem_size;
    uint32_t reserved1;
} __attribute__((packed));

#endif