#ifndef SRVROS_EXT4_INSPECT_H
#define SRVROS_EXT4_INSPECT_H

#include <stdbool.h>
#include <stdint.h>

struct block_device;
struct ext4_dirent {
    uint32_t inode;
    uint8_t type, length;
    uint8_t name[255]; /* Raw bytes, not NUL terminated. */
};
struct ext4_listing {
    uint32_t groups, inode, mode, links, size, first_block, count;
    const struct ext4_dirent *entries;
};
/* Inspect a canonical absolute directory path on a read-only device.
 * A callback borrows one sorted listing at a time, starting at the root.
 * Do not reenter the filesystem. A failed walk invalidates partial results.
 * No symlink following, VFS publication, file reads or journal replay. */
typedef bool (*ext4_visit_fn)(const struct ext4_listing *, void *);
bool ext4_inspect_path(struct block_device *, const char *, ext4_visit_fn, void *);

/* Select regular files by exact basename in one inspected directory.
 * Map entries are physical filesystem blocks, zero for holes/unwritten
 * ranges. Approve the borrowed map before any content read. The content
 * callback borrows successive chunks (offset, length) of at most 64 KiB,
 * including zeroes for holes. Empty files get one zero-length callback.
 * A false return invalidates the entire batch. No symlink resolution. */
struct ext4_file_view {
    const char *name;
    uint32_t inode, size, unit, count;
    const uint32_t *map;
};
struct ext4_file_set {
    const char *const *names;
    unsigned count;
    bool (*accept)(const struct ext4_file_view *, void *);
    bool (*consume)(const struct ext4_file_view *, const uint8_t *, uint32_t offset,
                    uint32_t length, void *);
};
bool ext4_inspect_files(struct block_device *, const char *, ext4_visit_fn, void *,
                        const struct ext4_file_set *);

/* Publish only the named regular files and their ancestors, backed by
 * live device reads. Paths are absolute within the volume. The approval
 * callback must validate each map before any node is made visible. */
struct ext4_selection {
    const char *path;
    bool (*accept)(const struct ext4_file_view *, void *);
    void *context;
};
/* Exclusive, clean large-volume write admission with a complete ownership
 * audit before publication and on-demand namespace materialization. */
bool ext4_mount_large(const char *path,struct block_device *device);

/* Publish just the verified root without a file or extent allowlist. */
bool ext4_mount_root(const char *path, struct block_device *device);
bool ext4_mount_selected(const char *mountpoint, struct block_device *device,
                         const struct ext4_selection *items, unsigned count);
/* After boot verification, opt a selected read-only mount into lazy
 * discovery of world-readable regular files and public directories. */
bool ext4_enable_browsing(const char *mountpoint);
/* Opt into bounded, volume-rooted link traversal and larger listings. */
bool ext4_enable_desktop(const char *mountpoint);
uint64_t ext4_selected_bytes(const char *mountpoint);
#endif
