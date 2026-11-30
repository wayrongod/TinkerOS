#ifndef TINKEROS_VFS_H
#define TINKEROS_VFS_H

#include <stdbool.h>

bool vfs_init(void);
bool vfs_ready(void);
void vfs_list(const char *path);
void vfs_cat(const char *path);
bool vfs_read_file(const char *path, void **data, uint64_t *size);

bool vfs_mkdir(const char *path);
bool vfs_create(const char *path);
bool vfs_write(const char *path, const void *data, uint64_t size);
bool vfs_append(const char *path, const void *data, uint64_t size);
bool vfs_remove(const char *path);

#endif
