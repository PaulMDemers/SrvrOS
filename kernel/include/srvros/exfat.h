#ifndef SRVROS_EXFAT_H
#define SRVROS_EXFAT_H

#include <stdbool.h>
#include <stdint.h>

struct block_device;
struct vfs_node;
/* IF0, callback-free borrowed view of a completely mounted, immutable memory
 * volume only. Never a lease: the caller must consume it before enabling IRQs,
 * yielding, or invoking a callback. Writable/fragmented/partial-VDL files refuse. */
bool exfat_readonly_memory_view(const struct vfs_node *node,const uint8_t **data,uint64_t *size);

/* Diagnostic observation only, while the caller owns filesystem I/O exclusion.
 * Labels describe the current synchronous operation, not permission to reenter. */
enum exfat_io_phase { EXFAT_IO_METADATA, EXFAT_IO_ALLOCATE, EXFAT_IO_DATA,
    EXFAT_IO_FREE, EXFAT_IO_PHASE_COUNT };
enum exfat_io_phase exfat_io_phase(const struct block_device *device);

struct exfat_check_result {
    uint64_t mounts_checked;
    uint64_t files_checked;
    uint64_t clusters_checked;
    uint64_t leaked_clusters;
    /* Referenced clusters missing from the allocation bitmap; free clusters
     * may legally retain old FAT values. */
    uint64_t fat_bitmap_mismatches;
    uint64_t errors;
};

struct exfat_fsinfo {
    uint64_t block_size;
    uint64_t blocks;
    uint64_t blocks_free;
    uint64_t blocks_available;
    uint64_t files;
    uint64_t files_free;
    char filesystem[16];
    char mountpoint[160];
};

bool exfat_mount_image(const char *mountpoint, const uint8_t *image, uint64_t image_size);
/* Read-only block-backed boot image. New VFS nodes get boot-local IDs. */
bool exfat_mount_boot_image(const char *mountpoint, struct block_device *device);
bool exfat_mount_block_device(const char *mountpoint, struct block_device *device);
/* Installed-root admission: no writes or flushes during mount; reject media
 * needing recovery, including any pending metadata temporary sidecar. */
bool exfat_mount_block_device_clean(const char *mountpoint, struct block_device *device);
/* Clean admission plus a preexisting sidecar covering every live non-internal
 * mount node, validated atomically before mount publication or media writes. */
bool exfat_mount_block_device_auth(const char *mountpoint, struct block_device *device);
/* Refuses active backend operations and linked process files/directories/cwds.
 * Mount lifecycle is serialized through the CPU0 storage owner. */
bool exfat_mount_removable(const char *path, struct block_device *device);
bool exfat_unmount(const char *mountpoint);
bool exfat_is_writable(const char *mountpoint);
struct srv_mount_snapshot;
int64_t exfat_mount_snapshot(struct srv_mount_snapshot *snapshot, uint64_t uid, uint64_t gid);
/* Diagnostic preparation only: verified, exclusive single-cluster 4096-byte
 * file. Caller must serialize against mutations and unmount before bypass I/O. */
bool exfat_scratch_range(const char *path, struct block_device **device, uint64_t *offset);
/* Diagnostic-only admission of an exact-sized, fully allocated contiguous file.
 * Caller holds filesystem exclusion and must unmount before using the range. */
bool exfat_exclusive_range(const char *path, uint64_t bytes,
    struct block_device **device, uint64_t *offset);
bool exfat_write_file(const char *path, const uint8_t *data, uint64_t size);
/* On failure, optional *retryable is true only for an admitted clean outer
 * operation: either capacity/heap reservation failed before dirty marking, or
 * no allocation/data/directory writes occurred and clean state was durably
 * restored. Captured under storage exclusion. Success, invalid/unsupported or
 * ownership/device admission refusal, and uncertain mutation leave it false. */
bool exfat_write_file_retryable(const char *path, const uint8_t *data, uint64_t size, bool *retryable);
bool exfat_write_file_owned(const char *path,const uint8_t *data,uint64_t size,uint64_t mode,uint64_t uid,uint64_t gid);
bool exfat_create_directory_owned(const char *path,uint64_t mode,uint64_t uid,uint64_t gid);
bool exfat_write_file_mode(const char *path, const uint8_t *data, uint64_t size, uint64_t mode);
bool exfat_create_directory_mode(const char *path, uint64_t mode);
bool exfat_delete_file(const char *path);
bool exfat_create_directory(const char *path);
bool exfat_delete_directory(const char *path);
bool exfat_rename(const char *old_path, const char *new_path);
/* POSIX regular-file replacement; native guarded rename stays non-overwriting.
 * published distinguishes a post-publication I/O failure from an unchanged VFS.
 * Caller retains any open target contents before entry/cluster retirement. */
bool exfat_replace_file(const char *old_path, const char *new_path, bool *published);
bool exfat_same_mount(const char *first, const char *second);
/* Read-only node-table admission, including metadata replacement and VFS slots.
 * Caller owns filesystem exclusion. This is a point-in-time check, not a lease. */
bool exfat_creation_capacity(const char *path, uint64_t files, uint64_t dirs);
bool exfat_statfs(const char *path, struct exfat_fsinfo *info);
bool exfat_check(const char *mountpoint, struct exfat_check_result *result);
void exfat_check_print(const char *mountpoint);
void exfat_print_mounts(void);
/* Four longest completed mutations, with actual block I/O phase costs. */
void exfat_print_costs(void);
/* Cached counters; caller must select the explicit sync diagnostic profile. */
void exfat_print_sidecar_equality(void);
/* Same fixed counters with a caller-supplied final timestamp; no clock or I/O
 * in the measured interval. Paths and actual field values are never logged. */
void exfat_print_sidecar_equality_at(uint64_t at);
struct exfat_sidecar_trace {
    uint64_t checks,equal,changed,refused,flush_failed,active,invalid,shape,retained_bytes;
    uint64_t fields[10],last_offset;
};
/* Fixed CPU0 counters only; no clock, allocation, media or scheduler operation. */
void exfat_sidecar_snapshot(struct exfat_sidecar_trace *out);
/* Render the supplied immutable observation with its original clock; never
 * resample counters under an old timestamp. Ordinary logger context only. */
void exfat_print_sidecar_trace(uint64_t at,const struct exfat_sidecar_trace *s);
void exfat_print_append_contiguity(void);
/* Explicit diagnostic, under the existing storage owner. No authority grant.
 * Numeric field bits: inode/mode/nlink/uid/gid/atime/mtime/ctime, in that order. */
struct exfat_metadata_audit {
    uint64_t valid,old_bytes,new_bytes,old_rows,new_rows,matched,added,removed,changed;
    uint64_t fields[8],subject_fields,marker_fields,representation;
};
uint64_t exfat_metadata_audit_begin(const char *subject,const char *marker);
bool exfat_metadata_audit_end(uint64_t token,struct exfat_metadata_audit *out);

#endif
