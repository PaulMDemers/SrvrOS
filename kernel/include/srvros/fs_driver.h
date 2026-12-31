#ifndef SRVROS_FS_DRIVER_H
#define SRVROS_FS_DRIVER_H

#include <srvros/filesystem.h>
#include <srvros/file_stream.h>

struct vfs_metadata;

/* A borrowed slot description, never retained over a callback or yield.
 * Enumerate reserved slots even before publication to prevent overlapping
 * mounts. Only ready slots may be used for ordinary requests. */
struct fs_volume {
    const char *path, *source;
    bool ready, writable;
    uint64_t files, allocation_unit; /* Retained counts, zero unit if unavailable. */
    struct vfs_inode_space *inodes;
};

/* Handles belong to one driver. Its leases must block unmount until close. */
struct fs_stream_ops {
    int64_t (*open_read)(const char *);
    int64_t (*create)(const char *,uint64_t mode,uint64_t uid,uint64_t gid);
    int64_t (*pread)(uint64_t,void *,uint64_t length,uint64_t offset);
    int64_t (*append)(uint64_t,const void *,uint64_t length);
    int64_t (*stat)(uint64_t,struct srv_file_stream_stat *);
    int64_t (*sync)(uint64_t);
    int64_t (*close)(uint64_t);
    bool (*busy)(const char *,bool subtree);
};

enum fs_probe_result { FS_NO_MATCH, FS_MATCH, FS_PROBE_ERROR };
struct fs_driver {
    const char *name;
    uint32_t filesystem; /* Stable SRV_MOUNT_* snapshot ID. */
    unsigned slots;
    bool replace_empty_directory;
    bool removable_writes; /* Explicit opt-in before USB write enablement. */
    bool (*volume)(unsigned slot,struct fs_volume *out);
    enum fs_probe_result (*probe)(struct block_device *);
    /* Optional backup recognition for operator requests only. */
    bool (*recognize_backup)(struct block_device *);
    bool (*check_print)(const char *mountpoint);
    bool (*mount)(const char *,struct block_device *,enum fs_admission);
    bool (*mount_image)(const char *,const uint8_t *,uint64_t);
    bool (*unmount)(const char *);
    bool (*statfs)(const char *,struct fs_info *);
    /* Optional hooks. No emulation of absent mutations or replacements.
     * UINT64_MAX denotes default mode. Check writability again in the
     * operation's own storage window, including after any device I/O. */
    bool (*write)(const char *,const uint8_t *,uint64_t,uint64_t mode,uint64_t uid,uint64_t gid,bool *retryable);
    bool (*mkdir)(const char *,uint64_t mode,uint64_t uid,uint64_t gid);
    bool (*hardlink)(const char *,const char *);
    bool (*symlink)(const char *,const char *);
    bool (*unlink)(const char *);
    bool (*rmdir)(const char *);
    bool (*rename)(const char *,const char *);
    bool (*replace)(const char *,const char *,bool *published);
    bool (*capacity)(const char *,uint64_t files,uint64_t directories);
    bool (*memory_view)(const struct vfs_node *,const uint8_t **,uint64_t *);
    const struct fs_stream_ops *streams;
    /* Fail closed for unprivileged access and metadata persistence unless
     * the driver explicitly supports each operation. */
    bool (*local_access)(const char *path);
    bool (*metadata_changed)(const char *path,const struct vfs_metadata *metadata);
};

/* Bind the VFS hooks inside the storage window before publishing a slot.
 * Rebind after a VFS reset. All drivers share these dispatchers. */
void fs_bind_vfs(void);
/* Under storage exclusion, before reserving a driver slot. */
bool fs_mountpoint_free(const char *path);

/* Enumerate published slots under storage ownership. No device I/O. */
const struct fs_driver *fs_mount_at(unsigned index,struct fs_volume *volume);

/* Built-in registry, NULL terminated. Only the storage owner changes mounts. */
extern const struct fs_driver *const fs_drivers[];
#endif
