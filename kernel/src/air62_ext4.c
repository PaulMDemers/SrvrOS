/* Air6,2 terminal superblock inspection. Never invoke mount or recovery.
 * The partition and its parent share the cached 1 KiB read. */
#include <srvros/air62_ext4.h>
#include <srvros/block.h>
#include <srvros/console.h>
#include <srvros/fs_driver.h>
#include <srvros/ext4_inspect.h>
#include <srvros/heap.h>
#include <srvros/sha256.h>
#include "air62_files.h"

static uint64_t field(const uint8_t *p, unsigned bytes) {
    uint64_t n = 0;
    while (bytes) n = (n << 8) | p[--bytes];
    return n;
}

static void format_digest(const uint8_t digest[32], char hash[65]) {
    static const char hex[] = "0123456789abcdef";
    hash[64] = 0;
    for (unsigned i = 0; i < 32; i++) {
        hash[2*i] = hex[digest[i] >> 4];
        hash[2*i+1] = hex[digest[i] & 15];
    }
}

enum ahci_probe_result air62_ext4_check(struct block_device *root) {
    uint8_t s[1024];
    if (!root || root->write || root->flush || !block_read(root, 1024, s, sizeof s))
        return AHCI_PROBE_FAILED;
    /* Never log the label, mount path, or UUID. Bind the reference to
     * stable fields, since Ubuntu updates counters and flags on shutdown. */
    uint8_t identity[20], digest[32];
    for (unsigned i = 0; i < 16; i++) identity[i] = s[104+i];
    for (unsigned i = 0; i < 4; i++) identity[16+i] = s[624+i];
    sha256_digest(identity, sizeof identity, digest);
    char hash[65];
    format_digest(digest, hash);
    uint64_t shift = field(s+24, 4);
    console_printf("air62-ssd-ext4: identity=%s blocks=%u block_size=%u inodes=%u inode_size=%u\n",
        hash, field(s+4, 4), shift <= 2 ? UINT64_C(1024) << shift : 0, field(s, 4), field(s+88, 2));
    console_printf("air62-ssd-groups: blocks_per_group=%u inodes_per_group=%u descriptor=%u journal=%u orphan_file=%u\n",
        field(s+32, 4), field(s+40, 4), field(s+254, 2), field(s+224, 4), field(s+640, 4));
    console_printf("air62-ssd-features: compat=%u incompat=%u ro_compat=%u state=%u last_orphan=%u\n",
        field(s+92, 4), field(s+96, 4), field(s+100, 4), field(s+58, 2), field(s+232, 4));
    /* The existing read-only probe validates CRC32C, geometry, supported
     * feature masks and absence of pending journal or orphan recovery. */
    const struct fs_driver *driver = fs_driver_named("ext4");
    if (!(field(s+100, 4) & 0x400) || !driver || driver->probe(root) != FS_MATCH) {
        console_write("air62-ssd-ext4: superblock refused; no mount or replay\n");
        return AHCI_PROBE_FAILED;
    }
    console_write("air62-ssd-ext4: superblock=compatible crc32c=valid mounted=no replay=no\n");
    return AHCI_PROBE_PASS;
}

/* Stable, byte-sorted records: inode LE32, file type, length, name.
 * Only a digest leaves the system, never the names or any file contents. */
static bool report_directory(const struct ext4_listing *list, void *context) {
    unsigned *depth = context;
    size_t size = 0;
    for (unsigned i = 0; i < list->count; i++) size += 6 + list->entries[i].length;
    uint8_t *data = kmalloc(size ? size : 1);
    if (!data) return false;
    uint8_t *p = data;
    for (unsigned i = 0; i < list->count; i++) {
        const struct ext4_dirent *e = &list->entries[i];
        for (unsigned j = 0; j < 4; j++) *p++ = e->inode >> (8*j);
        *p++ = e->type;
        *p++ = e->length;
        for (unsigned j = 0; j < e->length; j++) *p++ = e->name[j];
    }
    uint8_t digest[32];
    char hash[65];
    sha256_digest(data, size, digest);
    kfree(data);
    format_digest(digest, hash);
    if (!*depth) console_printf("air62-ssd-descriptors: groups=%u validated=yes\n", (uint64_t)list->groups);
    console_printf("air62-ssd-directory: depth=%u inode=%u mode=%u links=%u size=%u block=%u entries=%u sha256=%s\n",
        (uint64_t)*depth, (uint64_t)list->inode, (uint64_t)list->mode, (uint64_t)list->links,
        (uint64_t)list->size, (uint64_t)list->first_block, (uint64_t)list->count, hash);
    (*depth)++;
    return true;
}

enum ahci_probe_result air62_ext4_walk(struct block_device *root) {
    if (air62_ext4_check(root) != AHCI_PROBE_PASS) return AHCI_PROBE_FAILED;
    unsigned depth = 0;
    bool ok = ext4_inspect_path(root, "/usr/local/bin", report_directory, &depth);
    if (!block_claim_available(root, NULL)) return AHCI_PROBE_UNSAFE;
    if (!ok || depth != 4) return AHCI_PROBE_FAILED;
    console_write("air62-ssd-walk: released=yes mounted=no replay=no\n");
    return AHCI_PROBE_PASS;
}

struct file_trial {
    unsigned depth, next;
    const struct air62_file *targets;
    struct sha256_state hash;
};

static bool file_directory(const struct ext4_listing *list, void *context) {
    struct file_trial *trial = context;
    /* systemd creates per-boot subdirectories here. Bind the stable
     * directory identity only. The walker checks the next exact name. */
    if (trial->targets == air62_ranges && trial->depth == 2) {
        if (list->inode != 2359310 || list->first_block != 16101970 || list->size != 4096) return false;
        console_printf("air62-ssd-parent: depth=2 inode=%u mode=%u size=%u block=%u\n",
            (uint64_t)list->inode, (uint64_t)list->mode, (uint64_t)list->size, (uint64_t)list->first_block);
        trial->depth++;
        return true;
    }
    return report_directory(list, &trial->depth);
}

static bool accept_file(const struct ext4_file_view *file, void *context) {
    struct file_trial *trial = context;
    if (trial->depth != 4 || trial->next >= AIR62_FILE_COUNT) return false;
    const struct air62_file *expected = &trial->targets[trial->next];
    if (file->name != expected->name || file->inode != expected->inode ||
        file->size != expected->bytes || file->unit != 4096 ||
        file->count != (expected->bytes + 4095) / 4096) return false;
    unsigned pos = 0;
    for (unsigned i = 0; i < expected->count; i++) {
        const struct air62_extent *run = &expected->runs[i];
        if (run->logical < pos || run->logical >= file->count ||
            run->blocks > file->count - run->logical) return false;
        while (pos < run->logical) if (file->map[pos++]) return false;
        for (unsigned j = 0; j < run->blocks; j++)
            if (file->map[pos++] != run->physical + j) return false;
    }
    while (pos < file->count) if (file->map[pos++]) return false;
    sha256_start(&trial->hash);
    return true;
}

static bool verify_file(const struct ext4_file_view *file, const uint8_t *data,
                        uint32_t offset, uint32_t length, void *context) {
    struct file_trial *trial = context;
    if (offset != trial->hash.bytes || offset > file->size || length > file->size-offset) return false;
    sha256_append(&trial->hash, data, length);
    if (trial->hash.bytes < file->size) return true;
    const struct air62_file *target = &trial->targets[trial->next];
    uint8_t digest[32];
    char hash[65];
    sha256_finish(&trial->hash, digest);
    format_digest(digest, hash);
    if (trial->targets == air62_ranges) {
        unsigned mapped = 0;
        for (unsigned i = 0; i < file->count; i++) mapped += file->map[i] != 0;
        console_printf("air62-ssd-map: runs=%u mapped=%u holes=%u\n",
            (uint64_t)target->count, (uint64_t)mapped, (uint64_t)(file->count-mapped));
    }
    console_printf("air62-ssd-regular: name=%s inode=%u bytes=%u first=%u blocks=%u sha256=%s\n",
        file->name, (uint64_t)file->inode, (uint64_t)file->size, (uint64_t)target->runs[0].physical,
        (uint64_t)file->count, hash);
    for (unsigned i = 0; i < 64; i++)
        if (hash[i] != target->sha256[i]) return false;
    trial->next++;
    return true;
}

static enum ahci_probe_result inspect_files(struct block_device *root, bool ranges) {
    if (air62_ext4_check(root) != AHCI_PROBE_PASS) return AHCI_PROBE_FAILED;
    struct file_trial trial = {.targets = ranges ? air62_ranges : air62_files};
    const char *names[AIR62_FILE_COUNT];
    for (unsigned i = 0; i < AIR62_FILE_COUNT; i++) names[i] = trial.targets[i].name;
    const struct ext4_file_set files = {names, AIR62_FILE_COUNT, accept_file, verify_file};
    const char *path = ranges ? AIR62_RANGE_DIR : "/usr/share/common-licenses";
    bool ok = ext4_inspect_files(root, path, file_directory, &trial, &files);
    if (!block_claim_available(root, NULL)) return AHCI_PROBE_UNSAFE;
    if (!ok || trial.next != AIR62_FILE_COUNT) return AHCI_PROBE_FAILED;
    console_write("air62-ssd-files: verified=3 released=yes mounted=no replay=no\n");
    return AHCI_PROBE_PASS;
}

enum ahci_probe_result air62_ext4_files(struct block_device *root) {
    return inspect_files(root, false);
}

enum ahci_probe_result air62_ext4_ranges(struct block_device *root) {
    return inspect_files(root, true);
}
