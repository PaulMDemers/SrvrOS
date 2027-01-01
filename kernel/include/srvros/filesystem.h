#ifndef SRVROS_FILESYSTEM_H
#define SRVROS_FILESYSTEM_H

#include <stdbool.h>
#include <stdint.h>
#include <srvros/path_limits.h>

struct block_device;
struct vfs_node;
struct srv_mount_snapshot;
struct fs_driver;
struct fs_stream_ops;

/* One kernel consumer. Paths are borrowed for this call only. */
/* Internal observer controls. Exact alias events skip directory subscribers.
 * Rebinding retains a watch when another name still refers to this file. */
#define FS_WATCH_SELF 0x200u
#define FS_WATCH_REBIND 0x400u
typedef void (*fs_observer_fn)(const char *path,uint32_t kind,const char *destination);
void fs_set_observer(fs_observer_fn observer);

struct fs_info {
    uint64_t block_size, blocks, blocks_free, blocks_available, files, files_free;
    char filesystem[16];
    char mountpoint[160];
};

/* The caller selects admission. A failed policy is never retried as a
 * weaker one. FS_BOOT_IMAGE requires a read-only block device.
 * FS_VOLATILE_BOOT requires clean writable admission and uses temporary
 * inode numbers for generated nodes on the private boot RAM copy. */
enum fs_admission {
    FS_NORMAL, FS_BOOT_IMAGE, FS_CLEAN, FS_AUTHENTICATED, FS_REMOVABLE,
    FS_VOLATILE_BOOT, FS_REQUIRE_WRITE,
    /* Only after installed_root_select has validated every GPT and selected
     * a unique system partition. May restore a verified exFAT undo log before
     * publishing /fat. Ordinary clean and authenticated mounts never replay. */
    FS_INSTALLED, FS_INSTALLED_AUTH
};

/* Driver descriptors are immutable for the life of the kernel. Probing is
 * read-only and gives no authority to mount or to enable device writes. */
const struct fs_driver *fs_driver_named(const char *name);
const struct fs_driver *fs_probe(struct block_device *device);
bool fs_mount_block(const struct fs_driver *driver,const char *path,
                    struct block_device *device,enum fs_admission policy);
bool fs_mount_image(const struct fs_driver *driver,const char *path,const uint8_t *image,uint64_t size);
/* Manual mounts only. NULL type requests read-only identification followed
 * by normal admission. Never overrides device policy or existing claims. */
const struct fs_driver *fs_mount_request(const char *type,const char *path,struct block_device *device);
bool fs_unmount(const char *mountpoint);
bool fs_is_writable(const char *mountpoint);
bool fs_statfs(const char *path,struct fs_info *info);
int64_t fs_mount_snapshot(struct srv_mount_snapshot *snapshot,uint64_t uid,uint64_t gid);

/* Use resolved storage paths, after VFS permission and namespace checks.
 * Reads, lookup and enumeration still use the driver's registered VFS nodes.
 * Drivers own operation admission, durability and media failure containment. */
bool fs_write_file(const char *path,const uint8_t *data,uint64_t size);
bool fs_write_file_mode(const char *path,const uint8_t *data,uint64_t size,uint64_t mode);
bool fs_write_file_owned(const char *path,const uint8_t *data,uint64_t size,uint64_t mode,uint64_t uid,uint64_t gid);
/* Retry only after a failure proven clean by the driver. */
bool fs_write_file_retryable(const char *path,const uint8_t *data,uint64_t size,bool *retryable);
bool fs_create_directory(const char *path);
bool fs_create_directory_mode(const char *path,uint64_t mode);
bool fs_create_directory_owned(const char *path,uint64_t mode,uint64_t uid,uint64_t gid);
int64_t fs_hardlink(const char *from,const char *to);
bool fs_can_symlink(const char *path);
bool fs_symlink(const char *target,const char *path);
bool fs_delete_file(const char *path);
bool fs_delete_directory(const char *path);
bool fs_same_mount(const char *first,const char *second);
bool fs_can_replace_directory(const char *path);
bool fs_rename(const char *from,const char *to);
/* A failure after publication must still report the replacement. */
bool fs_replace_file(const char *from,const char *to,bool *published);
bool fs_creation_capacity(const char *path,uint64_t files,uint64_t directories);
bool fs_stream_busy(const char *path,bool subtree);
const struct fs_stream_ops *fs_stream_for(const char *path);
/* Borrow only with interrupts disabled, without yielding or callbacks. */
bool fs_readonly_memory_view(const struct vfs_node *node,const uint8_t **data,uint64_t *size);
#endif
