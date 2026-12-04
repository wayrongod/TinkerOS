#ifndef TINKEROS_TINKFS_H
#define TINKEROS_TINKFS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TINKFS_MAGIC 0x54494E4B465331ULL
#define TINKFS_VERSION 1u
#define TINKFS_NAME_LEN 32
#define TINKFS_MAX_FILES 32
#define TINKFS_BLOCK_SIZE 512u
#define TINKFS_DATA_BLOCKS 32u

struct tinkfs_dirent {
    int used;
    char name[TINKFS_NAME_LEN];
    uint32_t size;
    uint32_t start_block;
    uint32_t block_count;
};

bool tinkfs_format(void);
bool tinkfs_mount(const char *backing_path);
bool tinkfs_sync(void);
bool tinkfs_ready(void);
size_t tinkfs_list(struct tinkfs_dirent *out, size_t max);
bool tinkfs_create(const char *name);
bool tinkfs_write(const char *name, const void *data, uint64_t size);
bool tinkfs_read(const char *name, void **data, uint64_t *size);
bool tinkfs_append(const char *name, const void *data, uint64_t size);
bool tinkfs_rename(const char *old_name, const char *new_name);
bool tinkfs_remove(const char *name);
uint64_t tinkfs_file_size(const char *name);
bool tinkfs_exists(const char *name);

#endif
