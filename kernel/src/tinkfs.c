#include "tinkfs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "heap.h"
#include "fat32.h"

#define TINKFS_SUPER_BLOCKS 1u
#define TINKFS_TABLE_BLOCKS (TINKFS_MAX_FILES * sizeof(struct tinkfs_dirent) + TINKFS_BLOCK_SIZE - 1) / TINKFS_BLOCK_SIZE
#define TINKFS_DATA_START (TINKFS_SUPER_BLOCKS + TINKFS_TABLE_BLOCKS)
#define TINKFS_TOTAL_BLOCKS (TINKFS_DATA_START + TINKFS_DATA_BLOCKS)

struct tinkfs_super {
    uint64_t magic;
    uint32_t version;
    uint32_t total_blocks;
    uint32_t max_files;
    uint32_t data_start;
    uint32_t data_blocks;
    uint32_t reserved[10];
};

static bool mounted;
static char backing_path[128];
static struct tinkfs_dirent table[TINKFS_MAX_FILES];
static uint8_t *data_blocks;
static size_t data_blocks_size;

static int find_file(const char *name) {
    if (name == NULL) {
        return -1;
    }
    for (int i = 0; i < TINKFS_MAX_FILES; i++) {
        if (table[i].used && strcmp(table[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

static int find_free_file(void) {
    for (int i = 0; i < TINKFS_MAX_FILES; i++) {
        if (!table[i].used) {
            return i;
        }
    }
    return -1;
}

static void clear_table(void) {
    memset(table, 0, sizeof(table));
}

static size_t allocate_blocks(uint32_t need) {
    uint32_t count = TINKFS_DATA_BLOCKS;
    uint8_t *used = (uint8_t *)kmalloc(count);
    if (used == NULL) {
        return UINT32_MAX;
    }
    memset(used, 0, count);

    for (int i = 0; i < TINKFS_MAX_FILES; i++) {
        if (!table[i].used) {
            continue;
        }
        for (uint32_t b = 0; b < table[i].block_count; b++) {
            uint32_t block = table[i].start_block + b;
            if (block < count) {
                used[block] = 1;
            }
        }
    }

    for (uint32_t start = 0; start + need <= count; start++) {
        bool ok = true;
        for (uint32_t b = 0; b < need; b++) {
            if (used[start + b]) {
                ok = false;
                break;
            }
        }
        if (ok) {
            kfree(used);
            return start;
        }
    }

    kfree(used);
    return UINT32_MAX;
}

bool tinkfs_format(void) {
    if (!data_blocks) return false;
    clear_table();
    memset(data_blocks, 0, data_blocks_size);
    return true;
}

static bool valid_image(const struct tinkfs_super *super, uint64_t size) {
    if (size != (uint64_t)TINKFS_TOTAL_BLOCKS * TINKFS_BLOCK_SIZE ||
        super->magic != TINKFS_MAGIC || super->version != TINKFS_VERSION ||
        super->total_blocks != TINKFS_TOTAL_BLOCKS || super->max_files != TINKFS_MAX_FILES ||
        super->data_start != TINKFS_DATA_START || super->data_blocks != TINKFS_DATA_BLOCKS) {
        return false;
    }
    const struct tinkfs_dirent *entries = (const void *)(super + 1);
    bool taken[TINKFS_DATA_BLOCKS] = {false};
    for (size_t i = 0; i < TINKFS_MAX_FILES; ++i) {
        const struct tinkfs_dirent *e = &entries[i];
        if (!e->used) continue;
        size_t n = 0;
        while (n < TINKFS_NAME_LEN && e->name[n]) ++n;
        if (!n || n == TINKFS_NAME_LEN || e->size > data_blocks_size ||
            e->block_count != (e->size + TINKFS_BLOCK_SIZE - 1) / TINKFS_BLOCK_SIZE ||
            e->start_block > TINKFS_DATA_BLOCKS - e->block_count) return false;
        for (size_t j = 0; j < i; ++j) {
            if (entries[j].used && !strcmp(entries[j].name, e->name)) return false;
        }
        for (uint32_t j = 0; j < e->block_count; ++j) {
            if (taken[e->start_block + j]) return false;
            taken[e->start_block + j] = true;
        }
    }
    return true;
}

bool tinkfs_mount(const char *backing) {
    if (!backing || !*backing || strlen(backing) >= sizeof(backing_path)) return false;
    if (!data_blocks) {
        data_blocks_size = TINKFS_DATA_BLOCKS * TINKFS_BLOCK_SIZE;
        data_blocks = kmalloc(data_blocks_size);
        if (!data_blocks) return false;
    }

    // Only a deliberately empty backing file represents a fresh volume.
    void *image = NULL;
    uint64_t size = 0;
    if (!fat32_read_file(backing, &image, &size)) return false;
    if (!size) {
        tinkfs_format();
    } else if (valid_image(image, size)) {
        const uint8_t *raw = image;
        memcpy(table, raw + sizeof(struct tinkfs_super), sizeof(table));
        memcpy(data_blocks, raw + TINKFS_DATA_START * TINKFS_BLOCK_SIZE, data_blocks_size);
    } else {
        kfree(image);
        return false;
    }
    kfree(image);
    memcpy(backing_path, backing, strlen(backing) + 1);
    mounted = true;
    return true;
}

bool tinkfs_sync(void) {
    if (!mounted || !fat32_ready()) return false;
    size_t table_off = sizeof(struct tinkfs_super);
    size_t data_off = TINKFS_DATA_START * TINKFS_BLOCK_SIZE;
    size_t image_size = data_off + data_blocks_size;
    uint8_t *image = (uint8_t *)kmalloc(image_size);
    if (image == NULL) {
        return false;
    }
    memset(image, 0, image_size);

    struct tinkfs_super super;
    memset(&super, 0, sizeof(super));
    super.magic = TINKFS_MAGIC;
    super.version = TINKFS_VERSION;
    super.total_blocks = TINKFS_TOTAL_BLOCKS;
    super.max_files = TINKFS_MAX_FILES;
    super.data_start = TINKFS_DATA_START;
    super.data_blocks = TINKFS_DATA_BLOCKS;

    memcpy(image, &super, sizeof(super));
    memcpy(image + table_off, table, sizeof(table));
    memcpy(image + data_off, data_blocks, data_blocks_size);

    bool ok = fat32_write(backing_path, image, image_size);
    kfree(image);
    return ok;
}

bool tinkfs_ready(void) {
    return mounted;
}

size_t tinkfs_list(struct tinkfs_dirent *out, size_t max) {
    size_t count = 0;
    for (int i = 0; i < TINKFS_MAX_FILES; i++) {
        if (!table[i].used) {
            continue;
        }
        if (out != NULL && count < max) {
            out[count] = table[i];
        }
        count++;
    }
    return count;
}

bool tinkfs_create(const char *name) {
    if (!mounted || name == NULL || name[0] == '\0'
     || strlen(name) >= TINKFS_NAME_LEN) {
        return false;
    }
    if (find_file(name) >= 0) {
        return true;
    }
    int slot = find_free_file();
    if (slot < 0) {
        return false;
    }
    memset(&table[slot], 0, sizeof(table[slot]));
    table[slot].used = 1;
    memcpy(table[slot].name, name, strlen(name) + 1);
    return true;
}

bool tinkfs_write(const char *name, const void *data, uint64_t size) {
    if (!mounted || !name || size > data_blocks_size || (size && !data)) {
        return false;
    }
    bool existed = find_file(name) >= 0;
    if (!tinkfs_create(name)) {
        return false;
    }
    int slot = find_file(name);
    if (slot < 0) {
        return false;
    }

    uint32_t previous = table[slot].block_count;
    table[slot].block_count = 0;
    uint32_t need = size == 0 ? 0
        : (uint32_t)((size + TINKFS_BLOCK_SIZE - 1) / TINKFS_BLOCK_SIZE);
    uint32_t start = 0;
    if (need > 0) {
        size_t found = allocate_blocks(need);
        if (found == UINT32_MAX) {
            table[slot].block_count = previous;
            if (!existed) table[slot].used = 0;
            return false;
        }
        start = (uint32_t)found;
        memset(data_blocks + (size_t)start * TINKFS_BLOCK_SIZE, 0,
               (size_t)need * TINKFS_BLOCK_SIZE);
        memcpy(data_blocks + (size_t)start * TINKFS_BLOCK_SIZE, data,
               (size_t)size);
    }

    table[slot].size = (uint32_t)size;
    table[slot].start_block = start;
    table[slot].block_count = need;
    return true;
}

bool tinkfs_read(const char *name, void **data, uint64_t *size) {
    if (!mounted || data == NULL || size == NULL) {
        return false;
    }
    int slot = find_file(name);
    if (slot < 0) {
        return false;
    }

    uint32_t length = table[slot].size;
    uint8_t *buffer = (uint8_t *)kmalloc(length + 1);
    if (buffer == NULL) {
        return false;
    }
    if (length > 0) {
        memcpy(buffer, data_blocks + (size_t)table[slot].start_block
                       * TINKFS_BLOCK_SIZE, length);
    }
    buffer[length] = 0;
    *data = buffer;
    *size = length;
    return true;
}

bool tinkfs_append(const char *name, const void *data, uint64_t size) {
    if (!mounted || name == NULL || data == NULL) { return false; }
    int slot = find_file(name);
    if (slot < 0) return tinkfs_write(name, data, size);
    uint32_t old = table[slot].size;
    if (size > data_blocks_size - old) return false;
    uint32_t newsize = old + (uint32_t)size;
    uint8_t *tmp = (uint8_t *)kmalloc(newsize ? newsize : 1);
    if (tmp == NULL) { return false; }
    if (old > 0 && table[slot].block_count > 0) {
        memcpy(tmp, data_blocks + (size_t)table[slot].start_block * TINKFS_BLOCK_SIZE, old);
    }
    memcpy(tmp + old, data, (size_t)size);
    bool ok = tinkfs_write(name, tmp, newsize);
    kfree(tmp);
    return ok;
}

bool tinkfs_rename(const char *old_name, const char *new_name) {
    if (!mounted || new_name == NULL || new_name[0] == '\0' || strlen(new_name) >= TINKFS_NAME_LEN) { return false; }
    int slot = find_file(old_name);
    if (slot < 0) { return false; }
    int other = find_file(new_name);
    if (other >= 0 && other != slot) { return false; }
    memset(table[slot].name, 0, TINKFS_NAME_LEN);
    memcpy(table[slot].name, new_name, strlen(new_name) + 1);
    return true;
}

bool tinkfs_remove(const char *name) {
    if (!mounted) {
        return false;
    }
    int slot = find_file(name);
    if (slot < 0) {
        return false;
    }
    memset(&table[slot], 0, sizeof(table[slot]));
    return true;
}

uint64_t tinkfs_file_size(const char *name) {
    int slot = find_file(name);
    return slot < 0 ? 0 : table[slot].size;
}

bool tinkfs_exists(const char *name) {
    return find_file(name) >= 0;
}
