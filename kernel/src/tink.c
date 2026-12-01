#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "console.h"
#include "fat32.h"
#include "heap.h"
#include "string.h"
#include "tink.h"
#include "vfs.h"

#define TINK_REPO "/REPO"
#define TINK_DB "/var/tink"

static void join_path(char *out, size_t out_size, const char *a, const char *b) {
    if (a == NULL || a[0] == '\0') {
        a = "/";
    }
    size_t la = strlen(a);
    if (la + 1 + strlen(b) + 1 > out_size) {
        out[0] = '\0';
        return;
    }
    memcpy(out, a, la);
    if (la > 0 && a[la - 1] != '/') {
        out[la++] = '/';
    }
    size_t lb = strlen(b);
    memcpy(out + la, b, lb);
    out[la + lb] = '\0';
}

static bool ensure_dir(const char *path) {
    if (path == NULL || path[0] == '\0' || (path[0] == '/' && path[1] == '\0')) {
        return true;
    }
    vfs_mkdir(path);
    return true;
}

void tink_list(void) {
    fat32_entry_t entries[32];
    int n = fat32_readdir(TINK_REPO, entries, 32);
    if (n <= 0) {
        kprintf("tink: no packages in %s\n", TINK_REPO);
        return;
    }
    kprintf("Available packages:\n");
    for (int i = 0; i < n; i++) {
        if (entries[i].attr & 0x10) {
            kprintf("  %s/\n", entries[i].name);
        } else {
            kprintf("  %s\n", entries[i].name);
        }
    }
}

void tink_info(const char *name) {
    if (name == NULL) {
        kprintf("usage: tink info NAME\n");
        return;
    }
    char path[256];
    join_path(path, sizeof(path), TINK_REPO, name);
    char meta[256];
    join_path(meta, sizeof(meta), path, "META");
    void *data = NULL;
    uint64_t size = 0;
    if (!vfs_read_file(meta, &data, &size)) {
        kprintf("tink: no metadata for %s\n", name);
        return;
    }
    for (uint64_t i = 0; i < size; i++) {
        char c = ((char *)data)[i];
        kprintf("%c", (c >= 32 && c < 127) || c == '\n' || c == '\r' || c == '\t' ? c : '.');
    }
    if (size > 0 && ((char *)data)[size - 1] != '\n') {
        kprintf("\n");
    }
    kfree(data);
}

static void install_recursive(const char *src, const char *dst, char *manifest, size_t *manifest_len, size_t manifest_cap) {
    fat32_entry_t entries[32];
    int n = fat32_readdir(src, entries, 32);
    for (int i = 0; i < n; i++) {
        if (strcmp(entries[i].name, "META") == 0) {
            continue;
        }
        char src_path[256];
        char dst_path[256];
        join_path(src_path, sizeof(src_path), src, entries[i].name);
        join_path(dst_path, sizeof(dst_path), dst, entries[i].name);

        if (entries[i].attr & 0x10) {
            ensure_dir(dst_path);
            install_recursive(src_path, dst_path, manifest, manifest_len, manifest_cap);
        } else {
            void *data = NULL;
            uint64_t size = 0;
            if (!vfs_read_file(src_path, &data, &size)) {
                kprintf("tink: cannot read %s\n", src_path);
                continue;
            }
            if (!vfs_write(dst_path, data, size)) {
                kprintf("tink: cannot write %s\n", dst_path);
                kfree(data);
                continue;
            }
            
            size_t plen = strlen(dst_path);
            if (*manifest_len + plen + 2 < manifest_cap) {
                memcpy(manifest + *manifest_len, dst_path, plen);
                *manifest_len += plen;
                manifest[(*manifest_len)++] = '\n';
                manifest[*manifest_len] = '\0';
            }
            kfree(data);
            kprintf("  installed %s\n", dst_path);
        }
    }
}

void tink_install(const char *name) {
    if (name == NULL) {
        kprintf("usage: tink install NAME\n");
        return;
    }

    char src[256];
    join_path(src, sizeof(src), TINK_REPO, name);

    fat32_entry_t entries[1];
    if (fat32_readdir(src, entries, 1) < 0 && !vfs_ready()) {
        
    }

    
    fat32_entry_t tmp[1];
    if (fat32_readdir(src, tmp, 1) == 0) {
        
    }

    ensure_dir(TINK_DB);
    ensure_dir("/");

    char manifest[65536];
    manifest[0] = '\0';
    size_t manifest_len = 0;

    kprintf("tink: installing %s\n", name);
    install_recursive(src, "/", manifest, &manifest_len, sizeof(manifest));

    
    char manifest_path[256];
    join_path(manifest_path, sizeof(manifest_path), TINK_DB, name);
    
    size_t ml = strlen(manifest_path);
    if (ml + 10 < sizeof(manifest_path)) {
        memcpy(manifest_path + ml, ".mft", 5);
    }
    if (manifest_len > 0) {
        if (!vfs_write(manifest_path, manifest, manifest_len)) {
            kprintf("tink: failed to write manifest\n");
            return;
        }
    } else {
        kprintf("tink: package %s has no files\n", name);
    }
    kprintf("tink: done\n");
}

void tink_remove(const char *name) {
    if (name == NULL) {
        kprintf("usage: tink remove NAME\n");
        return;
    }

    char manifest_path[256];
    join_path(manifest_path, sizeof(manifest_path), TINK_DB, name);
    size_t ml = strlen(manifest_path);
    if (ml + 10 < sizeof(manifest_path)) {
        memcpy(manifest_path + ml, ".mft", 5);
    }

    void *data = NULL;
    uint64_t size = 0;
    if (!vfs_read_file(manifest_path, &data, &size)) {
        kprintf("tink: %s is not installed\n", name);
        return;
    }

    
    char *cursor = (char *)data;
    char *line_start = cursor;
    for (uint64_t i = 0; i <= size; i++) {
        if (i == size || cursor[i] == '\n') {
            size_t len = (size_t)((cursor + i) - line_start);
            if (len > 0) {
                char path[256];
                if (len >= sizeof(path)) len = sizeof(path) - 1;
                memcpy(path, line_start, len);
                path[len] = '\0';
                if (vfs_remove(path)) {
                    kprintf("  removed %s\n", path);
                } else {
                    kprintf("  failed to remove %s\n", path);
                }
            }
            line_start = cursor + i + 1;
        }
    }
    kfree(data);

    vfs_remove(manifest_path);
    kprintf("tink: removed %s\n", name);
}

void tink_installed(void) {
    fat32_entry_t entries[32];
    int n = fat32_readdir(TINK_DB, entries, 32);
    if (n <= 0) {
        kprintf("tink: no packages installed\n");
        return;
    }
    kprintf("Installed packages:\n");
    for (int i = 0; i < n; i++) {
        if (entries[i].attr & 0x10) continue;
        
        char name[64];
        size_t len = strlen(entries[i].name);
        memcpy(name, entries[i].name, len + 1);
        if (len > 4) {
            char *ext = name + len - 4;
            if ((ext[0] == '.' ) &&
                (ext[1] == 'm' || ext[1] == 'M') &&
                (ext[2] == 'f' || ext[2] == 'F') &&
                (ext[3] == 't' || ext[3] == 'T')) {
                name[len - 4] = '\0';
            }
        }
        kprintf("  %s\n", name);
    }
}

