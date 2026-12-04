#ifndef TINKEROS_PMM_H
#define TINKEROS_PMM_H

#include <stdint.h>

#include "tinkeros/boot_info.h"

#define PMM_PAGE_SIZE 4096ULL

void pmm_init(const struct boot_info *info);
uint64_t pmm_alloc_page(void);
void pmm_free_page(uint64_t physical_address);
void pmm_ref_page(uint64_t physical_address);
uint16_t pmm_refcount(uint64_t physical_address);
uint64_t pmm_total_pages(void);
uint64_t pmm_free_pages(void);

#endif
