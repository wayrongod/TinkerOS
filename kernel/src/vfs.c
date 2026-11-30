#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "console.h"
#include "fat32.h"
#include "gpt.h"
#include "vfs.h"

static bool vfs_mounted;

bool vfs_init(void) {
    vfs_mounted = false;

    uint64_t start = 0;
    uint64_t size = 0;
    if (!gpt_find_esp(&start, &size)) {
        kprintf("vfs: ESP partition not found\n");
        return false;
    }
    if (!fat32_mount(start)) {
        kprintf("vfs: FAT32 mount failed (LBA %lu)\n", (unsigned long)start);
        return false;
    }

    vfs_mounted = true;
    kprintf("vfs: mounted ESP at LBA %lu (%lu sectors)\n",
            (unsigned long)start, (unsigned long)size);
    return true;
}

bool vfs_ready(void) {
    return vfs_mounted;
}

void vfs_list(const char *path) {
    if (!vfs_mounted) {
        kprintf("ls: filesystem not mounted\n");
        return;
    }
    fat32_list(path == NULL ? "/" : path);
}

void vfs_cat(const char *path) {
    if (!vfs_mounted) {
        kprintf("cat: filesystem not mounted\n");
        return;
    }
    if (path == NULL || path[0] == '\0') {
        kprintf("usage: cat PATH\n");
        return;
    }
    fat32_cat(path);
}

bool vfs_mkdir(const char *path) {
    if (!vfs_mounted || path == NULL || path[0] == '\0') {
        return false;
    }
    return fat32_mkdir(path);
}

bool vfs_create(const char *path) {
    if (!vfs_mounted || path == NULL || path[0] == '\0') {
        return false;
    }
    return fat32_create(path);
}

bool vfs_write(const char *path, const void *data, uint64_t size) {
    if (!vfs_mounted || path == NULL || path[0] == '\0') {
        return false;
    }
    return fat32_write(path, data, size);
}

bool vfs_append(const char *path, const void *data, uint64_t size) {
    if (!vfs_mounted || path == NULL || path[0] == '\0') {
        return false;
    }
    return fat32_append(path, data, size);
}

bool vfs_remove(const char *path) {
    if (!vfs_mounted || path == NULL || path[0] == '\0') {
        return false;
    }
    return fat32_remove(path);
}
bool vfs_read_file(const char *path, void **data, uint64_t *size) {
    if (!vfs_mounted || path == NULL || path[0] == '\0') {
        return false;
    }
    return fat32_read_file(path, data, size);
}
