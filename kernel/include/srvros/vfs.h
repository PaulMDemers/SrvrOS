#ifndef SRVROS_VFS_H
#define SRVROS_VFS_H

#include <stdbool.h>
#include <stdint.h>

/* Shared across mounts, including the boot and workspace filesystems. */
#define VFS_MAX_NODES 32768

enum vfs_node_type {
    VFS_NODE_FILE,
    VFS_NODE_DIRECTORY,
    VFS_NODE_SYMLINK,
    VFS_NODE_NULL,
};

#define VFS_MODE_IFMT 0170000u
#define VFS_MODE_IFCHR 0020000u
#define VFS_MODE_IFIFO 0010000u
#define VFS_MODE_IFDIR 0040000u
#define VFS_MODE_IFLNK 0120000u
#define VFS_MODE_IFREG 0100000u
#define VFS_MODE_IFSOCK 0140000u

struct vfs_metadata {
    uint64_t inode;
    uint64_t mode;
    uint64_t nlink;
    uint64_t uid;
    uint64_t gid;
    uint64_t atime;
    uint64_t mtime;
    uint64_t ctime;
};

/* A driver owns one zeroed space per mount, from the first registration
 * until the last node retires. Device numbers are never serialized. */
struct vfs_inode_space {
    uint64_t device, next;
    bool wrapped;
};
typedef struct vfs_inode_space *(*vfs_inode_space_fn)(const char *path);
void vfs_set_inode_space_lookup(vfs_inode_space_fn lookup);

struct vfs_node;
typedef bool (*vfs_read_all_fn)(const struct vfs_node *node, const uint8_t **data, uint64_t *size);
typedef void (*vfs_release_data_fn)(const struct vfs_node *node, const uint8_t *data);
typedef bool (*vfs_metadata_changed_fn)(const char *path, const struct vfs_metadata *metadata);

struct vfs_node {
    bool used;
    const char *path;
    enum vfs_node_type type;
    uint64_t size;
    struct vfs_metadata metadata;
    struct vfs_inode_space *space;
    const void *private_data;
    vfs_read_all_fn read_all;
    vfs_release_data_fn release_data;
    bool immutable; /* Refuse writable descriptors before buffered I/O. */
    struct vfs_node *alias_next; /* Circular for shared files, NULL for a single name. */
};

static inline uint64_t vfs_node_device(const struct vfs_node *node) {
    return node && node->space ? node->space->device : 1;
}

/* One consumer; invoked before any matching live node is retired. The callback
 * must not mutate the VFS. A prefix event includes the named path and subtree. */
typedef void (*vfs_retire_fn)(const char *path, bool prefix);
void vfs_set_retire_callback(vfs_retire_fn callback);
/* CPU0 only. Snapshot proof and consumption require continuous IRQ exclusion;
 * these do not acquire/release storage ownership or authorize callbacks. */
uint64_t vfs_view_write_begin(void);
void vfs_view_write_end(uint64_t flags);
/* Filesystem backends rewriting borrowed names in place must refresh the
 * exact-path index before any lookup or releasing the VFS write view. */
void vfs_reindex_borrowed_paths(void);
bool vfs_view_snapshot_ready(void);
void vfs_init(void);
bool vfs_register_null_device(void);
bool vfs_register_file(const char *path, uint64_t size, const void *private_data, vfs_read_all_fn read_all);
bool vfs_register_directory(const char *path);
/* Generate a boot-local identity for data coming from an immutable image. */
/* Join entries already verified by the same mounted driver. */
bool vfs_bind_file_alias(const char *path,const char *existing,uint64_t links);
bool vfs_register_readonly_file(const char *path,uint64_t size,const void *private_data,
    vfs_read_all_fn read_all,vfs_release_data_fn release_data);
/* Borrowed names and targets live until the owning mount is retired.
 * A resolver returns the input outside its mounts, or NULL for a broken link. */
typedef const char *(*vfs_links_fn)(const char *,bool follow_final);
/* Optional read-only namespace population. A miss requests only one path,
 * while a directory open requests its immediate children. */
typedef bool (*vfs_populate_fn)(const char *path,bool children);
void vfs_set_populator(vfs_populate_fn populate);
bool vfs_prepare_directory(const char *path);
void vfs_set_link_resolver(vfs_links_fn resolve);
const char *vfs_follow_links(const char *path);
const struct vfs_node *vfs_link_node(const char *path);
bool vfs_register_symlink_with_metadata(const char *path,const char *target,uint64_t size,
    const struct vfs_metadata *metadata);
bool vfs_register_readonly_symlink(const char *path,const char *target,uint64_t size);
bool vfs_register_boot_directory(const char *path);
bool vfs_register_boot_file(const char *path, uint64_t size, const void *private_data,
    vfs_read_all_fn read_all, vfs_release_data_fn release_data);
bool vfs_register_file_with_release(const char *path,
    uint64_t size,
    const void *private_data,
    vfs_read_all_fn read_all,
    vfs_release_data_fn release_data);
bool vfs_register_file_with_metadata(const char *path,
    uint64_t size,
    const void *private_data,
    vfs_read_all_fn read_all,
    vfs_release_data_fn release_data,
    const struct vfs_metadata *metadata);
bool vfs_register_directory_with_metadata(const char *path, const struct vfs_metadata *metadata);
uint64_t vfs_count(void);
/* Budget headroom; allocation may still fail. Reserve under filesystem exclusion
 * before publishing nodes or mutating disk. Existing node addresses never move. */
uint64_t vfs_free_nodes(void);
/* Compare registered names only, ignoring the exact old spelling during rename. */
bool vfs_ascii_name_conflicts(const char *path, const char *ignore);
bool vfs_reserve_nodes(uint64_t additional);
const struct vfs_node *vfs_node_at(uint64_t index);
#define VFS_MAX_NODES 32768
/* Resume at a stable slot, independent of the dense vfs_node_at index.
 * The caller starts at zero and reserves VFS_MAX_NODES for projections. */
const struct vfs_node *vfs_next_node(uint64_t *slot);
/* Exact paths have priority. A resolver may return a borrowed stored spelling
 * for an existing name inside its own mounts. No I/O or recursion. */
void vfs_set_spelling_resolver(const char *(*resolve)(const char *));
const struct vfs_node *vfs_lookup(const char *path);
bool vfs_read_all(const struct vfs_node *node, const uint8_t **data, uint64_t *size);
void vfs_note_read(const struct vfs_node *node);
void vfs_release_data(const struct vfs_node *node, const uint8_t *data);
void vfs_set_metadata_changed_callback(vfs_metadata_changed_fn callback);
void vfs_set_access_guard(bool (*guard)(const char *path));
bool vfs_update_file_size(const char *path, uint64_t size);
bool vfs_stat(const char *path, struct vfs_metadata *metadata_out, uint64_t *size_out, uint64_t *type_out);
bool vfs_set_metadata(const char *path, const struct vfs_metadata *metadata);
/* Restore metadata before publishing a newly mounted subtree. Caller holds
 * filesystem/namespace exclusion (exFAT fs_enter masks IRQs) and retains
 * immutable entries. Commit allocates nothing and invokes no callbacks.
 * Desired IDs displace only same-subtree provisional IDs. A collision on
 * another volume is independent. A same-volume collision outside the subtree
 * refuses atomically. Unlisted nodes retain every attribute except a displaced
 * provisional inode. Existing live/borrowed mounts must not use this operation. */
struct vfs_metadata_restore {
    const struct vfs_node *node;
    struct vfs_metadata metadata;
};
bool vfs_restore_metadata(const char *prefix,
    const struct vfs_metadata_restore *entries, uint64_t count);

/* Canonical absolute paths only. Caller holds syscall namespace admission across
 * check and operation. Ancestors require search; uid 0 bypasses mode bits. */
int64_t vfs_check_access(const char *canonical_path,uint64_t uid,uint64_t gid,unsigned access);
int64_t vfs_check_parent_access(const char *canonical_path,uint64_t uid,uint64_t gid,unsigned access);
bool vfs_chown(const char *path,uint64_t uid,uint64_t gid);
bool vfs_chmod(const char *path, uint64_t mode);
void vfs_metadata_utime(struct vfs_metadata *metadata,uint64_t atime,uint64_t mtime);
bool vfs_utime(const char *path, uint64_t atime, uint64_t mtime);
bool vfs_unregister_path(const char *path);
/* Publish a regular-file replacement under filesystem exclusion. No allocation
 * or metadata callback: backend persists the operation and sidecar. Storage
 * belongs to the source backend node and must outlive its VFS registration. */
bool vfs_replace_file_path(const char *old_path, const char *new_path,
    char *storage, uint64_t capacity);
uint64_t vfs_unregister_prefix(const char *prefix);

#endif
