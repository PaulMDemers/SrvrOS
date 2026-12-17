/* Standalone Air6,2 trial. Only fixed names and digests go into the receipt.
 * Ubuntu compares the complete directory against its pre-launch reference. */
#include <srvros/air62_efi.h>
#include <srvros/block.h>
#include <srvros/console.h>
#include <srvros/filesystem.h>
#include <srvros/sha256.h>
#include <srvros/vfs.h>

#define ESP "/air62esp"
#define DIRECTORY ESP "/EFI/ubuntu"
static const char *const names[] = {
    "BOOTX64.CSV", "grub.cfg", "grubx64.efi", "mmx64.efi", "shimx64.efi"
};
#define FILES (sizeof(names) / sizeof(names[0]))

static char lower(char c) {
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

static const char *suffix(const char *path, const char *prefix) {
    while (*prefix)
        if (lower(*path++) != lower(*prefix++)) return NULL;
    return path;
}

static bool enumerate(void) {
    const struct vfs_node *files[FILES] = {0};
    const struct vfs_node *dir = vfs_lookup(DIRECTORY);
    if (!dir || dir->type != VFS_NODE_DIRECTORY) return false;
    for (uint64_t i = 0; i < vfs_count(); i++) {
        const struct vfs_node *node = vfs_node_at(i);
        const char *name = node ? suffix(node->path, DIRECTORY "/") : NULL;
        if (!name) continue;
        unsigned j = 0;
        for (; j < FILES; j++) {
            const char *end = suffix(name, names[j]);
            if (end && !*end) break;
        }
        if (j == FILES || files[j] || node->type != VFS_NODE_FILE ||
            !node->size || node->size > 4 * 1024 * 1024) return false;
        files[j] = node;
    }
    for (unsigned i = 0; i < FILES; i++) if (!files[i]) return false;
    console_printf("air62-ssd-dir: path=/EFI/ubuntu files=%u\n", (uint64_t)FILES);
    for (unsigned i = 0; i < FILES; i++) {
        const uint8_t *data;
        uint64_t size;
        if (!vfs_read_all(files[i], &data, &size)) return false;
        uint8_t digest[32];
        bool ok = size == files[i]->size && data;
        if (ok) sha256_digest(data, size, digest);
        vfs_release_data(files[i], data);
        if (!ok) return false;
        static const char hex[] = "0123456789abcdef";
        char hash[65] = {0};
        for (unsigned j = 0; j < 32; j++) {
            hash[2*j] = hex[digest[j] >> 4];
            hash[2*j+1] = hex[digest[j] & 15];
        }
        console_printf("air62-ssd-file: name=%s bytes=%u sha256=%s\n", names[i], size, hash);
    }
    return true;
}

enum ahci_probe_result air62_efi_check(struct block_device *efi) {
    if (!efi || efi->write || efi->flush || vfs_lookup(ESP) ||
        !fs_mount_block(fs_driver_named("fat32"), ESP, efi, FS_NORMAL))
        return AHCI_PROBE_FAILED;
    bool ok = !fs_is_writable(ESP);
    if (ok) {
        console_write("air62-ssd-mount: type=fat32 read_only=yes\n");
        ok = enumerate();
    }
    if (!fs_unmount(ESP) || vfs_lookup(ESP) || !block_claim_available(efi, NULL))
        return AHCI_PROBE_UNSAFE;
    console_write("air62-ssd-unmount: released=yes\n");
    return ok ? AHCI_PROBE_PASS : AHCI_PROBE_FAILED;
}
