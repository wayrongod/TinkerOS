#include "loader.h"

#define PAGE_TABLE_POOL_PAGES 256ULL

static uint64_t page_table_pool;
static uint64_t page_table_pool_used;
static uint64_t page_table_pool_pages;

static uint64_t align_down(uint64_t value, uint64_t alignment) {
    return value & ~(alignment - 1);
}

static uint64_t align_up(uint64_t value, uint64_t alignment) {
    return (value + alignment - 1) & ~(alignment - 1);
}

static uint64_t page_table_alloc(void) {
    if (page_table_pool_used >= page_table_pool_pages) {
        loader_fail("page table pool exhausted");
    }

    uint64_t page = page_table_pool + page_table_pool_used * PAGE_SIZE;
    page_table_pool_used++;
    memset((void *)(uintptr_t)page, 0, PAGE_SIZE);
    return page;
}

static uint64_t *next_table(uint64_t *entry) {
    if ((*entry & PTE_PRESENT) == 0) {
        *entry = page_table_alloc() | PTE_PRESENT | PTE_WRITE;
    }
    return (uint64_t *)(uintptr_t)(*entry & PTE_ADDRESS_MASK);
}

static void map_huge(
    uint64_t *pml4,
    uint64_t virtual_address,
    uint64_t physical_address,
    uint64_t size,
    uint64_t flags) {
    if ((virtual_address & (HUGE_PAGE_SIZE - 1)) != 0
     || (physical_address & (HUGE_PAGE_SIZE - 1)) != 0
     || (size & (HUGE_PAGE_SIZE - 1)) != 0) {
        loader_fail("unaligned huge page mapping");
    }

    for (uint64_t offset = 0; offset < size; offset += HUGE_PAGE_SIZE) {
        uint64_t virt = virtual_address + offset;
        uint64_t phys = physical_address + offset;

        uint64_t pml4_index = (virt >> 39) & 0x1ff;
        uint64_t pdpt_index = (virt >> 30) & 0x1ff;
        uint64_t pd_index = (virt >> 21) & 0x1ff;

        uint64_t *pdpt = next_table(&pml4[pml4_index]);
        uint64_t *pd = next_table(&pdpt[pdpt_index]);

        if ((pd[pd_index] & PTE_PRESENT) != 0) {
            loader_fail("page table mapping overlap");
        }

        pd[pd_index] = (phys & PTE_ADDRESS_MASK) | flags | PTE_HUGE | PTE_PRESENT;
    }
}

static void set_huge_flags(
    uint64_t *pml4,
    uint64_t virtual_address,
    uint64_t size,
    uint64_t flags) {
    for (uint64_t offset = 0; offset < size; offset += HUGE_PAGE_SIZE) {
        uint64_t virt = virtual_address + offset;

        uint64_t pml4_index = (virt >> 39) & 0x1ff;
        uint64_t pdpt_index = (virt >> 30) & 0x1ff;
        uint64_t pd_index = (virt >> 21) & 0x1ff;

        uint64_t pml4e = pml4[pml4_index];
        if ((pml4e & PTE_PRESENT) == 0) {
            continue;
        }

        uint64_t *pdpt = (uint64_t *)(uintptr_t)(pml4e & PTE_ADDRESS_MASK);
        uint64_t pdpte = pdpt[pdpt_index];
        if ((pdpte & PTE_PRESENT) == 0 || (pdpte & PTE_HUGE) != 0) {
            continue;
        }

        uint64_t *pd = (uint64_t *)(uintptr_t)(pdpte & PTE_ADDRESS_MASK);
        if ((pd[pd_index] & PTE_PRESENT) != 0) {
            pd[pd_index] |= flags;
        }
    }
}

uint64_t loader_build_page_tables(
    uint64_t kernel_physical_base,
    uint64_t kernel_virtual_base,
    uint64_t kernel_size,
    uint64_t framebuffer_physical,
    uint64_t framebuffer_size,
    uint64_t *page_tables_used) {
    page_table_pool_used = 0;
    EFI_PHYSICAL_ADDRESS pool_physical = 0;
    loader_alloc_pages(PAGE_TABLE_POOL_PAGES, &pool_physical);
    page_table_pool = pool_physical;
    page_table_pool_pages = PAGE_TABLE_POOL_PAGES;

    uint64_t *pml4 = (uint64_t *)(uintptr_t)page_table_alloc();

    uint64_t physical_map_size = (uint64_t)TINKEROS_MAX_PHYS_GB << 30;

    /* The loader keeps running on identity-mapped addresses until CR3 changes. */
    map_huge(pml4, 0, 0, physical_map_size, PTE_PRESENT | PTE_WRITE);

    /* Higher-half direct map: physical address X is at HHDM_BASE + X. */
    map_huge(pml4, TINKEROS_HHDM_BASE, 0, physical_map_size,
             PTE_PRESENT | PTE_WRITE);

    /* The kernel is linked at a fixed higher-half virtual address. */
    map_huge(pml4, kernel_virtual_base, kernel_physical_base, kernel_size,
             PTE_PRESENT | PTE_WRITE);

    /*
     * Framebuffer memory is MMIO. Mark the covering huge pages as
     * uncached in both the identity and HHDM views.
     */
    if (framebuffer_size != 0) {
        uint64_t fb_start = align_down(framebuffer_physical, HUGE_PAGE_SIZE);
        uint64_t fb_end = align_up(framebuffer_physical + framebuffer_size,
                                   HUGE_PAGE_SIZE);
        uint64_t fb_size = fb_end - fb_start;

        if (fb_end <= physical_map_size) {
            set_huge_flags(pml4, fb_start, fb_size, PTE_PCD | PTE_PWT);
            set_huge_flags(pml4, TINKEROS_HHDM_BASE + fb_start, fb_size,
                           PTE_PCD | PTE_PWT);
        }
    }

    if (page_tables_used != 0) {
        *page_tables_used = page_table_pool_used;
    }

    return (uint64_t)(uintptr_t)pml4;
}
