/* Air6,2 terminal superblock inspection. Never invoke mount or recovery.
 * The partition and its parent share the cached 1 KiB read. */
#include <srvros/air62_ext4.h>
#include <srvros/block.h>
#include <srvros/console.h>
#include <srvros/fs_driver.h>
#include <srvros/sha256.h>

static uint64_t field(const uint8_t *p, unsigned bytes) {
    uint64_t n = 0;
    while (bytes) n = (n << 8) | p[--bytes];
    return n;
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
    static const char hex[] = "0123456789abcdef";
    char hash[65] = {0};
    for (unsigned i = 0; i < 32; i++) {
        hash[2*i] = hex[digest[i] >> 4];
        hash[2*i+1] = hex[digest[i] & 15];
    }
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
