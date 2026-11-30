#ifndef TINKEROS_HEAP_H
#define TINKEROS_HEAP_H

#include <stddef.h>
#include <stdint.h>

#include "tinkeros/boot_info.h"

void heap_init(const struct boot_info *info);
void *kmalloc(size_t size);
void kfree(void *pointer);
void heap_stats(uint64_t *total_bytes, uint64_t *used_bytes,
                uint64_t *free_bytes, uint64_t *block_count);

#endif
