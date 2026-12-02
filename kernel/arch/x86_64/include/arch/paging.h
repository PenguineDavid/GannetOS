/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef PAGING_H
#define PAGING_H

#include <stdint.h>

#define PAGE_SIZE 4096

#define PAGE_PRESENT 0x1
#define PAGE_RW      0x2
#define PAGE_USER    0x4

/* Same API as the 32-bit paging.h. "Directory" here means the top-level
   PML4 table, and the values passed around are its physical address
   (identity-mapped, so also its kernel virtual address). All user-visible
   addresses in GannetOS live below 4 GiB, so uintptr_t values for vaddr
   arguments always fit the 32-bit syscall ABI. */
void paging_init(void);
int  paging_enabled(void);

uintptr_t paging_kernel_directory_phys(void);
uintptr_t paging_clone_kernel_directory(void);
void paging_free_directory(uintptr_t dir_phys);
void paging_switch_directory(uintptr_t phys_addr);

uintptr_t paging_map_private_page(uintptr_t dir_phys, uintptr_t vaddr);
void paging_mark_kernel_region_user(uintptr_t vaddr, uintptr_t length);

/* pde_out/pte_out receive the page-directory and page-table entries for
   vaddr (0 if not present), truncated to the low 32 bits for diagnostics. */
void paging_get_directory_entries(uintptr_t dir_phys, uintptr_t vaddr,
                                  uint32_t *pde_out, uint32_t *pte_out);

void paging_free_private_pages(uintptr_t dir_phys);
void paging_share_pde(uintptr_t dst_dir_phys, uintptr_t src_dir_phys, uintptr_t vaddr);
void paging_unmap_page(uintptr_t vaddr);

#endif