#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "console.h"
#include "fat32.h"
#include "gpt.h"
#include "vfs.h"
#include "tinkfs.h"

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

#define TINKFS_PREFIX "/tinkfs"

static const char *tinkfs_strip(const char *path) {
    size_t n = sizeof(TINKFS_PREFIX) - 1;
    for (size_t i = 0; i < n; i++) {
        if (path[i] != TINKFS_PREFIX[i]) { return NULL; }
    }
    const char *rest = path + n;
    if (*rest == '/') { rest++; }
    if (*rest == '\0') { rest = ""; }
    return rest;
}

void vfs_list(const char *path) {
    if (!vfs_mounted) {
        kprintf("ls: filesystem not mounted\n");
        return;
    }
    const char *p = path == NULL ? "/" : path;
    const char *tfs = tinkfs_strip(p);
    if (tfs != NULL) {
        struct tinkfs_dirent entries[TINKFS_MAX_FILES];
        size_t count = tinkfs_list(entries, TINKFS_MAX_FILES);
        for (size_t i = 0; i < count; i++) {
            kprintf("%lu %s\n", (unsigned long)entries[i].size, entries[i].name);
        }
        return;
    }
    fat32_list(p);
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
    const char *tfs = tinkfs_strip(path);
    if (tfs != NULL) {
        void *data = NULL;
        uint64_t size = 0;
        if (tfs[0] == '\0' || !tinkfs_read(tfs, &data, &size)) {
            kprintf("cat: not found: %s\n", path);
            return;
        }
        for (uint64_t i = 0; i < size; i++) {
            kprintf("%c", ((char *)data)[i]);
        }
        if (size == 0 || ((char *)data)[size - 1] != '\n') {
            kprintf("\n");
        }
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
    const char *tfs = tinkfs_strip(path);
    if (tfs != NULL) {
        if (!tinkfs_ready()) { tinkfs_mount(NULL); }
        return tfs[0] != '\0' ? tinkfs_create(tfs) : false;
    }
    return fat32_create(path);
}

bool vfs_write(const char *path, const void *data, uint64_t size) {
    if (!vfs_mounted || path == NULL || path[0] == '\0') {
        return false;
    }
    const char *tfs = tinkfs_strip(path);
    if (tfs != NULL) {
        if (!tinkfs_ready()) { tinkfs_mount(NULL); }
        return tfs[0] != '\0' ? tinkfs_write(tfs, data, size) : false;
    }
    return fat32_write(path, data, size);
}

bool vfs_append(const char *path, const void *data, uint64_t size) {
    if (!vfs_mounted || path == NULL || path[0] == '\0') {
        return false;
    }
    const char *tfs = tinkfs_strip(path);
    if (tfs != NULL) {
        if (!tinkfs_ready()) { tinkfs_mount(NULL); }
        return tfs[0] != '\0' ? tinkfs_append(tfs, data, size) : false;
    }
    return fat32_append(path, data, size);
}

bool vfs_remove(const char *path) {
    if (!vfs_mounted || path == NULL || path[0] == '\0') {
        return false;
    }
    const char *tfs = tinkfs_strip(path);
    if (tfs != NULL) {
        return tfs[0] != '\0' ? tinkfs_remove(tfs) : false;
    }
    return fat32_remove(path);
}
bool vfs_read_file(const char *path, void **data, uint64_t *size) {
    if (!vfs_mounted || path == NULL || path[0] == '\0') {
        return false;
    }
    const char *tfs = tinkfs_strip(path);
    if (tfs != NULL) {
        if (!tinkfs_ready()) { tinkfs_mount(NULL); }
        return tfs[0] != '\0' ? tinkfs_read(tfs, data, size) : false;
    }
    return fat32_read_file(path, data, size);
}
