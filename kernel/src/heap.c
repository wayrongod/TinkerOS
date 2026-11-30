#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "console.h"
#include "heap.h"
#include "panic.h"
#include "pmm.h"
#include "vmm.h"

#define HEAP_SIZE (64ULL * 1024ULL * 1024ULL)
#define HEAP_ALIGNMENT 16ULL
#define MIN_BLOCK_PAYLOAD 32ULL

typedef struct block_header {
    uint64_t size;
    uint32_t free;
    uint32_t reserved;
    struct block_header *next;
} __attribute__((aligned(HEAP_ALIGNMENT))) block_header_t;

static uint64_t heap_base;
static uint64_t heap_end;
static block_header_t *heap_head;

static uint64_t save_flags(void) {
    uint64_t flags;
    __asm__ volatile("pushfq; pop %0" : "=r"(flags));
    return flags;
}

static void restore_flags(uint64_t flags) {
    __asm__ volatile("push %0; popfq" :: "r"(flags) : "memory", "cc");
}

static void cli(void) {
    __asm__ volatile("cli");
}


void heap_init(const struct boot_info *info) {
    heap_base = (info->kernel_virtual_base + info->kernel_size +
                 0x200000ULL - 1) & ~(0x200000ULL - 1);
    heap_base += 0x200000ULL; /* leave a guard gap */
    heap_end = heap_base + HEAP_SIZE;

    for (uint64_t virtual = heap_base; virtual < heap_end;
         virtual += PMM_PAGE_SIZE) {
        uint64_t physical = pmm_alloc_page();
        if (physical == 0) {
            panic("heap_init: out of physical memory");
        }
        if (!vmm_map_page(virtual, physical,
                          VMM_FLAG_WRITE | VMM_FLAG_NX)) {
            panic("heap_init: cannot map heap page");
        }
    }

    heap_head = (block_header_t *)heap_base;
    heap_head->size = HEAP_SIZE - sizeof(block_header_t);
    heap_head->free = 1;
    heap_head->reserved = 0;
    heap_head->next = NULL;

    /* Guard pages: leave the pages immediately before and after the heap
       unmapped so a linear overflow traps instead of corrupting memory. */
    vmm_unmap_page(heap_base - PMM_PAGE_SIZE);
    vmm_unmap_page(heap_end);

    vmm_set_heap_range(heap_base, heap_end);
}

void *kmalloc(size_t size) {
    if (size == 0) {
        return NULL;
    }

    size = (size + HEAP_ALIGNMENT - 1) & ~(HEAP_ALIGNMENT - 1);
    if (size < MIN_BLOCK_PAYLOAD) {
        size = MIN_BLOCK_PAYLOAD;
    }

    uint64_t flags = save_flags();
    cli();

    block_header_t *current = heap_head;
    while (current != NULL) {
        if (current->free && current->size >= size) {
            if (current->size >= size + sizeof(block_header_t) + HEAP_ALIGNMENT) {
                block_header_t *next_block =
                    (block_header_t *)((uint8_t *)current +
                                       sizeof(block_header_t) + size);
                next_block->size =
                    current->size - size - sizeof(block_header_t);
                next_block->free = 1;
                next_block->reserved = 0;
                next_block->next = current->next;
                current->next = next_block;
                current->size = size;
            }
            current->free = 0;
            void *result = (void *)((uint8_t *)current + sizeof(block_header_t));

            restore_flags(flags);
            return result;
        }
        current = current->next;
    }

    restore_flags(flags);
    return NULL;
}

void kfree(void *pointer) {
    if (pointer == NULL) {
        return;
    }

    block_header_t *block =
        (block_header_t *)((uint8_t *)pointer - sizeof(block_header_t));

    uint64_t flags = save_flags();
    cli();

    block->free = 1;

    /* Coalesce adjacent free blocks. */
    block_header_t *current = heap_head;
    while (current != NULL && current->next != NULL) {
        if (current->free && current->next->free) {
            current->size += sizeof(block_header_t) + current->next->size;
            current->next = current->next->next;
            continue; /* re-check the same block */
        }
        current = current->next;
    }

    restore_flags(flags);
}

void heap_stats(uint64_t *total_bytes, uint64_t *used_bytes,
                uint64_t *free_bytes, uint64_t *block_count) {
    uint64_t total = 0;
    uint64_t used = 0;
    uint64_t free = 0;
    uint64_t blocks = 0;

    uint64_t flags = save_flags();
    cli();

    block_header_t *current = heap_head;
    while (current != NULL) {
        blocks++;
        total += current->size + sizeof(block_header_t);
        if (current->free) {
            free += current->size;
        } else {
            used += current->size;
        }
        current = current->next;
    }

    restore_flags(flags);

    if (total_bytes != NULL) {
        *total_bytes = total;
    }
    if (used_bytes != NULL) {
        *used_bytes = used;
    }
    if (free_bytes != NULL) {
        *free_bytes = free;
    }
    if (block_count != NULL) {
        *block_count = blocks;
    }
}
