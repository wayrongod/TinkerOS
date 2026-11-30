#ifndef TINKEROS_VFS_H
#define TINKEROS_VFS_H

#include <stdbool.h>

bool vfs_init(void);
bool vfs_ready(void);
void vfs_list(const char *path);
void vfs_cat(const char *path);

#endif
