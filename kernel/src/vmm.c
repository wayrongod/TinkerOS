#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "console.h"
#include "panic.h"
#include "pmm.h"
#include "process.h"
#include "tinkeros/boot_info.h"
#include "vmm.h"

#define PTE_PRESENT (1ULL << 0)
#define PTE_WRITE   (1ULL << 1)
#define PTE_USER    (1ULL << 2)
#define PTE_HUGE    (1ULL << 7)
#define PTE_NX      (1ULL << 63)
#define PTE_COW     (1ULL << 9)
#define PTE_ADDR_MASK 0x000ffffffffff000ULL
#define PTE_FLAGS_MASK (0xFFFULL | PTE_NX)

static uint64_t hhdm_offset;
static uint64_t cr3_physical;

static uint64_t *table_at(uint64_t physical_address) {
    return (uint64_t *)(hhdm_offset + physical_address);
}

void vmm_init(const struct boot_info *info) {
    hhdm_offset = info->hhdm_offset;
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3_physical));
    cr3_physical &= PTE_ADDR_MASK;
}

static uint64_t *ensure_table(uint64_t *table, size_t index) {
    if (table[index] & PTE_PRESENT) {
        if (table[index] & PTE_HUGE) {
            return NULL; 
        }
        return table_at(table[index] & PTE_ADDR_MASK);
    }

    uint64_t physical = pmm_alloc_page();
    if (physical == 0) {
        return NULL;
    }
    uint64_t *new_table = table_at(physical);
    memset(new_table, 0, PMM_PAGE_SIZE);
    table[index] = physical | PTE_PRESENT | PTE_WRITE;
    return new_table;
}

bool vmm_map_page(uint64_t virtual_address, uint64_t physical_address,
                  uint64_t flags) {
    return vmm_map_page_in(cr3_physical, virtual_address, physical_address, flags);
}

bool vmm_map_page_in(uint64_t pml4_physical, uint64_t virtual_address,
                     uint64_t physical_address, uint64_t flags) {
    if ((virtual_address & (PMM_PAGE_SIZE - 1)) != 0) {
        return false;
    }
    if ((physical_address & (PMM_PAGE_SIZE - 1)) != 0) {
        return false;
    }

    uint64_t *pml4 = table_at(pml4_physical);
    size_t i4 = (virtual_address >> 39) & 0x1FF;
    uint64_t *pdpt = ensure_table(pml4, i4);
    if (pdpt == NULL) {
        return false;
    }
    if (flags & VMM_FLAG_USER) {
        pml4[i4] |= PTE_USER;
    }

    size_t i3 = (virtual_address >> 30) & 0x1FF;
    uint64_t *pd = ensure_table(pdpt, i3);
    if (pd == NULL) {
        return false;
    }
    if (flags & VMM_FLAG_USER) {
        pdpt[i3] |= PTE_USER;
    }

    size_t i2 = (virtual_address >> 21) & 0x1FF;
    if (pd[i2] & PTE_HUGE) {
        uint64_t huge_phys = pd[i2] & 0xFFFFFFFFFFE00000ULL;
        uint64_t hflags = pd[i2] & 0xFFF & ~PTE_HUGE;
        uint64_t new_pt_phys = pmm_alloc_page();
        if (new_pt_phys == 0) {
            return false;
        }
        uint64_t *new_pt = table_at(new_pt_phys);
        for (size_t i = 0; i < 512; i++) {
            new_pt[i] = (huge_phys + i * PMM_PAGE_SIZE) | hflags;
        }
        pd[i2] = new_pt_phys | PTE_PRESENT | PTE_WRITE;
        if (flags & VMM_FLAG_USER) {
            pd[i2] |= PTE_USER;
        }
    }
    uint64_t *pt = ensure_table(pd, i2);
    if (pt == NULL) {
        return false;
    }
    if (flags & VMM_FLAG_USER) {
        pd[i2] |= PTE_USER;
    }

    size_t i1 = (virtual_address >> 12) & 0x1FF;
    uint64_t pte_flags = flags & ~PTE_ADDR_MASK;
    if (flags & VMM_FLAG_USER) {
        pte_flags |= PTE_USER;
    }
    pt[i1] = physical_address | pte_flags | PTE_PRESENT;
    __asm__ volatile("invlpg (%0)" :: "r"(virtual_address) : "memory");
    return true;
}

void vmm_unmap_page(uint64_t virtual_address) {
    if ((virtual_address & (PMM_PAGE_SIZE - 1)) != 0) {
        return;
    }

    uint64_t *pml4 = table_at(cr3_physical);
    size_t i4 = (virtual_address >> 39) & 0x1FF;
    if (!(pml4[i4] & PTE_PRESENT)) {
        return;
    }
    uint64_t *pdpt = table_at(pml4[i4] & PTE_ADDR_MASK);
    size_t i3 = (virtual_address >> 30) & 0x1FF;
    if (!(pdpt[i3] & PTE_PRESENT)) {
        return;
    }
    uint64_t *pd = table_at(pdpt[i3] & PTE_ADDR_MASK);
    size_t i2 = (virtual_address >> 21) & 0x1FF;
    if (!(pd[i2] & PTE_PRESENT)) {
        return;
    }
    uint64_t *pt = table_at(pd[i2] & PTE_ADDR_MASK);
    size_t i1 = (virtual_address >> 12) & 0x1FF;
    pt[i1] = 0;
    __asm__ volatile("invlpg (%0)" :: "r"(virtual_address) : "memory");
}

bool vmm_map_range(uint64_t virtual_address, uint64_t physical_address,
                   uint64_t page_count, uint64_t flags) {
    for (uint64_t i = 0; i < page_count; i++) {
        uint64_t virt = virtual_address + i * PMM_PAGE_SIZE;
        uint64_t phys = physical_address + i * PMM_PAGE_SIZE;
        if (!vmm_map_page(virt, phys, flags)) {
            
            for (uint64_t j = 0; j < i; j++) {
                vmm_unmap_page(virtual_address + j * PMM_PAGE_SIZE);
            }
            return false;
        }
    }
    return true;
}

static uint64_t heap_base_address;
static uint64_t heap_end_address;

uint64_t vmm_create_user_pml4(void) {
    uint64_t new_pml4_phys = pmm_alloc_page();
    if (new_pml4_phys == 0) {
        return 0;
    }
    uint64_t *new_pml4 = table_at(new_pml4_phys);
    memset(new_pml4, 0, PMM_PAGE_SIZE);

    uint64_t *kernel_pml4 = table_at(cr3_physical);
    for (size_t i = 256; i < 512; i++) {
        new_pml4[i] = kernel_pml4[i];
    }
    return new_pml4_phys;
}

static bool clone_user_table(uint64_t source_physical,
                             uint64_t destination_physical, size_t level,
                             uint64_t *pages, size_t *page_count,
                             size_t max_pages) {
    uint64_t *source = table_at(source_physical);
    uint64_t *destination = table_at(destination_physical);

    size_t limit = level == 0 ? 256 : 512;
    for (size_t i = 0; i < limit; i++) {
        uint64_t entry = source[i];
        if ((entry & PTE_PRESENT) == 0) {
            continue;
        }

        if (level < 3) {
            if (entry & PTE_HUGE) {
                return false;
            }
            uint64_t table_physical = pmm_alloc_page();
            if (table_physical == 0) {
                return false;
            }
            uint64_t *table = table_at(table_physical);
            memset(table, 0, PMM_PAGE_SIZE);
            destination[i] = (entry & (0xFFFULL | PTE_NX)) | table_physical;
            if (!clone_user_table(entry & PTE_ADDR_MASK, table_physical,
                                  level + 1, pages, page_count, max_pages)) {
                return false;
            }
            continue;
        }

        if (*page_count >= max_pages) {
            return false;
        }
        uint64_t page_physical = pmm_alloc_page();
        if (page_physical == 0) {
            return false;
        }
        memcpy(table_at(page_physical), table_at(entry & PTE_ADDR_MASK),
               PMM_PAGE_SIZE);
        destination[i] = (entry & (0xFFFULL | PTE_NX)) | page_physical;
        pages[(*page_count)++] = page_physical;
    }
    return true;
}

bool vmm_clone_user_pml4(uint64_t source_pml4, uint64_t destination_pml4,
                         uint64_t *pages, size_t *page_count,
                         size_t max_pages) {
    if (source_pml4 == 0 || destination_pml4 == 0 || pages == NULL
     || page_count == NULL) {
        return false;
    }

    *page_count = 0;
    return clone_user_table(source_pml4, destination_pml4, 0, pages,
                            page_count, max_pages);
}


static bool clone_user_table_cow(uint64_t source_physical,
                                 uint64_t destination_physical, size_t level,
                                 uint64_t *pages, size_t *page_count,
                                 size_t max_pages) {
    uint64_t *source = table_at(source_physical);
    uint64_t *destination = table_at(destination_physical);

    size_t limit = level == 0 ? 256 : 512;
    for (size_t i = 0; i < limit; i++) {
        uint64_t entry = source[i];
        if ((entry & PTE_PRESENT) == 0) {
            continue;
        }

        if (level < 3) {
            if (entry & PTE_HUGE) {
                return false;
            }
            uint64_t table_physical = pmm_alloc_page();
            if (table_physical == 0) {
                return false;
            }
            uint64_t *table = table_at(table_physical);
            memset(table, 0, PMM_PAGE_SIZE);
            destination[i] = (entry & PTE_FLAGS_MASK) | table_physical;
            if (!clone_user_table_cow(entry & PTE_ADDR_MASK, table_physical,
                                      level + 1, pages, page_count,
                                      max_pages)) {
                return false;
            }
            continue;
        }

        if (*page_count >= max_pages) {
            return false;
        }
        uint64_t page_physical = entry & PTE_ADDR_MASK;
        uint64_t flags = (entry & PTE_FLAGS_MASK) & ~PTE_WRITE;
        flags |= PTE_COW;
        source[i] = (entry & PTE_ADDR_MASK) | flags | PTE_PRESENT;
        destination[i] = page_physical | flags | PTE_PRESENT;
        pmm_ref_page(page_physical);
        pages[(*page_count)++] = page_physical;
    }
    return true;
}

bool vmm_clone_user_pml4_cow(uint64_t source_pml4, uint64_t destination_pml4,
                             uint64_t *pages, size_t *page_count,
                             size_t max_pages) {
    if (source_pml4 == 0 || destination_pml4 == 0 || pages == NULL
     || page_count == NULL) {
        return false;
    }
    *page_count = 0;
    return clone_user_table_cow(source_pml4, destination_pml4, 0, pages,
                                page_count, max_pages);
}

bool vmm_handle_cow_fault(struct process *process, uint64_t virtual_address) {
    if (process == NULL || process->pml4 == 0) {
        return false;
    }
    uint64_t cr3;
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    uint64_t *pml4 = table_at(cr3 & PTE_ADDR_MASK);

    uint64_t va = virtual_address & ~(PMM_PAGE_SIZE - 1);
    uint64_t i4 = (va >> 39) & 0x1ff;
    uint64_t i3 = (va >> 30) & 0x1ff;
    uint64_t i2 = (va >> 21) & 0x1ff;
    uint64_t i1 = (va >> 12) & 0x1ff;
    if (i4 >= 256) {
        return false;
    }
    if ((pml4[i4] & PTE_PRESENT) == 0) {
        return false;
    }
    uint64_t *pdpt = table_at(pml4[i4] & PTE_ADDR_MASK);
    if ((pdpt[i3] & PTE_PRESENT) == 0 || (pdpt[i3] & PTE_HUGE)) {
        return false;
    }
    uint64_t *pd = table_at(pdpt[i3] & PTE_ADDR_MASK);
    if ((pd[i2] & PTE_PRESENT) == 0 || (pd[i2] & PTE_HUGE)) {
        return false;
    }
    uint64_t *pt = table_at(pd[i2] & PTE_ADDR_MASK);
    uint64_t *pte = &pt[i1];
    uint64_t entry = *pte;
    if ((entry & PTE_PRESENT) == 0 || (entry & PTE_COW) == 0) {
        return false;
    }

    uint64_t old_physical = entry & PTE_ADDR_MASK;
    uint64_t flags = (entry & PTE_FLAGS_MASK & ~PTE_COW) | PTE_WRITE
                   | PTE_PRESENT;

    if (pmm_refcount(old_physical) > 1) {
        uint64_t new_physical = pmm_alloc_page();
        if (new_physical == 0) {
            return false;
        }
        memcpy(table_at(new_physical), table_at(old_physical), PMM_PAGE_SIZE);
        pmm_free_page(old_physical);
        *pte = new_physical | flags;
        process_replace_page(process, old_physical, new_physical);
    } else {
        *pte = old_physical | flags;
    }

    __asm__ volatile("invlpg (%0)" :: "r"(va) : "memory");
    return true;
}

void vmm_tlb_flush(void) {
    uint64_t current;
    __asm__ volatile("mov %%cr3, %0" : "=r"(current));
    __asm__ volatile("mov %0, %%cr3" :: "r"(current) : "memory");
}

void vmm_switch_address_space(uint64_t pml4_physical) {
    uint64_t current;
    __asm__ volatile("mov %%cr3, %0" : "=r"(current));
    current &= PTE_ADDR_MASK;
    if (current == pml4_physical || pml4_physical == 0) {
        return;
    }
    __asm__ volatile("mov %0, %%cr3" :: "r"(pml4_physical) : "memory");
}

void vmm_map_current_stack(uint64_t pml4_physical) {
    uint64_t rsp;
    __asm__ volatile("mov %%rsp, %0" : "=r"(rsp));

    uint64_t page = rsp & ~(PMM_PAGE_SIZE - 1);
    for (int i = 3; i >= 0; i--) {
        uint64_t va = page - (uint64_t)i * PMM_PAGE_SIZE;
        if (va >= 0x0000800000000000ULL) {
            continue;
        }
        vmm_map_page_in(pml4_physical, va, va,
                        VMM_FLAG_READ | VMM_FLAG_WRITE);
    }
}

static void free_user_table(uint64_t physical, size_t level) {
    uint64_t *table = table_at(physical);
    for (size_t i = 0; i < 512; i++) {
        uint64_t entry = table[i];
        if ((entry & PTE_PRESENT) == 0 || (entry & PTE_HUGE) != 0) {
            continue;
        }
        if (level < 3) {
            free_user_table(entry & PTE_ADDR_MASK, level + 1);
        }
    }
    pmm_free_page(physical);
}

void vmm_destroy_user_pml4(uint64_t pml4_physical) {
    if (pml4_physical == 0 || pml4_physical == cr3_physical) {
        return;
    }

    uint64_t *pml4 = table_at(pml4_physical);
    for (size_t i = 0; i < 256; i++) {
        uint64_t entry = pml4[i];
        if ((entry & PTE_PRESENT) == 0 || (entry & PTE_HUGE) != 0) {
            continue;
        }
        free_user_table(entry & PTE_ADDR_MASK, 1);
    }
    pmm_free_page(pml4_physical);
}

void vmm_set_heap_range(uint64_t base, uint64_t end) {
    heap_base_address = base;
    heap_end_address = end;
}

uint64_t vmm_heap_base(void) {
    return heap_base_address;
}

uint64_t vmm_heap_end(void) {
    return heap_end_address;
}
