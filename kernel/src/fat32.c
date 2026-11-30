#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "ata.h"
#include "console.h"
#include "fat32.h"
#include "heap.h"
#include "string.h"

static uint64_t part_lba;
static uint16_t bytes_per_sector;
static uint8_t sectors_per_cluster;
static uint16_t reserved_sectors;
static uint8_t num_fats;
static uint32_t sectors_per_fat;
static uint32_t root_cluster;
static uint64_t fat_start;
static uint64_t data_start;
static uint32_t cluster_size;
static bool mounted;

static bool read_sector(uint64_t lba, void *buffer) {
    return ata_read_sectors(part_lba + lba, 1, buffer);
}

static uint32_t fat_entry(uint32_t cluster) {
    uint32_t fat_offset = cluster * 4;
    uint32_t fat_sector = fat_offset / bytes_per_sector;
    uint32_t entry_offset = fat_offset % bytes_per_sector;

    uint8_t sector[ATA_SECTOR_SIZE];
    if (!read_sector(fat_start - part_lba + fat_sector, sector)) {
        return 0;
    }

    uint32_t value = *(uint32_t *)(sector + entry_offset);
    return value & 0x0FFFFFFF;
}

static void to_short_name(const char *name, char out[11]) {
    memset(out, ' ', 11);
    size_t i = 0;
    size_t j = 0;
    /* name without path */
    const char *base = name;
    for (const char *p = name; *p; p++) {
        if (*p == '/') {
            base = p + 1;
        }
    }

    while (base[i] != '\0' && base[i] != '.' && j < 8) {
        char c = base[i];
        if (c >= 'a' && c <= 'z') {
            c = (char)(c - 'a' + 'A');
        }
        out[j++] = c;
        i++;
    }
    /* skip rest of base name */
    while (base[i] != '\0' && base[i] != '.') {
        i++;
    }
    if (base[i] == '.') {
        i++;
        j = 8;
        size_t ext = 0;
        while (base[i] != '\0' && ext < 3) {
            char c = base[i];
            if (c >= 'a' && c <= 'z') {
                c = (char)(c - 'a' + 'A');
            }
            out[8 + ext] = c;
            ext++;
            i++;
        }
    }
}

static bool name_matches(const char *entry_name, const char *wanted) {
    char short_name[11];
    to_short_name(wanted, short_name);
    for (int i = 0; i < 11; i++) {
        char a = entry_name[i];
        char b = short_name[i];
        if (a >= 'a' && a <= 'z') a = (char)(a - 'a' + 'A');
        if (b >= 'a' && b <= 'z') b = (char)(b - 'a' + 'A');
        if (a != b) {
            return false;
        }
    }
    return true;
}

/* Resolve to entry attributes for a path (returns 0 on failure, sets is_dir). */
static bool resolve_entry(const char *path, uint32_t *cluster_out,
                       uint32_t *size_out, uint8_t *attr_out) {
    if (path == NULL || path[0] == '\0' ||
        (path[0] == '/' && path[1] == '\0')) {
        *cluster_out = root_cluster;
        *size_out = 0;
        *attr_out = 0x10;
        return true;
    }

    /* Split path into components. */
    char components[16][64];
    int component_count = 0;
    const char *p = path;
    while (*p == '/') {
        p++;
    }
    while (*p != '\0' && component_count < 16) {
        size_t ci = 0;
        while (*p != '\0' && *p != '/' && ci < 63) {
            components[component_count][ci++] = *p++;
        }
        components[component_count][ci] = '\0';
        component_count++;
        while (*p == '/') {
            p++;
        }
    }

    if (component_count == 0) {
        *cluster_out = root_cluster;
        *size_out = 0;
        *attr_out = 0x10;
        return true;
    }

    uint32_t parent = root_cluster;
    uint32_t final_cluster = root_cluster;
    uint32_t final_size = 0;
    uint8_t final_attr = 0x10;
    bool ok = false;

    for (int ci = 0; ci < component_count; ci++) {
        const char *name = components[ci];
        bool is_last = (ci == component_count - 1);

        uint8_t *dir_data = kmalloc(cluster_size);
        if (dir_data == NULL) {
            return false;
        }

        uint32_t cur = parent;
        bool found = false;
        uint32_t next = 0;
        uint32_t found_size = 0;
        uint8_t found_attr = 0;

        while (cur >= 2 && cur < 0x0FFFFFF8) {
            uint64_t lba = data_start + (uint64_t)(cur - 2) * sectors_per_cluster;
            if (!ata_read_sectors(part_lba + lba, sectors_per_cluster, dir_data)) {
                kfree(dir_data);
                return false;
            }
            for (uint32_t off = 0; off < cluster_size; off += 32) {
                uint8_t *entry = dir_data + off;
                if (entry[0] == 0) {
                    break;
                }
                if (entry[0] == 0xE5) {
                    continue;
                }
                if (entry[11] == 0x0F) {
                    continue;
                }
                if (entry[11] & 0x08) {
                    continue;
                }
                if (name_matches((const char *)entry, name)) {
                    next = ((uint32_t)entry[20] << 16) | *(uint16_t *)(entry + 26);
                    found_size = *(uint32_t *)(entry + 28);
                    found_attr = entry[11];
                    found = true;
                    break;
                }
            }
            if (found) {
                break;
            }
            cur = fat_entry(cur);
        }
        kfree(dir_data);

        if (!found) {
            return false;
        }

        if (is_last) {
            final_cluster = next;
            final_size = found_size;
            final_attr = found_attr;
            ok = true;
        } else {
            if (!(found_attr & 0x10)) {
                return false; /* not a directory */
            }
            if (next < 2) {
                return false;
            }
            parent = next;
        }
    }

    *cluster_out = final_cluster;
    *size_out = final_size;
    *attr_out = final_attr;
    return ok;
}

bool fat32_mount(uint64_t partition_lba_in) {
    part_lba = partition_lba_in;
    mounted = false;

    uint8_t bpb[ATA_SECTOR_SIZE];
    if (!read_sector(0, bpb)) {
        return false;
    }

    bytes_per_sector = *(uint16_t *)(bpb + 11);
    sectors_per_cluster = bpb[13];
    reserved_sectors = *(uint16_t *)(bpb + 14);
    num_fats = bpb[16];
    uint16_t sectors_per_fat16 = *(uint16_t *)(bpb + 22);
    sectors_per_fat = sectors_per_fat16 != 0 ? sectors_per_fat16 : *(uint32_t *)(bpb + 36);
    root_cluster = *(uint32_t *)(bpb + 44);

    if (bytes_per_sector != ATA_SECTOR_SIZE || sectors_per_cluster == 0 ||
        reserved_sectors == 0 || num_fats == 0 || sectors_per_fat == 0 ||
        root_cluster < 2) {
        return false;
    }

    cluster_size = (uint32_t)bytes_per_sector * sectors_per_cluster;
    fat_start = reserved_sectors;
    data_start = reserved_sectors + (uint64_t)num_fats * sectors_per_fat;

    mounted = true;
    return true;
}

bool fat32_ready(void) {
    return mounted;
}

static void list_directory(uint32_t cluster) {
    uint8_t *data = kmalloc(cluster_size);
    if (data == NULL) {
        kprintf("ls: out of memory\n");
        return;
    }

    uint32_t current = cluster;
    while (current >= 2 && current < 0x0FFFFFF8) {
        uint64_t lba = data_start + (uint64_t)(current - 2) * sectors_per_cluster;
        if (!ata_read_sectors(part_lba + lba, sectors_per_cluster, data)) {
            kfree(data);
            kprintf("ls: read error\n");
            return;
        }

        for (uint32_t off = 0; off < cluster_size; off += 32) {
            uint8_t *entry = data + off;
            if (entry[0] == 0) {
                kfree(data);
                return;
            }
            if (entry[0] == 0xE5) continue;
            if (entry[11] == 0x0F) continue;
            if (entry[11] & 0x08) continue;

            char name[13];
            int ni = 0;
            for (int i = 0; i < 8; i++) {
                if (entry[i] != ' ') name[ni++] = (char)entry[i];
            }
            if (entry[8] != ' ') {
                name[ni++] = '.';
                for (int i = 8; i < 11; i++) {
                    if (entry[i] != ' ') name[ni++] = (char)entry[i];
                }
            }
            name[ni] = '\0';

            uint32_t size = *(uint32_t *)(entry + 28);
            if (entry[11] & 0x10) {
                kprintf("  <dir>  %s\n", name);
            } else {
                kprintf("  %lu  %s\n", (unsigned long)size, name);
            }
        }
        current = fat_entry(current);
    }
    kfree(data);
}

void fat32_list(const char *path) {
    if (!mounted) {
        kprintf("ls: filesystem not mounted\n");
        return;
    }

    uint32_t cluster, size;
    uint8_t attr;
    if (!resolve_entry(path, &cluster, &size, &attr)) {
        kprintf("ls: not found: %s\n", path ? path : "/");
        return;
    }
    if (!(attr & 0x10) && path != NULL && path[0] != '\0' &&
        !(path[0] == '/' && path[1] == '\0')) {
        /* single file */
        kprintf("  %lu  %s\n", (unsigned long)size, path);
        return;
    }

    list_directory(cluster);
}

void fat32_cat(const char *path) {
    if (!mounted) {
        kprintf("cat: filesystem not mounted\n");
        return;
    }

    uint32_t cluster, size;
    uint8_t attr;
    if (!resolve_entry(path, &cluster, &size, &attr)) {
        kprintf("cat: not found: %s\n", path);
        return;
    }
    if (attr & 0x10) {
        kprintf("cat: %s is a directory\n", path);
        return;
    }
    if (size == 0) {
        return;
    }

    uint64_t to_read = size;
    if (to_read > 4096) {
        to_read = 4096;
    }

    uint8_t *buffer = kmalloc((size_t)to_read + 1);
    if (buffer == NULL) {
        kprintf("cat: out of memory\n");
        return;
    }

    uint32_t current = cluster;
    uint64_t offset = 0;
    while (current >= 2 && current < 0x0FFFFFF8 && offset < to_read) {
        uint8_t *cluster_data = kmalloc(cluster_size);
        if (cluster_data == NULL) {
            kfree(buffer);
            kprintf("cat: out of memory\n");
            return;
        }
        uint64_t lba = data_start + (uint64_t)(current - 2) * sectors_per_cluster;
        if (!ata_read_sectors(part_lba + lba, sectors_per_cluster, cluster_data)) {
            kfree(cluster_data);
            kfree(buffer);
            kprintf("cat: read error\n");
            return;
        }
        uint64_t chunk = cluster_size;
        if (chunk > to_read - offset) {
            chunk = to_read - offset;
        }
        memcpy(buffer + offset, cluster_data, (size_t)chunk);
        offset += chunk;
        kfree(cluster_data);
        current = fat_entry(current);
    }
    buffer[to_read] = '\0';

    for (uint64_t i = 0; i < to_read; i++) {
        unsigned char c = buffer[i];
        kprintf("%c", (c >= 32 && c < 127) || c == '\n' || c == '\r' || c == '\t' ? c : '.');
    }
    if (size > to_read) {
        kprintf("\n... (%lu bytes total, showing %lu)\n",
                (unsigned long)size, (unsigned long)to_read);
    } else {
        kprintf("\n");
    }

    kfree(buffer);
}