#ifndef TINKEROS_FAT32_H
#define TINKEROS_FAT32_H

#include <stdbool.h>
#include <stdint.h>

bool fat32_mount(uint64_t partition_lba);
bool fat32_ready(void);

void fat32_list(const char *path);
void fat32_cat(const char *path);
bool fat32_read_file(const char *path, void **data, uint64_t *size);

bool fat32_mkdir(const char *path);
bool fat32_create(const char *path);
bool fat32_write(const char *path, const void *data, uint64_t size);
bool fat32_append(const char *path, const void *data, uint64_t size);
bool fat32_remove(const char *path);

typedef struct {
    char name[64];
    uint8_t attr;
    uint32_t cluster;
    uint32_t size;
} fat32_entry_t;

int fat32_readdir(const char *path, fat32_entry_t *entries, int max);

#endif
