#ifndef SRVROS_WORKSPACE_H
#define SRVROS_WORKSPACE_H
#include <stdbool.h>
#include <stdint.h>
struct block_device;
bool workspace_mount(const char *uuid);
bool workspace_sync(void);
/* Kernel direct writer only: flush already-completed exFAT writes to this
 * workspace's device. Does not submit dirty process-file buffers. Caller must
 * finish its mutation/readback first and retain the ordinary mounted lifetime.
 * The same I/O gate, writable/health checks and failure poisoning apply.
 * Explicit sync and unmount still synchronize all process files. */
bool workspace_flush_committed(void);
bool workspace_unmount(void);
bool workspace_active(void);
#ifdef SRVROS_SELFHOST
bool workspace_deploy(bool commit);
#endif
const char *workspace_mountpoint(void);
bool workspace_suspend_ready(void);
/* CPU0 exclusive sleep owner, after quiescing all clients. Nonzero
 * generation identifies one unmounted, write-revoked USB lifetime.
 * A replacement device cannot satisfy reopen, even with the same UUID. */
uint64_t workspace_sleep_park(void);
bool workspace_sleep_parked(uint64_t generation);
/* Temporary read-only mount. Retains the original sleep ticket. */
bool workspace_sleep_inspect(struct block_device *parent, bool (*check)(void));
uint64_t workspace_sleep_commit(struct block_device *parent, bool (*write)(void), bool (*verify)(void));
bool workspace_sleep_reopen(uint64_t generation);
/* CPU0 mounted-lifetime pin, not an I/O lock or permission to access raw blocks.
 * One owner; acquisition requires a healthy mount and no active I/O scope.
 * A nonzero token binds this volume/parent and mount generation. It prevents
 * unmount/conversion but permits ordinary file I/O and sync. Tokens never reuse.
 * The owner must retire all dependent activity before release. Storage health
 * failure does not invalidate the identity or prevent orderly owner release. */
uint64_t workspace_mount_hold_acquire(void);
bool workspace_mount_hold_valid(uint64_t token);
bool workspace_mount_hold_release(uint64_t token);
bool workspace_mount_held(void);
/* Last successfully validated/unmounted device, only while all writes remain
 * revoked. CPU0 diagnostic caller must retain this state throughout use. */
bool workspace_references_disk(struct block_device *root);
struct block_device *workspace_parked_device(void);
/* Diagnostic-only single-file capability. Prepare allocates a unique file,
 * verifies its data extent, flushes/unmounts, and leaves all write aliases off.
 * A cycle accepts exactly 4096 bytes and performs raw write/flush/readback.
 * End revokes the capability even on failure; failed I/O blocks remount. */
bool workspace_scratch_prepare(void);
bool workspace_scratch_ready(void);
bool workspace_scratch_cycle(const uint8_t data[4096]);
bool workspace_scratch_end(void);
/* Explicit fixed32KiB diagnostic only; six balanced filesystem/direct extent
 * pairs, no caller-supplied range and no change to the4096-byte scratch API. */
bool workspace_storage_compare(void);
/* Same bounded workload, with explicit per-role command attribution receipts. */
bool workspace_storage_compare_trace(void);
bool workspace_storage_compare_metadata(void);
void workspace_status(void);
void workspace_boot(const char *cmdline);
#endif
