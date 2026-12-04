#ifndef TINKEROS_VMM_H
#define TINKEROS_VMM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "tinkeros/boot_info.h"

struct process;

#define VMM_PAGE_SIZE 4096ULL

#define VMM_FLAG_READ   0x001ULL
#define VMM_FLAG_WRITE  0x002ULL
#define VMM_FLAG_USER   0x004ULL
#define VMM_FLAG_NX     (1ULL << 63)

void vmm_init(const struct boot_info *info);
bool vmm_map_page(uint64_t virtual_address, uint64_t physical_address,
                  uint64_t flags);
bool vmm_map_page_in(uint64_t pml4_physical, uint64_t virtual_address,
                     uint64_t physical_address, uint64_t flags);
void vmm_unmap_page(uint64_t virtual_address);
bool vmm_map_range(uint64_t virtual_address, uint64_t physical_address,
                   uint64_t page_count, uint64_t flags);

void vmm_set_heap_range(uint64_t base, uint64_t end);
uint64_t vmm_create_user_pml4(void);
bool vmm_clone_user_pml4(uint64_t source_pml4, uint64_t destination_pml4,
                         uint64_t *pages, size_t *page_count,
                         size_t max_pages);
bool vmm_clone_user_pml4_cow(uint64_t source_pml4, uint64_t destination_pml4,
                             uint64_t *pages, size_t *page_count,
                             size_t max_pages);
bool vmm_handle_cow_fault(struct process *process, uint64_t virtual_address);
void vmm_tlb_flush(void);
void vmm_destroy_user_pml4(uint64_t pml4_physical);
void vmm_switch_address_space(uint64_t pml4_physical);
void vmm_map_current_stack(uint64_t pml4_physical);
uint64_t vmm_heap_base(void);
uint64_t vmm_heap_end(void);

#endif
