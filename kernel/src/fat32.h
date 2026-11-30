#ifndef TINKEROS_FAT32_H
#define TINKEROS_FAT32_H

#include <stdbool.h>
#include <stdint.h>

bool fat32_mount(uint64_t partition_lba);
bool fat32_ready(void);

void fat32_list(const char *path);
void fat32_cat(const char *path);

#endif
