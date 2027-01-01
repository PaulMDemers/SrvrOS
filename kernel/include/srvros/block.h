#ifndef SRVROS_BLOCK_H
#define SRVROS_BLOCK_H

#include <stdbool.h>
#include <stdint.h>

#define BLOCK_MAX_DEVICES 32
#define BLOCK_MAX_BATCH_BYTES 16384u
#define BLOCK_PREPARE_PAGE_BYTES 4096u

struct block_device;

typedef bool (*block_read_fn)(struct block_device *device,
    uint64_t offset,
    void *buffer,
    uint64_t length);
typedef bool (*block_write_fn)(struct block_device *device,
    uint64_t offset,
    const void *buffer,
    uint64_t length);

typedef bool (*block_flush_fn)(struct block_device *device);

struct block_device {
    bool used;
    bool offline; /* Terminal identity loss: no rebind/reuse before reboot. */
    const char *name;
    uint64_t block_size;
    uint64_t block_count;
    /* Opt-in aligned I/O batching; zero retains single-block cache transfers.
     * The cache caps this at 16 KiB and preserves synchronous write-through. */
    uint32_t max_transfer_bytes;
    block_read_fn read;
    block_write_fn write;
    block_flush_fn flush; /* NULL on writable media means durability unsupported. */
    void *private_data;
    /* Physical identity for bounded views; callbacks still implement I/O.
     * Immutable while mounted/leased. NULL identifies an independent medium. */
    struct block_device *backing;
    uint64_t backing_offset;
    /* A private writable view exclusively leased from a read-only disk.
     * Include its checkpoints in global sync without granting raw writes. */
    struct block_device *sync_view;
    /* Optional, best-effort hint for a released filesystem byte range.
     * The provider owns cache invalidation and serialization. */
    void (*reclaim)(struct block_device *device, uint64_t offset, uint64_t length);
    /* Optional private backing for existing metadata before writable mount.
     * One bit per BLOCK_PREPARE_PAGE_BYTES, low bit first. All or nothing.
     * No content changes and no retained pointer into the caller's map. */
    bool (*prepare_metadata)(struct block_device *device, const uint8_t *map,
                             uint64_t pages, uint64_t spare_pages);
    /* Count unbacked pages of an existing byte range without modifying it.
     * Valid only under exclusive filesystem ownership. */
    bool (*missing_pages)(struct block_device *device, uint64_t offset, uint64_t length,
                          uint64_t *count);
    /* Optional paired callbacks under exclusive filesystem ownership.
     * Before dirty marking, hold fresh frames for ordinary payloads and
     * supplement the protected metadata reserve. Release unused frames
     * on every outer exit, including a failed dirty marker. */
    bool (*begin_growth)(struct block_device *device, uint64_t payload_pages,
                         uint64_t metadata_pages);
    void (*end_growth)(struct block_device *device);
    /* Back new directory or internal metadata bytes. Ordinary data writes
     * must never consume the emergency frames reserved during admission. */
    bool (*prepare_growth)(struct block_device *device, uint64_t offset, uint64_t length);
};

void block_init(void);
struct block_device *block_register_memory(const char *name,
    const uint8_t *data,
    uint64_t size,
    uint64_t block_size);
/* The boot image remains immutable and resident for the lifetime of this
 * volatile device. Larger images allocate private pages on first write. */
struct block_device *block_register_boot_ram(const char *name,const uint8_t *data,uint64_t size);
/* Independent eager copy for scratch images up to 128 MiB. */
struct block_device *block_register_ram_copy(const char *name,const uint8_t *data,uint64_t size);
#ifdef SRVROS_SELFHOST
struct block_device *block_register_build_ram(const uint8_t *prefix,uint64_t length);
#endif
struct block_device *block_register(const char *name,
    uint64_t block_size,
    uint64_t block_count,
    block_read_fn read,
    block_write_fn write,
    void *private_data);
struct block_device *block_device_at(uint64_t index);
struct block_device *block_parent(struct block_device *device);
/* Resolve a bounded partition-relative range to its raw device. No I/O. */
bool block_raw_range(struct block_device *device, uint64_t offset, uint64_t length,
    struct block_device **parent, uint64_t *raw_offset);
/* Terminal failure invalidation; descriptors/claims stay pinned until reboot or
 * ordinary owner teardown. Online checks include every declared backing view. */
void block_invalidate(struct block_device *device);
/* Only after transport retirement, outside any file operation. */
bool block_release_removable(struct block_device *root);
bool block_claims_retired(struct block_device *root);
bool block_device_online(struct block_device *device);
/* Exclusive physical-range admission. A raw transport lease may delegate one
 * contained view to a filesystem mount. Release the child before the lease.
 * Tokens never repeat; zero means refusal. No I/O or scheduler yield here. */
uint64_t block_claim_mount(struct block_device *device);
uint64_t block_claim_raw(struct block_device *device, struct block_device *allowed_view);
bool block_claim_release(uint64_t token);
/* Whole-device handoff under the storage owner. Only the listed filesystem
 * views may be mounted. An overlapping raw claim always prevents handoff. */
bool block_claim_group_available(struct block_device *device,struct block_device *const *mounts,unsigned count);
/* Handoff preflight: ignore only the named existing filesystem mount. */
bool block_claim_available(struct block_device *device, struct block_device *except_mount);
/* Discard clean write-through cache entries for all aliases after bypass I/O. */
void block_forget(struct block_device *device);
bool block_enable_partition_writes(struct block_device *device);
struct block_device *block_find(const char *name);
uint64_t block_register_mbr_partitions(struct block_device *device);
uint64_t block_register_gpt_partitions(struct block_device *device);
/* GUIDs use the on-disk GPT byte order. Metadata remains valid in the caller's
 * map; views live for the registry lifetime. Empty valid maps are supported. */
#define BLOCK_GPT_MAX_PARTITIONS 32
struct block_gpt_partition {
    uint8_t type[16], guid[16];
    uint16_t name[36];
    struct block_device *view;
};
struct block_gpt_map {
    uint8_t disk_guid[16];
    uint32_t count;
    struct block_gpt_partition partitions[BLOCK_GPT_MAX_PARTITIONS];
};
struct block_gpt_expected { uint8_t type[16]; uint64_t first, last; };
/* Conventional 128-entry GPT. Validate mirrored metadata in captured
 * sectors without registering a disk or publishing partition views. */
bool block_gpt_verify_pair512(const uint8_t primary[34 * 512],
    const uint8_t backup[33 * 512], uint64_t sectors,
    const struct block_gpt_expected *expected, unsigned count);
#ifdef SRVROS_SELFHOST
/* Validate a guest image and move its backup GPT to the end of a larger
 * READ(10) disk. Does not change partition extents or issue any I/O. */
bool block_gpt_fit512(uint8_t *primary, uint8_t *backup, uint32_t original,
    uint32_t sectors, const struct block_gpt_expected *partition);
#endif
bool block_gpt_scan(struct block_device *device, struct block_gpt_map *map);
bool block_read(struct block_device *device, uint64_t offset, void *buffer, uint64_t length);
bool block_write(struct block_device *device, uint64_t offset, const void *buffer, uint64_t length);
bool block_flush_all(void);
uint64_t block_device_size(const struct block_device *device);
const uint8_t *block_memory_data(struct block_device *device, uint64_t *size_out);
void block_print_status(void);

#endif
