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
#endif
