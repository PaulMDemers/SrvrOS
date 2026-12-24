#include <srvros/block.h>
#include <srvros/console.h>
#include <srvros/scheduler.h>
#include <srvros/timer.h>

#include <stddef.h>

#define BLOCK_CACHE_ENTRIES 32
#define BLOCK_CACHE_MAX_BLOCK_SIZE 4096
#define BLOCK_MAX_PARTITIONS 32

struct memory_block_device {
    const uint8_t *data;
    uint64_t size;
};

struct partition_block_device {
    struct block_device *parent;
    uint64_t offset;
    uint64_t size;
};

struct block_cache_entry {
    bool valid;
    struct block_device *device;
    uint64_t block_index;
    uint64_t last_used;
    uint8_t data[BLOCK_CACHE_MAX_BLOCK_SIZE];
};

static struct block_device devices[BLOCK_MAX_DEVICES];
static struct memory_block_device memory_devices[BLOCK_MAX_DEVICES];
static struct partition_block_device partition_devices[BLOCK_MAX_PARTITIONS];
static char partition_names[BLOCK_MAX_PARTITIONS][16];
static struct block_cache_entry cache[BLOCK_CACHE_ENTRIES];
static uint64_t device_count;
static uint64_t partition_count;
static uint64_t cache_clock;
static uint64_t cache_hits;
static uint64_t cache_misses;
static uint64_t cache_write_throughs;
static unsigned service_blocks;
static uint64_t last_service_us, service_windows;

#ifdef SRVROS_BLOCK_HOST_TEST
uint64_t block_test_irq_save(void);
void block_test_irq_restore(uint64_t flags);
#endif

static uint64_t irq_save(void) {
#ifdef SRVROS_BLOCK_HOST_TEST
    return block_test_irq_save();
#else
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    return flags;
#endif
}

static void irq_restore(uint64_t flags) {
#ifdef SRVROS_BLOCK_HOST_TEST
    block_test_irq_restore(flags);
#else
    if (flags & (1ull << 9)) __asm__ volatile ("sti" : : : "memory");
#endif
}

static bool streq(const char *a, const char *b) {
    while (*a != '\0' && *b != '\0') {
        if (*a != *b) {
            return false;
        }
        a++;
        b++;
    }
    return *a == *b;
}

static void copy_memory(void *dst, const void *src, uint64_t length) {
    uint8_t *out = dst;
    const uint8_t *in = src;
    for (uint64_t i = 0; i < length; i++) {
        out[i] = in[i];
    }
}

static uint32_t read_le32(const uint8_t *data) {
    return (uint32_t)data[0] |
        ((uint32_t)data[1] << 8) |
        ((uint32_t)data[2] << 16) |
        ((uint32_t)data[3] << 24);
}

static uint64_t read_le64(const uint8_t *data) {
    return (uint64_t)read_le32(data) | ((uint64_t)read_le32(data + 4) << 32);
}

static bool guid_is_zero(const uint8_t *guid) {
    for (uint64_t i = 0; i < 16; i++) {
        if (guid[i] != 0) {
            return false;
        }
    }
    return true;
}

static void make_partition_name(char *out, uint64_t out_size, const char *base, uint64_t number) {
    uint64_t pos = 0;
    while (base[pos] != '\0' && pos + 1 < out_size) {
        out[pos] = base[pos];
        pos++;
    }
    if (pos + 1 < out_size) {
        out[pos++] = 'p';
    }

    char digits[20];
    uint64_t digit_count = 0;
    do {
        digits[digit_count++] = (char)('0' + (number % 10));
        number /= 10;
    } while (number != 0 && digit_count < sizeof(digits));

    while (digit_count > 0 && pos + 1 < out_size) {
        out[pos++] = digits[--digit_count];
    }
    out[pos] = '\0';
}

static bool memory_read(struct block_device *device, uint64_t offset, void *buffer, uint64_t length) {
    if (device == 0 || buffer == 0) {
        return false;
    }

    struct memory_block_device *memory = device->private_data;
    if (memory == 0 || offset > memory->size || length > memory->size - offset) {
        return false;
    }

    uint8_t *dst = buffer;
    for (uint64_t i = 0; i < length; i++) {
        dst[i] = memory->data[offset + i];
    }
    return true;
}

static bool partition_read(struct block_device *device, uint64_t offset, void *buffer, uint64_t length) {
    if (device == 0 || buffer == 0) {
        return false;
    }

    struct partition_block_device *partition = device->private_data;
    if (partition == 0 || partition->parent == 0 ||
        offset > partition->size || length > partition->size - offset) {
        return false;
    }

    return block_read(partition->parent, partition->offset + offset, buffer, length);
}

static bool partition_write(struct block_device *device, uint64_t offset, const void *buffer, uint64_t length) {
    if (device == 0 || buffer == 0) {
        return false;
    }

    struct partition_block_device *partition = device->private_data;
    if (partition == 0 || partition->parent == 0 || partition->parent->write == 0 ||
        offset > partition->size || length > partition->size - offset) {
        return false;
    }

    return block_write(partition->parent, partition->offset + offset, buffer, length);
}

void block_init(void) {
    device_count = 0;
    partition_count = 0;
    for (unsigned i=0;i<BLOCK_MAX_PARTITIONS;i++) partition_devices[i].parent=NULL;
    cache_clock = 0;
    cache_hits = 0;
    cache_misses = 0;
    cache_write_throughs = 0;
    service_blocks = 0;
    last_service_us = service_windows = 0;
    for (uint64_t i = 0; i < BLOCK_MAX_DEVICES; i++) {
        devices[i].used = false;
    }
    for (uint64_t i = 0; i < BLOCK_CACHE_ENTRIES; i++) {
        cache[i].valid = false;
    }
    console_printf("block: registry ready slots=%u cache_entries=%u\n",
        (uint64_t)BLOCK_MAX_DEVICES,
        (uint64_t)BLOCK_CACHE_ENTRIES);
}

static unsigned free_device_slot(void) {
    unsigned i=0;
    while (i<BLOCK_MAX_DEVICES && devices[i].used) i++;
    return i;
}

static unsigned free_partition_slot(void) {
    unsigned i=0;
    while (i<BLOCK_MAX_PARTITIONS && partition_devices[i].parent) i++;
    return i;
}

struct block_device *block_register_memory(const char *name,
    const uint8_t *data,
    uint64_t size,
    uint64_t block_size) {
    if (name == 0 || data == 0 || size == 0 || block_size == 0) {
        return 0;
    }
    if (device_count >= BLOCK_MAX_DEVICES) {
        console_printf("block: registry full, cannot register memory device %s\n", name);
        return 0;
    }

    uint64_t index = free_device_slot();
    memory_devices[index] = (struct memory_block_device) {
        .data = data,
        .size = size,
    };
    struct block_device *device = block_register(name,
        block_size,
        (size + block_size - 1) / block_size,
        memory_read,
        NULL,
        &memory_devices[index]);
    if (device == 0) {
        return 0;
    }

    console_printf("block: registered %s size=%u block=%u\n",
        name,
        size,
        block_size);
    return device;
}

struct block_device *block_register(const char *name,
    uint64_t block_size,
    uint64_t block_count,
    block_read_fn read,
    block_write_fn write,
    void *private_data) {
    if (name == 0 ||
        block_size == 0 ||
        block_count == 0 ||
        block_count > UINT64_MAX / block_size ||
        read == 0) {
        return 0;
    }
    if (device_count >= BLOCK_MAX_DEVICES) {
        console_printf("block: registry full, cannot register %s\n", name);
        return 0;
    }

    uint64_t index = free_device_slot();
    device_count++;
    devices[index] = (struct block_device) {
        .used = true,
        .name = name,
        .block_size = block_size,
        .block_count = block_count,
        .read = read,
        .write = write,
        .private_data = private_data,
    };
    return &devices[index];
}

struct block_device *block_device_at(uint64_t index) {
    if (index>=device_count) return NULL;
    for (unsigned i=0;i<BLOCK_MAX_DEVICES;i++) {
        if (!devices[i].used) continue;
        if (!index) return &devices[i];
        index--;
    }
    return NULL;
}

struct block_device *block_parent(struct block_device *device) {
    if (device && device->read == partition_read) {
        struct partition_block_device *partition = device->private_data;
        return partition->parent;
    }
    return device;
}

void block_forget(struct block_device *device) {
    if(!device)return;
    uint64_t flags=irq_save();
    struct block_device *parent=device;uint64_t offset;
    (void)block_raw_range(device,0,block_device_size(device),&parent,&offset);
    for(unsigned i=0;i<BLOCK_CACHE_ENTRIES;i++) {
        struct block_device *root=cache[i].device;
        if(cache[i].valid && (cache[i].device==device ||
           (block_raw_range(root,0,block_device_size(root),&root,&offset) && root==parent)))
            cache[i].valid=false;
    }
    irq_restore(flags);
}

void block_invalidate(struct block_device *device) {
    uint64_t flags=irq_save();
    /* Mark the whole physical lineage, even if it was already invalidated.
     * Never free descriptors or DMA state on uncertain completion. */
    for(unsigned depth=0;device && depth<BLOCK_MAX_DEVICES;depth++) {
        device->offline=true;block_forget(device);device=device->backing;
    }
    irq_restore(flags);
}

bool block_enable_partition_writes(struct block_device *device) {
    struct block_device *parent = block_parent(device);
    if (!block_device_online(device) || !parent || !parent->write) return false;
    if (device != parent) device->write = partition_write;
    return true;
}

struct block_device *block_find(const char *name) {
    if (name == 0) {
        return 0;
    }

    for (uint64_t i = 0; i < BLOCK_MAX_DEVICES; i++) {
        if (devices[i].used && streq(devices[i].name, name)) {
            return &devices[i];
        }
    }
    return 0;
}

static uint32_t gpt_crc32(uint32_t crc, const uint8_t *bytes, uint64_t count) {
    for (uint64_t i = 0; i < count; i++) {
        crc ^= bytes[i];
        for (unsigned bit = 0; bit < 8; bit++)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return crc;
}

/* Conventional 128-entry GPT. Validate mirrored metadata in captured
 * sectors without registering a disk or publishing partition views. */
bool block_gpt_verify_pair512(const uint8_t primary[34 * 512],
    const uint8_t backup[33 * 512], uint64_t sectors,
    const struct block_gpt_expected *expected, unsigned count) {
    if (!primary || !backup || sectors < 68 || primary[510] != 0x55 || primary[511] != 0xaa)
        return false;
    unsigned protective = 0;
    for (unsigned i = 0; i < 4; i++) {
        const uint8_t *p = primary + 446 + 16 * i;
        if (!p[4]) {
            for (unsigned j = 0; j < 16; j++) if (p[j]) return false;
        } else {
            uint32_t length = read_le32(p + 12);
            if (p[0] || p[4] != 0xee || read_le32(p + 8) != 1 ||
                (length != UINT32_MAX && length != sectors - 1)) return false;
            protective++;
        }
    }
    if (protective != 1) return false;
    const uint8_t *a = primary + 512, *b = backup + 32 * 512;
    for (unsigned i = 0; i < 32 * 512; i++) if (primary[1024 + i] != backup[i]) return false;
    uint32_t table_crc = ~gpt_crc32(UINT32_MAX, backup, 32 * 512);
    for (unsigned copy = 0; copy < 2; copy++) {
        const uint8_t *h = copy ? b : a;
        uint32_t size = read_le32(h + 12);
        if (read_le64(h) != UINT64_C(0x5452415020494645) || read_le32(h + 8) != 0x10000 ||
            size < 92 || size > 512 || read_le32(h + 20) ||
            read_le64(h + 24) != (copy ? sectors - 1 : 1) ||
            read_le64(h + 32) != (copy ? 1 : sectors - 1) ||
            read_le64(h + 40) < 34 || read_le64(h + 40) > read_le64(h + 48) ||
            read_le64(h + 48) >= sectors - 33 || !(read_le64(h + 56) | read_le64(h + 64)) ||
            read_le64(h + 72) != (copy ? sectors - 33 : 2) ||
            read_le32(h + 80) != 128 || read_le32(h + 84) != 128 ||
            read_le32(h + 88) != table_crc) return false;
        const uint8_t zero[4] = {0};
        uint32_t crc = gpt_crc32(gpt_crc32(UINT32_MAX, h, 16), zero, 4);
        if (~gpt_crc32(crc, h + 20, size - 20) != read_le32(h + 16)) return false;
    }
    for (unsigned i = 40; i < 72; i++) if (a[i] != b[i]) return false;
    if (!expected || !count || count > 128) return false;
    for (unsigned i = 0; i < 128; i++) {
        const uint8_t *p = backup + i * 128;
        bool used = read_le64(p) || read_le64(p + 8);
        if (used != (i < count)) return false;
        if (!used) continue;
        for (unsigned j = 0; j < 16; j++) if (p[j] != expected[i].type[j]) return false;
        uint64_t first = read_le64(p + 32), last = read_le64(p + 40);
        if (first != expected[i].first || last != expected[i].last || first > last ||
            first < read_le64(a + 40) || last > read_le64(a + 48) ||
            (i && first <= expected[i - 1].last) || !(read_le64(p + 16) | read_le64(p + 24))) return false;
        for (unsigned j = 0; j < i; j++) {
            const uint8_t *q = backup + j * 128;
            if (read_le64(p + 16) == read_le64(q + 16) && read_le64(p + 24) == read_le64(q + 24)) return false;
        }
    }
    return true;
}

#ifdef SRVROS_SELFHOST
static void gpt_set32(uint8_t *p, uint32_t v) {
    for (unsigned i=0; i<4; i++) p[i]=(uint8_t)(v>>(8*i));
}

bool block_gpt_fit512(uint8_t *primary, uint8_t *backup, uint32_t original,
    uint32_t sectors, const struct block_gpt_expected *partition) {
    if (sectors < original || !block_gpt_verify_pair512(primary,backup,original,partition,1))
        return false;
    if (sectors == original) return true;
    /* The image writer puts the protective entry in slot zero. The validated
     * original LBAs and all new LBAs fit in 32 bits, leaving high words zero. */
    if (primary[450] != 0xee) return false;
    gpt_set32(primary+458,sectors-1);
    for (unsigned i=0; i<2; i++) {
        uint8_t *header = i ? backup+32*512 : primary+512;
        gpt_set32(header+(i ? 24 : 32),sectors-1);
        gpt_set32(header+48,sectors-34);
        if (i) gpt_set32(header+72,sectors-33);
        gpt_set32(header+16,0);
        gpt_set32(header+16,~gpt_crc32(UINT32_MAX,header,read_le32(header+12)));
    }
    return block_gpt_verify_pair512(primary,backup,sectors,partition,1);
}
#endif

/* Validate the complete primary map before exposing any writable aliases.
 * Bounded to a 64 KiB table and 32 used entries. No backup repair or disk writes. */
static uint64_t gpt_scan(struct block_device *device, struct block_gpt_map *map, bool *valid) {
    if (valid) *valid = false;
    if (!device || !device->used || device->read == partition_read ||
        device->block_size < 512 || device->block_size > 4096 ||
        (device->block_size & (device->block_size - 1)) || device->block_count < 6 ||
        device->block_count > UINT64_MAX / device->block_size) return 0;
    uint8_t header[512], entry[512];
    if (!block_read(device, 0, header, 512) || header[510] != 0x55 || header[511] != 0xaa) return 0;
    unsigned protective = 0;
    for (unsigned i = 0; i < 4; i++) {
        const uint8_t *p = header + 446 + 16 * i;
        if (!p[4]) { /* Empty means empty, not a hidden overlapping extent. */
            for (unsigned j = 0; j < 16; j++) if (p[j]) return 0;
            continue;
        }
        uint64_t sectors = device->block_count - 1;
        if (sectors > UINT32_MAX) sectors = UINT32_MAX;
        /* Some formatters saturate the protective length even on small disks.
         * This entry is never exposed; all actual extents come from checked GPT. */
        uint32_t protective_size = read_le32(p + 12);
        if (p[0] || p[4] != 0xee || read_le32(p + 8) != 1 ||
            (protective_size != sectors && protective_size != UINT32_MAX)) return 0;
        protective++;
    }
    if (protective != 1 || !block_read(device, device->block_size, header, 512)) return 0;
    static const uint8_t signature[8] = {'E','F','I',' ','P','A','R','T'};
    for (unsigned i = 0; i < 8; i++) if (header[i] != signature[i]) return 0;
    uint32_t header_size = read_le32(header + 12), crc = read_le32(header + 16);
    if (read_le32(header + 8) != 0x10000 || header_size < 92 || header_size > sizeof(header) ||
        read_le32(header + 20) || read_le64(header + 24) != 1 ||
        read_le64(header + 32) != device->block_count - 1) return 0;
    for (unsigned i = 16; i < 20; i++) header[i] = 0;
    if (~gpt_crc32(UINT32_MAX, header, header_size) != crc) return 0;
    uint64_t first = read_le64(header + 40), last = read_le64(header + 48);
    uint64_t table_lba = read_le64(header + 72);
    uint32_t count = read_le32(header + 80), size = read_le32(header + 84);
    if (!count || size < 128 || size > 512 || (size & (size - 1)) ||
        (uint64_t)count * size > 65536) return 0;
    uint64_t table_blocks = ((uint64_t)count * size + device->block_size - 1) / device->block_size;
    if (table_lba < 2 || first >= device->block_count || first > last ||
        table_lba >= first || table_blocks > first - table_lba ||
        last >= device->block_count - 1 || table_blocks > device->block_count - 2 - last) return 0;
    struct { uint64_t first, last; uint32_t index; uint8_t guid[16], type[16]; uint16_t name[36]; } ranges[BLOCK_MAX_PARTITIONS];
    uint8_t disk_guid[16];
    for (unsigned k = 0; k < 16; k++) disk_guid[k] = header[56 + k];
    if (map && guid_is_zero(disk_guid)) return 0;
    unsigned used = 0;
    crc = UINT32_MAX;
    for (uint32_t i = 0; i < count; i++) {
        uint64_t offset = table_lba * device->block_size + (uint64_t)i * size;
        if (!block_read(device, offset, entry, size)) return 0;
        crc = gpt_crc32(crc, entry, size);
        if (guid_is_zero(entry)) continue;
        uint64_t begin = read_le64(entry + 32), end = read_le64(entry + 40);
        /* Read-only GPT entries cannot be promoted through workspace opt-in. */
        if (used == BLOCK_MAX_PARTITIONS || guid_is_zero(entry + 16) ||
            begin < first || end > last || begin > end || (read_le64(entry + 48) & (1ull << 60))) return 0;
        for (unsigned j = 0; j < used; j++) {
            bool same = true;
            for (unsigned k = 0; k < 16; k++) same &= ranges[j].guid[k] == entry[16 + k];
            if (same || (begin <= ranges[j].last && ranges[j].first <= end)) return 0;
        }
        ranges[used].first = begin; ranges[used].last = end; ranges[used].index = i + 1;
        for (unsigned k = 0; k < 16; k++) {
            ranges[used].guid[k] = entry[16 + k];
            ranges[used].type[k] = entry[k];
        }
        for (unsigned k = 0; k < 36; k++)
            ranges[used].name[k] = (uint16_t)entry[56 + 2*k] | ((uint16_t)entry[57 + 2*k] << 8);
        used++;
    }
    if (~crc != read_le32(header + 88)) return 0;
    /* Strict callers can reuse a previously registered matching view. Legacy
     * repeated scans retain their historical refusal. Check all capacity and
     * names before creating any aliases. */
    struct block_device *views[BLOCK_MAX_PARTITIONS] = {0};
    unsigned needed = 0;
    char name[16];
    for (unsigned i = 0; i < used; i++) {
        make_partition_name(name, sizeof(name), device->name, ranges[i].index);
        views[i] = block_find(name);
        if (views[i]) {
            uint64_t bytes = (ranges[i].last - ranges[i].first + 1) * device->block_size;
            if (!map || views[i]->read != partition_read || views[i]->backing != device ||
                views[i]->backing_offset != ranges[i].first * device->block_size ||
                block_device_size(views[i]) != bytes) return 0;
        } else needed++;
    }
    if (needed > BLOCK_MAX_PARTITIONS - partition_count ||
        needed > BLOCK_MAX_DEVICES - device_count) return 0;
    if (map) {
        for (unsigned k = 0; k < 16; k++) map->disk_guid[k] = disk_guid[k];
        map->count = used;
    }

    for (unsigned i = 0; i < used; i++) {
        if (views[i]) continue;
        uint64_t slot = free_partition_slot();
        partition_count++;
        uint64_t blocks = ranges[i].last - ranges[i].first + 1;
        partition_devices[slot] = (struct partition_block_device){.parent = device,
            .offset = ranges[i].first * device->block_size, .size = blocks * device->block_size};
        make_partition_name(partition_names[slot], sizeof(partition_names[slot]), device->name, ranges[i].index);
        struct block_device *partition = block_register(partition_names[slot], device->block_size,
            blocks, partition_read, device->write ? partition_write : NULL, &partition_devices[slot]);
        if (!partition) { partition_devices[slot].parent=NULL; partition_count--; return i; }
        partition->backing=device;partition->backing_offset=partition_devices[slot].offset;
        views[i] = partition;
        console_printf("block: registered GPT partition %s offset=%u size=%u\n", partition->name,
            partition_devices[slot].offset, partition_devices[slot].size);
    }
    if (map) for (unsigned i = 0; i < used; i++) {
        for (unsigned k = 0; k < 16; k++) {
            map->partitions[i].guid[k] = ranges[i].guid[k];
            map->partitions[i].type[k] = ranges[i].type[k];
        }
        for (unsigned k = 0; k < 36; k++) map->partitions[i].name[k] = ranges[i].name[k];
        map->partitions[i].view = views[i];
    }
    if (valid) *valid = true;
    return used;
}

uint64_t block_register_gpt_partitions(struct block_device *device) {
    return gpt_scan(device, NULL, NULL);
}
bool block_gpt_scan(struct block_device *device, struct block_gpt_map *map) {
    bool valid = false;
    if (!map) return false;
    (void)gpt_scan(device, map, &valid);
    return valid;
}

/* Primary MBR partitions only. Reject ambiguous/overlapping maps as a unit;
 * protective GPT, extended containers and hybrid maps are not writable aliases. */
uint64_t block_register_mbr_partitions(struct block_device *device) {
    if (!device || !device->used || device->block_size < 512 || device->read == partition_read) return 0;
    uint8_t mbr[512];
    if (!block_read(device,0,mbr,512) || mbr[510]!=0x55 || mbr[511]!=0xaa) return 0;
    uint64_t first[4]={0}, count[4]={0};
    for (unsigned i=0;i<4;i++) {
        const uint8_t *p=mbr+446+i*16;
        if(p[4]==0xee) return 0; /* Do not expose a protective/hybrid MBR. */
        if(!p[4]) continue;
        if(p[0]!=0 && p[0]!=0x80) return 0;
        first[i]=read_le32(p+8); count[i]=read_le32(p+12);
        if(!first[i] || !count[i] || first[i]>=device->block_count || count[i]>device->block_count-first[i]) return 0;
        for(unsigned j=0;j<i;j++)
            if(count[j] && first[i]<first[j]+count[j] && first[j]<first[i]+count[i]) return 0;
    }
    uint64_t added=0;
    for(unsigned i=0;i<4 && partition_count<BLOCK_MAX_PARTITIONS;i++) {
        uint8_t type=mbr[446+i*16+4];
        if(!count[i] || type==5 || type==0xf || type==0x85) continue;
        uint64_t slot=free_partition_slot();
        make_partition_name(partition_names[slot],sizeof(partition_names[slot]),device->name,i+1);
        if(block_find(partition_names[slot])) continue;
        partition_devices[slot]=(struct partition_block_device){.parent=device,
            .offset=first[i]*device->block_size,.size=count[i]*device->block_size};
        struct block_device *p=block_register(partition_names[slot],device->block_size,count[i],
            partition_read,device->write?partition_write:NULL,&partition_devices[slot]);
        if(!p) {partition_devices[slot].parent=NULL;break;}
        p->backing=device;p->backing_offset=partition_devices[slot].offset;
        partition_count++; added++;
        console_printf("block: registered MBR partition %s offset=%u size=%u\n",p->name,
            partition_devices[slot].offset,partition_devices[slot].size);
    }
    return added;
}

static bool block_range_valid(struct block_device *device, uint64_t offset, uint64_t length) {
    uint64_t size = block_device_size(device);
    return offset <= size && length <= size - offset;
}

static bool cache_supported(struct block_device *device) {
    /* Partition aliases use the parent cache so either name sees each write. */
    return device->read != partition_read && device->block_size > 0 &&
        device->block_size <= BLOCK_CACHE_MAX_BLOCK_SIZE;
}

static struct block_cache_entry *cache_lookup(struct block_device *device, uint64_t block_index) {
    for (uint64_t i = 0; i < BLOCK_CACHE_ENTRIES; i++) {
        if (cache[i].valid && cache[i].device == device && cache[i].block_index == block_index) {
            return &cache[i];
        }
    }
    return NULL;
}

static struct block_cache_entry *cache_pick_victim(void) {
    struct block_cache_entry *victim = &cache[0];
    for (uint64_t i = 0; i < BLOCK_CACHE_ENTRIES; i++) {
        if (!cache[i].valid) {
            return &cache[i];
        }
        if (cache[i].last_used < victim->last_used) {
            victim = &cache[i];
        }
    }
    return victim;
}

static struct block_cache_entry *cache_get(struct block_device *device, uint64_t block_index) {
    struct block_cache_entry *entry = cache_lookup(device, block_index);
    if (entry != NULL) {
        cache_hits++;
        entry->last_used = ++cache_clock;
        return entry;
    }

    cache_misses++;
    entry = cache_pick_victim();
    uint64_t offset = block_index * device->block_size;
    if (!device->read(device, offset, entry->data, device->block_size)) {
        entry->valid = false;
        return NULL;
    }

    entry->valid = true;
    entry->device = device;
    entry->block_index = block_index;
    entry->last_used = ++cache_clock;
    return entry;
}

/* RAM-backed devices and cache hits never reach the AHCI wait loop. Admit
 * the same restricted services between completed blocks, with ownership still
 * held. Check the reference clock every 32 blocks to bound polling overhead. */
static void service_checkpoint(void) {
    if (++service_blocks < 32) return;
    uint64_t now = timer_monotonic_us();
    if (timer_reference_ready()) {
        service_blocks = 0;
        if (now - last_service_us < 1000) return;
    } else if (service_blocks < 256) {
        return;
    }
    service_blocks = 0;
    if (scheduler_io_yield()) {
        service_windows++;
        last_service_us = timer_monotonic_us();
    }
}

static uint64_t batch_bytes(struct block_device *device, uint64_t remaining) {
    uint64_t limit=device->max_transfer_bytes;
    if (limit>BLOCK_MAX_BATCH_BYTES) limit=BLOCK_MAX_BATCH_BYTES;
    if (limit>remaining) limit=remaining;
    return limit-limit%device->block_size;
}

/* Publish only completed I/O. Ownership excludes other cache users even when
 * the driver yields to keyboard/console services while DMA is in flight. */
static void cache_publish(struct block_device *device, uint64_t first,
    const uint8_t *data, uint64_t bytes) {
    for (uint64_t done=0; done<bytes; done+=device->block_size, first++) {
        struct block_cache_entry *entry=cache_lookup(device,first);
        if (!entry) entry=cache_pick_victim();
        copy_memory(entry->data,data+done,device->block_size);
        entry->device=device; entry->block_index=first;
        entry->last_used=++cache_clock; entry->valid=true;
        service_checkpoint();
    }
}

static void cache_invalidate_range(struct block_device *device, uint64_t first, uint64_t count) {
    for (unsigned i=0;i<BLOCK_CACHE_ENTRIES;i++) {
        if (cache[i].valid && cache[i].device==device &&
            cache[i].block_index>=first && cache[i].block_index-first<count) cache[i].valid=false;
    }
}

static bool read_locked(struct block_device *device, uint64_t offset, void *buffer, uint64_t length) {
    if (!block_device_online(device) || device->read == 0 || buffer == 0) {
        return false;
    }
    if (length == 0) {
        return true;
    }
    if (!block_range_valid(device, offset, length)) {
        return false;
    }
    if (!cache_supported(device)) {
        return device->read(device, offset, buffer, length);
    }

    uint8_t *out = buffer;
    uint64_t copied = 0;
    while (copied < length) {
        if(!block_device_online(device))return false;
        uint64_t absolute = offset + copied;
        uint64_t block_index = absolute / device->block_size;
        uint64_t block_offset = absolute % device->block_size;
        uint64_t batch = block_offset ? 0 : batch_bytes(device,length-copied);
        if (batch && !cache_lookup(device,block_index)) {
            /* Stop before a cached sector; never replace a hit with disk I/O. */
            uint64_t bytes=device->block_size;
            while (bytes<batch && !cache_lookup(device,block_index+bytes/device->block_size))
                bytes+=device->block_size;
            cache_misses+=bytes/device->block_size;
            if (!device->read(device,absolute,out+copied,bytes)) return false;
            cache_publish(device,block_index,out+copied,bytes);
            copied+=bytes;
            continue;
        }
        uint64_t chunk = device->block_size - block_offset;
        if (chunk > length - copied) {
            chunk = length - copied;
        }

        struct block_cache_entry *entry = cache_get(device, block_index);
        if (entry == NULL) {
            return false;
        }
        copy_memory(out + copied, entry->data + block_offset, chunk);
        copied += chunk;
        service_checkpoint();
    }

    return block_device_online(device);
}

static bool write_locked(struct block_device *device, uint64_t offset, const void *buffer, uint64_t length) {
    if (!block_device_online(device) || device->write == 0 || buffer == 0) {
        return false;
    }
    if (length == 0) {
        return true;
    }
    if (!block_range_valid(device, offset, length)) {
        return false;
    }
    if (!cache_supported(device)) {
        return device->write(device, offset, buffer, length);
    }

    const uint8_t *in = buffer;
    uint64_t copied = 0;
    while (copied < length) {
        if(!block_device_online(device))return false;
        uint64_t absolute = offset + copied;
        uint64_t block_index = absolute / device->block_size;
        uint64_t block_offset = absolute % device->block_size;
        uint64_t batch = block_offset ? 0 : batch_bytes(device,length-copied);
        if (batch) {
            /* Full sectors need no read-before-write. A failed multi-sector
             * write may have changed any prefix: invalidate the entire range. */
            cache_invalidate_range(device,block_index,batch/device->block_size);
            if (!device->write(device,absolute,in+copied,batch)) return false;
            cache_write_throughs+=batch/device->block_size;
            cache_publish(device,block_index,in+copied,batch);
            copied+=batch;
            continue;
        }
        uint64_t chunk = device->block_size - block_offset;
        if (chunk > length - copied) {
            chunk = length - copied;
        }

        struct block_cache_entry *entry = cache_get(device, block_index);
        if (entry == NULL) {
            return false;
        }
        copy_memory(entry->data + block_offset, in + copied, chunk);

        uint64_t block_start = block_index * device->block_size;
        if (!device->write(device, block_start, entry->data, device->block_size)) {
            /* The write may have partially reached media. Reload on next read. */
            entry->valid = false;
            return false;
        }
        cache_write_throughs++;
        copied += chunk;
        service_checkpoint();
    }

    return block_device_online(device);
}

/* A cache victim remains private until its data, tag and caller copy are all
 * complete. Driver-level ownership alone leaves a preemption gap at return.
 * Nested partition/driver calls inherit this scope. Drivers may still admit
 * keyboard/console service threads, which must not enter the block cache. */
bool block_read(struct block_device *device, uint64_t offset, void *buffer, uint64_t length) {
    uint64_t flags = irq_save();
    bool services = scheduler_io_begin();
    bool ok = false;
    if (services || !scheduler_io_active()) ok = read_locked(device, offset, buffer, length);
    if (services) scheduler_io_end();
    irq_restore(flags);
    return ok;
}

bool block_write(struct block_device *device, uint64_t offset, const void *buffer, uint64_t length) {
    uint64_t flags = irq_save();
    bool services = scheduler_io_begin();
    bool ok = false;
    if (services || !scheduler_io_active()) ok = write_locked(device, offset, buffer, length);
    if (services) scheduler_io_end();
    irq_restore(flags);
    return ok;
}

bool block_flush_all(void) {
    bool success = true;
    for (uint64_t i = 0; i < BLOCK_MAX_DEVICES; i++) {
        struct block_device *device = &devices[i];
        if (!device->used || device->read == partition_read) continue;
        if (device->sync_view) {
            /* Hold the owner across the complete multi-read checkpoint.
             * Eject can release a private view between individual reads. */
            uint64_t flags = irq_save();
            bool services = scheduler_io_begin();
            struct block_device *view = device->sync_view;
            if ((!services && scheduler_io_active()) || !block_device_online(view) ||
                !view->flush || !view->flush(view)) success = false;
            if (services) scheduler_io_end();
            irq_restore(flags);
            continue;
        }
        if (!device->write) continue;
        if (!block_device_online(device) || device->flush == NULL || !device->flush(device)) success = false;
    }
    return success;
}

uint64_t block_device_size(const struct block_device *device) {
    if (device == 0 || !device->used) {
        return 0;
    }
    return device->block_size * device->block_count;
}

const uint8_t *block_memory_data(struct block_device *device, uint64_t *size_out) {
    if (device == 0 || !device->used || device->read != memory_read) {
        return 0;
    }

    struct memory_block_device *memory = device->private_data;
    if (memory == 0) {
        return 0;
    }

    if (size_out != 0) {
        *size_out = memory->size;
    }
    return memory->data;
}

void block_print_status(void) {
    console_printf("block: devices=%u\n", device_count);
    for (uint64_t i = 0; i < BLOCK_MAX_DEVICES; i++) {
        if (devices[i].used) {
            char fs_name[9];
            for (uint64_t j = 0; j < sizeof(fs_name); j++) {
                fs_name[j] = '\0';
            }
            bool has_boot_name = block_read(&devices[i], 3, fs_name, 8);
            for (uint64_t j = 0; j < 8; j++) {
                if (fs_name[j] < 32 || fs_name[j] > 126) {
                    fs_name[j] = '.';
                }
            }

            console_printf("block: %s blocks=%u block_size=%u size=%u fs=%s write=%s\n",
                devices[i].name,
                devices[i].block_count,
                devices[i].block_size,
                block_device_size(&devices[i]),
                has_boot_name ? fs_name : "unreadable",
                devices[i].write != 0 ? "yes" : "no");
        }
    }
    console_printf("block: cache entries=%u block_max=%u hits=%u misses=%u writes=%u service_windows=%u\n",
        (uint64_t)BLOCK_CACHE_ENTRIES,
        (uint64_t)BLOCK_CACHE_MAX_BLOCK_SIZE,
        cache_hits,
        cache_misses,
        cache_write_throughs,
        service_windows);
}

/* Never compact live descriptors. Owners of unrelated mounts retain their
 * addresses. Discard cached aliases before reusing a detached disk's slots. */
bool block_release_removable(struct block_device *root) {
    uint64_t flags=irq_save();
    bool found=false;
    if (!root || !root->used || !root->offline || root->private_data ||
        root->backing || !block_claims_retired(root)) goto done;
    for(unsigned i=0;i<BLOCK_MAX_DEVICES;i++) {
        struct block_device *d=&devices[i],*raw;
        uint64_t offset;
        if (!d->used) continue;
        if (d==root) found=true;
        else if (!block_raw_range(d,0,block_device_size(d),&raw,&offset) ||
                 (raw==root && (d->read!=partition_read || d->backing!=root || !d->private_data))) {
            found=false;
            goto done;
        }
    }
    if (!found) goto done;
    block_forget(root);
    for(unsigned i=0;i<BLOCK_MAX_DEVICES;i++) {
        struct block_device *d=&devices[i];
        if (!d->used || d->backing!=root) continue;
        ((struct partition_block_device *)d->private_data)->parent=NULL;
        *d=(struct block_device){0};
        partition_count--;
        device_count--;
    }
    *root=(struct block_device){0};
    device_count--;
done:
    irq_restore(flags);
    return found;
}
