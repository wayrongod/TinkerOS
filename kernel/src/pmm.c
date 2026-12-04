#include "pmm.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "string.h"


#define PMM_MAX_PHYS (4ULL * 1024ULL * 1024ULL * 1024ULL)
#define PMM_MAX_PAGES (PMM_MAX_PHYS / PMM_PAGE_SIZE)
#define PMM_LOW_RESERVED (1024ULL * 1024ULL)

static uint8_t bitmap[PMM_MAX_PAGES / 8];
static uint16_t page_refs[PMM_MAX_PAGES];
static uint64_t total_pages;
static uint64_t free_pages;
static uint64_t search_hint;

static bool page_used(uint64_t page) {
    return (bitmap[page / 8] & (uint8_t)(1u << (page % 8))) != 0;
}

static void mark_used(uint64_t page) {
    bitmap[page / 8] |= (uint8_t)(1u << (page % 8));
}

static void mark_free(uint64_t page) {
    bitmap[page / 8] &= (uint8_t)~(1u << (page % 8));
}

static uint64_t align_up(uint64_t value, uint64_t alignment) {
    return (value + alignment - 1) & ~(alignment - 1);
}

static uint64_t align_down(uint64_t value, uint64_t alignment) {
    return value & ~(alignment - 1);
}

void pmm_init(const struct boot_info *info) {
    memset(bitmap, 0xff, sizeof(bitmap));
    memset(page_refs, 0, sizeof(page_refs));
    total_pages = 0;
    free_pages = 0;
    search_hint = PMM_LOW_RESERVED / PMM_PAGE_SIZE;

    for (uint32_t i = 0; i < info->memory_map_count && i < TINKEROS_MAX_MEMMAP; i++) {
        const struct boot_memory_entry *entry = &info->memory_map[i];

        if (entry->type != BOOT_MEMORY_USABLE) {
            continue;
        }

        uint64_t start = align_up(entry->base, PMM_PAGE_SIZE);
        uint64_t end = align_down(entry->base + entry->length, PMM_PAGE_SIZE);

        if (end > PMM_MAX_PHYS) {
            end = PMM_MAX_PHYS;
        }
        if (start >= end) {
            continue;
        }

        for (uint64_t page = start / PMM_PAGE_SIZE;
             page < end / PMM_PAGE_SIZE;
             page++) {
            if (page_used(page)) {
                mark_free(page);
                free_pages++;
                total_pages++;
            }
        }
    }

    
    for (uint64_t page = 0; page < PMM_LOW_RESERVED / PMM_PAGE_SIZE; page++) {
        if (!page_used(page)) {
            mark_used(page);
            free_pages--;
        }
    }
}

uint64_t pmm_alloc_page(void) {
    for (uint64_t page = search_hint; page < PMM_MAX_PAGES; page++) {
        if (!page_used(page)) {
            mark_used(page);
            page_refs[page] = 1;
            free_pages--;
            search_hint = page + 1;
            return page * PMM_PAGE_SIZE;
        }
    }

    
    for (uint64_t page = PMM_LOW_RESERVED / PMM_PAGE_SIZE;
         page < search_hint;
         page++) {
        if (!page_used(page)) {
            mark_used(page);
            page_refs[page] = 1;
            free_pages--;
            search_hint = page + 1;
            return page * PMM_PAGE_SIZE;
        }
    }

    return 0;
}

void pmm_free_page(uint64_t physical_address) {
    if ((physical_address & (PMM_PAGE_SIZE - 1)) != 0
     || physical_address < PMM_LOW_RESERVED
     || physical_address >= PMM_MAX_PHYS) {
        return;
    }

    uint64_t page = physical_address / PMM_PAGE_SIZE;
    if (!page_used(page)) {
        return;
    }
    if (page_refs[page] > 1) {
        page_refs[page]--;
        return;
    }
    page_refs[page] = 0;
    mark_free(page);
    free_pages++;
    if (page < search_hint) {
        search_hint = page;
    }
}

void pmm_ref_page(uint64_t physical_address) {
    if ((physical_address & (PMM_PAGE_SIZE - 1)) != 0
     || physical_address < PMM_LOW_RESERVED
     || physical_address >= PMM_MAX_PHYS) {
        return;
    }
    uint64_t page = physical_address / PMM_PAGE_SIZE;
    if (page_used(page)) {
        page_refs[page]++;
    }
}

uint16_t pmm_refcount(uint64_t physical_address) {
    if ((physical_address & (PMM_PAGE_SIZE - 1)) != 0
     || physical_address < PMM_LOW_RESERVED
     || physical_address >= PMM_MAX_PHYS) {
        return 0;
    }
    return page_refs[physical_address / PMM_PAGE_SIZE];
}

uint64_t pmm_total_pages(void) {
    return total_pages;
}

uint64_t pmm_free_pages(void) {
    return free_pages;
}
