#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "tinkfs.h"
#include "fat32.h"
#include "heap.h"

static unsigned char disk[32768];
static size_t bytes;
static bool writable = true;

void *kmalloc(size_t n) { return malloc(n); }
void kfree(void *p) { free(p); }
bool fat32_ready(void) { return true; }

bool fat32_read_file(const char *path, void **out, uint64_t *size) {
    if (strcmp(path, "/TINKFS.TFS")) return false;
    *size = bytes;
    *out = malloc(bytes + 1);
    assert(*out);
    memcpy(*out, disk, bytes);
    return true;
}

bool fat32_write(const char *path, const void *data, uint64_t size) {
    assert(!strcmp(path, "/TINKFS.TFS"));
    if (!writable || size > sizeof(disk)) return false;
    memcpy(disk, data, size);
    bytes = size;
    return true;
}

static void check_note(void) {
    void *data;
    uint64_t size;
    assert(tinkfs_read("note", &data, &size));
    assert(size == 4 && !memcmp(data, "test", 4));
    free(data);
}

int main(void) {
    const char *path = "/TINKFS.TFS";
    char filler[(TINKFS_DATA_BLOCKS - 1) * TINKFS_BLOCK_SIZE] = {0};
    assert(!tinkfs_sync());
    assert(tinkfs_mount(path));
    assert(tinkfs_write("note", "test", 4));
    assert(tinkfs_write("full", filler, sizeof(filler)));
    assert(!tinkfs_append("note", filler, 512));
    assert(!tinkfs_write("extra", "x", 1));
    assert(!tinkfs_exists("extra"));
    assert(!tinkfs_rename("full", "note"));
    check_note();
    assert(tinkfs_sync());
    assert(tinkfs_remove("note"));
    writable = false;
    assert(!tinkfs_sync());
    assert(tinkfs_mount(path));
    check_note();
    assert(!tinkfs_mount("/missing"));
    bytes--;
    assert(!tinkfs_mount(path));
    check_note();
}
