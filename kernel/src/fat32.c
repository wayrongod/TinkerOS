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
    if (!read_sector(fat_start + fat_sector, sector)) {
        return 0;
    }

    uint32_t value = *(uint32_t *)(sector + entry_offset);
    return value & 0x0FFFFFFF;
}

static void to_short_name(const char *name, char out[11]) {
    memset(out, ' ', 11);
    size_t i = 0;
    size_t j = 0;
    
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


static bool resolve_entry(const char *path, uint32_t *cluster_out,
                       uint32_t *size_out, uint8_t *attr_out) {
    if (path == NULL || path[0] == '\0' ||
        (path[0] == '/' && path[1] == '\0')) {
        *cluster_out = root_cluster;
        *size_out = 0;
        *attr_out = 0x10;
        return true;
    }

    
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
                return false; 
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


static uint32_t max_clusters(void) {
    return (sectors_per_fat * bytes_per_sector) / 4;
}

static void set_fat_entry(uint32_t cluster, uint32_t value) {
    uint32_t fat_offset = cluster * 4;
    uint32_t fat_sector = fat_offset / bytes_per_sector;
    uint32_t entry_offset = fat_offset % bytes_per_sector;

    uint8_t sector[ATA_SECTOR_SIZE];
    if (!read_sector(fat_start + fat_sector, sector)) {
        return;
    }
    uint32_t old = *(uint32_t *)(sector + entry_offset);
    *(uint32_t *)(sector + entry_offset) = (value & 0x0FFFFFFF) | (old & 0xF0000000);
    ata_write_sectors(part_lba + fat_start + fat_sector, 1, sector);
}

static uint32_t alloc_one_cluster(void) {
    uint32_t limit = max_clusters();
    for (uint32_t c = 2; c < limit; c++) {
        if (fat_entry(c) == 0) {
            set_fat_entry(c, 0x0FFFFFFF);
            uint8_t *buf = kmalloc(cluster_size);
            if (buf != NULL) {
                memset(buf, 0, cluster_size);
                uint64_t lba = data_start + (uint64_t)(c - 2) * sectors_per_cluster;
                ata_write_sectors(part_lba + lba, sectors_per_cluster, buf);
                kfree(buf);
            }
            return c;
        }
    }
    return 0;
}

static uint32_t alloc_chain(uint32_t count) {
    if (count == 0) {
        return 0;
    }
    uint32_t first = 0;
    uint32_t prev = 0;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t c = alloc_one_cluster();
        if (c == 0) {
            if (first != 0) {
                
                uint32_t cur = first;
                while (cur >= 2 && cur < 0x0FFFFFF8) {
                    uint32_t nxt = fat_entry(cur);
                    set_fat_entry(cur, 0);
                    cur = nxt;
                }
            }
            return 0;
        }
        if (prev != 0) {
            set_fat_entry(prev, c);
        }
        if (first == 0) {
            first = c;
        }
        prev = c;
    }
    if (prev != 0) {
        set_fat_entry(prev, 0x0FFFFFFF);
    }
    return first;
}

static void free_chain(uint32_t cluster) {
    uint32_t cur = cluster;
    while (cur >= 2 && cur < 0x0FFFFFF8) {
        uint32_t nxt = fat_entry(cur);
        set_fat_entry(cur, 0);
        cur = nxt;
    }
}

static bool write_clusters(uint32_t first, const uint8_t *data, uint64_t size) {
    uint32_t cluster = first;
    uint64_t offset = 0;
    uint8_t *buf = kmalloc(cluster_size);
    if (buf == NULL) {
        return false;
    }
    while (offset < size && cluster >= 2 && cluster < 0x0FFFFFF8) {
        memset(buf, 0, cluster_size);
        uint64_t chunk = cluster_size;
        if (chunk > size - offset) {
            chunk = size - offset;
        }
        memcpy(buf, data + offset, (size_t)chunk);
        uint64_t lba = data_start + (uint64_t)(cluster - 2) * sectors_per_cluster;
        if (!ata_write_sectors(part_lba + lba, sectors_per_cluster, buf)) {
            kfree(buf);
            return false;
        }
        offset += chunk;
        cluster = fat_entry(cluster);
    }
    kfree(buf);
    return offset == size;
}

static void split_path(const char *path, char *parent, size_t parent_size,
                      char *name, size_t name_size) {
    
    parent[0] = '/';
    parent[1] = '\0';
    name[0] = '\0';

    if (path == NULL || path[0] == '\0') {
        return;
    }

    size_t len = strlen(path);
    
    while (len > 1 && path[len - 1] == '/') {
        len--;
    }

    
    int last_slash = -1;
    for (size_t i = 0; i < len; i++) {
        if (path[i] == '/') {
            last_slash = (int)i;
        }
    }

    if (last_slash < 0) {
        
        size_t n = len;
        if (n >= name_size) n = name_size - 1;
        memcpy(name, path, n);
        name[n] = '\0';
        return;
    }

    
    size_t plen = (size_t)last_slash;
    if (plen == 0) plen = 1; 
    if (plen >= parent_size) plen = parent_size - 1;
    if (last_slash == 0) {
        parent[0] = '/';
        parent[1] = '\0';
    } else {
        memcpy(parent, path, (size_t)last_slash);
        parent[last_slash] = '\0';
    }

    
    const char *nm = path + last_slash + 1;
    size_t n = strlen(nm);
    if (n >= name_size) n = name_size - 1;
    memcpy(name, nm, n);
    name[n] = '\0';
}

static bool find_slot(uint32_t dir_cluster, const char *name,
                     uint32_t *slot_cluster, uint32_t *slot_offset,
                     bool *found, uint32_t *old_cluster) {
    *found = false;
    *old_cluster = 0;

    uint8_t *data = kmalloc(cluster_size);
    if (data == NULL) {
        return false;
    }

    uint32_t cur = dir_cluster;
    while (cur >= 2 && cur < 0x0FFFFFF8) {
        uint64_t lba = data_start + (uint64_t)(cur - 2) * sectors_per_cluster;
        if (!ata_read_sectors(part_lba + lba, sectors_per_cluster, data)) {
            kfree(data);
            return false;
        }
        for (uint32_t off = 0; off < cluster_size; off += 32) {
            uint8_t *entry = data + off;
            if (entry[0] == 0 || entry[0] == 0xE5) {
                
                if (*slot_cluster == 0) {
                    *slot_cluster = cur;
                    *slot_offset = off;
                }
                continue;
            }
            if (entry[11] == 0x0F) {
                continue;
            }
            if (entry[11] & 0x08) {
                continue;
            }
            if (name_matches((const char *)entry, name)) {
                *slot_cluster = cur;
                *slot_offset = off;
                *old_cluster = ((uint32_t)entry[20] << 16) | *(uint16_t *)(entry + 26);
                *found = true;
                kfree(data);
                return true;
            }
        }
        uint32_t next = fat_entry(cur);
        if (next >= 0x0FFFFFF8) {
            
            if (*slot_cluster == 0) {
                uint32_t newc = alloc_one_cluster();
                if (newc == 0) {
                    kfree(data);
                    return false;
                }
                set_fat_entry(cur, newc);
                *slot_cluster = newc;
                *slot_offset = 0;
            }
            kfree(data);
            return true;
        }
        cur = next;
    }
    kfree(data);
    return (*slot_cluster != 0);
}

static bool init_dir_cluster(uint32_t cluster, uint32_t parent_cluster) {
    uint8_t *buf = kmalloc(cluster_size);
    if (buf == NULL) {
        return false;
    }
    memset(buf, 0, cluster_size);

    
    memset(buf, ' ', 11);
    buf[0] = '.';
    buf[11] = 0x10;
    *(uint16_t *)(buf + 26) = (uint16_t)(cluster & 0xFFFF);
    buf[20] = (uint8_t)((cluster >> 16) & 0xFF);
    buf[21] = (uint8_t)((cluster >> 24) & 0xFF);

    
    uint8_t *dotdot = buf + 32;
    memset(dotdot, ' ', 11);
    dotdot[0] = '.';
    dotdot[1] = '.';
    dotdot[11] = 0x10;
    *(uint16_t *)(dotdot + 26) = (uint16_t)(parent_cluster & 0xFFFF);
    dotdot[20] = (uint8_t)((parent_cluster >> 16) & 0xFF);
    dotdot[21] = (uint8_t)((parent_cluster >> 24) & 0xFF);

    uint64_t lba = data_start + (uint64_t)(cluster - 2) * sectors_per_cluster;
    bool ok = ata_write_sectors(part_lba + lba, sectors_per_cluster, buf);
    kfree(buf);
    return ok;
}

bool fat32_mkdir(const char *path) {
    if (!mounted || path == NULL || path[0] == '\0') {
        return false;
    }

    char parent_path[256];
    char name[64];
    split_path(path, parent_path, sizeof(parent_path), name, sizeof(name));
    if (name[0] == '\0') {
        return false;
    }

    uint32_t parent_cluster, ps;
    uint8_t pa;
    if (!resolve_entry(parent_path, &parent_cluster, &ps, &pa)) {
        return false;
    }
    if (!(pa & 0x10)) {
        return false;
    }

    uint32_t slot_cluster = 0;
    uint32_t slot_offset = 0;
    bool found = false;
    uint32_t old_cluster = 0;
    if (!find_slot(parent_cluster, name, &slot_cluster, &slot_offset, &found, &old_cluster)) {
        return false;
    }
    if (found) {
        return false; 
    }

    uint32_t new_cluster = alloc_one_cluster();
    if (new_cluster == 0) {
        return false;
    }
    if (!init_dir_cluster(new_cluster, parent_cluster)) {
        free_chain(new_cluster);
        return false;
    }

    
    uint8_t *buf = kmalloc(cluster_size);
    if (buf == NULL) {
        free_chain(new_cluster);
        return false;
    }
    uint64_t lba = data_start + (uint64_t)(slot_cluster - 2) * sectors_per_cluster;
    if (!ata_read_sectors(part_lba + lba, sectors_per_cluster, buf)) {
        kfree(buf);
        free_chain(new_cluster);
        return false;
    }
    uint8_t *entry = buf + slot_offset;
    memset(entry, 0, 32);
    to_short_name(name, (char *)entry);
    entry[11] = 0x10;
    *(uint16_t *)(entry + 26) = (uint16_t)(new_cluster & 0xFFFF);
    entry[20] = (uint8_t)((new_cluster >> 16) & 0xFF);
    entry[21] = (uint8_t)((new_cluster >> 24) & 0xFF);
    *(uint32_t *)(entry + 28) = 0;

    bool ok = ata_write_sectors(part_lba + lba, sectors_per_cluster, buf);
    kfree(buf);
    if (!ok) {
        free_chain(new_cluster);
        return false;
    }
    return true;
}

bool fat32_create(const char *path) {
    if (!mounted || path == NULL || path[0] == '\0') {
        return false;
    }

    char parent_path[256];
    char name[64];
    split_path(path, parent_path, sizeof(parent_path), name, sizeof(name));
    if (name[0] == '\0') {
        return false;
    }

    uint32_t parent_cluster, ps;
    uint8_t pa;
    if (!resolve_entry(parent_path, &parent_cluster, &ps, &pa)) {
        return false;
    }
    if (!(pa & 0x10)) {
        return false;
    }

    uint32_t slot_cluster = 0;
    uint32_t slot_offset = 0;
    bool found = false;
    uint32_t old_cluster = 0;
    if (!find_slot(parent_cluster, name, &slot_cluster, &slot_offset, &found, &old_cluster)) {
        return false;
    }
    if (found) {
        return true; 
    }

    uint8_t *buf = kmalloc(cluster_size);
    if (buf == NULL) {
        return false;
    }
    uint64_t lba = data_start + (uint64_t)(slot_cluster - 2) * sectors_per_cluster;
    if (!ata_read_sectors(part_lba + lba, sectors_per_cluster, buf)) {
        kfree(buf);
        return false;
    }
    uint8_t *entry = buf + slot_offset;
    memset(entry, 0, 32);
    to_short_name(name, (char *)entry);
    entry[11] = 0x20;
    *(uint32_t *)(entry + 28) = 0;

    bool ok = ata_write_sectors(part_lba + lba, sectors_per_cluster, buf);
    kfree(buf);
    return ok;
}

bool fat32_write(const char *path, const void *data, uint64_t size) {
    if (!mounted || path == NULL || path[0] == '\0') {
        return false;
    }

    char parent_path[256];
    char name[64];
    split_path(path, parent_path, sizeof(parent_path), name, sizeof(name));
    if (name[0] == '\0') {
        return false;
    }

    uint32_t parent_cluster, ps;
    uint8_t pa;
    if (!resolve_entry(parent_path, &parent_cluster, &ps, &pa)) {
        return false;
    }
    if (!(pa & 0x10)) {
        return false;
    }

    uint32_t slot_cluster = 0;
    uint32_t slot_offset = 0;
    bool found = false;
    uint32_t old_cluster = 0;
    if (!find_slot(parent_cluster, name, &slot_cluster, &slot_offset, &found, &old_cluster)) {
        return false;
    }

    // Keep the old contents until the replacement entry is on disk.
    uint32_t new_cluster = 0;
    if (size > 0) {
        uint32_t clusters_needed = (uint32_t)((size + cluster_size - 1) / cluster_size);
        new_cluster = alloc_chain(clusters_needed);
        if (new_cluster == 0) {
            return false;
        }
        if (!write_clusters(new_cluster, (const uint8_t *)data, size)) {
            free_chain(new_cluster);
            return false;
        }
    }

    uint8_t *buf = kmalloc(cluster_size);
    if (buf == NULL) {
        if (new_cluster != 0) {
            free_chain(new_cluster);
        }
        return false;
    }
    uint64_t lba = data_start + (uint64_t)(slot_cluster - 2) * sectors_per_cluster;
    if (!ata_read_sectors(part_lba + lba, sectors_per_cluster, buf)) {
        kfree(buf);
        if (new_cluster != 0) {
            free_chain(new_cluster);
        }
        return false;
    }
    uint8_t *entry = buf + slot_offset;
    if (found && (entry[11] & 0x10)) {
        kfree(buf);
        if (new_cluster) free_chain(new_cluster);
        return false;
    }
    if (!found) {
        memset(entry, 0, 32);
        to_short_name(name, (char *)entry);
        entry[11] = 0x20;
    }
    *(uint16_t *)(entry + 26) = (uint16_t)(new_cluster & 0xFFFF);
    entry[20] = (uint8_t)((new_cluster >> 16) & 0xFF);
    entry[21] = (uint8_t)((new_cluster >> 24) & 0xFF);
    *(uint32_t *)(entry + 28) = (uint32_t)size;

    bool ok = ata_write_sectors(part_lba + lba, sectors_per_cluster, buf);
    kfree(buf);
    if (!ok) {
        if (new_cluster != 0) {
            free_chain(new_cluster);
        }
        return false;
    }
    if (found && old_cluster >= 2) {
        free_chain(old_cluster);
    }
    return true;
}

bool fat32_append(const char *path, const void *data, uint64_t size) {
    if (!mounted || path == NULL || path[0] == '\0' || size == 0) {
        return false;
    }

    uint32_t cluster, fsize;
    uint8_t attr;
    if (!resolve_entry(path, &cluster, &fsize, &attr)) {
        return fat32_write(path, data, size);
    }
    if (attr & 0x10) {
        return false;
    }

    uint64_t new_size = (uint64_t)fsize + size;
    uint8_t *buf = kmalloc((size_t)new_size);
    if (buf == NULL) {
        return false;
    }

    
    uint32_t cur = cluster;
    uint64_t off = 0;
    uint8_t *tmp = kmalloc(cluster_size);
    if (tmp == NULL) {
        kfree(buf);
        return false;
    }
    while (cur >= 2 && cur < 0x0FFFFFF8 && off < fsize) {
        uint64_t lba = data_start + (uint64_t)(cur - 2) * sectors_per_cluster;
        if (!ata_read_sectors(part_lba + lba, sectors_per_cluster, tmp)) {
            kfree(tmp);
            kfree(buf);
            return false;
        }
        uint64_t chunk = cluster_size;
        if (chunk > fsize - off) chunk = fsize - off;
        memcpy(buf + off, tmp, (size_t)chunk);
        off += chunk;
        cur = fat_entry(cur);
    }
    kfree(tmp);

    memcpy(buf + fsize, data, (size_t)size);
    bool ok = fat32_write(path, buf, new_size);
    kfree(buf);
    return ok;
}

bool fat32_remove(const char *path) {
    if (!mounted || path == NULL || path[0] == '\0') {
        return false;
    }
    if (path[0] == '/' && path[1] == '\0') {
        return false;
    }

    uint32_t target_cluster, target_size;
    uint8_t target_attr;
    if (!resolve_entry(path, &target_cluster, &target_size, &target_attr)) {
        return false;
    }

    if (target_attr & 0x10) {
        uint8_t *buf = kmalloc(cluster_size);
        if (buf == NULL) {
            return false;
        }
        bool empty = true;
        uint32_t cur = target_cluster;
        while (cur >= 2 && cur < 0x0FFFFFF8) {
            uint64_t lba = data_start + (uint64_t)(cur - 2) * sectors_per_cluster;
            if (!ata_read_sectors(part_lba + lba, sectors_per_cluster, buf)) {
                kfree(buf);
                return false;
            }
            for (uint32_t off = 0; off < cluster_size; off += 32) {
                uint8_t *entry = buf + off;
                if (entry[0] == 0) break;
                if (entry[0] == 0xE5) continue;
                if (entry[11] == 0x0F) continue;
                if (entry[11] & 0x08) continue;
                if (entry[0] == '.' && (entry[1] == ' ' || entry[1] == '.')) continue;
                empty = false;
                break;
            }
            if (!empty) break;
            cur = fat_entry(cur);
        }
        kfree(buf);
        if (!empty) {
            return false;
        }
    }
    char parent_path[256];
    char name[64];
    split_path(path, parent_path, sizeof(parent_path), name, sizeof(name));
    if (name[0] == '\0') {
        return false;
    }

    uint32_t parent_cluster, ps;
    uint8_t pa;
    if (!resolve_entry(parent_path, &parent_cluster, &ps, &pa)) {
        return false;
    }
    if (!(pa & 0x10)) {
        return false;
    }

    uint32_t slot_cluster = 0;
    uint32_t slot_offset = 0;
    bool found = false;
    uint32_t old_cluster = 0;
    if (!find_slot(parent_cluster, name, &slot_cluster, &slot_offset, &found, &old_cluster)) {
        return false;
    }
    if (!found) {
        return false;
    }

    
    
    

    free_chain(old_cluster);

    uint8_t *buf = kmalloc(cluster_size);
    if (buf == NULL) {
        return false;
    }
    uint64_t lba = data_start + (uint64_t)(slot_cluster - 2) * sectors_per_cluster;
    if (!ata_read_sectors(part_lba + lba, sectors_per_cluster, buf)) {
        kfree(buf);
        return false;
    }
    buf[slot_offset] = 0xE5;
    bool ok = ata_write_sectors(part_lba + lba, sectors_per_cluster, buf);
    kfree(buf);
    return ok;
}

bool fat32_read_file(const char *path, void **data, uint64_t *size) {
    if (data == NULL || size == NULL) {
        return false;
    }
    *data = NULL;
    *size = 0;
    if (!mounted || path == NULL || path[0] == '\0') {
        return false;
    }

    uint32_t cluster, fsize;
    uint8_t attr;
    if (!resolve_entry(path, &cluster, &fsize, &attr)) {
        return false;
    }
    if (attr & 0x10) {
        return false;
    }

    *size = fsize;
    if (fsize == 0) {
        *data = kmalloc(1);
        if (*data == NULL) return false;
        return true;
    }

    uint8_t *buf = kmalloc(fsize);
    if (buf == NULL) {
        return false;
    }

    uint32_t cur = cluster;
    uint64_t off = 0;
    uint8_t *tmp = kmalloc(cluster_size);
    if (tmp == NULL) {
        kfree(buf);
        return false;
    }
    while (cur >= 2 && cur < 0x0FFFFFF8 && off < fsize) {
        uint64_t lba = data_start + (uint64_t)(cur - 2) * sectors_per_cluster;
        if (!ata_read_sectors(part_lba + lba, sectors_per_cluster, tmp)) {
            kfree(tmp);
            kfree(buf);
            return false;
        }
        uint64_t chunk = cluster_size;
        if (chunk > fsize - off) chunk = fsize - off;
        memcpy(buf + off, tmp, (size_t)chunk);
        off += chunk;
        cur = fat_entry(cur);
    }
    kfree(tmp);

    if (off != fsize) {
        kfree(buf);
        return false;
    }
    *data = buf;
    return true;
}

int fat32_readdir(const char *path, fat32_entry_t *entries, int max) {
    if (!mounted || entries == NULL || max <= 0) {
        return 0;
    }

    uint32_t cluster, size;
    uint8_t attr;
    if (!resolve_entry(path == NULL ? "/" : path, &cluster, &size, &attr)) {
        return 0;
    }
    if (!(attr & 0x10)) {
        return 0;
    }

    int count = 0;
    uint8_t *data = kmalloc(cluster_size);
    if (data == NULL) {
        return 0;
    }

    uint32_t cur = cluster;
    while (cur >= 2 && cur < 0x0FFFFFF8 && count < max) {
        uint64_t lba = data_start + (uint64_t)(cur - 2) * sectors_per_cluster;
        if (!ata_read_sectors(part_lba + lba, sectors_per_cluster, data)) {
            kfree(data);
            return count;
        }
        for (uint32_t off = 0; off < cluster_size && count < max; off += 32) {
            uint8_t *entry = data + off;
            if (entry[0] == 0) {
                break;
            }
            if (entry[0] == 0xE5) continue;
            if (entry[11] == 0x0F) continue;
            if (entry[11] & 0x08) continue;

            char name[64];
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

            if (name[0] == '.' && (name[1] == '\0' || (name[1] == '.' && name[2] == '\0'))) {
                continue;
            }
            if (name[0] == '\0') continue;

            size_t nlen = strlen(name);
            if (nlen >= sizeof(entries[count].name)) nlen = sizeof(entries[count].name) - 1;
            memcpy(entries[count].name, name, nlen);
            entries[count].name[nlen] = '\0';
            entries[count].attr = entry[11];
            entries[count].cluster = ((uint32_t)entry[20] << 16) | *(uint16_t *)(entry + 26);
            entries[count].size = *(uint32_t *)(entry + 28);
            count++;
        }
        cur = fat_entry(cur);
    }
    kfree(data);
    return count;
}
