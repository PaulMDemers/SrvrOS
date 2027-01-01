#include <srvros/path_limits.h>
#include <srvros/console.h>
#include <srvros/block.h>
#include <srvros/exfat.h>
#include <srvros/fs_driver.h>
#include "guard.h"
#include <srvros/sync_timing.h>
#include <srvros/exfat_stream.h>
#include <srvros/mount_snapshot.h>
#include <srvros/syscall_numbers.h>
#include <srvros/heap.h>
#include <srvros/vfs.h>
#include <srvros/vfs_namespace.h>
#include <srvros/scheduler.h>
#include <srvros/process.h>
#include <srvros/timer.h>

#include <stddef.h>
#include <stdint.h>

#define EXFAT_MAX_VOLUMES SRV_MOUNT_VOLUME_MAX
/* Files and directories draw from the same VFS budget. The blocks below
 * are allocated on demand. Neither type has a separate per-volume quota. */
#define EXFAT_MAX_PATH SRV_PATH_MAX
#define EXFAT_MAX_FILE_ENTRIES 19
/* Every mounted node can require a path, eight full-width decimal fields,
 * separators and a newline. Keep serialization capacity tied to node limits. */
#define EXFAT_METADATA_MAX_BYTES ((VFS_MAX_NODES) * (EXFAT_MAX_PATH + 8 * 21 + 1) + 16)
#define EXFAT_ENTRY_SIZE 32
#define EXFAT_ENTRY_END 0x00
#define EXFAT_ENTRY_BITMAP 0x81
#define EXFAT_ENTRY_UPCASE 0x82
#define EXFAT_ENTRY_FILE 0x85
#define EXFAT_ENTRY_STREAM 0xc0
#define EXFAT_ENTRY_NAME 0xc1
#define EXFAT_ATTR_DIRECTORY 0x0010
#define EXFAT_FAT_CHAIN_END 0xfffffff8u

/* Standalone media fixtures provide their existing SYS_SYNC role model. The
 * kernel and real BOT fixture use the generic already-owned USB window. */
#if defined(SRVROS_SYNC_CONTENT_DISABLED_HOST_TEST) || (defined(SRVROS_EXFAT_HOST_TEST) && (!defined(SRVROS_USB_STORAGE_HOST_TEST) || defined(SRVROS_EXFAT_LEGACY_ROLE_MODEL)))
#define exfat_content_role_begin sync_timing_content_role_begin
#define exfat_content_role_end sync_timing_content_role_end
#else
#define exfat_content_role_begin usb_storage_content_role_begin
#define exfat_content_role_end usb_storage_content_role_end
#endif

struct exfat_boot_sector {
    uint8_t jump_boot[3];
    char filesystem_name[8];
    uint8_t must_be_zero[53];
    uint64_t partition_offset;
    uint64_t volume_length;
    uint32_t fat_offset;
    uint32_t fat_length;
    uint32_t cluster_heap_offset;
    uint32_t cluster_count;
    uint32_t root_directory_cluster;
    uint32_t volume_serial_number;
    uint16_t filesystem_revision;
    uint16_t volume_flags;
    uint8_t bytes_per_sector_shift;
    uint8_t sectors_per_cluster_shift;
    uint8_t number_of_fats;
    uint8_t drive_select;
    uint8_t percent_in_use;
    uint8_t reserved[7];
    uint8_t boot_code[390];
    uint16_t boot_signature;
} __attribute__((packed));

struct exfat_file_entry {
    uint8_t entry_type;
    uint8_t secondary_count;
    uint16_t set_checksum;
    uint16_t file_attributes;
    uint8_t reserved[26];
} __attribute__((packed));

struct exfat_stream_entry {
    uint8_t entry_type;
    uint8_t flags;
    uint8_t reserved0;
    uint8_t name_length;
    uint16_t name_hash;
    uint16_t reserved1;
    uint64_t valid_data_length;
    uint32_t reserved2;
    uint32_t first_cluster;
    uint64_t data_length;
} __attribute__((packed));

struct exfat_name_entry {
    uint8_t entry_type;
    uint8_t flags;
    uint16_t name[15];
} __attribute__((packed));

/* Bounded observation only. No paths, delayed I/O or dynamic allocation. */
struct exfat_cost_phase { uint64_t reads,read_bytes,read_us,writes,write_bytes,write_us,flushes,flush_us; };
struct exfat_cost { uint64_t start,end;const char *operation;bool active,ok;struct exfat_cost_phase phase[EXFAT_IO_PHASE_COUNT]; };
#define EXFAT_COST_ROWS 4
static struct exfat_cost slow_costs[EXFAT_COST_ROWS];
struct sidecar_equality_stats { uint64_t checks,equal,changed,refused,retained_bytes,flush_failed,active,invalid; };
static struct sidecar_equality_stats sidecar_stats;
/* First differing serialized field, not a semantic cause or a cached proof. */
struct sidecar_difference_stats { uint64_t shape,field[10],last_offset; };
static struct sidecar_difference_stats sidecar_differences;
static bool metadata_audit_armed;
static uint64_t metadata_audit_seen,metadata_audit_generation;
static char metadata_audit_subject[EXFAT_MAX_PATH],metadata_audit_marker[EXFAT_MAX_PATH];
static struct exfat_metadata_audit metadata_audit_result;
struct contiguous_append_stats { uint64_t local_complete,links_avoided,prefix_bytes,invalid; };
static struct contiguous_append_stats contiguous_appends;
static uint64_t cost_clock(void) {
#ifdef SRVROS_EXFAT_HOST_TEST
#ifdef SRVROS_EXFAT_COST_TEST
    return timer_monotonic_us();
#else
    return 0; /* Ordinary host fixtures do not emulate a kernel clock. */
#endif
#else
    return timer_monotonic_us();
#endif
}
static uint64_t cost_elapsed(uint64_t start) {
    uint64_t end=cost_clock();
    if(!start || end<start)sync_timing_content_fault();
    return start && end>=start?end-start:0;
}
static void cost_begin(struct exfat_cost *c,const char *operation) {
    *c=(struct exfat_cost){.start=cost_clock(),.operation=operation,.active=true};
}
static void cost_end(struct exfat_cost *c,bool ok) {
    c->end=cost_clock();c->ok=ok;c->active=false;
    if(!c->start || c->end<c->start || c->end-c->start<100000)return;
    unsigned at=0;
    for(unsigned i=1;i<EXFAT_COST_ROWS;i++)
        if(slow_costs[i].end-slow_costs[i].start<slow_costs[at].end-slow_costs[at].start)at=i;
    if(c->end-c->start>slow_costs[at].end-slow_costs[at].start)slow_costs[at]=*c;
}

struct exfat_volume {
    struct exfat_cost cost;
    enum exfat_io_phase io_phase;
    const uint8_t *image;
    struct block_device *device;
    uint64_t image_size;
    uint64_t sector_size;
    uint64_t sectors_per_cluster;
    uint64_t cluster_size;
    uint64_t fat_offset_bytes;
    uint64_t cluster_heap_offset_bytes;
    uint32_t allocation_bitmap_cluster;
    uint64_t allocation_bitmap_size;
    uint32_t upcase_table_cluster;
    uint64_t upcase_table_size;
    uint32_t upcase_table_checksum;
    bool bitmap_seen, upcase_seen;
    uint32_t cluster_count;
    uint32_t root_directory_cluster;
    uint16_t flags;
    bool write_blocked;
    bool mutation_written;
    bool undo_enabled, undo_failed, undo_pending;
    uint32_t undo_version;
    uint32_t serial;
    struct undo_stage *undo;
    unsigned mutation_depth;
    /* Two independently leased buffers cover a directory scan plus an
     * allocation map, or a fragmented cluster list plus its map. */
    uint8_t *work;
    uint64_t work_bytes;
    bool work_busy[2];
};

struct exfat_file {
    struct exfat_volume *volume;
    uint32_t first_cluster;
    uint64_t size;
    uint64_t valid_size;
    uint64_t allocated_clusters;
    uint64_t file_entry_offset;
    uint64_t stream_entry_offset;
    uint8_t secondary_count;
    bool no_fat_chain;
};

struct exfat_directory {
    char path[EXFAT_MAX_PATH];
    uint32_t first_cluster;
    uint64_t data_length;
    uint64_t allocated_clusters;
    uint64_t file_entry_offset;
    uint8_t secondary_count;
    bool no_fat_chain;
};

#define EXFAT_NODE_BLOCK 64
struct exfat_file_slot { struct exfat_file file; char path[EXFAT_MAX_PATH]; };
struct exfat_mount {
    struct vfs_inode_space vfs_inodes;
    bool used;
    bool ready;
    bool credential_mount;
    bool boot_image,portable;
    uint64_t block_claim;
    struct exfat_volume volume;
    struct exfat_file_slot *file_blocks[VFS_MAX_NODES/EXFAT_NODE_BLOCK];
    struct exfat_directory *dir_blocks[VFS_MAX_NODES/EXFAT_NODE_BLOCK];
    uint64_t file_capacity, dir_capacity;
    uint64_t first_free_file, first_free_dir;
    char *metadata_buffer;
    uint64_t metadata_capacity;
    const struct vfs_node **metadata_nodes;
    uint64_t metadata_node_capacity;
    char mountpoint[EXFAT_MAX_PATH];
    uint64_t file_count;
    uint64_t dir_count;
};

static struct exfat_mount mounts[EXFAT_MAX_VOLUMES];
/* Only while a stream operation owns filesystem admission. */
static unsigned stream_mutation_depth;
enum exfat_io_phase exfat_io_phase(const struct block_device *device) {
    if (device) for (unsigned i=0;i<EXFAT_MAX_VOLUMES;i++)
        if (mounts[i].used && mounts[i].volume.device==device)
            return mounts[i].volume.io_phase;
    return EXFAT_IO_METADATA;
}

/* Reject same-owner callback teardown, including across block transfers. */
static uint64_t fs_operations;
static bool fs_enter(struct fs_scope *scope) {
    if(!fs_scope_enter(scope)) return false;
    if(fs_operations==UINT64_MAX) { fs_scope_leave(scope); return false; }
    fs_operations++;
    return true;
}
static void fs_leave(struct fs_scope *scope) {
    fs_operations--;
    fs_scope_leave(scope);
}

static bool metadata_syncing;
static bool sync_prefix_proof,sync_sidecar_proof;
static unsigned sync_io_role(const struct exfat_volume *v) {
    if(sync_sidecar_proof)return 5;
    if(sync_prefix_proof)return 3;
    if(v->io_phase==EXFAT_IO_ALLOCATE || v->io_phase==EXFAT_IO_FREE)return 1;
    if(metadata_syncing)return 4;
    return v->io_phase==EXFAT_IO_DATA?2:0;
}
/* Per-mount blocks never move: VFS paths/private_data can outlive a growth.
 * Allocated blocks and metadata scratch are reclaimed together at unmount. */
static struct exfat_file *file_slot(const struct exfat_mount *m,uint64_t i) {
    return &m->file_blocks[i/EXFAT_NODE_BLOCK][i%EXFAT_NODE_BLOCK].file;
}
static char *path_slot(const struct exfat_mount *m,uint64_t i) {
    return m->file_blocks[i/EXFAT_NODE_BLOCK][i%EXFAT_NODE_BLOCK].path;
}
static struct exfat_directory *dir_slot(const struct exfat_mount *m,uint64_t i) {
    return &m->dir_blocks[i/EXFAT_NODE_BLOCK][i%EXFAT_NODE_BLOCK];
}
/* Only the writable live image has retained scratch. Larger or nested
 * requests keep their own allocation and never alias a borrowed buffer. */
static void *work_get(struct exfat_volume *v, uint64_t bytes, bool clear) {
    uint8_t *p = NULL;
    if (v->work && bytes <= v->work_bytes) {
        for (unsigned i = 0; i < 2; ++i) {
            if (v->work_busy[i]) continue;
            v->work_busy[i] = true;
            p = v->work + i * v->work_bytes;
            break;
        }
    }
    if (!p) p = kmalloc(bytes);
    if (clear && p) for (uint64_t n = 0; n < bytes; ++n) p[n] = 0;
    return p;
}

static void work_put(struct exfat_volume *v, void *p) {
    if (v->work) {
        for (unsigned i = 0; i < 2; ++i) {
            if (p != v->work + i * v->work_bytes) continue;
            v->work_busy[i] = false;
            return;
        }
    }
    kfree(p);
}

static bool prepare_growth(struct exfat_volume *v, uint64_t offset, uint64_t length) {
    return !v->device || !v->device->prepare_growth ||
        v->device->prepare_growth(v->device, offset, length);
}

static bool reserve_tables(struct exfat_mount *m,uint64_t files,uint64_t dirs) {
    if(files>VFS_MAX_NODES || dirs>VFS_MAX_NODES) return false;
    while(m->file_capacity<files) {
        struct exfat_file_slot *block=kcalloc(EXFAT_NODE_BLOCK,sizeof(*block));
        if(!block) return false;
        m->file_blocks[m->file_capacity/EXFAT_NODE_BLOCK]=block;
        m->file_capacity+=EXFAT_NODE_BLOCK;
    }
    while(m->dir_capacity<dirs) {
        struct exfat_directory *block=kcalloc(EXFAT_NODE_BLOCK,sizeof(*block));
        if(!block) return false;
        m->dir_blocks[m->dir_capacity/EXFAT_NODE_BLOCK]=block;
        m->dir_capacity+=EXFAT_NODE_BLOCK;
    }
    return true;
}
static uint64_t used_files(const struct exfat_mount *m) {
    uint64_t n=0;for(uint64_t i=0;i<m->file_count;i++) n+=path_slot(m,i)[0]!=0;
    return n;
}
static uint64_t used_dirs(const struct exfat_mount *m) {
    uint64_t n=0;for(uint64_t i=0;i<m->dir_count;i++) n+=dir_slot(m,i)->path[0]!=0;
    return n;
}
static bool reserve_metadata(struct exfat_mount *m,uint64_t nodes) {
    if(nodes>VFS_MAX_NODES)return false;
    /* Reserve before the outer dirty marker; serialization never allocates or
     * reorders live VFS slots. Retained pointers are refilled under FS ownership. */
    if(nodes>m->metadata_node_capacity) {
        uint64_t capacity=(nodes+EXFAT_NODE_BLOCK-1)/EXFAT_NODE_BLOCK*EXFAT_NODE_BLOCK;
        const struct vfs_node **ordered=kmalloc(capacity*sizeof(*ordered));
        if(!ordered)return false;
        kfree(m->metadata_nodes);m->metadata_nodes=ordered;m->metadata_node_capacity=capacity;
    }
    uint64_t needed=nodes*(EXFAT_MAX_PATH+8*21+1)+16;
    if(needed>EXFAT_METADATA_MAX_BYTES) return false;
    if(needed<=m->metadata_capacity) return true;
    uint64_t capacity=m->metadata_capacity?m->metadata_capacity:4096;
    while(capacity<needed) {
        capacity*=2;
        if(capacity>EXFAT_METADATA_MAX_BYTES) capacity=EXFAT_METADATA_MAX_BYTES;
    }
    char *buffer=kmalloc(capacity);if(!buffer) return false;
    kfree(m->metadata_buffer);m->metadata_buffer=buffer;m->metadata_capacity=capacity;
    return true;
}

static uint16_t entry_set_checksum(const uint8_t *entries, uint64_t entry_count);
static bool streq(const char *a, const char *b);
static bool allocate_contiguous_clusters(struct exfat_volume *volume, uint64_t count, uint32_t *first_cluster);
static bool allocate_clusters(struct exfat_volume *volume, uint64_t count, uint32_t *first_cluster, bool *no_fat_chain);
static bool free_file_clusters(struct exfat_file *file);

static void copy_cstr(char *dst, uint64_t capacity, const char *src) {
    uint64_t i = 0;
    if (dst == NULL || capacity == 0) {
        return;
    }
    while (src != NULL && src[i] != '\0' && i + 1 < capacity) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static bool streqn(const char *a, const char *b, uint64_t length) {
    for (uint64_t i = 0; i < length; i++) {
        if (a[i] != b[i]) {
            return false;
        }
    }
    return true;
}

static uint16_t read_u16(const void *data) {
    const uint8_t *bytes = data;
    return (uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8);
}

static uint32_t read_u32(const void *data) {
    const uint8_t *bytes = data;
    return (uint32_t)bytes[0] |
        ((uint32_t)bytes[1] << 8) |
        ((uint32_t)bytes[2] << 16) |
        ((uint32_t)bytes[3] << 24);
}

static uint64_t read_u64(const void *data) {
    const uint8_t *bytes = data;
    return (uint64_t)bytes[0] |
        ((uint64_t)bytes[1] << 8) |
        ((uint64_t)bytes[2] << 16) |
        ((uint64_t)bytes[3] << 24) |
        ((uint64_t)bytes[4] << 32) |
        ((uint64_t)bytes[5] << 40) |
        ((uint64_t)bytes[6] << 48) |
        ((uint64_t)bytes[7] << 56);
}

static void write_u16(void *data, uint16_t value) {
    uint8_t *bytes = data;
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
}

static void write_u32(void *data, uint32_t value) {
    uint8_t *bytes = data;
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
    bytes[2] = (uint8_t)(value >> 16);
    bytes[3] = (uint8_t)(value >> 24);
}

static void write_u64(void *data, uint64_t value) {
    uint8_t *bytes = data;
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
    bytes[2] = (uint8_t)(value >> 16);
    bytes[3] = (uint8_t)(value >> 24);
    bytes[4] = (uint8_t)(value >> 32);
    bytes[5] = (uint8_t)(value >> 40);
    bytes[6] = (uint8_t)(value >> 48);
    bytes[7] = (uint8_t)(value >> 56);
}

static void copy_memory(void *dst, const void *src, uint64_t length) {
    uint8_t *out = dst;
    const uint8_t *in = src;
    for (uint64_t i = 0; i < length; i++) {
        out[i] = in[i];
    }
}

/* Only the serialized outer mutation owns these read-through copies. No
 * delayed writes: overlap invalidation precedes even a failed media write.
 * Exact/contained reads avoid repeated directory/bitmap transfers; requests
 * larger than a target cluster bypass the bounded cache. */
#define EXFAT_READ_CACHE_ROWS 4
#define EXFAT_READ_CACHE_BYTES (128u*1024u)
static struct {
    const struct exfat_volume *volume;
    unsigned next;
    bool reclaim_busy; /* Last row is scratch until cluster release returns. */
    uint64_t epoch;
    struct {uint64_t offset,length;uint8_t bytes[EXFAT_READ_CACHE_BYTES];} rows[EXFAT_READ_CACHE_ROWS];
} mutation_reads;
static void mutation_reads_advance(void) {
    if(mutation_reads.epoch!=UINT64_MAX)mutation_reads.epoch++;
    if(mutation_reads.epoch==UINT64_MAX)mutation_reads.volume=NULL; /* Never ABA. */
}
static void mutation_reads_reset(const struct exfat_volume *volume) {
    mutation_reads_advance();
    mutation_reads.volume=mutation_reads.epoch==UINT64_MAX?NULL:volume;mutation_reads.next=0;
    for(unsigned i=0;i<EXFAT_READ_CACHE_ROWS;i++)mutation_reads.rows[i].length=0;
}
static void mutation_reads_invalidate(const struct exfat_volume *volume,uint64_t offset,uint64_t length) {
    if(mutation_reads.volume!=volume || !length)return;
    mutation_reads_advance();
    for(unsigned i=0;i<EXFAT_READ_CACHE_ROWS;i++) {
        uint64_t base=mutation_reads.rows[i].offset,size=mutation_reads.rows[i].length;
        /* Subtraction comparisons do not overflow on an invalid write range. */
        if(size && (offset>=base?offset-base<size:base-offset<length))mutation_reads.rows[i].length=0;
    }
}
/* The OEM marker reserves space directly after both boot regions.
 * Version 1 uses the original zero extension. Version 2 keeps the marker
 * so older writers recognize the unsupported geometry and refuse writes.
 * Entries always describe 512 bytes, even on a larger logical sector. */
#define UNDO_SECTOR 512u
#define UNDO_BATCH 64u
#define UNDO_MAX 4096u
struct undo_entry {
    uint8_t offset[8], before[UNDO_SECTOR], after[UNDO_SECTOR];
};
struct undo_stage {
    uint32_t count;
    bool restoring;
    struct undo_entry *batch[UNDO_MAX/UNDO_BATCH];
    uint8_t restored[UNDO_MAX/8];
    uint8_t block[];
};

/* Reserve one device block for coalescing before dirty publication.
 * The original 512-byte path writes straight from the staged records. */
static struct undo_stage *undo_create(const struct exfat_volume *v) {
    uint64_t size=v->device->block_size;
    if(size<UNDO_SECTOR || size>4096 || size%UNDO_SECTOR)return NULL;
    return kcalloc(1,sizeof(struct undo_stage)+(size==UNDO_SECTOR?0:size));
}
_Static_assert(sizeof(struct undo_entry)==1032 &&
    UNDO_SECTOR+UNDO_MAX*sizeof(struct undo_entry)<=8u*1024*1024,"undo layout");

static uint64_t undo_start(const struct exfat_volume *v) { return 24*v->sector_size; }
static unsigned undo_limit(const struct exfat_volume *v) { return v->undo_version==2?UNDO_MAX:512; }

static struct undo_entry *undo_at(const struct undo_stage *stage,unsigned i) {
    return &stage->batch[i/UNDO_BATCH][i%UNDO_BATCH];
}

static void undo_release(struct exfat_volume *v) {
    if(!v->undo)return;
    for(unsigned i=0;i<UNDO_MAX/UNDO_BATCH && v->undo->batch[i];i++)
        kfree(v->undo->batch[i]);
    kfree(v->undo);
    v->undo=NULL;
}

static bool undo_reserve(struct undo_stage *stage,unsigned index) {
    struct undo_entry **batch=&stage->batch[index/UNDO_BATCH];
    if(!*batch)*batch=kmalloc(UNDO_BATCH*sizeof(struct undo_entry));
    return *batch!=NULL;
}

static bool undo_write(struct exfat_volume *v,uint64_t offset,const uint8_t *data,uint64_t length) {
    struct undo_stage *stage=v->undo;
    if(!stage || stage->restoring || offset<v->fat_offset_bytes)return false;
    while(length) {
        unsigned within=offset%UNDO_SECTOR;
        uint64_t base=offset-within, n=UNDO_SECTOR-within;
        if(n>length)n=length;
        unsigned i=0;
        while(i<stage->count && read_u64(undo_at(stage,i)->offset)!=base)i++;
        if(i==undo_limit(v) || !undo_reserve(stage,i))return false;
        struct undo_entry *entry=undo_at(stage,i);
        if(i==stage->count) {
            if(!block_read(v->device,base,entry->before,UNDO_SECTOR))return false;
            write_u64(entry->offset,base);
            copy_memory(entry->after,entry->before,UNDO_SECTOR);
            stage->count++;
        }
        copy_memory(entry->after+within,data,n);
        offset+=n;data+=n;length-=n;
    }
    return true;
}

static void undo_overlay(const struct undo_stage *stage,uint64_t offset,uint8_t *data,uint64_t length) {
    for(unsigned i=0;i<stage->count;i++) {
        const struct undo_entry *entry=undo_at(stage,i);
        uint64_t base=read_u64(entry->offset);
        uint64_t start=base>offset?base:offset;
        uint64_t end=base+UNDO_SECTOR<offset+length?base+UNDO_SECTOR:offset+length;
        const uint8_t *contents=stage->restoring?entry->before:entry->after;
        if(end>start)copy_memory(data+(start-offset),contents+(start-base),end-start);
    }
}

/* Uncached media bytes, with the same bounds and cost accounting as a read
 * cache miss. Equality proofs never substitute a RAM cache hit for media. */
static bool volume_read_device(const struct exfat_volume *volume,uint64_t offset,void *buffer,uint64_t length) {
    if(!volume || !buffer || volume->image || offset>volume->image_size ||
       length>volume->image_size-offset)return false;
    uint64_t start=cost_clock();
    unsigned token=exfat_content_role_begin(volume->cost.active?sync_io_role(volume):USB_STORAGE_CONTENT_ROLES-1);
    bool ok=block_read(volume->device,offset,buffer,length);
    if(ok && volume->undo)undo_overlay(volume->undo,offset,buffer,length);
    exfat_content_role_end(token);
    if(volume->cost.active) {
        struct exfat_cost_phase *p=&((struct exfat_volume *)volume)->cost.phase[volume->io_phase];
        uint64_t us=cost_elapsed(start);p->reads++;p->read_bytes+=length;p->read_us+=us;
        sync_timing_content_io(sync_io_role(volume),0,length,us,ok);
    }
    return ok;
}
static bool volume_read(const struct exfat_volume *volume, uint64_t offset, void *buffer, uint64_t length) {
    if (volume == NULL || buffer == NULL || offset > volume->image_size || length > volume->image_size - offset) {
        return false;
    }

    if (volume->image != NULL) {
        copy_memory(buffer, volume->image + offset, length);
        return true;
    }

    if (volume->undo_failed) return false;
    bool prefix=sync_prefix_proof;
#if defined(SRVROS_EXFAT_HOST_TEST) && defined(SRVROS_EXFAT_PREFIX_CACHE_ON)
    prefix=false; /* Original payload-cache pollution for host comparison. */
#endif
    /* Prefix proofs still read every byte, directly through the block layer.
     * They have no reuse here and must not evict owned directory/FAT copies. */
    bool cached=!prefix && mutation_reads.volume==volume && volume->mutation_depth &&
        length && length<=EXFAT_READ_CACHE_BYTES && !volume->write_blocked;
#if defined(SRVROS_EXFAT_HOST_TEST) && defined(SRVROS_EXFAT_READ_CACHE_OFF)
    cached=false; /* Disposable comparative host driver only. */
#endif
    if(cached)for(unsigned i=0;i<EXFAT_READ_CACHE_ROWS;i++) {
        uint64_t base=mutation_reads.rows[i].offset,size=mutation_reads.rows[i].length;
        if(offset>=base && offset-base<=size && length<=size-(offset-base)) {
            copy_memory(buffer,mutation_reads.rows[i].bytes+(offset-base),length);return true;
        }
    }
    uint64_t epoch=mutation_reads.epoch;
    bool ok=volume_read_device(volume,offset,buffer,length);
    if(ok && cached && mutation_reads.volume==volume && epoch==mutation_reads.epoch) {
        mutation_reads_advance();
        unsigned i=mutation_reads.next++%EXFAT_READ_CACHE_ROWS;
        if (mutation_reads.reclaim_busy && i == EXFAT_READ_CACHE_ROWS - 1) return ok;
        mutation_reads.rows[i].offset=offset;mutation_reads.rows[i].length=length;
        copy_memory(mutation_reads.rows[i].bytes,buffer,length);
    }
    return ok;
}

static bool volume_write(struct exfat_volume *volume, uint64_t offset, const void *buffer, uint64_t length) {
    if (volume == NULL || buffer == NULL || offset > volume->image_size || length > volume->image_size - offset) {
        return false;
    }
    if (volume->image != NULL || volume->write_blocked) return false;
    uint64_t saved[EXFAT_READ_CACHE_ROWS];
    bool cached=mutation_reads.volume==volume && volume->mutation_depth;
    for(unsigned i=0;i<EXFAT_READ_CACHE_ROWS;i++)saved[i]=cached?mutation_reads.rows[i].length:0;
    mutation_reads_invalidate(volume,offset,length);
    uint64_t epoch=mutation_reads.epoch;
    volume->mutation_written = true;
    uint64_t start=cost_clock();
    unsigned token=exfat_content_role_begin(volume->cost.active?sync_io_role(volume):USB_STORAGE_CONTENT_ROLES-1);
    bool ok = volume->undo_enabled ? undo_write(volume,offset,buffer,length) :
        block_write(volume->device, offset, buffer, length);
    exfat_content_role_end(token);
    if(volume->cost.active) {
        struct exfat_cost_phase *p=&volume->cost.phase[volume->io_phase];
        uint64_t us=cost_elapsed(start);p->writes++;p->write_bytes+=length;p->write_us+=us;
        sync_timing_content_io(sync_io_role(volume),1,length,us,ok);
    }
    /* Restore only after complete success and no intervening cache/transaction
     * activity. A failed/partial or reentrant transfer leaves overlap invalid.
     * Successful partial directory writes patch the owned full-cluster copy. */
    if(ok && cached && mutation_reads.volume==volume && epoch!=UINT64_MAX && epoch==mutation_reads.epoch) {
        for(unsigned i=0;i<EXFAT_READ_CACHE_ROWS;i++)if(saved[i]) {
            uint64_t base=mutation_reads.rows[i].offset;
            uint64_t first=offset>base?offset:base,last=offset+length<base+saved[i]?offset+length:base+saved[i];
            if(last>first)copy_memory(mutation_reads.rows[i].bytes+(first-base),(const uint8_t *)buffer+(first-offset),last-first);
            mutation_reads.rows[i].length=saved[i];
        }
    }
    if (!ok) volume->write_blocked = true;
    return ok;
}

static bool volume_flush(struct exfat_volume *volume) {
    /* During staging all writes are private. Only the outer commit has
     * durable ordering points on a journaled device. */
    if (volume->undo && volume->mutation_depth) return !volume->write_blocked;
    struct block_device *parent = block_parent(volume->device);
    uint64_t start=cost_clock();
    unsigned token=exfat_content_role_begin(volume->cost.active?sync_io_role(volume):USB_STORAGE_CONTENT_ROLES-1);
    bool ok = parent && parent->flush && parent->flush(parent);
    exfat_content_role_end(token);
    if(volume->cost.active) {
        struct exfat_cost_phase *p=&volume->cost.phase[volume->io_phase];
        uint64_t us=cost_elapsed(start);p->flushes++;p->flush_us+=us;
        sync_timing_content_io(sync_io_role(volume),2,0,us,ok);
    }
    if (!ok) volume->write_blocked = true;
    return ok;
}

static bool cluster_offset(const struct exfat_volume *volume, uint32_t cluster, uint64_t *offset) {
    if (cluster < 2 || cluster >= volume->cluster_count + 2) {
        return false;
    }

    uint64_t result = volume->cluster_heap_offset_bytes +
        ((uint64_t)cluster - 2) * volume->cluster_size;
    if (result >= volume->image_size || volume->cluster_size > volume->image_size - result) {
        return false;
    }

    *offset = result;
    return true;
}

static bool next_cluster(const struct exfat_volume *volume, uint32_t cluster, uint32_t *next) {
    uint64_t offset = volume->fat_offset_bytes + (uint64_t)cluster * sizeof(uint32_t);
#if !defined(SRVROS_EXFAT_HOST_TEST) || (!defined(SRVROS_EXFAT_FAT_WINDOW_OFF) && !defined(SRVROS_EXFAT_READ_CACHE_OFF))
    /* The serialized mutation owns this small read-through window. A normal
     * read/lease or a proof outside that owner keeps its original direct read.
     * Successful/failed FAT writes use the existing patch/invalidate protocol.
     * Smaller clusters keep their FAT sector hot in the block cache; retain
     * their single-entry path rather than suppressing those useful touches. */
    if(volume->cluster_size>=EXFAT_READ_CACHE_BYTES && mutation_reads.volume==volume && volume->mutation_depth &&
       !volume->image && !volume->write_blocked && !sync_prefix_proof &&
       !(volume->fat_offset_bytes%512) && cluster>=2 &&
       (uint64_t)cluster<(uint64_t)volume->cluster_count+2) {
        uint64_t relative=(uint64_t)cluster*4,base=relative-relative%512;
        uint64_t count=((uint64_t)volume->cluster_count+2)*4-base;
        if(count>512)count=512;
        uint8_t window[512];
        if(!volume_read(volume,volume->fat_offset_bytes+base,window,count))return false;
        *next=read_u32(window+relative-base);return true;
    }
#endif
    uint8_t bytes[sizeof(uint32_t)];
    if (!volume_read(volume, offset, bytes, sizeof(bytes))) {
        return false;
    }

    *next = read_u32(bytes);
    return true;
}

static bool write_fat_entry(struct exfat_volume *volume, uint32_t cluster, uint32_t value) {
    uint8_t bytes[sizeof(uint32_t)];
    write_u32(bytes, value);
    return volume_write(volume,
        volume->fat_offset_bytes + (uint64_t)cluster * sizeof(uint32_t),
        bytes,
        sizeof(bytes));
}

/* Prepare consecutive links only while they are unpublished: newly allocated
 * extents, or the ignored FAT of an existing NoFatChain stream. Final tail
 * attachment and every publication barrier remain separate. */
static bool write_linked_fat_range(struct exfat_volume *volume,uint32_t first,uint64_t count,
    bool terminal) {
    if(!volume || first<2 || (uint64_t)first-2>=volume->cluster_count ||
       volume->fat_offset_bytes%4 || volume->fat_offset_bytes>UINT64_MAX-(uint64_t)first*4 ||
       (terminal && !count) ||
       count>volume->cluster_count-((uint64_t)first-2)-(terminal?0:1))return false;
#if defined(SRVROS_EXFAT_HOST_TEST) && defined(SRVROS_EXFAT_LINK_BATCH_OFF)
    for(uint64_t i=0;i<count;i++)
        if(!write_fat_entry(volume,first+(uint32_t)i,
            terminal && i+1==count ? 0xffffffffu : first+(uint32_t)i+1))return false;
#else
    uint8_t entries[512];
    uint64_t offset=volume->fat_offset_bytes+(uint64_t)first*4;
    while(count) {
        uint64_t n=(sizeof(entries)-offset%sizeof(entries))/4;
        if(n>count)n=count;
        for(uint64_t i=0;i<n;i++)write_u32(entries+i*4,
            terminal && i+1==count ? 0xffffffffu : first+(uint32_t)i+1);
        if(!volume_write(volume,offset,entries,n*4))return false;
        first+=(uint32_t)n;offset+=n*4;count-=n;
    }
#endif
    return true;
}
static bool link_fat_range(struct exfat_volume *volume,uint32_t first,uint64_t count) {
    return write_linked_fat_range(volume,first,count,false);
}

/* Keep the existing FAT values/ordering, but avoid one sector RMW for every
 * four-byte entry in a contiguous run. Only the requested bytes are passed to
 * block_write: its partial-sector handling preserves neighboring entries even
 * when the device has sectors larger than this bounded scratch buffer. */
static bool fill_fat_range(struct exfat_volume *volume, uint32_t first,
    uint64_t count, uint32_t value) {
    if (volume == NULL || first < 2 || first >= volume->cluster_count + 2 ||
        count > volume->cluster_count - ((uint64_t)first - 2)) return false;
    uint8_t entries[512];
    for (unsigned i = 0; i < sizeof(entries); i += 4) write_u32(entries + i, value);
    uint64_t offset = volume->fat_offset_bytes + (uint64_t)first * 4;
    uint64_t bytes = count * 4;
    while (bytes) {
        uint64_t chunk = sizeof(entries) - offset % sizeof(entries);
        if (chunk > bytes) chunk = bytes;
        if (!volume_write(volume, offset, entries, chunk)) return false;
        offset += chunk;
        bytes -= chunk;
    }
    return true;
}

static uint64_t append_mount_path(char *path, uint64_t capacity, const char *mountpoint) {
    uint64_t written = 0;
    while (mountpoint[written] != '\0' && written + 1 < capacity) {
        path[written] = mountpoint[written];
        written++;
    }
    if (written + 1 < capacity && (written == 0 || path[written - 1] != '/')) {
        path[written++] = '/';
    }
    return written;
}

static uint64_t append_parent_path(char *path, uint64_t capacity, const char *parent) {
    uint64_t written = 0;
    while (parent[written] != '\0' && written + 1 < capacity) {
        path[written] = parent[written];
        written++;
    }
    if (written + 1 < capacity && (written == 0 || path[written - 1] != '/')) {
        path[written++] = '/';
    }
    return written;
}

static void append_ascii_name(char *path, uint64_t *offset, uint64_t capacity, const uint8_t *name, uint64_t count) {
    for (uint64_t i = 0; i < count && *offset + 1 < capacity; i++) {
        uint16_t c = read_u16(name + i * 2);
        path[(*offset)++] = (c >= 32 && c < 127) ? (char)c : '?';
    }
}

static bool build_child_path(char *path,
    uint64_t capacity,
    const char *parent,
    const struct exfat_stream_entry *stream,
    const struct exfat_name_entry *names,
    uint64_t name_entry_count) {
    uint64_t parent_length=0;while(parent[parent_length]) parent_length++;
    uint64_t separator=parent_length && parent[parent_length-1]!='/'?1:0;
    if(!stream->name_length || stream->name_length>name_entry_count*15 ||
       parent_length+separator+stream->name_length>=capacity) return false;
    uint64_t path_offset = append_parent_path(path, capacity, parent);
    uint64_t remaining = stream->name_length;
    for (uint64_t i = 0; i < name_entry_count && remaining > 0; i++) {
        uint64_t count = remaining > 15 ? 15 : remaining;
        append_ascii_name(path, &path_offset, capacity, (const uint8_t *)&names[i] + 2, count);
        remaining -= count;
    }
    path[path_offset] = '\0';
    return true;
}

static bool exfat_read_all_impl(const struct vfs_node *node, const uint8_t **data, uint64_t *size) {
    const struct exfat_file *file = node->private_data;
    if (file->valid_size > file->size) return false;
    uint8_t *buffer = kmalloc(file->size == 0 ? 1 : file->size);
    uint64_t copied = 0;
    uint32_t cluster = file->first_cluster;

    if (buffer == NULL) {
        return false;
    }

    while (copied < file->valid_size) {
        uint64_t source_offset;
        if (!cluster_offset(file->volume, cluster, &source_offset)) {
            kfree(buffer);
            return false;
        }

        uint64_t chunk = file->volume->cluster_size;
        if (chunk > file->valid_size - copied) {
            chunk = file->valid_size - copied;
        }

        if (!volume_read(file->volume, source_offset, buffer + copied, chunk)) {
            kfree(buffer);
            return false;
        }
        copied += chunk;

        if (copied < file->valid_size) {
            if (file->no_fat_chain) {
                cluster++;
            } else if (!next_cluster(file->volume, cluster, &cluster) || cluster >= EXFAT_FAT_CHAIN_END) {
                kfree(buffer);
                return false;
            }
        }
    }

    /* Allocated bytes beyond ValidDataLength may contain previous disk data. */
    for (uint64_t i = copied; i < file->size; i++) buffer[i] = 0;
    *data = buffer;
    *size = file->size;
    return true;
}

static bool exfat_read_all(const struct vfs_node *node,const uint8_t **data,uint64_t *size) {
    if(!node || exfat_stream_busy(node->path,false))return false;
    struct fs_scope scope;if(!fs_enter(&scope))return false;
    bool ok=exfat_read_all_impl(node,data,size);fs_leave(&scope);return ok;
}

static void exfat_release_data(const struct vfs_node *node, const uint8_t *data) {
    (void)node;
    kfree((void *)data);
}

static uint64_t clusters_for_size(const struct exfat_volume *volume, uint64_t size) {
    if (size == 0) {
        return 0;
    }
    return size / volume->cluster_size + (size % volume->cluster_size != 0);
}

bool exfat_readonly_memory_view(const struct vfs_node *node,const uint8_t **data,uint64_t *size) {
    if(!node || !node->path || !data || !size || !node->used || node->type!=VFS_NODE_FILE ||
       node->read_all!=exfat_read_all || node->release_data!=exfat_release_data ||
       vfs_lookup(node->path)!=node)return false;
    for(unsigned m=0;m<EXFAT_MAX_VOLUMES;m++) {
        struct exfat_mount *mount=&mounts[m];
        if(!mount->used || !mount->ready || mount->volume.mutation_depth ||
           mount->file_count>mount->file_capacity || mount->file_capacity>VFS_MAX_NODES)continue;
        struct exfat_volume *v=&mount->volume;
        const uint8_t *image=v->image;uint64_t bytes=v->image_size;
        if(v->device) {
            if(v->device->write || !block_device_online(v->device))continue;
            image=block_memory_data(v->device,&bytes);
        }
        if(!image || bytes<v->image_size || !v->cluster_size)continue;
        for(uint64_t i=0;i<mount->file_count;i++) {
            struct exfat_file *file=file_slot(mount,i);
            if(node->private_data!=file)continue;
            uint64_t offset=0,clusters=clusters_for_size(v,file->size);
            const char *registered=path_slot(mount,i);uint64_t n=0;
            while(node->path[n] && node->path[n]==registered[n])n++;
            if(node->path[n]!=registered[n])return false;
            if(file->volume!=v || !path_slot(mount,i)[0] ||
               node->path==NULL ||
               !file->no_fat_chain || !file->size || file->size!=file->valid_size ||
               node->size!=file->size || file->allocated_clusters!=clusters ||
               file->first_cluster<2 || file->first_cluster-2>=v->cluster_count ||
               clusters>v->cluster_count-(file->first_cluster-2) ||
               !cluster_offset(v,file->first_cluster,&offset) ||
               offset>v->image_size || file->size>v->image_size-offset)return false;
            *data=image+offset;*size=file->size;return true;
        }
    }
    return false;
}

static bool mount_has_file_slot(const struct exfat_mount *mount) {
    if (mount == NULL) {
        return false;
    }
    if (mount->file_count < VFS_MAX_NODES) {
        return true;
    }
    for (uint64_t i = 0; i < VFS_MAX_NODES; i++) {
        if (path_slot(mount, i)[0] == '\0') {
            return true;
        }
    }
    return false;
}

static bool metadata_path_is_internal(const struct exfat_mount *mount, const char *path);

/* The sidecar omits its own subtree. Its provisional IDs would otherwise
 * survive restore and could occupy saved IDs on another volume simply
 * because the directory scan order changed. Use the boot-local allocator
 * on both import and creation, including replacement metadata files. */
static bool boot_local_inode(const struct exfat_mount *mount, const char *path) {
    return mount->boot_image || (!mount->portable && metadata_path_is_internal(mount, path));
}

static bool register_file(struct exfat_mount *mount,
    const char *parent,
    const struct exfat_file_entry *file_entry,
    const struct exfat_stream_entry *stream,
    const struct exfat_name_entry *names,
    uint64_t name_entry_count,
    uint64_t file_entry_offset,
    uint64_t stream_entry_offset) {
    if (mount == NULL ||
        (file_entry->file_attributes & EXFAT_ATTR_DIRECTORY) != 0 ||
        (stream->data_length != 0 && stream->first_cluster < 2)) {
        return false;
    }

    char child_path[EXFAT_MAX_PATH];
    if (!build_child_path(child_path, sizeof(child_path), parent, stream, names,
            name_entry_count) || vfs_ascii_name_conflicts(child_path, NULL)) return false;

    uint64_t index = mount->first_free_file;
    while (index < mount->file_count && path_slot(mount,index)[0]) index++;
    if(!reserve_tables(mount,index+1,mount->dir_count) || !vfs_reserve_nodes(1)) return false;
    copy_cstr(path_slot(mount, index), EXFAT_MAX_PATH, child_path);

    (*file_slot(mount, index)) = (struct exfat_file) {
        .volume = &mount->volume,
        .first_cluster = stream->first_cluster,
        .size = stream->data_length,
        .valid_size = stream->valid_data_length,
        .allocated_clusters = clusters_for_size(&mount->volume, stream->data_length),
        .file_entry_offset = file_entry_offset,
        .stream_entry_offset = stream_entry_offset,
        .secondary_count = file_entry->secondary_count,
        .no_fat_chain = (stream->flags & 0x02) != 0,
    };

    struct exfat_file *file = file_slot(mount, index);
    const char *path = path_slot(mount, index);
    bool registered = boot_local_inode(mount, path)
        ? vfs_register_boot_file(path, file->size, file, exfat_read_all, exfat_release_data)
        : vfs_register_file_with_release(path, file->size, file, exfat_read_all, exfat_release_data);
    if (!registered) {
        path_slot(mount,index)[0]=0;
        return false;
    }

    mount->first_free_file=index+1;
    if (index == mount->file_count) {
        mount->file_count++;
    }
    return true;
}

static bool register_directory(struct exfat_mount *mount,
    const char *path,
    uint32_t first_cluster,
    bool no_fat_chain,
    uint64_t data_length,
    uint64_t file_entry_offset,
    uint8_t secondary_count) {
    if (mount == NULL || path == NULL || path[0] == '\0') {
        return false;
    }
    if (vfs_ascii_name_conflicts(path, NULL)) return false;
    uint64_t index=mount->first_free_dir;
    while(index<mount->dir_count && dir_slot(mount,index)->path[0]) index++;
    if(index>=VFS_MAX_NODES || !reserve_tables(mount,mount->file_count,index+1) ||
       !vfs_reserve_nodes(1)) return false;
    uint64_t i = 0;
    while (path[i] != '\0' && i + 1 < sizeof(dir_slot(mount, index)->path)) {
        dir_slot(mount, index)->path[i] = path[i];
        i++;
    }
    dir_slot(mount, index)->path[i] = '\0';
    dir_slot(mount, index)->first_cluster = first_cluster;
    dir_slot(mount, index)->data_length = data_length;
    dir_slot(mount, index)->allocated_clusters = data_length == 0 ? 1 : clusters_for_size(&mount->volume, data_length);
    if (dir_slot(mount, index)->allocated_clusters == 0) {
        dir_slot(mount, index)->allocated_clusters = 1;
    }
    dir_slot(mount, index)->no_fat_chain = no_fat_chain;
    dir_slot(mount, index)->file_entry_offset = file_entry_offset;
    dir_slot(mount, index)->secondary_count = secondary_count;
    const char *registered_path = dir_slot(mount, index)->path;
    bool registered = boot_local_inode(mount, registered_path)
        ? vfs_register_boot_directory(registered_path)
        : vfs_register_directory(registered_path);
    if (!registered) {
        dir_slot(mount,index)->path[0]=0;return false;
    }
    mount->first_free_dir=index+1;
    if(index==mount->dir_count) mount->dir_count++;
    return true;
}

/* This driver can mutate only the basic stream + ASCII name entry set.
 * Refuse extensions rather than silently discard their metadata on rename. */
static const char *import_entry_error(const uint8_t *entry, uint64_t available) {
    uint64_t count = (uint64_t)entry[1] + 1;
    if (count < 3 || count > EXFAT_MAX_FILE_ENTRIES || count * EXFAT_ENTRY_SIZE > available)
        return "file entry set size";
    if (read_u16(entry + 2) != entry_set_checksum(entry, count)) return "file entry set checksum";
    const struct exfat_stream_entry *stream = (const void *)(entry + EXFAT_ENTRY_SIZE);
    uint64_t names = ((uint64_t)stream->name_length + 14) / 15;
    if (stream->entry_type != EXFAT_ENTRY_STREAM || !stream->name_length || !(stream->flags & 1))
        return "file stream header";
    if (count != 2 + names) return "unsupported file entry set layout";
    if (!stream->data_length && (stream->first_cluster || (stream->flags & 2)))
        return "empty stream allocation";
    uint16_t hash = 0;
    for (uint64_t i = 0; i < names; i++) {
        const uint8_t *name = entry + (2 + i) * EXFAT_ENTRY_SIZE;
        if (name[0] != EXFAT_ENTRY_NAME || (name[1] & 3)) return "file name entry layout";
        for (uint64_t j = 0; j < 15 && i * 15 + j < stream->name_length; j++) {
            uint16_t c = read_u16(name + 2 + j * 2);
            if (c < 0x20 || c >= 0x7f || c == '"' || c == '*' || c == '/' ||
                c == ':' || c == '<' || c == '>' || c == '?' || c == '\\' || c == '|')
                return "unsupported file name character";
            uint16_t upper = c >= 'a' && c <= 'z' ? c - ('a' - 'A') : c;
            hash = (uint16_t)(((hash >> 1) | ((hash & 1u) << 15)) + upper);
            hash = (uint16_t)((hash >> 1) | ((hash & 1u) << 15));
        }
    }
    if (read_u16(entry + 2 * EXFAT_ENTRY_SIZE + 2) == '.' &&
        (stream->name_length == 1 || (stream->name_length == 2 &&
         read_u16(entry + 2 * EXFAT_ENTRY_SIZE + 4) == '.'))) return "reserved file name";
    return hash == stream->name_hash ? NULL : "file name hash";
}

static void directory_scan_error(const char *reason, uint64_t depth, uint32_t cluster, uint64_t entry_offset) {
    console_write("exfat: directory scan failed during ");
    console_write(reason);
    console_write("\n");
    console_printf("exfat: directory depth=%u cluster=%u entry_offset=%u\n",
        depth, (uint64_t)cluster, entry_offset);
}

static bool scan_directory(const char *path,
    struct exfat_mount *mount,
    uint32_t first_cluster,
    bool no_fat_chain,
    uint64_t data_length,
    uint64_t depth) {
    struct exfat_volume *volume = &mount->volume;
    uint32_t cluster = first_cluster;
    uint64_t visited = 0;
    uint64_t scanned = 0;
    /* Brent cycle detection: bounded state, without a volume-sized bitmap. */
    uint32_t chain_anchor = first_cluster;
    uint64_t chain_power = 1, chain_distance = 0;
    bool ok = true;
    const char *failure = NULL;
    uint64_t entry_offset = 0;
    uint8_t *cluster_buffer = kmalloc(volume->cluster_size);

    if (cluster_buffer == NULL) {
        directory_scan_error("cluster buffer allocation", depth, cluster, 0);
        return false;
    }

    while (cluster >= 2 && cluster < EXFAT_FAT_CHAIN_END && visited++ < volume->cluster_count) {
        entry_offset = 0;
        uint64_t offset;
        if (!cluster_offset(volume, cluster, &offset)) {
            ok = false;
            failure = "cluster bounds check";
            goto out;
        }

        uint64_t cluster_limit = volume->cluster_size;
        if (data_length != 0 && data_length - scanned < cluster_limit) {
            cluster_limit = data_length - scanned;
        }

        if (!volume_read(volume, offset, cluster_buffer, cluster_limit)) {
            ok = false;
            failure = "directory cluster read";
            goto out;
        }

        for (; entry_offset + EXFAT_ENTRY_SIZE <= cluster_limit; entry_offset += EXFAT_ENTRY_SIZE) {
            const uint8_t *entry = cluster_buffer + entry_offset;
            if (entry[0] == EXFAT_ENTRY_END) {
                goto out;
            }

            if (entry[0] == EXFAT_ENTRY_BITMAP) {
                if (depth || volume->bitmap_seen || (entry[1] & 1)) {
                    ok = false; failure = "allocation bitmap entry"; goto out;
                }
                volume->bitmap_seen = true;
                volume->allocation_bitmap_cluster = read_u32(entry + 20);
                volume->allocation_bitmap_size = read_u64(entry + 24);
                continue;
            }

            if (entry[0] == EXFAT_ENTRY_UPCASE) {
                if (depth || volume->upcase_seen) { ok = false; failure = "up-case table entry"; goto out; }
                volume->upcase_seen = true;
                volume->upcase_table_checksum = read_u32(entry + 4);
                volume->upcase_table_cluster = read_u32(entry + 20);
                volume->upcase_table_size = read_u64(entry + 24);
                continue;
            }

            if (entry[0] != EXFAT_ENTRY_FILE) {
                /* Unknown active critical entries may own storage or alter
                 * interpretation. Only benign extensions can be skipped. */
                if ((entry[0] & 0x80) && !(entry[0] & 0x20) &&
                    (entry[0] != 0x83 || depth)) { ok = false; failure = "unsupported critical entry"; goto out; }
                continue;
            }

            const struct exfat_file_entry *file_entry = (const struct exfat_file_entry *)entry;
            failure = import_entry_error(entry, cluster_limit - entry_offset);
            if (failure) {
                ok = false;
                goto out;
            }
            const struct exfat_stream_entry *stream = (const void *)(entry + EXFAT_ENTRY_SIZE);
            const struct exfat_name_entry *names = (const void *)(entry + 2 * EXFAT_ENTRY_SIZE);
            uint64_t name_entry_count = ((uint64_t)stream->name_length + 14) / 15;

            {
                uint64_t heap_bytes = (uint64_t)volume->cluster_count * volume->cluster_size;
                bool directory = (file_entry->file_attributes & EXFAT_ATTR_DIRECTORY) != 0;
                if (stream->valid_data_length > stream->data_length ||
                    stream->data_length > heap_bytes ||
                    (directory && (!stream->data_length ||
                        stream->valid_data_length != stream->data_length ||
                        stream->data_length % volume->cluster_size)) ||
                    (stream->data_length && (stream->first_cluster < 2 ||
                        stream->first_cluster >= volume->cluster_count + 2 ||
                        ((stream->flags & 2) && clusters_for_size(volume, stream->data_length) >
                            (uint64_t)volume->cluster_count + 2 - stream->first_cluster)))) {
                    ok = false; failure = "stream geometry"; goto out;
                }
                uint64_t absolute_file_entry_offset = offset + entry_offset;
                uint64_t absolute_stream_entry_offset = (const uint8_t *)stream - cluster_buffer + offset;
                if ((file_entry->file_attributes & EXFAT_ATTR_DIRECTORY) != 0) {
                    char child_path[EXFAT_MAX_PATH];
                    if (!build_child_path(child_path, sizeof(child_path), path, stream, names, name_entry_count)) {
                        ok = false; failure = "directory path"; goto out;
                    }
                    for (uint64_t i = 0; i < mount->dir_count; ++i) {
                        if (dir_slot(mount, i)->first_cluster == stream->first_cluster) {
                            ok = false; failure = "repeated directory cluster"; goto out;
                        }
                    }
                    if (!register_directory(mount,
                        child_path,
                        stream->first_cluster,
                        (stream->flags & 0x02) != 0,
                        stream->data_length,
                        absolute_file_entry_offset,
                        file_entry->secondary_count)) { ok = false; failure = "directory registration"; goto out; }
                } else {
                    if (!register_file(mount,
                        path,
                        file_entry,
                        stream,
                        names,
                        name_entry_count,
                        absolute_file_entry_offset,
                        absolute_stream_entry_offset)) { ok = false; failure = "file registration"; goto out; }
                }
            }

            entry_offset += (uint64_t)file_entry->secondary_count * EXFAT_ENTRY_SIZE;
        }

        scanned += cluster_limit;
        if (data_length != 0 && scanned >= data_length) {
            goto out;
        }

        if (no_fat_chain) {
            cluster++;
        } else {
            if (!next_cluster(volume, cluster, &cluster)) { ok = false; failure = "directory FAT read"; goto out; }
            if (cluster >= EXFAT_FAT_CHAIN_END) {
                ok = data_length == 0; /* Otherwise the declared directory was short. */
                if (!ok) failure = "short directory chain";
                goto out;
            }
            if (cluster < 2 || cluster >= volume->cluster_count + 2 ||
                cluster == chain_anchor) { ok = false; failure = "invalid directory chain"; goto out; }
            if (++chain_distance == chain_power) {
                chain_anchor = cluster;
                chain_power *= 2;
                chain_distance = 0;
            }
        }
    }
    ok = false; /* Invalid start or exhausted traversal budget is not an EOF. */
    failure = "directory traversal bounds";

out:
    if (failure) directory_scan_error(failure, depth, cluster, entry_offset);
    kfree(cluster_buffer);
    return ok;
}

/* System streams use FAT chains even when their clusters happen to be
 * adjacent. Validate exact termination before any sidecar replay or writes. */
static bool validate_system_stream(struct exfat_volume *volume, uint32_t cluster,
    uint64_t size, bool upcase) {
    uint64_t remaining = size, mapped = 0;
    uint32_t checksum = 0;
    bool skip = false;
    if (!size || size > (uint64_t)volume->cluster_count * volume->cluster_size ||
        (upcase && ((size & 1) || size > 131072))) return false;
    while (remaining) {
        uint64_t base;
        if (!cluster_offset(volume, cluster, &base)) return false;
        uint64_t bytes = remaining < volume->cluster_size ? remaining : volume->cluster_size;
        for (uint64_t off = 0; upcase && off < bytes;) {
            uint8_t buffer[512];
            uint64_t n = bytes-off < sizeof(buffer) ? bytes-off : sizeof(buffer);
            if (!volume_read(volume, base+off, buffer, n)) return false;
            for (uint64_t i=0;i<n;i++) checksum=(checksum>>1)|(checksum<<31),checksum+=buffer[i];
            for (uint64_t i=0;i<n;i+=2) {
                uint16_t value=read_u16(buffer+i);
                if (skip) {
                    if (!value || value > 65536-mapped) return false;
                    /* Mandatory ASCII lower-case characters cannot be skipped. */
                    if (mapped < 123 && mapped+value > 97) return false;
                    mapped += value;skip=false;
                } else if (value==0xffff && mapped!=65535) {
                    skip=true;
                } else {
                    if (mapped>=65536 || (mapped<128 && value !=
                        (mapped>='a' && mapped<='z' ? mapped-32 : mapped))) return false;
                    mapped++;
                }
            }
            off += n;
        }
        remaining -= bytes;
        uint32_t next;
        if (!next_cluster(volume, cluster, &next)) return false;
        if (!remaining) return next>=EXFAT_FAT_CHAIN_END &&
            (!upcase || (!skip && mapped==65536 && checksum==volume->upcase_table_checksum));
        cluster=next;
    }
    return false;
}

static bool validate_system_streams(struct exfat_volume *volume) {
    if (!volume->bitmap_seen || !volume->upcase_seen) {
        console_write("exfat: missing allocation bitmap or up-case table entry\n");
        return false;
    }
    /* exFAT 7.1.5 reserves the bits beyond ClusterCount. Validate the
     * declared stream and use only the bits corresponding to real clusters. */
    if (volume->allocation_bitmap_size < ((uint64_t)volume->cluster_count + 7) / 8) {
        console_write("exfat: allocation bitmap is shorter than the cluster count requires\n");
        return false;
    }
    if (!validate_system_stream(volume, volume->allocation_bitmap_cluster, volume->allocation_bitmap_size, false)) {
        console_write("exfat: allocation bitmap FAT chain failed validation\n");
        return false;
    }
    if (!validate_system_stream(volume, volume->upcase_table_cluster, volume->upcase_table_size, true)) {
        console_write("exfat: up-case table contents or FAT chain failed validation\n");
        return false;
    }
    return true;
}

static bool scan_root_directory(struct exfat_mount *mount) {
    char root_path[EXFAT_MAX_PATH];
    uint64_t root_length = append_mount_path(root_path, sizeof(root_path), mount->mountpoint);
    if (root_length > 0 && root_path[root_length - 1] == '/') {
        root_path[root_length - 1] = '\0';
    } else {
        root_path[root_length] = '\0';
    }

    uint32_t root = mount->volume.root_directory_cluster;
    if (!register_directory(mount, root_path, root, false, 0, 0, 0)) {
        directory_scan_error("root registration", 0, root, 0);
        return false;
    }
    /* The mount's bounded directory table doubles as the traversal queue.
     * A package tree inside an account home can exceed eight components. */
    uint64_t depth = 0, next_level = 1;
    for (uint64_t i = 0; i < mount->dir_count; ++i) {
        if (i == next_level) {
            ++depth;
            next_level = mount->dir_count;
        }
        const struct exfat_directory *dir = dir_slot(mount, i);
        if (!scan_directory(dir->path, mount, dir->first_cluster, dir->no_fat_chain,
                            dir->data_length, depth)) return false;
    }
    return validate_system_streams(&mount->volume);
}

static void remember_mountpoint(struct exfat_mount *mount, const char *mountpoint) {
    uint64_t i = 0;
    while (mount != NULL && mountpoint != NULL && mountpoint[i] != '\0' && i + 1 < sizeof(mount->mountpoint)) {
        mount->mountpoint[i] = mountpoint[i];
        i++;
    }
    if (mount != NULL) {
        mount->mountpoint[i] = '\0';
    }
}

static bool streq(const char *a, const char *b) {
    while (*a != '\0' && *b != '\0') {
        if (*a != *b) {
            return false;
        }
        a++;
        b++;
    }
    return *a == *b;
}

static bool mount_matches(const struct exfat_mount *mount, const char *mountpoint) {
    return mount != NULL &&
        mount->used &&
        (mountpoint == NULL || mountpoint[0] == '\0' || streq(mount->mountpoint, mountpoint));
}

static bool valid_mountpoint(const char *mountpoint) {
    if (!mountpoint || mountpoint[0] != '/' || !mountpoint[1]) return false;
    uint64_t start = 1;
    for (uint64_t i = 1; i < EXFAT_MAX_PATH; i++) {
        if (mountpoint[i] && mountpoint[i] != '/') continue;
        uint64_t length = i - start;
        if (!length || (length == 1 && mountpoint[start] == '.') ||
            (length == 2 && mountpoint[start] == '.' && mountpoint[start + 1] == '.')) return false;
        if (!mountpoint[i]) return true;
        start = i + 1;
    }
    return false;
}

static bool path_in_subtree(const char *path, const char *prefix) {
    uint64_t i = 0;
    while (prefix[i]) {
        if (path[i] != prefix[i]) return false;
        i++;
    }
    return !path[i] || path[i] == '/';
}

static bool mountpoint_in_use(const char *mountpoint) {
    /* No stacking: rollback/unmount unregisters the complete subtree. */
    for (uint64_t i = 0; i < EXFAT_MAX_VOLUMES; i++) {
        if (mounts[i].used && (path_in_subtree(mountpoint, mounts[i].mountpoint) ||
                path_in_subtree(mounts[i].mountpoint, mountpoint))) return true;
    }
    for (uint64_t i = 0; i < vfs_count(); i++) {
        const struct vfs_node *node = vfs_node_at(i);
        if (node && (path_in_subtree(node->path, mountpoint) ||
                (node->type != VFS_NODE_DIRECTORY && path_in_subtree(mountpoint, node->path)))) return true;
    }
    return false;
}

static struct exfat_file *find_file(const char *path) {
    for (uint64_t mount_index = 0; mount_index < EXFAT_MAX_VOLUMES; mount_index++) {
        struct exfat_mount *mount = &mounts[mount_index];
        if (!mount->used) {
            continue;
        }
        for (uint64_t i = 0; i < mount->file_count; i++) {
            if (streq(path_slot(mount, i), path)) {
                return file_slot(mount, i);
            }
        }
    }
    return NULL;
}

static struct exfat_mount *find_mount_and_index_for_file(const char *path, uint64_t *index_out) {
    for (uint64_t mount_index = 0; mount_index < EXFAT_MAX_VOLUMES; mount_index++) {
        struct exfat_mount *mount = &mounts[mount_index];
        if (!mount->used) {
            continue;
        }
        for (uint64_t i = 0; i < mount->file_count; i++) {
            if (streq(path_slot(mount, i), path)) {
                if (index_out != NULL) {
                    *index_out = i;
                }
                return mount;
            }
        }
    }
    return NULL;
}

static bool valid_ascii_basename(const char *path) {
    if (!path) return false;
    uint64_t length=0;while(length<EXFAT_MAX_PATH && path[length]) length++;
    if(length==EXFAT_MAX_PATH) return false;
    const char *name = path;
    for (const char *p = path; *p; p++) if (*p == '/') name = p + 1;
    if (!*name || streq(name, ".") || streq(name, "..")) return false;
    for (const char *p = name; *p; p++) {
        uint8_t c = (uint8_t)*p;
        if (c < 0x20 || c >= 0x7f || c == '"' || c == '*' || c == ':' ||
            c == '<' || c == '>' || c == '?' || c == '\\' || c == '|') return false;
    }
    return true;
}
static bool ascii_case_equal(const char *a, const char *b) {
    while (*a && *b) {
        char x = *a++, y = *b++;
        if (x >= 'a' && x <= 'z') x -= 'a' - 'A';
        if (y >= 'a' && y <= 'z') y -= 'a' - 'A';
        if (x != y) return false;
    }
    return *a == *b;
}
static const char *path_basename(const char *path) {
    const char *name = path;
    for (uint64_t i = 0; path[i] != '\0'; i++) {
        if (path[i] == '/') {
            name = path + i + 1;
        }
    }
    return name[0] != '\0' ? name : NULL;
}

static bool parent_path_of(const char *path, char *parent, uint64_t capacity) {
    if (path == NULL || parent == NULL || capacity == 0 || path[0] != '/') {
        return false;
    }

    uint64_t length = 0;
    uint64_t last_slash = 0;
    while (path[length] != '\0') {
        if (path[length] == '/') {
            last_slash = length;
        }
        length++;
    }
    if (length == 0 || last_slash == 0 || last_slash + 1 >= capacity) {
        return false;
    }
    for (uint64_t i = 0; i < last_slash; i++) {
        parent[i] = path[i];
    }
    parent[last_slash] = '\0';
    return true;
}

static struct exfat_directory *find_directory_in_mount(struct exfat_mount *mount, const char *path) {
    if (mount == NULL || path == NULL) {
        return NULL;
    }
    for (uint64_t i = 0; i < mount->dir_count; i++) {
        if (streq(dir_slot(mount, i)->path, path)) {
            return dir_slot(mount, i);
        }
    }
    return NULL;
}

static struct exfat_mount *find_mount_and_index_for_directory(const char *path, uint64_t *index_out) {
    for (uint64_t mount_index = 0; mount_index < EXFAT_MAX_VOLUMES; mount_index++) {
        struct exfat_mount *mount = &mounts[mount_index];
        if (!mount->used) {
            continue;
        }
        for (uint64_t i = 0; i < mount->dir_count; i++) {
            if (dir_slot(mount, i)->path[0] != '\0' && streq(dir_slot(mount, i)->path, path)) {
                if (index_out != NULL) {
                    *index_out = i;
                }
                return mount;
            }
        }
    }
    return NULL;
}

static struct exfat_mount *find_mount_and_parent_directory(const char *path,
    struct exfat_directory **directory_out,
    const char **name_out) {
    char parent[EXFAT_MAX_PATH];
    if (!parent_path_of(path, parent, sizeof(parent))) {
        return NULL;
    }
    const char *name = path_basename(path);
    if (name == NULL) {
        return NULL;
    }
    for (uint64_t i = 0; i < EXFAT_MAX_VOLUMES; i++) {
        if (!mounts[i].used) {
            continue;
        }
        struct exfat_directory *directory = find_directory_in_mount(&mounts[i], parent);
        if (directory != NULL) {
            if (directory_out != NULL) {
                *directory_out = directory;
            }
            if (name_out != NULL) {
                *name_out = name;
            }
            return &mounts[i];
        }
    }
    return NULL;
}

static uint64_t ascii_length(const char *s) {
    uint64_t length = 0;
    while (s[length] != '\0') {
        length++;
    }
    return length;
}

static bool append_text(char *out, uint64_t capacity, uint64_t *offset, const char *text) {
    if (out == NULL || offset == NULL || text == NULL) {
        return false;
    }
    for (uint64_t i = 0; text[i] != '\0'; i++) {
        if (*offset + 1 >= capacity) {
            return false;
        }
        out[(*offset)++] = text[i];
    }
    out[*offset] = '\0';
    return true;
}

static bool append_char(char *out, uint64_t capacity, uint64_t *offset, char ch) {
    if (out == NULL || offset == NULL || *offset + 1 >= capacity) {
        return false;
    }
    out[(*offset)++] = ch;
    out[*offset] = '\0';
    return true;
}

static bool append_u64(char *out, uint64_t capacity, uint64_t *offset, uint64_t value) {
    char digits[21];
    uint64_t count = 0;
    do {
        digits[count++] = (char)('0' + (value % 10));
        value /= 10;
    } while (value != 0 && count < sizeof(digits));

    while (count > 0) {
        if (!append_char(out, capacity, offset, digits[--count])) {
            return false;
        }
    }
    return true;
}

static bool append_path_piece(char *out, uint64_t capacity, const char *piece) {
    uint64_t offset = ascii_length(out);
    return append_text(out, capacity, &offset, piece);
}

static bool path_under_mount(const struct exfat_mount *mount, const char *path) {
    if (mount == NULL || path == NULL || !mount->used) {
        return false;
    }
    uint64_t i = 0;
    while (mount->mountpoint[i] != '\0') {
        if (path[i] != mount->mountpoint[i]) {
            return false;
        }
        i++;
    }
    return path[i] == '\0' || path[i] == '/';
}

static bool metadata_directory_path(const struct exfat_mount *mount, char *out, uint64_t capacity) {
    if (mount == NULL || out == NULL || capacity == 0) {
        return false;
    }
    uint64_t offset = append_mount_path(out, capacity, mount->mountpoint);
    out[offset] = '\0';
    return append_path_piece(out, capacity, ".srvros");
}

static bool metadata_file_path(const struct exfat_mount *mount, char *out, uint64_t capacity) {
    if (!metadata_directory_path(mount, out, capacity)) {
        return false;
    }
    return append_path_piece(out, capacity, "/meta");
}

static bool metadata_temp_path(const struct exfat_mount *mount, char *out, uint64_t capacity) {
    if (!metadata_directory_path(mount, out, capacity)) {
        return false;
    }
    return append_path_piece(out, capacity, "/meta.tmp");
}

static bool metadata_path_is_internal(const struct exfat_mount *mount, const char *path) {
    char directory[EXFAT_MAX_PATH];
    if (!metadata_directory_path(mount, directory, sizeof(directory))) {
        return false;
    }
    uint64_t i = 0;
    while (directory[i] != '\0') {
        if (path[i] != directory[i]) {
            return false;
        }
        i++;
    }
    return path[i] == '\0' || path[i] == '/';
}

static struct exfat_mount *find_mount_for_path(const char *path) {
    for (uint64_t i = 0; i < EXFAT_MAX_VOLUMES; i++) {
        if (path_under_mount(&mounts[i], path)) {
            return &mounts[i];
        }
    }
    return NULL;
}

/* Recovery and removable volumes can have provisional UID/GID and mode
 * values. The isolated path trusts only the clean installed filesystem. */
static bool exfat_local_access(const char *path) {
    struct exfat_mount *mount=find_mount_for_path(path);
    if(!mount) return true;
    return mount->ready && mount->credential_mount && !mount->volume.write_blocked &&
        !metadata_path_is_internal(mount,path) && vfs_lookup("/fat/.srvros/meta");
}

static bool parse_u64_field(const uint8_t *data,
    uint64_t size,
    uint64_t *offset,
    uint64_t *value_out,
    bool final_field) {
    if (data == NULL || offset == NULL || value_out == NULL || *offset >= size) {
        return false;
    }
    uint64_t value = 0;
    uint64_t digits = 0;
    while (*offset < size && data[*offset] >= '0' && data[*offset] <= '9') {
        uint64_t digit = (uint64_t)(data[*offset] - '0');
        if (value > (UINT64_MAX - digit) / 10) return false;
        value = value * 10 + digit;
        (*offset)++;
        digits++;
    }
    if (digits == 0) {
        return false;
    }
    if (final_field) {
        while (*offset < size && data[*offset] == '\r') {
            (*offset)++;
        }
        if (*offset < size && data[*offset] == '\n') {
            (*offset)++;
        } else {
            return false; /* Every serialized record ends in a newline. */
        }
    } else {
        if (*offset >= size || data[*offset] != '\t') {
            return false;
        }
        (*offset)++;
    }
    *value_out = value;
    return true;
}

static bool serialize_metadata_record(char *out,
    uint64_t capacity,
    uint64_t *offset,
    const struct vfs_node *node) {
    if (!append_text(out, capacity, offset, node->path) ||
        !append_char(out, capacity, offset, '\t') ||
        !append_u64(out, capacity, offset, node->metadata.inode) ||
        !append_char(out, capacity, offset, '\t') ||
        !append_u64(out, capacity, offset, node->metadata.mode) ||
        !append_char(out, capacity, offset, '\t') ||
        !append_u64(out, capacity, offset, node->metadata.nlink) ||
        !append_char(out, capacity, offset, '\t') ||
        !append_u64(out, capacity, offset, node->metadata.uid) ||
        !append_char(out, capacity, offset, '\t') ||
        !append_u64(out, capacity, offset, node->metadata.gid) ||
        !append_char(out, capacity, offset, '\t') ||
        !append_u64(out, capacity, offset, node->metadata.atime) ||
        !append_char(out, capacity, offset, '\t') ||
        !append_u64(out, capacity, offset, node->metadata.mtime) ||
        !append_char(out, capacity, offset, '\t') ||
        !append_u64(out, capacity, offset, node->metadata.ctime) ||
        !append_char(out, capacity, offset, '\n')) {
        return false;
    }
    return true;
}

/* Bytewise path order makes the same namespace/metadata serialize identically
 * after depth-first import or VFS slot reuse. All eight fields remain literal.
 * In-place heap sort is bounded O(n log n), with no recursion or I/O. */
static bool metadata_path_less(const struct vfs_node *a,const struct vfs_node *b) {
    const unsigned char *x=(const void *)a->path,*y=(const void *)b->path;
    while(*x && *x==*y){x++;y++;}
    return *x<*y;
}
static void metadata_sift(const struct vfs_node **nodes,uint64_t root,uint64_t count) {
    while(root<count/2) {
        uint64_t child=root*2+1;
        if(child+1<count && metadata_path_less(nodes[child],nodes[child+1]))child++;
        if(!metadata_path_less(nodes[root],nodes[child]))return;
        const struct vfs_node *swap=nodes[root];nodes[root]=nodes[child];nodes[child]=swap;
        root=child;
    }
}
static void metadata_sort(const struct vfs_node **nodes,uint64_t count) {
    for(uint64_t i=count/2;i>0;i--)metadata_sift(nodes,i-1,count);
    for(uint64_t i=count;i>1;i--) {
        const struct vfs_node *swap=nodes[0];nodes[0]=nodes[i-1];nodes[i-1]=swap;
        metadata_sift(nodes,0,i-1);
    }
}

/* Serialize a complete mutation while allowing only the existing I/O service
 * threads to run during disk waits. Nested sidecar changes share its dirty bit. */
struct mutation_scope { struct fs_scope access; struct exfat_volume *volume; };
static bool write_volume_flags(struct exfat_volume *volume, uint16_t flags) {
    uint8_t bytes[2]; write_u16(bytes, flags);
    mutation_reads_invalidate(volume,106,sizeof(bytes));
    uint64_t start=cost_clock();
    unsigned token=exfat_content_role_begin(volume->cost.active?sync_io_role(volume):USB_STORAGE_CONTENT_ROLES-1);
    bool ok=block_write(volume->device,106,bytes,sizeof(bytes));
    exfat_content_role_end(token);
    if(volume->cost.active) {
        struct exfat_cost_phase *p=&volume->cost.phase[EXFAT_IO_METADATA];
        uint64_t us=cost_elapsed(start);p->writes++;p->write_bytes+=sizeof(bytes);p->write_us+=us;
        sync_timing_content_io(sync_io_role(volume),1,sizeof(bytes),us,ok);
    }
    if(!ok)return false;
    volume->flags = flags;
    return volume_flush(volume);
}
/* Feed the prior finalized CRC to process a log in bounded batches. */
static uint32_t undo_crc(uint32_t previous,const void *data,uint64_t size) {
    const uint8_t *bytes=data;
    uint32_t crc=~previous;
    for(uint64_t i=0;i<size;i++) {
        crc^=bytes[i];
        for(unsigned bit=0;bit<8;bit++)crc=(crc>>1)^((crc&1)?0xedb88320u:0);
    }
    return ~crc;
}

enum undo_action { UNDO_SAVE, UNDO_LOAD, UNDO_ERASE };
static bool undo_records(struct exfat_volume *v,enum undo_action action,uint32_t *crc) {
    struct undo_stage *stage=v->undo;
    uint64_t at=undo_start(v)+UNDO_SECTOR;
    uint32_t sum=0;
    for(unsigned i=0;i<stage->count;i+=UNDO_BATCH) {
        unsigned n=stage->count-i;
        if(n>UNDO_BATCH)n=UNDO_BATCH;
        unsigned bytes=n*sizeof(struct undo_entry);
        if(!undo_reserve(stage,i))return false;
        uint8_t *data=(uint8_t *)undo_at(stage,i);
        if(action==UNDO_LOAD) {
            if(!block_read(v->device,at,data,bytes))return false;
        } else {
            if(action==UNDO_ERASE)for(unsigned j=0;j<bytes;j++)data[j]=0;
            if(!block_write(v->device,at,data,bytes))return false;
        }
        if(crc)sum=undo_crc(sum,data,bytes);
        at+=bytes;
    }
    if(crc)*crc=sum;
    return true;
}

/* Any interrupted home write leaves a new prefix. Repeated partial undo
 * can consume that prefix from the left, leaving one interval of new bytes. */
static bool undo_matches(const struct undo_entry *entry,const uint8_t *home) {
    unsigned first=0,end=UNDO_SECTOR;
    while(first<end && home[first]==entry->before[first])first++;
    while(end>first && home[end-1]==entry->before[end-1])end--;
    for(unsigned i=first;i<end;i++)if(home[i]!=entry->after[i])return false;
    return true;
}

static bool undo_load(struct exfat_volume *v) {
    uint8_t buffer[UNDO_SECTOR];
    if(!block_read(v->device,undo_start(v),buffer,sizeof(buffer)) ||
       !streqn((const char *)buffer,"SRVLOG01",8) ||
       read_u32(buffer+28)!=undo_crc(0,buffer,28) ||
       read_u64(buffer+16)!=v->image_size || read_u32(buffer+24)!=v->serial)return false;
    for(unsigned i=32;i<sizeof(buffer);i++)if(buffer[i])return false;
    uint32_t count=read_u32(buffer+8),expected=read_u32(buffer+12),actual;
    if(!count || count>undo_limit(v))return false;
    v->undo=undo_create(v);
    if(!v->undo)return false;
    v->undo->count=count;
    v->undo->restoring=true;
    if(!undo_records(v,UNDO_LOAD,&actual) || actual!=expected)return false;
    for(unsigned i=0;i<count;i++) {
        const struct undo_entry *entry=undo_at(v->undo,i);
        uint64_t at=read_u64(entry->offset);
        if(at<v->fat_offset_bytes || at%UNDO_SECTOR || at>v->image_size-UNDO_SECTOR)return false;
        for(unsigned j=0;j<i;j++)if(read_u64(undo_at(v->undo,j)->offset)==at)return false;
        if(!block_read(v->device,at,buffer,sizeof(buffer)) || !undo_matches(entry,buffer))return false;
        /* The mount claim covers verification through replay. Keep these
         * records for the private view, CRC and erasure, but skip home I/O. */
        if(streqn((const char *)buffer,(const char *)entry->before,UNDO_SECTOR))
            v->undo->restored[i/8]|=1u<<(i%8);
    }
    return true;
}

/* Collapse only final, byte-identical records. A sector can be edited
 * multiple times by one outer mutation, including by nested sidecars. */
static void undo_compact(struct undo_stage *stage) {
    unsigned changed=0;
    for(unsigned i=0;i<stage->count;i++) {
        const struct undo_entry *entry=undo_at(stage,i);
        if(streqn((const char *)entry->before,(const char *)entry->after,UNDO_SECTOR))continue;
        if(changed!=i)copy_memory(undo_at(stage,changed),entry,sizeof(*entry));
        changed++;
    }
    stage->count=changed;
}

static bool undo_home_writes(struct exfat_volume *v) {
    struct undo_stage *stage=v->undo;
    uint64_t block=v->device->block_size;
    for(unsigned i=0;i<stage->count;) {
        if(stage->restored[i/8]&(1u<<(i%8))) { i++;continue; }
        const struct undo_entry *entry=undo_at(stage,i++);
        uint64_t offset=read_u64(entry->offset);
        const uint8_t *data=stage->restoring?entry->before:entry->after;
        /* Adjacent slices of one physical block otherwise trigger a full
         * read-modify-write for every 512 bytes. Preserve record order. */
        unsigned length=UNDO_SECTOR;
        while(i<stage->count && length<block-offset%block &&
              !(stage->restored[i/8]&(1u<<(i%8)))) {
            const struct undo_entry *next=undo_at(stage,i);
            if(read_u64(next->offset)!=offset+length)break;
            if(length==UNDO_SECTOR)copy_memory(stage->block,data,length);
            copy_memory(stage->block+length,stage->restoring?next->before:next->after,UNDO_SECTOR);
            length+=UNDO_SECTOR;
            i++;
        }
        if(!block_write(v->device,offset,length==UNDO_SECTOR?data:stage->block,length))return false;
    }
    return true;
}

static bool undo_commit(struct exfat_volume *v) {
    struct undo_stage *stage=v->undo;
    if(!stage->restoring)undo_compact(stage);
    if(!stage->count)return true;
    uint8_t header[UNDO_SECTOR]={0};
    /* Recovery never overwrites the log until all old sectors are durable.
     * Forward commit must persist the entire log before dirty publication. */
    if(!stage->restoring) {
        uint32_t crc;
        if(!undo_records(v,UNDO_SAVE,&crc))return false;
        copy_memory(header,"SRVLOG01",8);
        write_u32(header+8,stage->count);
        write_u32(header+12,crc);
        write_u64(header+16,v->image_size);
        write_u32(header+24,v->serial);
        write_u32(header+28,undo_crc(0,header,28));
        if(!block_write(v->device,undo_start(v),header,sizeof(header)) ||
           !volume_flush(v) || !write_volume_flags(v,2))return false;
    }
    if(!undo_home_writes(v) || !volume_flush(v) || !write_volume_flags(v,0))return false;
    /* A cleanup fault can report failure with a committed clean image. */
    for(unsigned i=0;i<sizeof(header);i++)header[i]=0;
    return block_write(v->device,undo_start(v),header,sizeof(header)) &&
           undo_records(v,UNDO_ERASE,NULL) && volume_flush(v);
}

static bool reserve_mutation(struct exfat_mount *,const char *,uint64_t,uint64_t);
enum append_result { APPEND_UNCHECKED, APPEND_FALLBACK, APPEND_OK, APPEND_FAILED };
/* Stack-local to a single write. Never reuse a prefix proof after releasing
 * the filesystem owner, or fall back to a replacement on a suffix budget. */
struct append_plan {
    const uint8_t *data;
    enum append_result result;
    uint32_t last;
};
static enum append_result prove_append(struct exfat_file *, const uint8_t *, uint64_t, uint32_t *);

struct mutation_growth {
    uint64_t payload; /* Bytes requiring whole-cluster initialization. */
    uint64_t pages;   /* Pages for range writes or a proven suffix. */
    struct append_plan *write;
    bool relocate;
};

static uint64_t pages_per_cluster(const struct exfat_volume *v) {
    uint64_t page = BLOCK_PREPARE_PAGE_BYTES;
    uint64_t alignment = v->cluster_size < page ? v->cluster_size : page;
    return (v->cluster_size + page - 1) / page + (v->cluster_heap_offset_bytes % alignment != 0);
}

/* New clusters may be fragmented, but each starts at the same page
 * offset when clusters are at least a page. Count the final partial
 * cluster by bytes and retain a whole-cluster bound on smaller media. */
static bool add_new_append_pages(struct exfat_volume *v,uint64_t length,uint64_t *pages) {
    uint64_t clusters = length / v->cluster_size, tail = length % v->cluster_size;
    if (clusters > v->cluster_count) return false;
    *pages += clusters * pages_per_cluster(v);
    if (tail) {
        uint64_t page = BLOCK_PREPARE_PAGE_BYTES;
        *pages += v->cluster_size < page ? pages_per_cluster(v) :
            (v->cluster_heap_offset_bytes % page + tail + page - 1) / page;
    }
    return true;
}

/* A whole-buffer append writes just the suffix. Its old tail has a known location. */
static bool append_pages(struct exfat_file *f, uint32_t last, uint64_t length, uint64_t *pages) {
    struct exfat_volume *v = f->volume;
    uint64_t within = f->size % v->cluster_size;
    uint64_t missing = 0;
    if (within) {
        uint64_t base, n = v->cluster_size - within;
        if (n > length) n = length;
        if (!cluster_offset(v,last,&base) ||
            !v->device->missing_pages(v->device,base+within,n,&missing)) return false;
        length -= n;
    }
    *pages = missing;
    return add_new_append_pages(v,length,pages);
}

/* Size the COW sidecar from the current namespace while the outer owner
 * excludes changes. Allow a full new/replaced record and a parent update.
 * Its scratch buffer is overwritten by the real serialization later.
 * Growth leaves room for another replacement so that deletion can still
 * make progress even if the old sidecar came from the immutable image. */
static bool begin_live_growth(struct exfat_mount *m, const char *path, uint64_t files, uint64_t dirs,
                              struct mutation_growth request) {
    struct exfat_volume *v = &m->volume;
    struct block_device *device = v->device;
    if (!device->begin_growth) return true;
    if (!device->end_growth || !device->prepare_growth || !v->cluster_size) return false;
    uint64_t per_cluster = pages_per_cluster(v);
    if (device->missing_pages && request.write && !files) {
        struct exfat_file *file = find_file(path);
        if (!file || file->volume != v) return false;
        struct append_plan *plan = request.write;
        plan->result = prove_append(file,plan->data,request.payload,&plan->last);
        if (plan->result == APPEND_FAILED) return false;
        if (plan->result == APPEND_OK) {
            if (!append_pages(file,plan->last,request.payload-file->size,&request.pages)) return false;
            request.payload = 0;
        }
    }
    uint64_t data = clusters_for_size(v, request.payload);
    if (data > v->cluster_count) return false;
    bool new_entry = files || dirs || request.relocate;
    uint64_t growth = dirs + new_entry; /* new directory contents and parent extension */
    if (!m->portable) {
        uint64_t bytes = 16;
        for (uint64_t i = 0; i < vfs_count(); ++i) {
            const struct vfs_node *node = vfs_node_at(i);
            if (!node || !path_under_mount(m, node->path) ||
                metadata_path_is_internal(m, node->path)) continue;
            if (!serialize_metadata_record(m->metadata_buffer, m->metadata_capacity,
                                           &bytes, node)) return false;
        }
        bytes += 2 * (EXFAT_MAX_PATH + 8 * 21 + 1);
        uint64_t replace = clusters_for_size(v, bytes) + 1; /* possible meta.tmp directory extension */
        growth += replace;
        if (new_entry || data || request.pages) growth += replace;
        char directory[EXFAT_MAX_PATH];
        if (!metadata_directory_path(m, directory, sizeof(directory))) return false;
        if (!vfs_lookup(directory)) growth += 2; /* .srvros and its parent */
    }
    return device->begin_growth(device, data * per_cluster + request.pages, growth * per_cluster);
}

static bool mutation_begin_result(struct exfat_mount *mount, struct mutation_scope *scope,
    const char *path,uint64_t files,uint64_t dirs,struct mutation_growth request,
    bool *retryable,const char *operation) {
    if(!fs_enter(&scope->access))return false;
    if(!mount || !mount->used)goto denied;
    struct exfat_volume *volume = &mount->volume;
    struct block_device *parent = block_parent(volume->device);
    if (volume->image || !block_device_online(volume->device) || !volume->device->write ||
        !parent || !parent->flush || volume->write_blocked) goto denied;
    if(!reserve_mutation(mount,path,files,dirs) ||
       (!volume->mutation_depth && !begin_live_growth(mount,path,files,dirs,request))) {
        /* Capacity/heap reservation has no media effects. Only an admitted,
         * clean outer operation can promise this before dirty marking. */
        if(retryable && !volume->mutation_depth && !(volume->flags & 2u)) *retryable=true;
        goto denied;
    }
    scope->volume = volume;
    if (volume->mutation_depth == 0) {
        volume->mutation_written = false;
        cost_begin(&volume->cost,operation);
        /* Main VolumeFlags are authoritative; backup flags may be stale and
         * neither flags field participates in the boot-region checksum. */
        if (volume->undo_enabled) {
            volume->undo = undo_create(volume);
            if (!volume->undo) {
                cost_end(&volume->cost,false);
                if (retryable) *retryable=true;
                goto denied;
            }
        } else if (!write_volume_flags(volume, (volume->flags | 2u) & ~8u)) {
            volume->write_blocked = true;
            cost_end(&volume->cost,false);
            if (volume->device->begin_growth) volume->device->end_growth(volume->device);
            goto denied;
        }
    }
    if(volume->mutation_depth++==0)mutation_reads_reset(volume);
    return true;
denied:
    fs_leave(&scope->access);
    return false;
}
static bool mutation_begin(struct exfat_mount *mount, struct mutation_scope *scope,
    const char *path,uint64_t files,uint64_t dirs,const char *operation) {
    return mutation_begin_result(mount,scope,path,files,dirs,(struct mutation_growth){0},NULL,operation);
}
static bool mutation_end_result(struct mutation_scope *scope, bool ok, bool *retryable) {
    struct exfat_volume *volume = scope->volume;
    if (!ok && volume->mutation_written) volume->write_blocked = true;
    if (--volume->mutation_depth == 0 && !volume->write_blocked) {
        /* Data/metadata must be durable before publishing the clean marker. */
        if (volume->undo) {
            if (ok && !undo_commit(volume)) volume->write_blocked=true;
        } else if (!volume_flush(volume) || !write_volume_flags(volume, volume->flags & ~2u)) {
            volume->write_blocked = true;
            /* Best effort only: a quarantined transport may reject this. */
            (void)write_volume_flags(volume, volume->flags | 2u);
        }
    }
    if (volume->write_blocked) ok = false;
    /* Capture the result before releasing storage ownership. A later writable
     * probe cannot describe this transaction's writes or clean-marker flush. */
    if (retryable) *retryable = !ok && !volume->mutation_depth &&
        !volume->mutation_written && !volume->write_blocked && !(volume->flags & 2u) &&
        block_device_online(volume->device);
    if (!volume->mutation_depth) {
        if (volume->undo) {
            /* A failed commit may leave in-memory nodes ahead of the disk.
             * Block data reads as well as further writes until remount. */
            volume->undo_failed=volume->write_blocked;
            undo_release(volume);
        }
        mutation_reads_reset(NULL);
        cost_end(&volume->cost,ok);
        if (volume->device->begin_growth) volume->device->end_growth(volume->device);
    }
    fs_leave(&scope->access);
    return ok;
}

static bool mutation_end(struct mutation_scope *scope, bool ok) {
    return mutation_end_result(scope, ok, NULL);
}

/* Reserve transient sidecar nodes as well as the caller's new node. Check
 * under the mutation owner before any data/directory writes: a full table is
 * an ordinary refusal, not a partially published operation and quarantine. */
static bool mutation_capacity(struct exfat_mount *mount, const char *path,
    uint64_t files, uint64_t dirs) {
    if (!mount) return false;
    if (!mount->portable && (!path || !metadata_path_is_internal(mount, path))) {
        char name[EXFAT_MAX_PATH];
        if (!metadata_directory_path(mount, name, sizeof(name))) return false;
        if (!vfs_lookup(name)) dirs++;
        if (!metadata_file_path(mount, name, sizeof(name))) return false;
        if (!vfs_lookup(name)) files++;
        if (!metadata_temp_path(mount, name, sizeof(name))) return false;
        if (!vfs_lookup(name)) files++;
    }
    bool ok = vfs_free_nodes() >= files + dirs;
    if (!ok) console_write("exfat: node capacity exhausted; mutation refused\n");
    return ok;
}

static bool reserve_mutation(struct exfat_mount *mount,const char *path,uint64_t files,uint64_t dirs) {
    if(!mutation_capacity(mount,path,files,dirs)) return false;
    if(!mount->portable && (!path || !metadata_path_is_internal(mount,path))) {
        char name[EXFAT_MAX_PATH];
        if(!metadata_directory_path(mount,name,sizeof(name))) return false;
        if(!vfs_lookup(name)) dirs++;
        if(!metadata_file_path(mount,name,sizeof(name))) return false;
        if(!vfs_lookup(name)) files++;
        if(!metadata_temp_path(mount,name,sizeof(name))) return false;
        if(!vfs_lookup(name)) files++;
    }
    uint64_t f=used_files(mount),d=used_dirs(mount);
    uint64_t fh=mount->file_count-f,dh=mount->dir_count-d;
    bool ok=reserve_tables(mount,mount->file_count+(files>fh?files-fh:0),
        mount->dir_count+(dirs>dh?dirs-dh:0)) && vfs_reserve_nodes(files+dirs) &&
        (mount->portable || metadata_syncing || reserve_metadata(mount,f+d+files+dirs));
    if(!ok) console_write("exfat: node memory unavailable; mutation refused before writes\n");
    return ok;
}

bool exfat_creation_capacity(const char *path, uint64_t files, uint64_t dirs) {
    if (!path || files > VFS_MAX_NODES || dirs > VFS_MAX_NODES) return false;
    return mutation_capacity(find_mount_for_path(path), path, files, dirs);
}

#if !defined(SRVROS_EXFAT_HOST_TEST) || !defined(SRVROS_EXFAT_SIDECAR_EQUALITY_OFF)
static void sidecar_add(uint64_t *sum,uint64_t n) {
    if(n>UINT64_MAX-*sum)sidecar_stats.invalid=1;else *sum+=n;
}
enum metadata_equality { METADATA_DIFFERENT, METADATA_EQUAL, METADATA_UNPROVED };
static void sidecar_byte_difference(const uint8_t *expected,uint64_t at) {
    if(!sidecar_stats.active)return;
    uint64_t start=at,field=0;
    while(start && expected[start-1]!='\n')start--;
    if(!start)field=9; /* Header/format, never omit it from equality. */
    else for(uint64_t i=start;i<at;i++)if(expected[i]=='\t')field++;
    if(field>9)field=9;
    sidecar_add(&sidecar_differences.field[field],1);sidecar_differences.last_offset=at;
}
#include "sidecar_audit.inc"
static enum metadata_equality metadata_equal_media(const struct exfat_file *file,const uint8_t *expected,uint64_t size) {
    if(metadata_audit_armed) {
        if(metadata_audit_seen++)return METADATA_UNPROVED;
        return metadata_full_equal_media(file,expected,size);
    }
    if(!file || !file->volume || !file->volume->cluster_size || !expected || size>EXFAT_METADATA_MAX_BYTES)return METADATA_UNPROVED;
    if(file->size!=size || file->valid_size!=size || !size ||
       file->allocated_clusters!=clusters_for_size(file->volume,size)) {
        if(sidecar_stats.active)sidecar_add(&sidecar_differences.shape,1);
        return METADATA_DIFFERENT;
    }
    uint8_t *buffer=work_get(file->volume, 16384, false);if(!buffer)return METADATA_UNPROVED;
    uint64_t copied=0;uint32_t cluster=file->first_cluster;
    while(copied<size) {
        uint64_t offset;if(!cluster_offset(file->volume,cluster,&offset))goto unproved;
        uint64_t bytes=size-copied;if(bytes>file->volume->cluster_size)bytes=file->volume->cluster_size;
        for(uint64_t n=0;n<bytes;) {
            uint64_t count=bytes-n;if(count>16384)count=16384;
            if(!volume_read_device(file->volume,offset+n,buffer,count))goto unproved;
            for(uint64_t j=0;j<count;j++)if(buffer[j]!=expected[copied+n+j]){
                sidecar_byte_difference(expected,copied+n+j);
                work_put(file->volume, buffer);return METADATA_DIFFERENT;
            }
            n+=count;
        }
        copied+=bytes;
        if(file->no_fat_chain){if(copied<size)cluster++;}
        else {
            uint8_t link[4];
            if(!volume_read_device(file->volume,file->volume->fat_offset_bytes+(uint64_t)cluster*4,link,sizeof(link)))goto unproved;
            cluster=read_u32(link);
            if(copied<size ? cluster>=EXFAT_FAT_CHAIN_END : cluster<EXFAT_FAT_CHAIN_END)goto unproved;
        }
    }
    work_put(file->volume, buffer);return METADATA_EQUAL;
unproved:
    work_put(file->volume, buffer);return METADATA_UNPROVED;
}
#endif

static bool exfat_sync_mount_metadata_impl(struct exfat_mount *mount) {
    if (mount == NULL || mount->volume.image != NULL || metadata_syncing) {
        return true;
    }

    metadata_syncing = true;

    char directory[EXFAT_MAX_PATH];
    char path[EXFAT_MAX_PATH];
    char temp_path[EXFAT_MAX_PATH];
    bool ok = metadata_directory_path(mount, directory, sizeof(directory)) &&
        metadata_file_path(mount, path, sizeof(path)) &&
        metadata_temp_path(mount, temp_path, sizeof(temp_path));
    if (ok && vfs_lookup(directory) == NULL) {
        ok = exfat_create_directory(directory);
    }

    uint64_t offset = 0;
    if (ok) {
        ok = append_text(mount->metadata_buffer, mount->metadata_capacity, &offset, "SRVROSMETA1\n");
    }
    uint64_t records=0;
    for (uint64_t i = 0; ok && i < vfs_count(); i++) {
        const struct vfs_node *node = vfs_node_at(i);
        if (node == NULL ||
            !path_under_mount(mount, node->path) ||
            metadata_path_is_internal(mount, node->path)) {
            continue;
        }
        if(records>=mount->metadata_node_capacity){ok=false;break;}
        mount->metadata_nodes[records++]=node;
    }
#if !defined(SRVROS_EXFAT_HOST_TEST) || !defined(SRVROS_EXFAT_SIDECAR_ORDER_OFF)
    if(ok)metadata_sort(mount->metadata_nodes,records);
#else
    (void)metadata_sort; /* Disposable legacy-order comparison only. */
#endif
    for(uint64_t i=0;ok && i<records;i++)
        ok=serialize_metadata_record(mount->metadata_buffer,mount->metadata_capacity,&offset,mount->metadata_nodes[i]);
#if !defined(SRVROS_EXFAT_HOST_TEST) || !defined(SRVROS_EXFAT_SIDECAR_EQUALITY_OFF)
    /* No pending recovery name or live client may have its normal replacement
     * checks bypassed. Read every matching byte from media; never use a hint or
     * persistent equality cache. A failed proof refuses, rather than rewriting. */
    if(ok && !vfs_ascii_name_conflicts(temp_path,NULL) &&
       !process_has_open_vfs_prefix(path) && !process_has_open_vfs_prefix(temp_path) &&
       !exfat_stream_busy(path,true) && !exfat_stream_busy(temp_path,true)) {
        struct exfat_file *existing=find_file(path);
        if(existing && existing->volume==&mount->volume) {
            sidecar_add(&sidecar_stats.checks,1);sidecar_stats.active=1;
            bool proof_saved=sync_sidecar_proof;sync_sidecar_proof=true;
            enum metadata_equality same=metadata_equal_media(existing,(const uint8_t *)mount->metadata_buffer,offset);
            sync_sidecar_proof=proof_saved;
            sidecar_stats.active=0;
            if(same==METADATA_UNPROVED){sidecar_add(&sidecar_stats.refused,1);ok=false;}
            else if(same==METADATA_EQUAL) {
                sidecar_add(&sidecar_stats.equal,1);sidecar_add(&sidecar_stats.retained_bytes,offset);
                /* Existing sidecar bytes and all earlier owner writes must be
                 * durable before the outer clean marker/global barrier. */
                ok=volume_flush(&mount->volume);
                if(!ok)sidecar_add(&sidecar_stats.flush_failed,1);
                metadata_syncing=false;return ok;
            } else sidecar_add(&sidecar_stats.changed,1);
        }
    }
#endif
    if (ok) {
        if (vfs_lookup(temp_path) != NULL) {
            ok = exfat_delete_file(temp_path);
        }
        if (ok) {
            ok = exfat_write_file(temp_path, (const uint8_t *)mount->metadata_buffer, offset);
        }
        if (ok) {
            if (vfs_lookup(path) != NULL) {
                bool published;
                ok = exfat_replace_file(temp_path, path, &published);
            } else {
                ok = exfat_rename(temp_path, path);
            }
        }
    }

    metadata_syncing = false;
    return ok;
}

static bool exfat_sync_mount_metadata(struct exfat_mount *mount) {
    if (!mount || mount->portable || metadata_syncing || mount->volume.image) return true;
    struct mutation_scope scope;
    if (!mutation_begin(mount, &scope, NULL, 0, 0,"metadata")) return false;
    return mutation_end(&scope, mutation_capacity(mount, NULL, 0, 0) &&
        exfat_sync_mount_metadata_impl(mount));
}

static bool exfat_metadata_changed(const char *path, const struct vfs_metadata *metadata) {
    (void)metadata;
    if (metadata_syncing || path == NULL) {
        return true;
    }

    struct exfat_mount *mount = find_mount_for_path(path);
    if (mount == NULL ||
        mount->volume.image != NULL ||
        metadata_path_is_internal(mount, path)) {
        return true;
    }
    return exfat_sync_mount_metadata(mount);
}

/* Validate and apply the same immutable read buffer. A malformed suffix must
 * not partially install permissions/identities, nor may one volume name nodes
 * belonging to another filesystem. */
static bool decode_metadata_records(struct exfat_mount *mount, const uint8_t *data,
    uint64_t size, uint64_t magic_length, struct vfs_metadata_restore *entries,
    uint64_t capacity, uint64_t *count) {
    uint64_t offset = magic_length;
    *count = 0;
    while (offset < size) {
        while (offset < size && (data[offset] == '\n' || data[offset] == '\r')) offset++;
        if (offset >= size) break;
        char node_path[EXFAT_MAX_PATH];
        uint64_t path_length = 0;
        while (offset < size && data[offset] != '\t' && path_length + 1 < sizeof(node_path)) {
            if (data[offset] < 32 || data[offset] > 126) return false;
            node_path[path_length++] = (char)data[offset++];
        }
        node_path[path_length] = '\0';
        if (offset >= size || data[offset++] != '\t' ||
            !path_under_mount(mount, node_path) || metadata_path_is_internal(mount, node_path))
            return false;
        struct vfs_metadata metadata;
        if (!parse_u64_field(data, size, &offset, &metadata.inode, false) ||
            !parse_u64_field(data, size, &offset, &metadata.mode, false) ||
            !parse_u64_field(data, size, &offset, &metadata.nlink, false) ||
            !parse_u64_field(data, size, &offset, &metadata.uid, false) ||
            !parse_u64_field(data, size, &offset, &metadata.gid, false) ||
            !parse_u64_field(data, size, &offset, &metadata.atime, false) ||
            !parse_u64_field(data, size, &offset, &metadata.mtime, false) ||
            !parse_u64_field(data, size, &offset, &metadata.ctime, true)) return false;
        const struct vfs_node *target = vfs_lookup(node_path);
        /* Preserve historical handling of stale records for names deleted by
         * another OS. Only live records participate in the atomic restore. */
        if (!target) continue;
        if (entries) {
            if (*count >= capacity) return false;
            entries[*count] = (struct vfs_metadata_restore){target, metadata};
        }
        (*count)++;
    }
    return true;
}

static bool parse_metadata_records(struct exfat_mount *mount, const uint8_t *data,
    uint64_t size, uint64_t magic_length, bool complete) {
    uint64_t count = 0, decoded = 0;
    if (!decode_metadata_records(mount, data, size, magic_length, NULL, 0, &count)) return false;
    if (complete) {
        uint64_t expected=0;
        /* Match exactly the enumeration and exclusion used by serialization. */
        for (uint64_t i=0;i<vfs_count();i++) {
            const struct vfs_node *node=vfs_node_at(i);
            if (node && path_under_mount(mount,node->path) &&
                !metadata_path_is_internal(mount,node->path)) expected++;
        }
        if (count!=expected) return false;
    }
    if (!count) return true;
    /* Newly imported identities must not change under a live file/stream
     * client. The metadata file's own read buffer is a private copy. */
    if (process_has_open_vfs_prefix(mount->mountpoint) || exfat_stream_busy(mount->mountpoint, true)) return false;
    if (count > vfs_count() || count > UINT64_MAX / sizeof(struct vfs_metadata_restore)) return false;
    struct vfs_metadata_restore *entries = kmalloc(count * sizeof(*entries));
    if (!entries) return false;
    bool ok = decode_metadata_records(mount, data, size, magic_length, entries, count, &decoded) &&
        decoded == count && vfs_restore_metadata(mount->mountpoint, entries, count);
    kfree(entries);
    return ok;
}

static bool parse_metadata_file(struct exfat_mount *mount, const char *path, bool complete) {
    const struct vfs_node *node = vfs_lookup(path);
    const uint8_t *data = NULL;
    uint64_t size = 0;
    const char *magic = "SRVROSMETA1\n";
    uint64_t magic_length = ascii_length(magic);
    if (node == NULL ||
        !vfs_read_all(node, &data, &size) ||
        size < magic_length ||
        !streqn((const char *)data, magic, magic_length)) {
        if (node != NULL && data != NULL) {
            vfs_release_data(node, data);
        }
        return false;
    }

    bool ok = parse_metadata_records(mount, data, size, magic_length, complete);
    vfs_release_data(node, data);
    return ok;
}

enum exfat_admission {
    EXFAT_ADMIT_LEGACY, EXFAT_ADMIT_CLEAN, EXFAT_ADMIT_AUTH, EXFAT_ADMIT_MEDIA,
    EXFAT_ADMIT_PROBE, EXFAT_ADMIT_ROOT, EXFAT_ADMIT_ROOT_AUTH, EXFAT_ADMIT_INSPECT
};

static bool load_mount_metadata(struct exfat_mount *mount, enum exfat_admission admission) {
    bool clean = admission != EXFAT_ADMIT_LEGACY;
    char path[EXFAT_MAX_PATH];
    char temp_path[EXFAT_MAX_PATH];
    if (mount == NULL ||
        !metadata_file_path(mount, path, sizeof(path)) ||
        !metadata_temp_path(mount, temp_path, sizeof(temp_path))) {
        return false;
    }
    /* Treat any case variant or node type as pending. Do not invoke replay. */
    if (clean && vfs_ascii_name_conflicts(temp_path, NULL)) return false;

    metadata_syncing = true;
    /* Registration time is not a file modification date. Until native exFAT
     * timestamp/UTC-offset decoding is implemented, imported entries without
     * our persisted metadata have unknown dates. New mutations still get UTC. */
    for(uint64_t i=0;i<vfs_count();i++) {
        const struct vfs_node *node=vfs_node_at(i);
        if(node && find_mount_for_path(node->path)==mount) {
            struct vfs_metadata metadata=node->metadata;
            metadata.atime=metadata.mtime=metadata.ctime=0;
            (void)vfs_set_metadata(node->path,&metadata);
        }
    }
    /* Path-keyed sidecars cannot establish which inode owns a name after an
     * interrupted replacement. Keep default metadata on quarantined media;
     * neither replay nor cleanup is an offline recovery protocol. */
    if (mount->volume.write_blocked) {
        metadata_syncing = false;
        return !clean;
    }
    if (clean) {
        bool complete = admission == EXFAT_ADMIT_AUTH;
        bool ok = (!complete && !vfs_ascii_name_conflicts(path, NULL)) ||
            parse_metadata_file(mount, path, complete);
        metadata_syncing = false;
        return ok;
    }
    if (parse_metadata_file(mount, temp_path, false)) {
        if (vfs_lookup(path) != NULL) {
            bool published;
            (void)exfat_replace_file(temp_path, path, &published);
        } else {
            (void)exfat_rename(temp_path, path);
        }
    } else {
        if (vfs_lookup(path) && !parse_metadata_file(mount, path, false)) {
            /* Never replace an existing sidecar with freshly imported defaults
             * after a parse,allocation or identity-collision refusal. */
            mount->volume.write_blocked = true;
            metadata_syncing = false;
            return false;
        }
        /* A failed read is not proof of an invalid temporary file. Preserve
         * it for retry/offline inspection; the next explicit sync can replace
         * it after serializing the current namespace. */
    }
    metadata_syncing = false;
    return true;
}

static uint16_t entry_set_checksum(const uint8_t *entries, uint64_t entry_count) {
    uint16_t checksum = 0;
    uint64_t byte_count = entry_count * EXFAT_ENTRY_SIZE;
    for (uint64_t i = 0; i < byte_count; i++) {
        if (i == 2 || i == 3) {
            continue;
        }
        checksum = (uint16_t)(((checksum & 1) != 0 ? 0x8000 : 0) + (checksum >> 1) + entries[i]);
    }
    return checksum;
}

static bool write_file_data_impl(struct exfat_file *file, const uint8_t *data,
    uint64_t size, bool metadata_payload) {
    if (file != NULL && size == 0) {
        return true;
    }
    if (file == NULL || data == NULL || size > file->allocated_clusters * file->volume->cluster_size) {
        return false;
    }
#if defined(SRVROS_EXFAT_HOST_TEST) && defined(SRVROS_EXFAT_METADATA_TAIL_OFF)
    metadata_payload=false; /* Disposable original-padding comparison only. */
#endif

    /* Group only a proven contiguous allocation. Fragmented FAT chains retain
     * one-cluster traversal, and a large cluster retains its existing buffer.
     * The block layer and driver still enforce their own transfer limits. */
    uint64_t cluster_size=file->volume->cluster_size, buffer_bytes=cluster_size;
    if(file->no_fat_chain && file->volume->device) {
        struct block_device *device=block_parent(file->volume->device);
        uint64_t limit=device?device->max_transfer_bytes:0;
        if(limit>BLOCK_MAX_BATCH_BYTES)limit=BLOCK_MAX_BATCH_BYTES;
        if(stream_mutation_depth && limit>SRV_FILE_STREAM_CHUNK)limit=SRV_FILE_STREAM_CHUNK;
        if(limit>cluster_size)buffer_bytes=limit-limit%cluster_size;
    }
    uint8_t *cluster_buffer = work_get(file->volume, buffer_bytes, true);
    if (cluster_buffer == NULL) return false;

    uint64_t copied = 0;
    uint32_t cluster = file->first_cluster;
    uint64_t clusters = file->allocated_clusters;
    for (uint64_t i = 0; i < clusters;) {
        uint64_t span=buffer_bytes/cluster_size;
        if(span>clusters-i)span=clusters-i;
        uint64_t needed=(size-copied+cluster_size-1)/cluster_size;
        if(span>needed)span=needed;
        uint64_t offset,last_offset;
        if(span-1>UINT32_MAX-cluster ||
           !cluster_offset(file->volume,cluster,&offset) ||
           !cluster_offset(file->volume,cluster+(uint32_t)span-1,&last_offset)) {
            work_put(file->volume, cluster_buffer);return false;
        }
        uint64_t bytes=span*cluster_size;
        for (uint64_t j=0;j<bytes;j++)cluster_buffer[j]=0;
        uint64_t chunk=bytes;
        if(chunk>size-copied)chunk=size-copied;
        for(uint64_t j=0;j<chunk;j++)cluster_buffer[j]=data[copied+j];
        uint64_t write_bytes = bytes;
        /* Internal metadata publishes its exact DataLength/ValidDataLength.
         * Write every payload byte and zero the final sector, while allocation
         * slack beyond that sector remains outside the file. Ordinary payloads
         * retain whole-cluster initialization. Directory lengths fill clusters. */
        if (metadata_payload && chunk < bytes && file->volume->device) {
            uint64_t sector = file->volume->sector_size;
            if (file->volume->device->block_size > sector)
                sector = file->volume->device->block_size;
            if (sector && sector <= cluster_size && !(cluster_size % sector))
                write_bytes = chunk + (sector - chunk % sector) % sector;
        }
        if ((metadata_payload && !prepare_growth(file->volume, offset, write_bytes)) ||
            !volume_write(file->volume,offset,cluster_buffer,write_bytes)) {
            work_put(file->volume, cluster_buffer);return false;
        }
        copied+=chunk;i+=span;
        if(copied>=size)break;
        if(file->no_fat_chain)cluster+=(uint32_t)span;
        else if(!next_cluster(file->volume,cluster,&cluster) || cluster>=EXFAT_FAT_CHAIN_END) {
            work_put(file->volume, cluster_buffer);return false;
        }
    }
    work_put(file->volume, cluster_buffer);
    return true;
}

static bool write_file_data(struct exfat_file *file, const uint8_t *data,
    uint64_t size, bool metadata_payload) {
    struct exfat_volume *volume=file?file->volume:NULL;
    enum exfat_io_phase previous=volume?volume->io_phase:EXFAT_IO_METADATA;
    if(volume)volume->io_phase=EXFAT_IO_DATA;
    bool ok=write_file_data_impl(file,data,size,metadata_payload);
    if(volume)volume->io_phase=previous;
    return ok;
}

static bool update_file_length(struct exfat_file *file, const char *path, uint64_t size) {
    /* Length/cluster/flags belong to the checksummed entry set. Preserve the
     * name and any secondary records while publishing the updated checksum. */
    uint64_t count = (uint64_t)file->secondary_count + 1;
    uint8_t entries[EXFAT_ENTRY_SIZE * EXFAT_MAX_FILE_ENTRIES];
    if (count < 3 || count > EXFAT_MAX_FILE_ENTRIES ||
        file->stream_entry_offset != file->file_entry_offset + EXFAT_ENTRY_SIZE ||
        !volume_read(file->volume, file->file_entry_offset, entries, count * EXFAT_ENTRY_SIZE) ||
        entries[0] != EXFAT_ENTRY_FILE || entries[1] != file->secondary_count ||
        entries[EXFAT_ENTRY_SIZE] != EXFAT_ENTRY_STREAM) {
        return false;
    }
    uint8_t *stream = entries + EXFAT_ENTRY_SIZE;
    stream[1] = file->no_fat_chain && size != 0 ? 0x03 : 0x01; /* AllocationPossible is mandatory. */
    write_u64(stream + 8, size);
    write_u32(stream + 20, file->first_cluster);
    write_u64(stream + 24, size);
    write_u16(entries + 2, entry_set_checksum(entries, count));
    if (!volume_write(file->volume, file->file_entry_offset, entries, count * EXFAT_ENTRY_SIZE)) {
        return false;
    }

    file->size = size;
    file->valid_size = size;
    /* The owning operation persists metadata after retiring the old extent (or
     * finishing directory growth). An eager sidecar allocation can otherwise
     * exhaust space that this very operation is about to release. The VFS
     * update and suppressed callback do not yield; retain an outer sync guard. */
    bool syncing = metadata_syncing;
    metadata_syncing = true;
    (void)vfs_update_file_size(path, size);
    metadata_syncing = syncing;
    return true;
}

/* A full-buffer write may be a pure append (including global sync of another
 * writer). Prove the old prefix from media; never trust caller dirty hints.
 * Old payload sectors must remain untouched even on a torn new-data write. */
#if !defined(SRVROS_EXFAT_HOST_TEST) || !defined(SRVROS_EXFAT_APPEND_OFF)
/* Local append phases only: the outer mutation still has final flush/clean
 * publication that may fail. These counters never confer operation success. */
static void contiguous_append_local_complete(uint64_t links,uint64_t prefix) {
    uint64_t irq=fs_irq_save();
    if(contiguous_appends.local_complete==UINT64_MAX ||
       links>UINT64_MAX-contiguous_appends.links_avoided ||
       prefix>UINT64_MAX-contiguous_appends.prefix_bytes)contiguous_appends.invalid=1;
    else {
        contiguous_appends.local_complete++;
        contiguous_appends.links_avoided+=links;contiguous_appends.prefix_bytes+=prefix;
    }
    fs_irq_restore(irq);
}
#endif
static enum append_result prove_append(struct exfat_file *file,const uint8_t *data,
    uint64_t size,uint32_t *tail) {
#if defined(SRVROS_EXFAT_HOST_TEST) && defined(SRVROS_EXFAT_APPEND_OFF)
    (void)file;(void)tail;(void)data;(void)size;return APPEND_FALLBACK;
#else
    struct exfat_volume *v=file->volume;
    uint64_t block=v->device?v->device->block_size:0;
    if(!file->size || size<=file->size || file->valid_size!=file->size ||
       !block || v->cluster_size%block || v->cluster_heap_offset_bytes%block ||
       file->size%block || file->allocated_clusters!=clusters_for_size(v,file->size))return APPEND_FALLBACK;
    /* Imported exact aliases must keep private replacement semantics. */
    for(unsigned m=0;m<EXFAT_MAX_VOLUMES;m++)if(mounts[m].used && &mounts[m].volume==v)
        for(uint64_t i=0;i<mounts[m].file_count;i++) {
            struct exfat_file *other=file_slot(&mounts[m],i);
            if(other!=file && path_slot(&mounts[m],i)[0] && other->first_cluster==file->first_cluster)return APPEND_FALLBACK;
        }
    uint8_t *buffer=work_get(v,16384,false);if(!buffer)return APPEND_FAILED;
    uint64_t checked=0;uint32_t last=file->first_cluster;
    while(checked<file->size) {
        uint64_t base;if(!cluster_offset(v,last,&base)){work_put(v,buffer);return APPEND_FAILED;}
        uint64_t bytes=file->size-checked;if(bytes>v->cluster_size)bytes=v->cluster_size;
        for(uint64_t n=0;n<bytes;) {
            uint64_t count=bytes-n;if(count>16384)count=16384;
            bool proof_saved=sync_prefix_proof;sync_prefix_proof=!metadata_syncing;
            bool read_ok=volume_read(v,base+n,buffer,count);sync_prefix_proof=proof_saved;
            if(!read_ok){work_put(v,buffer);return APPEND_FAILED;}
            for(uint64_t j=0;j<count;j++)if(buffer[j]!=data[checked+n+j]){work_put(v,buffer);return APPEND_FALLBACK;}
            n+=count;
        }
        checked+=bytes;
        if(checked<file->size) {
            if(file->no_fat_chain)last++;
            else if(!next_cluster(v,last,&last) || last>=EXFAT_FAT_CHAIN_END){work_put(v,buffer);return APPEND_FAILED;}
        }
    }
    work_put(v,buffer);
    *tail=last;
    return APPEND_OK;
#endif
}

static enum append_result append_file(struct exfat_file *file,const char *path,
    const struct append_plan *plan,uint64_t size) {
#if defined(SRVROS_EXFAT_HOST_TEST) && defined(SRVROS_EXFAT_APPEND_OFF)
    (void)file;(void)path;(void)plan;(void)size;return APPEND_FALLBACK;
#else
    struct exfat_volume *v=file->volume;
    const uint8_t *data=plan->data;
    uint32_t last=plan->last;
    enum append_result result=plan->result;
    if(result==APPEND_UNCHECKED) result=prove_append(file,data,size,&last);
    if(result!=APPEND_OK)return result;
    uint64_t checked=file->size;
    if(v->cost.active && !metadata_syncing)v->cost.operation="append";
    uint64_t clusters=clusters_for_size(v,size),added=clusters-file->allocated_clusters;
    uint32_t first=0;bool contiguous=true;
    if(added && !allocate_clusters(v,added,&first,&contiguous))return APPEND_FAILED;
    /* A proved contiguous old extent followed by exactly adjacent contiguous
     * allocation remains NoFatChain. Its FAT links are deliberately ignored by
     * the stream; materializing them would force needless links and future FAT
     * traversal. Never infer this for an old FAT-backed or nonadjacent extent. */
    bool keep_contiguous=added && file->no_fat_chain && contiguous &&
        (uint64_t)first==(uint64_t)file->first_cluster+file->allocated_clusters;
#if defined(SRVROS_EXFAT_HOST_TEST) && defined(SRVROS_EXFAT_CONTIGUOUS_APPEND_OFF)
    keep_contiguous=false;
#endif
    /* NoFatChain allocation leaves FAT cells untouched. A newly required chain
     * must overwrite every cell, including the terminal, before publication.
     * The old stream ignores its links until its stream record changes. */
#if defined(SRVROS_EXFAT_HOST_TEST) && defined(SRVROS_EXFAT_EAGER_NOFAT)
    if(added && !keep_contiguous && contiguous && !link_fat_range(v,first,added-1))return APPEND_FAILED;
#else
    if(added && !keep_contiguous && contiguous &&
       !write_linked_fat_range(v,first,added,true))return APPEND_FAILED;
#endif
    if(added && !keep_contiguous && file->no_fat_chain &&
       !link_fat_range(v,file->first_cluster,file->allocated_clusters-1))return APPEND_FAILED;
    uint64_t done=file->size,within=done%v->cluster_size;
    uint32_t cluster=within?last:first;bool old_tail=within!=0;
    enum exfat_io_phase phase=v->io_phase;v->io_phase=EXFAT_IO_DATA;
    while(done<size) {
        uint64_t offset,bytes=v->cluster_size-within;if(bytes>size-done)bytes=size-done;
        if(!cluster_offset(v,cluster,&offset) || !volume_write(v,offset+within,data+done,bytes)) {
            v->io_phase=phase;return APPEND_FAILED;
        }
        done+=bytes;within=0;
        if(done<size) {
            if(old_tail){cluster=first;old_tail=false;}
            else if(contiguous)cluster++;
            else if(!next_cluster(v,cluster,&cluster) || cluster>=EXFAT_FAT_CHAIN_END){v->io_phase=phase;return APPEND_FAILED;}
        }
    }
    v->io_phase=phase;
    if(!volume_flush(v))return APPEND_FAILED;
    /* Retain the original link-publication barrier even when no link is needed.
     * Data and allocation must still precede the stream's length publication. */
    if(added && ((!keep_contiguous && !write_fat_entry(v,last,first)) || !volume_flush(v)))return APPEND_FAILED;
    uint64_t old_clusters=file->allocated_clusters;bool old_contiguous=file->no_fat_chain;
    file->allocated_clusters=clusters;if(added)file->no_fat_chain=keep_contiguous;
    if(!update_file_length(file,path,size)) {
        file->allocated_clusters=old_clusters;file->no_fat_chain=old_contiguous;return APPEND_FAILED;
    }
    if(!volume_flush(v) || !exfat_metadata_changed(path,NULL))return APPEND_FAILED;
    if(keep_contiguous)contiguous_append_local_complete(clusters-1,checked);
    return APPEND_OK;
#endif
}

static bool overwrite_file(const char *path, const struct append_plan *plan, uint64_t size) {
    struct exfat_file *file = find_file(path);
    if (file == NULL || file->volume->image != NULL) {
        return false;
    }

    uint64_t cluster_count = clusters_for_size(file->volume, size);
    if (size == 0) {
        uint32_t old_first_cluster = file->first_cluster;
        uint64_t old_allocated_clusters = file->allocated_clusters;
        bool old_no_fat_chain = file->no_fat_chain;
        file->first_cluster = 0;
        file->allocated_clusters = 0;
        file->no_fat_chain = true;
        if (!update_file_length(file, path, 0)) {
            file->first_cluster = old_first_cluster;
            file->allocated_clusters = old_allocated_clusters;
            file->no_fat_chain = old_no_fat_chain;
            return false;
        }
        struct exfat_file old = {
            .volume = file->volume,
            .first_cluster = old_first_cluster,
            .allocated_clusters = old_allocated_clusters,
            .no_fat_chain = old_no_fat_chain,
        };
        if (!volume_flush(file->volume)) return false;
        return free_file_clusters(&old) && exfat_metadata_changed(path, NULL);
    }

    const uint8_t *data=plan->data;
    enum append_result appended=append_file(file,path,plan,size);
    if(appended!=APPEND_FALLBACK)return appended==APPEND_OK;

    /* Always write replacement data into new clusters. In-place overwrite
     * destroys the old contents before the directory update can be published. */

    uint32_t old_first_cluster = file->first_cluster;
    uint64_t old_allocated_clusters = file->allocated_clusters;
    bool old_no_fat_chain = file->no_fat_chain;
    uint32_t first_cluster = 0;
    bool no_fat_chain = true;
    if (!allocate_clusters(file->volume, cluster_count, &first_cluster, &no_fat_chain)) {
        return false;
    }

    struct exfat_file scratch = {
        .volume = file->volume,
        .first_cluster = first_cluster,
        .size = size,
        .valid_size = size,
        .allocated_clusters = cluster_count,
        .no_fat_chain = no_fat_chain,
    };
    bool metadata_payload = metadata_syncing && metadata_path_is_internal(find_mount_for_path(path), path);
    if (!write_file_data(&scratch, data, size, metadata_payload)) {
        (void)free_file_clusters(&scratch);
        return false;
    }

    if (!volume_flush(file->volume)) return false;
    file->first_cluster = first_cluster;
    file->allocated_clusters = cluster_count;
    file->no_fat_chain = no_fat_chain;
    if (!update_file_length(file, path, size)) {
        file->first_cluster = old_first_cluster;
        file->allocated_clusters = old_allocated_clusters;
        file->no_fat_chain = old_no_fat_chain;
        (void)free_file_clusters(&scratch);
        return false;
    }

    struct exfat_file old = {
        .volume = file->volume,
        .first_cluster = old_first_cluster,
        .allocated_clusters = old_allocated_clusters,
        .no_fat_chain = old_no_fat_chain,
    };
    if (!volume_flush(file->volume)) return false;
    return free_file_clusters(&old) && exfat_metadata_changed(path, NULL);
}

static bool bitmap_bit_is_set(const uint8_t *bitmap, uint64_t index) {
    return (bitmap[index / 8] & (uint8_t)(1u << (index % 8))) != 0;
}

static uint64_t count_used_bitmap_bits(const uint8_t *bitmap, uint64_t start_bit, uint64_t bit_count) {
    uint64_t used = 0;
    for (uint64_t i = 0; i < bit_count; i++) {
        if (bitmap_bit_is_set(bitmap, start_bit + i)) {
            used++;
        }
    }
    return used;
}

static void bitmap_set_bit(uint8_t *bitmap, uint64_t index) {
    bitmap[index / 8] |= (uint8_t)(1u << (index % 8));
}

static void bitmap_clear_bit(uint8_t *bitmap, uint64_t index) {
    bitmap[index / 8] &= (uint8_t)~(1u << (index % 8));
}

/* Bound both the bitmap scratch and the independent ownership map.
 * Larger volumes can still be inspected and counted a cluster at a time. */
#define EXFAT_BITMAP_MAX_BYTES (1024u*1024u)
static uint64_t allocation_bitmap_bytes(const struct exfat_volume *volume) {
    if (!volume || !volume->cluster_size) return 0;
    uint64_t bytes = ((uint64_t)volume->cluster_count + 7) / 8;
    if (bytes > volume->allocation_bitmap_size ||
        (bytes > EXFAT_BITMAP_MAX_BYTES && bytes > volume->cluster_size)) return 0;
    return bytes;
}

static uint64_t allocation_bitmap_io_bytes(const struct exfat_volume *volume) {
    uint64_t bytes=allocation_bitmap_bytes(volume);
    if(!bytes)return 0;
#if defined(SRVROS_EXFAT_HOST_TEST) && (defined(SRVROS_EXFAT_BITMAP_CLUSTER_READS) || defined(SRVROS_EXFAT_BITMAP_SPAN_OFF))
    uint64_t block=volume->cluster_size;
#else
    uint64_t block=volume->device?volume->device->block_size:0;
#endif
    /* Padding stays outside the bit count and is never treated as ownership. */
    if(block && block<=volume->cluster_size && !(volume->cluster_size%block))
        bytes+=(block-bytes%block)%block;
    return bytes;
}

/* System streams are FAT-linked even if they look physically contiguous.
 * Walk from the first cluster to locate a logical byte range. The mount
 * check validates chain length and exclusive ownership before mutation. */
static bool bitmap_transfer(struct exfat_volume *v, uint8_t *dst, const uint8_t *src,
                            uint64_t first, uint64_t end) {
    uint32_t cluster=v->allocation_bitmap_cluster;
    for(uint64_t pos=0;pos<end;pos+=v->cluster_size) {
        uint64_t offset;
        if((pos && !next_cluster(v,cluster,&cluster)) || !cluster_offset(v,cluster,&offset))
            return false;
        uint64_t limit=pos+v->cluster_size;
        if(limit<=first) continue;
        if(limit>end) limit=end;
        uint64_t start=first>pos?first:pos;
        offset+=start-pos;
        if(src) {
            if(!volume_write(v,offset,src+start,limit-start)) return false;
        } else if(!volume_read(v,offset,dst+start,limit-start)) return false;
    }
    return true;
}

/* Only publish changed bytes. Preserve the existing sector read/modify/write
 * and quarantine even if a FAT lookup fails between two partial writes. */
static bool write_bitmap_span(struct exfat_volume *volume,
    const uint8_t *bitmap, uint64_t first_bit, uint64_t last_bit) {
    uint64_t bytes=allocation_bitmap_bytes(volume);
    if (!bytes || !bitmap || first_bit>last_bit || last_bit>=volume->cluster_count) return false;
#if defined(SRVROS_EXFAT_HOST_TEST) && defined(SRVROS_EXFAT_BITMAP_SPAN_OFF)
    uint64_t first=0, end=allocation_bitmap_io_bytes(volume);
#else
    uint64_t first=first_bit/8, end=last_bit/8+1;
#endif
    if(bitmap_transfer(volume,NULL,bitmap,first,end)) return true;
    volume->write_blocked=true;
    return false;
}

static bool allocate_contiguous_clusters_impl(struct exfat_volume *volume, uint64_t count,
    uint32_t *first_cluster, bool initialize_fat) {
    if (volume->allocation_bitmap_cluster < 2 || count == 0 || first_cluster == NULL) {
        return false;
    }

    uint64_t io_bytes=allocation_bitmap_io_bytes(volume);
    if(!io_bytes)return false;
    uint8_t *bitmap = work_get(volume, io_bytes, false);
    if (bitmap == NULL) {
        return false;
    }

    if (!bitmap_transfer(volume,bitmap,NULL,0,io_bytes)) {
        work_put(volume, bitmap);
        return false;
    }

    uint64_t bitmap_bytes = allocation_bitmap_bytes(volume);
    uint64_t bitmap_clusters = bitmap_bytes * 8;
    if (count > bitmap_clusters) {
        work_put(volume, bitmap);
        return false;
    }

    uint64_t run_start = 0;
    uint64_t run_length = 0;
    for (uint64_t index = 0; index < volume->cluster_count && index < bitmap_clusters; index++) {
        if (!bitmap_bit_is_set(bitmap, index)) {
            if (run_length == 0) {
                run_start = index;
            }
            run_length++;
            if (run_length == count) {
                for (uint64_t i = 0; i < count; i++) bitmap_set_bit(bitmap, run_start + i);
                uint32_t first = (uint32_t)(run_start + 2);
                if ((initialize_fat && !fill_fat_range(volume, first, count, 0xffffffffu)) ||
                    !write_bitmap_span(volume,bitmap,run_start,run_start+count-1)) {
                    /* A failed write blocks further mutation, as before. The
                     * dirty volume must be recovered before it can be reused. */
                    work_put(volume, bitmap);
                    return false;
                }
                *first_cluster = (uint32_t)(run_start + 2);
                work_put(volume, bitmap);
                return true;
            }
        } else {
            run_length = 0;
        }
    }

    work_put(volume, bitmap);
    return false;
}

static bool allocate_contiguous_clusters_kind(struct exfat_volume *volume, uint64_t count,
    uint32_t *first_cluster, bool initialize_fat) {
    enum exfat_io_phase previous=volume->io_phase;volume->io_phase=EXFAT_IO_ALLOCATE;
    bool ok=allocate_contiguous_clusters_impl(volume,count,first_cluster,initialize_fat);
    volume->io_phase=previous;return ok;
}

/* Directory/system callers retain initialized chains. File NoFatChain streams
 * instead use the allocation bitmap and exact contiguous extent exclusively. */
static bool allocate_contiguous_clusters(struct exfat_volume *volume, uint64_t count, uint32_t *first_cluster) {
    return allocate_contiguous_clusters_kind(volume,count,first_cluster,true);
}

static void clear_fat_entries(struct exfat_volume *volume, const uint32_t *clusters, uint64_t count) {
    uint8_t fat_entry[4];
    write_u32(fat_entry, 0);
    for (uint64_t i = 0; i < count; i++) {
        (void)volume_write(volume,
            volume->fat_offset_bytes + (uint64_t)clusters[i] * sizeof(uint32_t),
            fat_entry,
            sizeof(fat_entry));
    }
}

static bool allocate_fragmented_clusters_impl(struct exfat_volume *volume,
    uint64_t count,
    uint32_t *first_cluster,
    bool *no_fat_chain) {
    if (volume->allocation_bitmap_cluster < 2 ||
        count == 0 ||
        first_cluster == NULL ||
        no_fat_chain == NULL ||
        count > UINT64_MAX / sizeof(uint32_t)) {
        return false;
    }

    uint64_t io_bytes=allocation_bitmap_io_bytes(volume);
    if(!io_bytes)return false;
    uint64_t cluster_array_bytes = count * sizeof(uint32_t);
    uint32_t *clusters = work_get(volume, cluster_array_bytes, false);
    uint8_t *bitmap = work_get(volume, io_bytes, false);
    if (clusters == NULL || bitmap == NULL) {
        if (clusters != NULL) {
            work_put(volume, clusters);
        }
        if (bitmap != NULL) {
            work_put(volume, bitmap);
        }
        return false;
    }

    if (!bitmap_transfer(volume,bitmap,NULL,0,io_bytes)) {
        work_put(volume, clusters);
        work_put(volume, bitmap);
        return false;
    }

    uint64_t bitmap_bytes = allocation_bitmap_bytes(volume);
    uint64_t bitmap_clusters = bitmap_bytes * 8;
    uint64_t found = 0;
    for (uint64_t index = 0; index < volume->cluster_count && index < bitmap_clusters && found < count; index++) {
        if (!bitmap_bit_is_set(bitmap, index)) {
            clusters[found++] = (uint32_t)(index + 2);
            bitmap_set_bit(bitmap, index);
        }
    }
    if (found != count) {
        work_put(volume, clusters);
        work_put(volume, bitmap);
        return false;
    }

    for (uint64_t i = 0; i < count; i++) {
        uint32_t next = (i + 1 < count) ? clusters[i + 1] : 0xffffffffu;
        if (!write_fat_entry(volume, clusters[i], next)) {
            clear_fat_entries(volume, clusters, i);
            work_put(volume, clusters);
            work_put(volume, bitmap);
            return false;
        }
    }
    if (!write_bitmap_span(volume,bitmap,clusters[0]-2,clusters[count-1]-2)) {
        clear_fat_entries(volume, clusters, count);
        work_put(volume, clusters);
        work_put(volume, bitmap);
        return false;
    }

    *first_cluster = clusters[0];
    *no_fat_chain = false;
    work_put(volume, clusters);
    work_put(volume, bitmap);
    return true;
}

static bool allocate_fragmented_clusters(struct exfat_volume *volume, uint64_t count,
    uint32_t *first_cluster, bool *no_fat_chain) {
    enum exfat_io_phase previous=volume->io_phase;volume->io_phase=EXFAT_IO_ALLOCATE;
    bool ok=allocate_fragmented_clusters_impl(volume,count,first_cluster,no_fat_chain);
    volume->io_phase=previous;return ok;
}

static bool allocate_clusters(struct exfat_volume *volume,
    uint64_t count,
    uint32_t *first_cluster,
    bool *no_fat_chain) {
    if (first_cluster == NULL || no_fat_chain == NULL || count > volume->cluster_count) {
        return false;
    }
    if (count == 0) {
        *first_cluster = 0;
        *no_fat_chain = true;
        return true;
    }
    bool initialize_fat=false;
#if defined(SRVROS_EXFAT_HOST_TEST) && defined(SRVROS_EXFAT_EAGER_NOFAT)
    initialize_fat=true; /* Exact old work for host-only source-I/O comparisons. */
#endif
    if (allocate_contiguous_clusters_kind(volume, count, first_cluster, initialize_fat)) {
        *no_fat_chain = true;
        return true;
    }
    return !volume->write_blocked && allocate_fragmented_clusters(volume, count, first_cluster, no_fat_chain);
}

/* Allocation ownership changes only once the bitmap write succeeds. A
 * device may then release private storage. Do not expose stale directory
 * or payload bytes through the transaction-local read cache on reuse. */
static void reclaim_extent(struct exfat_volume *volume, uint64_t first, uint64_t last) {
    uint64_t start, end;
    if (!cluster_offset(volume, (uint32_t)first + 2, &start) ||
        !cluster_offset(volume, (uint32_t)last + 2, &end)) return;
    uint64_t length = end - start + volume->cluster_size;
    mutation_reads_invalidate(volume, start, length);
    volume->device->reclaim(volume->device, start, length);
}

static bool release_cluster_bits(struct exfat_file *file, uint8_t *bitmap,
                                 uint64_t io_bytes, bool reclaim) {
    struct exfat_volume *volume = file->volume;
    if (!bitmap_transfer(volume,bitmap,NULL,0,io_bytes)) {
        return false;
    }

    /* Save the original bits before clearing FAT links. Only ownership
     * transitions in the published bitmap are eligible for reclamation. */
    uint8_t *before = reclaim && !file->no_fat_chain ? bitmap + io_bytes : NULL;
    if (before) copy_memory(before, bitmap, io_bytes);
    uint64_t bitmap_bytes = allocation_bitmap_bytes(volume);
    uint64_t bitmap_clusters = bitmap_bytes * 8;
    uint32_t cluster = file->first_cluster;
    uint64_t first_bit=UINT64_MAX,last_bit=0;
    for (uint64_t i = 0; i < file->allocated_clusters; i++) {
        if (cluster < 2 || cluster >= volume->cluster_count + 2) {
            return false;
        }

        uint32_t next = cluster + 1;
        if (!file->no_fat_chain && i + 1 < file->allocated_clusters) {
            if (!next_cluster(volume, cluster, &next)) {
                return false;
            }
        }

        uint64_t bit_index = cluster - 2;
        if (bit_index < bitmap_clusters) {
            bitmap_clear_bit(bitmap, bit_index);
            if(bit_index<first_bit)first_bit=bit_index;
            if(bit_index>last_bit)last_bit=bit_index;
        }

        if (!file->no_fat_chain && !write_fat_entry(volume, cluster, 0)) {
            return false;
        }

        if (file->no_fat_chain) {
            cluster++;
        } else {
            cluster = next;
        }
    }

#if defined(SRVROS_EXFAT_HOST_TEST) && defined(SRVROS_EXFAT_EAGER_NOFAT)
    if (file->no_fat_chain && !fill_fat_range(volume, file->first_cluster,
            file->allocated_clusters, 0)) {
        return false;
    }
#endif
    /* NoFatChain FAT entries are invalid by format; freeing the bitmap is the
     * same ownership publication without rewriting ignored stale cells. */
    bool ok = write_bitmap_span(volume,bitmap,first_bit,last_bit);
    if (ok && reclaim) {
        if (file->no_fat_chain) {
            reclaim_extent(volume, first_bit, last_bit);
        } else {
            uint64_t bit = first_bit;
            while (bit <= last_bit) {
                uint64_t start = bit;
                while (bit <= last_bit && bitmap_bit_is_set(before, bit) &&
                       !bitmap_bit_is_set(bitmap, bit)) ++bit;
                if (bit > start) reclaim_extent(volume, start, bit - 1);
                ++bit;
            }
        }
    }
    return ok;
}

static bool free_file_clusters_impl(struct exfat_file *file) {
    if (file == NULL ||
        file->volume == NULL ||
        file->volume->allocation_bitmap_cluster < 2 ||
        file->first_cluster < 2 ||
        file->allocated_clusters == 0) {
        return true;
    }

    /* Published exact aliases own the allocation until their last name retires.
     * Callers remove/switch the retiring record before releasing its old extent. */
    for (uint64_t m = 0; m < EXFAT_MAX_VOLUMES; m++) {
        const struct exfat_mount *mount = &mounts[m];
        if (!mount->used || &mount->volume != file->volume) continue;
        for (uint64_t i = 0; i < mount->file_count; i++) {
            const struct exfat_file *live = file_slot(mount, i);
            if (path_slot(mount, i)[0] && live->first_cluster == file->first_cluster &&
                live->allocated_clusters == file->allocated_clusters &&
                live->no_fat_chain == file->no_fat_chain) return true;
        }
    }

    struct exfat_volume *volume = file->volume;
    uint64_t io_bytes=allocation_bitmap_io_bytes(volume);
    if(!io_bytes)return false;
    /* The serialized mutation can borrow one clean read-cache row. Even
     * at 512 bytes per cluster, a 256 MiB RAM disk needs at most 64 KiB
     * per bitmap. Keep the row invalid across FAT reads, cache wraps and
     * resets, including error paths. Advancing the epoch also prevents a
     * pending cache fill or write from restoring its previous contents. */
    bool reclaim = volume->device && volume->device->reclaim;
    if (reclaim && !mutation_reads.reclaim_busy && io_bytes <= EXFAT_READ_CACHE_BYTES / 2) {
        unsigned slot = EXFAT_READ_CACHE_ROWS - 1;
        mutation_reads_advance();
        mutation_reads.rows[slot].length = 0;
        mutation_reads.reclaim_busy = true;
        bool ok = release_cluster_bits(file, mutation_reads.rows[slot].bytes, io_bytes, true);
        mutation_reads.reclaim_busy = false;
        return ok;
    }

    /* Ordinary disks, oversized maps and nested releases retain their
     * independent single bitmap. Never borrow an active owner's row. */
    uint8_t *bitmap = kmalloc(io_bytes);
    if (!bitmap) return false;
    bool ok = release_cluster_bits(file, bitmap, io_bytes, false);
    kfree(bitmap);
    return ok;
}

static bool free_file_clusters(struct exfat_file *file) {
    struct exfat_volume *volume=file?file->volume:NULL;
    enum exfat_io_phase previous=volume?volume->io_phase:EXFAT_IO_METADATA;
    if(volume)volume->io_phase=EXFAT_IO_FREE;
    bool ok=free_file_clusters_impl(file);
    if(volume)volume->io_phase=previous;
    return ok;
}

static bool root_entry_is_free(uint8_t entry_type) {
    return entry_type == EXFAT_ENTRY_END || (entry_type & 0x80u) == 0;
}

static void release_created_clusters(struct exfat_volume *volume, uint32_t first_cluster, uint64_t cluster_count);

static bool scan_directory_cluster_for_free(const uint8_t *cluster_buffer,
    uint64_t cluster_size,
    uint64_t needed_entries,
    uint64_t *offset_out) {
    if (!needed_entries || needed_entries > cluster_size / EXFAT_ENTRY_SIZE) return false;
    uint64_t run_start = 0, run_length = 0;
    for (uint64_t offset = 0; offset + EXFAT_ENTRY_SIZE <= cluster_size; offset += EXFAT_ENTRY_SIZE) {
        if (root_entry_is_free(cluster_buffer[offset])) {
            if (!run_length) run_start = offset;
            if (cluster_buffer[offset] == EXFAT_ENTRY_END) {
                if (needed_entries * EXFAT_ENTRY_SIZE > cluster_size - run_start) return false;
                *offset_out = run_start;
                return true;
            }
            if (++run_length == needed_entries) {
                *offset_out = run_start;
                return true;
            }
        } else run_length = 0;
    }

    return false;
}

/* Strictly inactive slots only: END cannot participate in this proof. */
static bool scan_directory_inactive_prefix(const uint8_t *bytes,uint64_t size,uint64_t needed,uint64_t *out) {
    if(!bytes || !out || !needed || needed>size/EXFAT_ENTRY_SIZE)return false;
    uint64_t run=0;
    for(uint64_t at=0;at+EXFAT_ENTRY_SIZE<=size;at+=EXFAT_ENTRY_SIZE) {
        uint8_t type=bytes[at];if(type==EXFAT_ENTRY_END)return false;
        if(root_entry_is_free(type)) {
            if(++run==needed){*out=at-(run-1)*EXFAT_ENTRY_SIZE;return true;}
        } else run=0;
    }
    return false;
}

/* Prepare only the prefix that will actually be published. Allocation
 * exhaustion must not retire END markers. Bytes following END are undefined,
 * so clear them when consuming the marker rather than resurrecting stale names. */
static bool prepare_directory_prefix(struct exfat_volume *volume,
    const struct exfat_directory *directory,uint32_t target,uint64_t slot,
    uint64_t entries,uint8_t *buffer) {
    uint32_t cluster=directory->first_cluster;
    bool after_end=false;
    for(uint64_t visited=0;visited<volume->cluster_count;visited++) {
        uint64_t base;
        if(!cluster_offset(volume,cluster,&base) ||
            !volume_read(volume,base,buffer,volume->cluster_size))return false;
        for(uint64_t end=0;end<volume->cluster_size;end+=EXFAT_ENTRY_SIZE) {
            if(!after_end && buffer[end]!=EXFAT_ENTRY_END)continue;
            after_end=true;
            if(cluster!=target || slot+entries*EXFAT_ENTRY_SIZE>end) {
                bool changed=false;
                uint8_t fill=cluster==target?0:0x05;
                for(uint64_t i=end;i<volume->cluster_size;i++) {
                    if(buffer[i]!=fill)changed=true;
                    buffer[i]=fill;
                }
                if(changed && (!volume_write(volume,base+end,buffer+end,volume->cluster_size-end) ||
                    !volume_flush(volume)))return false;
            }
            break;
        }
        if(cluster==target)return true;
        if(directory->no_fat_chain) {
            if(visited+1==directory->allocated_clusters)return target==0;
            cluster++;
        } else {
            if(!next_cluster(volume,cluster,&cluster))return false;
            if(cluster>=EXFAT_FAT_CHAIN_END)return target==0;
        }
    }
    return false;
}

static bool directory_free_offset(struct exfat_volume *volume,
    struct exfat_directory *directory,
    uint64_t needed_entries,
    uint64_t *offset_out) {
    if (volume == NULL || directory == NULL || needed_entries == 0 || needed_entries > volume->cluster_size / EXFAT_ENTRY_SIZE || offset_out == NULL) {
        return false;
    }

    uint8_t *cluster_buffer = work_get(volume, volume->cluster_size, false);
    if (cluster_buffer == NULL) {
        return false;
    }

    /* Reusing inactive slots before any END in the first sector requires no
     * tail preparation: the legacy preparer cannot modify bytes beyond this
     * run. Keep its complete path for END consumption, growth or uncertainty.
     * Scratch size, transaction cache/invalidation and all writes are unchanged. */
#if defined(SRVROS_EXFAT_HOST_TEST) && defined(SRVROS_EXFAT_SIDECAR_DIRECTORY_OFF)
    (void)scan_directory_inactive_prefix;
#else
    struct exfat_mount *owner=find_mount_for_path(directory->path);
    char private_path[EXFAT_MAX_PATH];
    if(metadata_syncing && owner && &owner->volume==volume &&
       metadata_directory_path(owner,private_path,sizeof(private_path)) &&
       streq(private_path,directory->path) && volume->sector_size>=512 &&
       volume->sector_size<=4096 && volume->cluster_size>16384 &&
       volume->sector_size<volume->cluster_size &&
       needed_entries<=volume->sector_size/EXFAT_ENTRY_SIZE) {
        uint64_t base;
        if(!cluster_offset(volume,directory->first_cluster,&base) ||
           !volume_read(volume,base,cluster_buffer,volume->sector_size)) {
            work_put(volume, cluster_buffer);return false;
        }
        uint64_t offset;
        if(scan_directory_inactive_prefix(cluster_buffer,volume->sector_size,needed_entries,&offset)) {
            *offset_out=base+offset;work_put(volume, cluster_buffer);return true;
        }
    }
#endif

    uint32_t cluster = directory->first_cluster;
    uint32_t previous = 0;
    uint64_t visited = 0;
    bool after_end = false;
    while (cluster >= 2 && cluster < EXFAT_FAT_CHAIN_END && visited++ < volume->cluster_count) {
        uint64_t cluster_base;
        if (!cluster_offset(volume, cluster, &cluster_base) ||
            !volume_read(volume, cluster_base, cluster_buffer, volume->cluster_size)) {
            work_put(volume, cluster_buffer);
            return false;
        }

        if(after_end)for(uint64_t i=0;i<volume->cluster_size;i++)cluster_buffer[i]=0;
        uint64_t free_offset;
        if (scan_directory_cluster_for_free(cluster_buffer,
                volume->cluster_size,
                needed_entries,
                &free_offset)) {
            bool ok=prepare_directory_prefix(volume,directory,cluster,free_offset,needed_entries,cluster_buffer);
            if(ok)*offset_out = cluster_base + free_offset;
            work_put(volume, cluster_buffer);
            return ok;
        }

        for(uint64_t i=0;i<volume->cluster_size;i+=EXFAT_ENTRY_SIZE)
            if(cluster_buffer[i]==EXFAT_ENTRY_END) {after_end=true;break;}
        previous = cluster;
        if (directory->no_fat_chain) {
            if (visited >= directory->allocated_clusters) {
                cluster = EXFAT_FAT_CHAIN_END;
            } else {
                cluster++;
            }
        } else if (!next_cluster(volume, cluster, &cluster)) {
            work_put(volume, cluster_buffer);
            return false;
        }
    }

    if (previous < 2 || needed_entries * EXFAT_ENTRY_SIZE > volume->cluster_size) {
        work_put(volume, cluster_buffer);
        return false;
    }
    uint32_t new_cluster = 0;
    if (!allocate_contiguous_clusters(volume, 1, &new_cluster)) {
        work_put(volume, cluster_buffer);
        return false;
    }
    for (uint64_t i = 0; i < volume->cluster_size; i++) cluster_buffer[i] = 0;
    uint64_t new_cluster_base;
    if (!cluster_offset(volume, new_cluster, &new_cluster_base) ||
        !prepare_growth(volume, new_cluster_base, volume->cluster_size) ||
        !volume_write(volume, new_cluster_base, cluster_buffer, volume->cluster_size) ||
        !volume_flush(volume)) {
        release_created_clusters(volume, new_cluster, 1);
        work_put(volume, cluster_buffer);
        return false;
    }
    if(!prepare_directory_prefix(volume,directory,0,0,0,cluster_buffer)) {
        release_created_clusters(volume,new_cluster,1);work_put(volume, cluster_buffer);return false;
    }
    /* A contiguous directory can grow into a fragmented chain. Materialize its
     * old links before publishing the stream's NoFatChain transition. */
    if (directory->no_fat_chain) {
        for (uint64_t i = 0; i < directory->allocated_clusters; i++) {
            uint32_t c = directory->first_cluster + i;
            uint32_t next = i + 1 == directory->allocated_clusters ? new_cluster : c + 1;
            if (!write_fat_entry(volume, c, next)) { work_put(volume, cluster_buffer); return false; }
        }
    } else if (!write_fat_entry(volume, previous, new_cluster)) {
        work_put(volume, cluster_buffer); return false;
    }
    if (!volume_flush(volume)) { work_put(volume, cluster_buffer); return false; }
    if (directory->file_entry_offset != 0) {
        struct exfat_file descriptor = {
            .volume = volume, .first_cluster = directory->first_cluster,
            .file_entry_offset = directory->file_entry_offset,
            .stream_entry_offset = directory->file_entry_offset + EXFAT_ENTRY_SIZE,
            .secondary_count = directory->secondary_count, .no_fat_chain = false,
        };
        if (!update_file_length(&descriptor, directory->path, directory->data_length + volume->cluster_size)) {
            work_put(volume, cluster_buffer); return false;
        }
        directory->data_length += volume->cluster_size;
    }
    directory->allocated_clusters++;
    directory->no_fat_chain = false;

    *offset_out = new_cluster_base;
    work_put(volume, cluster_buffer);
    return true;
}

static void release_created_clusters(struct exfat_volume *volume, uint32_t first_cluster, uint64_t cluster_count) {
    struct exfat_file scratch = {
        .volume = volume,
        .first_cluster = first_cluster,
        .allocated_clusters = cluster_count,
        .no_fat_chain = true,
    };
    (void)free_file_clusters(&scratch);
}

static bool register_created_file(struct exfat_mount *mount,
    const char *parent,
    uint64_t directory_offset,
    const uint8_t *entries,
    uint64_t name_entry_count) {
    const struct exfat_file_entry *file_entry = (const struct exfat_file_entry *)entries;
    const struct exfat_stream_entry *stream = (const struct exfat_stream_entry *)(entries + EXFAT_ENTRY_SIZE);
    const struct exfat_name_entry *names = (const struct exfat_name_entry *)(entries + EXFAT_ENTRY_SIZE * 2);
    return register_file(mount,
        parent,
        file_entry,
        stream,
        names,
        name_entry_count,
        directory_offset,
        directory_offset + EXFAT_ENTRY_SIZE);
}

static bool read_entry_run(struct exfat_volume *volume, uint64_t offset, uint64_t entry_count, uint8_t *out) {
    if (volume == NULL || out == NULL || entry_count == 0 || entry_count > EXFAT_MAX_FILE_ENTRIES) {
        return false;
    }
    return volume_read(volume, offset, out, entry_count * EXFAT_ENTRY_SIZE);
}

static bool restore_entry_run(struct exfat_volume *volume, uint64_t offset, const uint8_t *entries, uint64_t entry_count) {
    if (volume == NULL || entries == NULL || entry_count == 0 || entry_count > EXFAT_MAX_FILE_ENTRIES) {
        return false;
    }
    return volume_write(volume, offset, entries, entry_count * EXFAT_ENTRY_SIZE);
}

static bool write_deleted_entries(struct exfat_volume *volume, uint64_t file_entry_offset, uint8_t secondary_count) {
    uint64_t entry_count = (uint64_t)secondary_count + 1;
    if (entry_count < 3 || entry_count > EXFAT_MAX_FILE_ENTRIES) {
        return false;
    }

    uint8_t deleted[EXFAT_ENTRY_SIZE * EXFAT_MAX_FILE_ENTRIES];
    uint64_t byte_count = entry_count * EXFAT_ENTRY_SIZE;
    for (uint64_t i = 0; i < byte_count; i++) {
        deleted[i] = 0;
    }
    deleted[0] = EXFAT_ENTRY_FILE & 0x7f;
    deleted[EXFAT_ENTRY_SIZE] = EXFAT_ENTRY_STREAM & 0x7f;
    for (uint64_t i = 2; i < entry_count; i++) {
        deleted[EXFAT_ENTRY_SIZE * i] = EXFAT_ENTRY_NAME & 0x7f;
    }

    /* A relocated rename must persist its replacement before removing the
     * old name. This also orders earlier allocation updates before deletion. */
    if (!volume_flush(volume)) return false;
    return volume_write(volume, file_entry_offset, deleted, byte_count);
}

static bool write_inactive_entry_run(struct exfat_volume *volume, uint64_t offset, uint64_t entry_count) {
    if (entry_count == 0 || entry_count > EXFAT_MAX_FILE_ENTRIES) {
        return true;
    }
    uint8_t deleted[EXFAT_ENTRY_SIZE * EXFAT_MAX_FILE_ENTRIES];
    uint64_t byte_count = entry_count * EXFAT_ENTRY_SIZE;
    for (uint64_t i = 0; i < byte_count; i++) {
        deleted[i] = 0;
    }
    for (uint64_t i = 0; i < entry_count; i++) {
        deleted[i * EXFAT_ENTRY_SIZE] = 0x01;
    }
    return volume_write(volume, offset, deleted, byte_count);
}

static bool write_deleted_entry_set(struct exfat_file *file) {
    return write_deleted_entries(file->volume, file->file_entry_offset, file->secondary_count);
}

static void clear_file_slot(struct exfat_mount *mount, uint64_t index) {
    if(index<mount->first_free_file) mount->first_free_file=index;
    path_slot(mount, index)[0] = '\0';
    uint8_t *file_bytes = (uint8_t *)file_slot(mount, index);
    for (uint64_t i = 0; i < sizeof((*file_slot(mount, index))); i++) {
        file_bytes[i] = 0;
    }

    while (mount->file_count > 0 && path_slot(mount, mount->file_count - 1)[0] == '\0') {
        mount->file_count--;
    }
}

static void clear_directory_slot(struct exfat_mount *mount, uint64_t index) {
    if(index<mount->first_free_dir) mount->first_free_dir=index;
    uint8_t *dir_bytes = (uint8_t *)dir_slot(mount, index);
    for (uint64_t i = 0; i < sizeof((*dir_slot(mount, index))); i++) {
        dir_bytes[i] = 0;
    }

    while (mount->dir_count > 0 && dir_slot(mount, mount->dir_count - 1)->path[0] == '\0') {
        mount->dir_count--;
    }
}

static bool path_is_child_of(const char *path, const char *parent) {
    if (path == NULL || parent == NULL || parent[0] == '\0') {
        return false;
    }
    uint64_t i = 0;
    while (parent[i] != '\0') {
        if (path[i] != parent[i]) {
            return false;
        }
        i++;
    }
    return path[i] == '/';
}

static bool directory_is_empty(const struct exfat_mount *mount, const char *path) {
    for (uint64_t i = 0; i < mount->file_count; i++) {
        if (path_slot(mount, i)[0] != '\0' && path_is_child_of(path_slot(mount, i), path)) {
            return false;
        }
    }
    for (uint64_t i = 0; i < mount->dir_count; i++) {
        if (dir_slot(mount, i)->path[0] != '\0' && path_is_child_of(dir_slot(mount, i)->path, path)) {
            return false;
        }
    }
    return true;
}

static bool build_file_entry_set(uint8_t *entries,
    const char *name,
    uint32_t first_cluster,
    uint64_t data_length,
    uint16_t attributes,
    bool no_fat_chain,
    uint64_t *entry_count_out,
    uint64_t *name_entry_count_out) {
    uint64_t name_length = ascii_length(name);
    uint64_t name_entry_count = (name_length + 14) / 15;
    uint64_t entry_count = 2 + name_entry_count;
    if (name_length == 0 ||
        name_length > 255 ||
        entry_count > EXFAT_MAX_FILE_ENTRIES ||
        entry_count_out == NULL ||
        name_entry_count_out == NULL) {
        return false;
    }

    for (uint64_t i = 0; i < EXFAT_ENTRY_SIZE * entry_count; i++) {
        entries[i] = 0;
    }

    uint8_t *primary = entries;
    uint8_t *stream = entries + EXFAT_ENTRY_SIZE;

    primary[0] = EXFAT_ENTRY_FILE;
    primary[1] = (uint8_t)(entry_count - 1);
    write_u16(primary + 4, attributes);

    stream[0] = EXFAT_ENTRY_STREAM;
    stream[1] = no_fat_chain && data_length != 0 ? 0x03 : 0x01;
    stream[3] = (uint8_t)name_length;
    write_u64(stream + 8, data_length);
    write_u32(stream + 20, first_cluster);
    write_u64(stream + 24, data_length);

    /* exFAT's mandatory ASCII up-case mapping; do not emit unsupported UTF-8
     * bytes as UTF-16 or invent hashes for non-ASCII names. */
    uint16_t name_hash = 0;
    for (uint64_t i = 0; i < name_length; i++) {
        uint8_t c = (uint8_t)name[i];
        if (c < 0x20 || c >= 0x7f || c == '"' || c == '*' || c == '/' ||
            c == ':' || c == '<' || c == '>' || c == '?' || c == '\\' || c == '|') return false;
        uint8_t upper = c >= 'a' && c <= 'z' ? c - ('a' - 'A') : c;
        name_hash = (uint16_t)((name_hash >> 1) | (name_hash << 15));
        name_hash = (uint16_t)(name_hash + upper);
        name_hash = (uint16_t)((name_hash >> 1) | (name_hash << 15)); /* UTF-16 high byte is zero. */
        uint64_t entry_index = i / 15;
        uint64_t slot = i % 15;
        uint8_t *name_entry = entries + EXFAT_ENTRY_SIZE * (2 + entry_index);
        name_entry[0] = EXFAT_ENTRY_NAME;
        write_u16(name_entry + 2 + slot * 2, (uint16_t)name[i]);
    }

    write_u16(stream + 4, name_hash);
    write_u16(primary + 2, entry_set_checksum(entries, entry_count));
    *entry_count_out = entry_count;
    *name_entry_count_out = name_entry_count;
    return true;
}

/* Set creation permissions before any service window after VFS publication.
 * vfs_set_metadata deliberately does not trigger a second metadata transaction;
 * the surrounding mutation persists the initialized metadata below. */
static bool initialize_owner_mode(const char *path,uint64_t mode,uint64_t uid,uint64_t gid) {
    if(mode==UINT64_MAX && uid==0 && gid==0) return true;
    const struct vfs_node *node=vfs_lookup(path);if(!node) return false;
    struct vfs_metadata metadata=node->metadata;
    if(mode!=UINT64_MAX) metadata.mode=(metadata.mode&VFS_MODE_IFMT)|(mode&07777);
    metadata.uid=uid; metadata.gid=gid;
    return vfs_set_metadata(path,&metadata);
}
static bool create_file(const char *path, const uint8_t *data, uint64_t size,uint64_t mode,uint64_t uid,uint64_t gid) {
    const char *name = NULL;
    struct exfat_directory *parent = NULL;
    struct exfat_mount *mount = find_mount_and_parent_directory(path, &parent, &name);
    if (mount == NULL ||
        parent == NULL ||
        name == NULL ||
        !mount_has_file_slot(mount) ||
        mount->volume.image != NULL ||
        vfs_lookup(path) != NULL) {
        return false;
    }

    uint64_t cluster_count = clusters_for_size(&mount->volume, size);
    uint32_t first_cluster = 0;
    bool no_fat_chain = true;
    if (!allocate_clusters(&mount->volume, cluster_count, &first_cluster, &no_fat_chain)) {
        return false;
    }

    struct exfat_file scratch = {
        .volume = &mount->volume,
        .first_cluster = first_cluster,
        .size = size,
        .valid_size = size,
        .allocated_clusters = cluster_count,
        .no_fat_chain = no_fat_chain,
    };
    bool metadata_payload = metadata_syncing && metadata_path_is_internal(mount, path);
    if (!write_file_data(&scratch, data, size, metadata_payload)) {
        (void)free_file_clusters(&scratch);
        return false;
    }

    /* Publish a new name only after its allocation and contents are durable. */
    if (!volume_flush(&mount->volume)) return false;

    uint8_t entries[EXFAT_ENTRY_SIZE * EXFAT_MAX_FILE_ENTRIES];
    uint64_t entry_count;
    uint64_t name_entry_count;
    if (!build_file_entry_set(entries, name, first_cluster, size, 0x20, no_fat_chain, &entry_count, &name_entry_count)) {
        (void)free_file_clusters(&scratch);
        return false;
    }

    uint64_t directory_offset;
    if (!directory_free_offset(&mount->volume, parent, entry_count, &directory_offset)) {
        (void)free_file_clusters(&scratch);
        return false;
    }

    uint8_t old_entries[EXFAT_ENTRY_SIZE * EXFAT_MAX_FILE_ENTRIES];
    if (!read_entry_run(&mount->volume, directory_offset, entry_count, old_entries)) {
        (void)free_file_clusters(&scratch);
        return false;
    }

    if (!volume_write(&mount->volume,
            directory_offset,
            entries,
            entry_count * EXFAT_ENTRY_SIZE)) {
        (void)restore_entry_run(&mount->volume, directory_offset, old_entries, entry_count);
        (void)free_file_clusters(&scratch);
        return false;
    }

    if (!register_created_file(mount, parent->path, directory_offset, entries, name_entry_count)) {
        (void)restore_entry_run(&mount->volume, directory_offset, old_entries, entry_count);
        (void)free_file_clusters(&scratch);
        return false;
    }
    if(!initialize_owner_mode(path,mode,uid,gid)) return false;
    if (!metadata_path_is_internal(mount, path)) {
        bool synced=exfat_sync_mount_metadata(mount);
        if(!synced && (uid || gid)) return false;
    }
    return true;
}

static bool exfat_create_directory_impl(const char *path,uint64_t mode,uint64_t uid,uint64_t gid) {
    const char *name = NULL;
    struct exfat_directory *parent = NULL;
    struct exfat_mount *mount = find_mount_and_parent_directory(path, &parent, &name);
    if (mount == NULL ||
        parent == NULL ||
        name == NULL ||
        used_dirs(mount) >= VFS_MAX_NODES ||
        mount->volume.image != NULL ||
        vfs_lookup(path) != NULL) {
        return false;
    }

    uint32_t first_cluster = 0;
    if (!allocate_contiguous_clusters(&mount->volume, 1, &first_cluster)) {
        return false;
    }

    uint8_t *empty_directory = work_get(&mount->volume, mount->volume.cluster_size, true);
    if (empty_directory == NULL) {
        release_created_clusters(&mount->volume, first_cluster, 1);
        return false;
    }

    struct exfat_file scratch = {
        .volume = &mount->volume,
        .first_cluster = first_cluster,
        .size = mount->volume.cluster_size,
        .valid_size = mount->volume.cluster_size,
        .allocated_clusters = 1,
        .no_fat_chain = true,
    };
    if (!write_file_data(&scratch, empty_directory, mount->volume.cluster_size, true)) {
        work_put(&mount->volume, empty_directory);
        release_created_clusters(&mount->volume, first_cluster, 1);
        return false;
    }
    work_put(&mount->volume, empty_directory);
    if (!volume_flush(&mount->volume)) return false;

    uint8_t entries[EXFAT_ENTRY_SIZE * EXFAT_MAX_FILE_ENTRIES];
    uint64_t entry_count;
    uint64_t name_entry_count;
    if (!build_file_entry_set(entries,
            name,
            first_cluster,
            mount->volume.cluster_size,
            EXFAT_ATTR_DIRECTORY,
            true,
            &entry_count,
            &name_entry_count)) {
        release_created_clusters(&mount->volume, first_cluster, 1);
        return false;
    }
    (void)name_entry_count;

    uint64_t directory_offset;
    if (!directory_free_offset(&mount->volume, parent, entry_count, &directory_offset)) {
        release_created_clusters(&mount->volume, first_cluster, 1);
        return false;
    }

    uint8_t old_entries[EXFAT_ENTRY_SIZE * EXFAT_MAX_FILE_ENTRIES];
    if (!read_entry_run(&mount->volume, directory_offset, entry_count, old_entries)) {
        release_created_clusters(&mount->volume, first_cluster, 1);
        return false;
    }

    if (!volume_write(&mount->volume,
            directory_offset,
            entries,
            entry_count * EXFAT_ENTRY_SIZE)) {
        (void)restore_entry_run(&mount->volume, directory_offset, old_entries, entry_count);
        release_created_clusters(&mount->volume, first_cluster, 1);
        return false;
    }

    bool ok = register_directory(mount,
        path,
        first_cluster,
        true,
        mount->volume.cluster_size,
        directory_offset,
        (uint8_t)(entry_count - 1));
    if (!ok) {
        (void)restore_entry_run(&mount->volume, directory_offset, old_entries, entry_count);
        release_created_clusters(&mount->volume, first_cluster, 1);
        return false;
    }
    if(!initialize_owner_mode(path,mode,uid,gid)) return false;
    if (ok && !metadata_path_is_internal(mount, path)) {
        bool synced=exfat_sync_mount_metadata(mount);
        if(!synced && (uid || gid)) return false;
    }
    return true;
}

static void clear_mount(struct exfat_mount *mount) {
    undo_release(&mount->volume);
    if(mount->block_claim)block_claim_release(mount->block_claim);
    for(uint64_t i=0;i<mount->file_capacity/EXFAT_NODE_BLOCK;i++) kfree(mount->file_blocks[i]);
    for(uint64_t i=0;i<mount->dir_capacity/EXFAT_NODE_BLOCK;i++) kfree(mount->dir_blocks[i]);
    if (mount->volume.work) kfree(mount->volume.work);
    kfree(mount->metadata_buffer);
    kfree(mount->metadata_nodes);
    uint8_t *bytes = (uint8_t *)mount;
    for (uint64_t i = 0; i < sizeof(*mount); i++) {
        bytes[i] = 0;
    }
}

static struct exfat_mount *alloc_mount(void) {
    for (uint64_t i = 0; i < EXFAT_MAX_VOLUMES; i++) {
        if (!mounts[i].used) {
            clear_mount(&mounts[i]);
            mounts[i].used = true;
            return &mounts[i];
        }
    }
    return NULL;
}


static void check_error(struct exfat_check_result *result, const char *mountpoint, const char *message) {
    if (result != NULL) {
        result->errors++;
    }
    console_printf("exfat-check: %s: %s\n", mountpoint != NULL ? mountpoint : "?", message);
}

static void check_file_error(struct exfat_check_result *result,
    const struct exfat_mount *mount,
    const char *path,
    const char *message) {
    if (result != NULL) {
        result->errors++;
    }
    console_printf("exfat-check: %s: %s: %s\n",
        mount != NULL ? mount->mountpoint : "?",
        path != NULL && path[0] != '\0' ? path : "?",
        message);
}

static bool mark_checked_cluster(uint8_t *seen, uint64_t seen_bytes, uint64_t bit_index) {
    if (bit_index / 8 >= seen_bytes) {
        return false;
    }
    uint8_t mask = (uint8_t)(1u << (bit_index % 8));
    bool already_seen = (seen[bit_index / 8] & mask) != 0;
    seen[bit_index / 8] |= mask;
    return !already_seen;
}

static bool checked_cluster_seen(const uint8_t *seen, uint64_t seen_bytes, uint64_t bit_index) {
    if (bit_index / 8 >= seen_bytes) {
        return false;
    }
    return (seen[bit_index / 8] & (uint8_t)(1u << (bit_index % 8))) != 0;
}

static void check_cluster_allocation(struct exfat_check_result *result,
    const struct exfat_mount *mount,
    const char *path,
    const uint8_t *bitmap,
    uint64_t bitmap_bits,
    uint8_t *seen,
    uint64_t seen_bytes,
    uint32_t cluster,
    bool allow_duplicate) {
    uint64_t bit_index = cluster - 2;
    if (bit_index >= bitmap_bits || !bitmap_bit_is_set(bitmap, bit_index)) {
        result->fat_bitmap_mismatches++;
        check_file_error(result, mount, path, "cluster not marked allocated in bitmap");
    }
    if (!mark_checked_cluster(seen, seen_bytes, bit_index) && !allow_duplicate) {
        check_file_error(result, mount, path, "duplicate cluster allocation");
    }
    result->clusters_checked++;
}

static bool file_has_existing_alias(const struct exfat_mount *mount, uint64_t file_index) {
    const struct exfat_file *file = file_slot(mount, file_index);
    for (uint64_t i = 0; i < file_index; i++) {
        const struct exfat_file *other = file_slot(mount, i);
        if (path_slot(mount, i)[0] != '\0' &&
            other->first_cluster == file->first_cluster &&
            other->size == file->size && other->valid_size == file->valid_size &&
            other->no_fat_chain == file->no_fat_chain &&
            other->allocated_clusters == file->allocated_clusters) {
            return true;
        }
    }
    return false;
}

static void check_file_clusters(struct exfat_check_result *result,
    const struct exfat_mount *mount,
    const uint8_t *bitmap,
    uint64_t bitmap_bits,
    uint8_t *seen,
    uint64_t seen_bytes,
    uint64_t file_index) {
    const struct exfat_file *file = file_slot(mount, file_index);
    const char *path = path_slot(mount, file_index);
    uint64_t expected_clusters = clusters_for_size(&mount->volume, file->size);
    uint32_t cluster = file->first_cluster;
    bool alias = file_has_existing_alias(mount, file_index);

    if (path[0] == '\0') {
        return;
    }
    result->files_checked++;

    if (file->volume != &mount->volume) {
        check_file_error(result, mount, path, "volume pointer mismatch");
        return;
    }
    if (file->allocated_clusters != expected_clusters) {
        check_file_error(result, mount, path, "allocated cluster count mismatch");
    }
    if (expected_clusters == 0) {
        return;
    }
    if (cluster < 2 || cluster >= mount->volume.cluster_count + 2) {
        check_file_error(result, mount, path, "first cluster out of range");
        return;
    }

    for (uint64_t i = 0; i < expected_clusters; i++) {
        if (cluster < 2 || cluster >= mount->volume.cluster_count + 2) {
            check_file_error(result, mount, path, "cluster chain left volume");
            return;
        }

        check_cluster_allocation(result, mount, path, bitmap, bitmap_bits, seen, seen_bytes, cluster, alias);

        if (i + 1 >= expected_clusters) {
            if (!file->no_fat_chain) {
                uint32_t next = 0;
                if (!next_cluster(file->volume, cluster, &next)) {
                    check_file_error(result, mount, path, "could not read FAT chain");
                } else if (next < EXFAT_FAT_CHAIN_END) {
                    check_file_error(result, mount, path, "FAT chain longer than file allocation");
                }
            }
            break;
        }
        if (file->no_fat_chain) {
            cluster++;
        } else if (!next_cluster(file->volume, cluster, &cluster)) {
            check_file_error(result, mount, path, "could not read FAT chain");
            return;
        }
    }
}

static void check_directory_clusters(struct exfat_check_result *result,
    const struct exfat_mount *mount,
    const uint8_t *bitmap,
    uint64_t bitmap_bits,
    uint8_t *seen,
    uint64_t seen_bytes,
    uint64_t directory_index) {
    const struct exfat_directory *directory = dir_slot(mount, directory_index);
    const char *path = directory->path;
    uint32_t cluster = directory->first_cluster;
    bool follow_to_end = directory->file_entry_offset == 0 &&
        directory->data_length == 0 &&
        !directory->no_fat_chain;
    uint64_t expected_clusters = follow_to_end ? mount->volume.cluster_count : directory->allocated_clusters;

    if (path[0] == '\0' || expected_clusters == 0) {
        return;
    }
    if (cluster < 2 || cluster >= mount->volume.cluster_count + 2) {
        check_file_error(result, mount, path, "directory first cluster out of range");
        return;
    }

    for (uint64_t i = 0; i < expected_clusters; i++) {
        if (cluster < 2 || cluster >= mount->volume.cluster_count + 2) {
            check_file_error(result, mount, path, "directory chain left volume");
            return;
        }

        check_cluster_allocation(result, mount, path, bitmap, bitmap_bits, seen, seen_bytes, cluster, false);

        if (directory->no_fat_chain) {
            if (i + 1 >= expected_clusters) {
                break;
            }
            cluster++;
            continue;
        }

        uint32_t next = 0;
        if (!next_cluster(&mount->volume, cluster, &next)) {
            check_file_error(result, mount, path, "could not read directory FAT chain");
            return;
        }
        if (follow_to_end) {
            if (next >= EXFAT_FAT_CHAIN_END) {
                break;
            }
            cluster = next;
            continue;
        }
        if (i + 1 >= expected_clusters) {
            if (next < EXFAT_FAT_CHAIN_END) {
                check_file_error(result, mount, path, "directory FAT chain longer than allocation");
            }
            break;
        }
        cluster = next;
    }
}

static void check_system_cluster_range(struct exfat_check_result *result,
    const struct exfat_mount *mount,
    const uint8_t *bitmap,
    uint64_t bitmap_bits,
    uint8_t *seen,
    uint64_t seen_bytes,
    const char *label,
    uint32_t first_cluster,
    uint64_t byte_length) {
    if (first_cluster < 2 || byte_length == 0) {
        return;
    }
    uint64_t clusters = clusters_for_size(&mount->volume, byte_length);
    uint32_t cluster = first_cluster;
    for (uint64_t i = 0; i < clusters; i++) {
        if (cluster < 2 || cluster >= mount->volume.cluster_count + 2) {
            check_file_error(result, mount, label, "system cluster out of range");
            return;
        }
        check_cluster_allocation(result, mount, label, bitmap, bitmap_bits, seen, seen_bytes, cluster, false);
        uint32_t next;
        if (!next_cluster(&mount->volume,cluster,&next) ||
            (i+1==clusters && next<EXFAT_FAT_CHAIN_END)) {
            check_file_error(result,mount,label,"invalid system FAT chain");return;
        }
        cluster=next;
    }
}

static void check_bitmap_leaks(struct exfat_check_result *result,
    const struct exfat_mount *mount,
    const uint8_t *bitmap,
    uint64_t bitmap_bits,
    const uint8_t *seen,
    uint64_t seen_bytes) {
    uint64_t leak_count = 0;
    uint64_t first_leak = 0;
    uint64_t limit = mount->volume.cluster_count < bitmap_bits ? mount->volume.cluster_count : bitmap_bits;
    for (uint64_t bit = 0; bit < limit; bit++) {
        if (bitmap_bit_is_set(bitmap, bit) && !checked_cluster_seen(seen, seen_bytes, bit)) {
            if (leak_count == 0) {
                first_leak = bit + 2;
            }
            leak_count++;
        }
    }
    if (leak_count != 0) {
        result->leaked_clusters += leak_count;
        result->errors++;
        console_printf("exfat-check: %s: leaked allocated clusters=%u first=%u\n",
            mount != NULL ? mount->mountpoint : "?",
            leak_count,
            first_leak);
    }
}

static bool mark_metadata_pages(const struct exfat_volume *v, uint8_t *map,
                                uint64_t offset, uint64_t length) {
    if (!length || offset >= v->image_size || length > v->image_size - offset) return false;
    uint64_t last = (offset + length - 1) / BLOCK_PREPARE_PAGE_BYTES;
    for (uint64_t i = offset / BLOCK_PREPARE_PAGE_BYTES; i <= last; ++i) bitmap_set_bit(map, i);
    return true;
}

/* Capture the validated system streams and directory chains before ordinary
 * files join the ownership map. Only the first boot region's flags change.
 * Include exactly the FAT entries addressable on this volume. */
static bool collect_metadata_pages(const struct exfat_volume *v, const uint8_t *seen, uint8_t *map) {
    if (!mark_metadata_pages(v, map, 106, 2) ||
        !mark_metadata_pages(v, map, v->fat_offset_bytes, ((uint64_t)v->cluster_count + 2) * 4))
        return false;
    for (uint32_t i = 0; i < v->cluster_count; ++i) {
        if (!bitmap_bit_is_set(seen, i)) continue;
        uint64_t offset;
        if (!cluster_offset(v, i + 2, &offset) ||
            !mark_metadata_pages(v, map, offset, v->cluster_size)) return false;
    }
    return true;
}

/* exFAT 5.1/7.1.5: the allocation bitmap, not the FAT, defines whether
 * a cluster is allocated. Linux deletion and exfatprogs recovery can leave
 * stale FAT entries in bitmap-free clusters. Validate every referenced cluster
 * against the bitmap above, and detect unreferenced allocated clusters below;
 * do not interpret an unreferenced free cluster's old FAT value as ownership. */
static bool check_mount(struct exfat_mount *mount, struct exfat_check_result *result,
                        uint8_t *metadata_pages) {
    struct exfat_volume *volume = &mount->volume;
    uint64_t bitmap_bytes = allocation_bitmap_bytes(volume);
    uint64_t bitmap_bits = bitmap_bytes * 8;
    uint64_t seen_bytes = bitmap_bytes;
    uint8_t *bitmap = NULL;
    uint8_t *seen = NULL;
    bool ok = true;

    result->mounts_checked++;
    if (volume->cluster_size == 0 || volume->cluster_count == 0) {
        check_error(result, mount->mountpoint, "invalid cluster geometry");
        return false;
    }
    if (volume->allocation_bitmap_cluster < 2) {
        check_error(result, mount->mountpoint, "missing allocation bitmap");
        return false;
    }
    uint64_t io_bytes=allocation_bitmap_io_bytes(volume);
    if(!io_bytes){check_error(result,mount->mountpoint,"unsupported allocation bitmap size");ok=false;goto out;}
    bitmap = kmalloc(io_bytes);
    seen = kcalloc(seen_bytes == 0 ? 1 : seen_bytes, 1);
    if (bitmap == NULL || seen == NULL) {
        check_error(result, mount->mountpoint, "out of memory");
        ok = false;
        goto out;
    }
    if (!bitmap_transfer(volume,bitmap,NULL,0,io_bytes)) {
        check_error(result, mount->mountpoint, "could not read allocation bitmap");
        ok = false;
        goto out;
    }

    check_system_cluster_range(result,
        mount,
        bitmap,
        bitmap_bits,
        seen,
        seen_bytes,
        "/allocation-bitmap",
        volume->allocation_bitmap_cluster,
        volume->allocation_bitmap_size);
    check_system_cluster_range(result,
        mount,
        bitmap,
        bitmap_bits,
        seen,
        seen_bytes,
        "/upcase-table",
        volume->upcase_table_cluster,
        volume->upcase_table_size);
    for (uint64_t i = 0; i < mount->dir_count; i++) {
        check_directory_clusters(result, mount, bitmap, bitmap_bits, seen, seen_bytes, i);
    }
    if (metadata_pages && !collect_metadata_pages(volume, seen, metadata_pages)) {
        check_error(result, mount->mountpoint, "invalid metadata extent");
        ok = false;
        goto out;
    }
    for (uint64_t i = 0; i < mount->file_count; i++) {
        if (path_slot(mount, i)[0] != '\0') {
            check_file_clusters(result, mount, bitmap, bitmap_bits, seen, seen_bytes, i);
        }
    }
    check_bitmap_leaks(result, mount, bitmap, bitmap_bits, seen, seen_bytes);

    ok = result->errors == 0;

out:
    if (bitmap != NULL) {
        kfree(bitmap);
    }
    if (seen != NULL) {
        kfree(seen);
    }
    return ok;
}

static bool exclusive_range(const char *path,uint64_t bytes,bool single,
    struct block_device **device,uint64_t *offset) {
    uint64_t index;
    if(!path||!device||!offset||!bytes)return false;
    struct exfat_mount *mount=find_mount_and_index_for_file(path,&index);
    if(!mount)return false;
    struct exfat_file *file=file_slot(mount, index);
    struct exfat_volume *v=&mount->volume;
    if(!v->device||v->image||v->write_blocked||v->undo_enabled||v->mutation_depth||v->flags||
       file->volume!=v||file->size!=bytes||!file->allocated_clusters||
       (single&&(file->allocated_clusters!=1||v->cluster_size<bytes))||
       !v->sector_size||bytes%v->sector_size)return false;
    struct exfat_stream_entry stream;
    if(!volume_read(v,file->stream_entry_offset,&stream,sizeof(stream))||
       stream.valid_data_length!=bytes||stream.data_length!=bytes)return false;
    /* The general checker permits VFS aliases. A raw scratch lease must not. */
    for(uint64_t i=0;i<mount->file_count;i++)
        if(i!=index && path_slot(mount, i)[0] && file_slot(mount, i)->first_cluster==file->first_cluster)return false;
    struct exfat_check_result result={0};
    uint64_t start;
    if(!check_mount(mount,&result,NULL)||!cluster_offset(v,file->first_cluster,&start)||
       start%v->sector_size)return false;
    if(!file->no_fat_chain) {
        for(uint64_t i=1;i<file->allocated_clusters;i++) {
            uint32_t next;
            if(!next_cluster(v,file->first_cluster+(uint32_t)i-1,&next)||
               next!=file->first_cluster+i)return false;
        }
    }
    *device=v->device;*offset=start;return true;
}
bool exfat_scratch_range(const char *path,struct block_device **device,uint64_t *offset) {
    struct fs_scope scope;if(!fs_enter(&scope))return false;
    bool ok=exclusive_range(path,4096,true,device,offset);fs_leave(&scope);return ok;
}
bool exfat_exclusive_range(const char *path,uint64_t bytes,
    struct block_device **device,uint64_t *offset) {
    struct fs_scope scope;if(!fs_enter(&scope))return false;
    bool ok=exclusive_range(path,bytes,false,device,offset);fs_leave(&scope);return ok;
}

static bool check_impl(const char *mountpoint, struct exfat_check_result *result) {
    struct exfat_check_result local = {0};
    struct exfat_check_result *out = result != NULL ? result : &local;
    uint8_t *bytes = (uint8_t *)out;
    bool any = false;

    for (uint64_t i = 0; i < sizeof(*out); i++) {
        bytes[i] = 0;
    }

    for (uint64_t i = 0; i < EXFAT_MAX_VOLUMES; i++) {
        if (!mount_matches(&mounts[i], mountpoint)) {
            continue;
        }
        any = true;
        (void)check_mount(&mounts[i], out, NULL);
    }

    if (!any) {
        out->errors++;
        console_printf("exfat-check: no mounted exFAT volume%s%s\n",
            mountpoint != NULL && mountpoint[0] != '\0' ? ": " : "",
            mountpoint != NULL && mountpoint[0] != '\0' ? mountpoint : "");
        return false;
    }
    return out->errors == 0;
}

bool exfat_check(const char *mountpoint,struct exfat_check_result *result) {
    struct fs_scope scope;if(!fs_enter(&scope)) {
        if(result)*result=(struct exfat_check_result){.errors=1};
        return false;
    }
    bool ok=check_impl(mountpoint,result);fs_leave(&scope);return ok;
}

static bool exfat_check_print(const char *mountpoint) {
    struct exfat_check_result result;
    bool ok = exfat_check(mountpoint, &result);
    console_printf("exfat-check: mounts=%u files=%u clusters=%u leaks=%u fat=%u errors=%u %s\n",
        result.mounts_checked,
        result.files_checked,
        result.clusters_checked,
        result.leaked_clusters,
        result.fat_bitmap_mismatches,
        result.errors,
        ok ? "ok" : "failed");
    return ok;
}

static bool mount_is_writable(const struct exfat_mount *mount) {
    struct block_device *device = mount->volume.device;
    struct block_device *parent = block_parent(device);
    return device && !mount->volume.write_blocked && block_device_online(device) &&
           device->write && parent && parent->flush;
}

bool exfat_is_writable(const char *mountpoint) {
    if (!mountpoint) return false;
    for (uint64_t i = 0; i < EXFAT_MAX_VOLUMES; i++) {
        struct exfat_mount *mount = &mounts[i];
        if (mount->used && streq(mount->mountpoint, mountpoint)) {
            return mount_is_writable(mount);
        }
    }
    return false;
}

static bool unmount_impl(const char *mountpoint) {
    if (!valid_mountpoint(mountpoint)) {
        return false;
    }

    for (uint64_t i = 0; i < EXFAT_MAX_VOLUMES; i++) {
        struct exfat_mount *mount = &mounts[i];
        if (!mount->used || !streq(mount->mountpoint, mountpoint)) {
            continue;
        }

        uint64_t removed = vfs_unregister_prefix(mountpoint);
        console_printf("exfat: unmounted %s removed=%u\n", mountpoint, removed);
        clear_mount(mount);
        return true;
    }

    return false;
}

bool exfat_unmount(const char *mountpoint) {
    struct fs_scope scope;if(!fs_enter(&scope))return false;
    bool ok=fs_operations==1 && valid_mountpoint(mountpoint) &&
        !process_has_open_vfs_prefix(mountpoint) && !exfat_stream_busy(mountpoint,true) && unmount_impl(mountpoint);
    fs_leave(&scope);return ok;
}

static bool exfat_write_file_impl(const char *path, const struct append_plan *plan, uint64_t size,uint64_t mode,uint64_t uid,uint64_t gid) {
    if (path == NULL || (plan->data == NULL && size != 0)) {
        return false;
    }

    if (find_file(path) != NULL) {
        return overwrite_file(path, plan, size);
    }
    return create_file(path, plan->data, size,mode,uid,gid);
}

static bool exfat_delete_file_impl(const char *path) {
    uint64_t index = 0;
    struct exfat_mount *mount = find_mount_and_index_for_file(path, &index);
    if (mount == NULL || mount->volume.image != NULL) {
        return false;
    }
    bool internal_path = metadata_path_is_internal(mount, path);

    struct exfat_file *file = file_slot(mount, index);
    struct exfat_file old_file = *file;
    uint64_t entry_count = (uint64_t)file->secondary_count + 1;
    uint8_t old_entries[EXFAT_ENTRY_SIZE * EXFAT_MAX_FILE_ENTRIES];
    if (!read_entry_run(&mount->volume, file->file_entry_offset, entry_count, old_entries)) {
        return false;
    }

    if (!write_deleted_entry_set(file)) {
        return false;
    }

    if (!volume_flush(&mount->volume)) return false;
    if (!vfs_unregister_path(path)) {
        (void)restore_entry_run(&mount->volume, old_file.file_entry_offset, old_entries, entry_count);
        return false;
    }

    clear_file_slot(mount, index);
    if (!free_file_clusters(&old_file)) return false;
    if (!internal_path) {
        (void)exfat_sync_mount_metadata(mount);
    }
    return true;
}

static bool exfat_delete_directory_impl(const char *path) {
    uint64_t index = 0;
    struct exfat_mount *mount = find_mount_and_index_for_directory(path, &index);
    if (mount == NULL ||
        mount->volume.image != NULL ||
        streq(path, mount->mountpoint) ||
        !directory_is_empty(mount, path)) {
        return false;
    }

    struct exfat_directory *directory = dir_slot(mount, index);
    bool internal_path = metadata_path_is_internal(mount, path);
    struct exfat_directory old_directory = *directory;
    uint64_t entry_count = (uint64_t)directory->secondary_count + 1;
    uint8_t old_entries[EXFAT_ENTRY_SIZE * EXFAT_MAX_FILE_ENTRIES];
    if (!read_entry_run(&mount->volume, directory->file_entry_offset, entry_count, old_entries)) {
        return false;
    }

    if (!write_deleted_entries(&mount->volume,
            directory->file_entry_offset,
            directory->secondary_count)) {
        return false;
    }

    struct exfat_file scratch = {
        .volume = &mount->volume,
        .first_cluster = directory->first_cluster,
        .allocated_clusters = directory->allocated_clusters,
        .no_fat_chain = directory->no_fat_chain,
    };
    if (!volume_flush(&mount->volume)) return false;
    if (!vfs_unregister_path(path)) {
        (void)restore_entry_run(&mount->volume, old_directory.file_entry_offset, old_entries, entry_count);
        return false;
    }
    clear_directory_slot(mount, index);
    if (!free_file_clusters(&scratch)) return false;
    if (!internal_path) {
        (void)exfat_sync_mount_metadata(mount);
    }
    return true;
}

static bool rename_file_in_mount(struct exfat_mount *mount,
    uint64_t index,
    const char *old_path,
    const char *new_path) {
    struct exfat_directory *parent = NULL;
    const char *name = NULL;
    struct vfs_metadata metadata;
    bool have_metadata = vfs_stat(old_path, &metadata, NULL, NULL);
    struct exfat_mount *new_mount = find_mount_and_parent_directory(new_path, &parent, &name);
    if (new_mount != mount || parent == NULL || name == NULL || vfs_lookup(new_path) != NULL) {
        return false;
    }

    struct exfat_directory *old_parent=NULL;
    const char *old_name=NULL;
    if(find_mount_and_parent_directory(old_path,&old_parent,&old_name)!=mount || !old_parent) return false;
    struct exfat_file *file = file_slot(mount, index);
    uint8_t entries[EXFAT_ENTRY_SIZE * EXFAT_MAX_FILE_ENTRIES];
    uint64_t entry_count;
    uint64_t name_entry_count;
    if (!build_file_entry_set(entries,
            name,
            file->first_cluster,
            file->size,
            0x20,
            file->no_fat_chain,
            &entry_count,
            &name_entry_count)) {
        return false;
    }

    /* Renaming does not initialize the allocation's unwritten tail. */
    write_u64(entries + EXFAT_ENTRY_SIZE + 8, file->valid_size);
    write_u16(entries + 2, entry_set_checksum(entries, entry_count));

    uint64_t old_entry_count = (uint64_t)file->secondary_count + 1;
    uint64_t old_directory_offset = file->file_entry_offset;
    uint64_t directory_offset = file->file_entry_offset;
    /* Entry width alone says nothing about its parent directory. Moving even
     * a shorter name must allocate a record in the destination directory. */
    bool relocate=parent!=old_parent || entry_count>old_entry_count;
    uint8_t old_entries[EXFAT_ENTRY_SIZE * EXFAT_MAX_FILE_ENTRIES];
    uint8_t displaced_entries[EXFAT_ENTRY_SIZE * EXFAT_MAX_FILE_ENTRIES];
    if (!read_entry_run(&mount->volume, old_directory_offset, old_entry_count, old_entries)) {
        return false;
    }
    if (relocate) {
        if (!directory_free_offset(&mount->volume, parent, entry_count, &directory_offset)) {
            return false;
        }
        if (!read_entry_run(&mount->volume, directory_offset, entry_count, displaced_entries)) {
            return false;
        }
    } else if (!read_entry_run(&mount->volume, directory_offset, old_entry_count, displaced_entries)) {
        return false;
    }

    if (!volume_write(&mount->volume, directory_offset, entries, entry_count * EXFAT_ENTRY_SIZE)) {
        if (relocate) {
            (void)restore_entry_run(&mount->volume, directory_offset, displaced_entries, entry_count);
        } else {
            (void)restore_entry_run(&mount->volume, old_directory_offset, old_entries, old_entry_count);
        }
        return false;
    }
    if (!relocate && entry_count < old_entry_count) {
        uint64_t extra_offset = directory_offset + entry_count * EXFAT_ENTRY_SIZE;
        if (!write_inactive_entry_run(&mount->volume,
                extra_offset,
                old_entry_count - entry_count)) {
            (void)restore_entry_run(&mount->volume, old_directory_offset, old_entries, old_entry_count);
            return false;
        }
    } else if (relocate) {
        if (!write_deleted_entry_set(file)) {
            (void)restore_entry_run(&mount->volume, directory_offset, displaced_entries, entry_count);
            return false;
        }
    }

    if (!vfs_unregister_path(old_path)) {
        if (relocate) {
            (void)restore_entry_run(&mount->volume, directory_offset, displaced_entries, entry_count);
            (void)restore_entry_run(&mount->volume, old_directory_offset, old_entries, old_entry_count);
        } else {
            (void)restore_entry_run(&mount->volume, old_directory_offset, old_entries, old_entry_count);
        }
        return false;
    }
    char old_path_copy[EXFAT_MAX_PATH];
    copy_cstr(old_path_copy, sizeof(old_path_copy), path_slot(mount, index));
    uint64_t old_file_entry_offset = file->file_entry_offset;
    uint64_t old_stream_entry_offset = file->stream_entry_offset;
    uint8_t old_secondary_count = file->secondary_count;
    file->file_entry_offset = directory_offset;
    file->stream_entry_offset = directory_offset + EXFAT_ENTRY_SIZE;
    file->secondary_count = (uint8_t)(entry_count - 1);
    copy_cstr(path_slot(mount, index), EXFAT_MAX_PATH, new_path);
    bool ok = vfs_register_file_with_metadata(path_slot(mount, index),
        file->size,
        file,
        exfat_read_all,
        exfat_release_data,
        have_metadata ? &metadata : NULL);
    if (ok) {
        (void)exfat_sync_mount_metadata(mount);
        return true;
    }

    if (relocate) {
        (void)restore_entry_run(&mount->volume, directory_offset, displaced_entries, entry_count);
        (void)restore_entry_run(&mount->volume, old_directory_offset, old_entries, old_entry_count);
    } else {
        (void)restore_entry_run(&mount->volume, old_directory_offset, old_entries, old_entry_count);
    }
    file->file_entry_offset = old_file_entry_offset;
    file->stream_entry_offset = old_stream_entry_offset;
    file->secondary_count = old_secondary_count;
    copy_cstr(path_slot(mount, index), EXFAT_MAX_PATH, old_path_copy);
    (void)vfs_register_file_with_metadata(path_slot(mount, index),
        file->size,
        file,
        exfat_read_all,
        exfat_release_data,
        have_metadata ? &metadata : NULL);
    return false;
}

static bool rename_empty_directory_in_mount(struct exfat_mount *mount,
    uint64_t index,
    const char *old_path,
    const char *new_path) {
    if (!directory_is_empty(mount, old_path)) {
        return false;
    }

    struct exfat_directory *parent = NULL;
    const char *name = NULL;
    struct vfs_metadata metadata;
    bool have_metadata = vfs_stat(old_path, &metadata, NULL, NULL);
    struct exfat_mount *new_mount = find_mount_and_parent_directory(new_path, &parent, &name);
    if (new_mount != mount || parent == NULL || name == NULL || vfs_lookup(new_path) != NULL) {
        return false;
    }

    struct exfat_directory *old_parent=NULL;
    const char *old_name=NULL;
    if(find_mount_and_parent_directory(old_path,&old_parent,&old_name)!=mount || !old_parent) return false;
    struct exfat_directory *directory = dir_slot(mount, index);
    uint8_t entries[EXFAT_ENTRY_SIZE * EXFAT_MAX_FILE_ENTRIES];
    uint64_t entry_count;
    uint64_t name_entry_count;
    if (!build_file_entry_set(entries,
            name,
            directory->first_cluster,
            directory->data_length,
            EXFAT_ATTR_DIRECTORY,
            directory->no_fat_chain,
            &entry_count,
            &name_entry_count)) {
        return false;
    }
    (void)name_entry_count;

    uint64_t old_entry_count = (uint64_t)directory->secondary_count + 1;
    uint64_t old_directory_offset = directory->file_entry_offset;
    uint64_t directory_offset = directory->file_entry_offset;
    /* Entry width alone says nothing about its parent directory. Moving even
     * a shorter name must allocate a record in the destination directory. */
    bool relocate=parent!=old_parent || entry_count>old_entry_count;
    uint8_t old_entries[EXFAT_ENTRY_SIZE * EXFAT_MAX_FILE_ENTRIES];
    uint8_t displaced_entries[EXFAT_ENTRY_SIZE * EXFAT_MAX_FILE_ENTRIES];
    if (!read_entry_run(&mount->volume, old_directory_offset, old_entry_count, old_entries)) {
        return false;
    }
    if (relocate) {
        if (!directory_free_offset(&mount->volume, parent, entry_count, &directory_offset)) {
            return false;
        }
        if (!read_entry_run(&mount->volume, directory_offset, entry_count, displaced_entries)) {
            return false;
        }
    } else if (!read_entry_run(&mount->volume, directory_offset, old_entry_count, displaced_entries)) {
        return false;
    }

    if (!volume_write(&mount->volume, directory_offset, entries, entry_count * EXFAT_ENTRY_SIZE)) {
        if (relocate) {
            (void)restore_entry_run(&mount->volume, directory_offset, displaced_entries, entry_count);
        } else {
            (void)restore_entry_run(&mount->volume, old_directory_offset, old_entries, old_entry_count);
        }
        return false;
    }
    if (!relocate && entry_count < old_entry_count) {
        uint64_t extra_offset = directory_offset + entry_count * EXFAT_ENTRY_SIZE;
        if (!write_inactive_entry_run(&mount->volume,
                extra_offset,
                old_entry_count - entry_count)) {
            (void)restore_entry_run(&mount->volume, old_directory_offset, old_entries, old_entry_count);
            return false;
        }
    } else if (relocate) {
        if (!write_deleted_entries(&mount->volume,
                old_directory_offset,
                directory->secondary_count)) {
            (void)restore_entry_run(&mount->volume, directory_offset, displaced_entries, entry_count);
            return false;
        }
    }

    if (!vfs_unregister_path(old_path)) {
        if (relocate) {
            (void)restore_entry_run(&mount->volume, directory_offset, displaced_entries, entry_count);
            (void)restore_entry_run(&mount->volume, old_directory_offset, old_entries, old_entry_count);
        } else {
            (void)restore_entry_run(&mount->volume, old_directory_offset, old_entries, old_entry_count);
        }
        return false;
    }
    char old_path_copy[EXFAT_MAX_PATH];
    copy_cstr(old_path_copy, sizeof(old_path_copy), directory->path);
    uint64_t old_file_entry_offset = directory->file_entry_offset;
    uint8_t old_secondary_count = directory->secondary_count;
    directory->file_entry_offset = directory_offset;
    directory->secondary_count = (uint8_t)(entry_count - 1);
    copy_cstr(directory->path, sizeof(directory->path), new_path);
    bool ok = vfs_register_directory_with_metadata(directory->path, have_metadata ? &metadata : NULL);
    if (ok) {
        (void)exfat_sync_mount_metadata(mount);
        return true;
    }

    if (relocate) {
        (void)restore_entry_run(&mount->volume, directory_offset, displaced_entries, entry_count);
        (void)restore_entry_run(&mount->volume, old_directory_offset, old_entries, old_entry_count);
    } else {
        (void)restore_entry_run(&mount->volume, old_directory_offset, old_entries, old_entry_count);
    }
    directory->file_entry_offset = old_file_entry_offset;
    directory->secondary_count = old_secondary_count;
    copy_cstr(directory->path, sizeof(directory->path), old_path_copy);
    (void)vfs_register_directory_with_metadata(directory->path, have_metadata ? &metadata : NULL);
    return false;
}

static bool exfat_rename_impl(const char *old_path, const char *new_path) {
    if (old_path == NULL ||
        new_path == NULL ||
        old_path[0] == '\0' ||
        new_path[0] == '\0' ||
        vfs_lookup(new_path) != NULL) {
        return false;
    }

    uint64_t index = 0;
    struct exfat_mount *mount = find_mount_and_index_for_file(old_path, &index);
    if (mount != NULL && mount->volume.image == NULL) {
        return rename_file_in_mount(mount, index, old_path, new_path);
    }

    mount = find_mount_and_index_for_directory(old_path, &index);
    if (mount != NULL && mount->volume.image == NULL && !streq(old_path, mount->mountpoint)) {
        return rename_empty_directory_in_mount(mount, index, old_path, new_path);
    }
    return false;
}

static bool statfs_impl(const char *path, struct fs_info *info) {
    if (path == NULL || info == NULL) {
        return false;
    }

    struct exfat_mount *mount = find_mount_for_path(path);
    if (mount == NULL ||
        mount->volume.cluster_size == 0 ||
        mount->volume.cluster_count == 0 ||
        mount->volume.allocation_bitmap_cluster < 2) {
        return false;
    }

    struct exfat_volume *volume = &mount->volume;
    uint64_t bitmap_offset = 0;
    uint64_t bitmap_bytes = volume->allocation_bitmap_size;
    if (!cluster_offset(volume, volume->allocation_bitmap_cluster, &bitmap_offset) || bitmap_bytes == 0) {
        return false;
    }

    uint8_t *buffer = kmalloc(volume->cluster_size);
    if (buffer == NULL) {
        return false;
    }

    uint64_t used_clusters = 0;
    uint64_t bit_base = 0;
    uint64_t remaining_bytes = bitmap_bytes;
    uint64_t offset = bitmap_offset;
    uint32_t cluster = volume->allocation_bitmap_cluster;
    while (remaining_bytes > 0 && bit_base < volume->cluster_count) {
        uint64_t chunk = remaining_bytes < volume->cluster_size ? remaining_bytes : volume->cluster_size;
        if (!volume_read(volume, offset, buffer, chunk)) {
            kfree(buffer);
            return false;
        }

        uint64_t bits = chunk * 8;
        if (bits > volume->cluster_count - bit_base) {
            bits = volume->cluster_count - bit_base;
        }
        used_clusters += count_used_bitmap_bits(buffer, 0, bits);
        bit_base += bits;
        remaining_bytes -= chunk;
        if (remaining_bytes && (!next_cluster(volume,cluster,&cluster) ||
            !cluster_offset(volume,cluster,&offset))) { kfree(buffer);return false; }
    }
    kfree(buffer);

    if (used_clusters > volume->cluster_count) {
        used_clusters = volume->cluster_count;
    }

    for (uint64_t i = 0; i < sizeof(*info); i++) {
        ((uint8_t *)info)[i] = 0;
    }
    info->block_size = volume->cluster_size;
    info->blocks = volume->cluster_count;
    info->blocks_free = volume->cluster_count - used_clusters;
    info->blocks_available = info->blocks_free;
    info->files = used_files(mount) + used_dirs(mount);
    info->files_free = vfs_free_nodes();

    const char *fs = "exfat";
    uint64_t i = 0;
    while (fs[i] != '\0' && i + 1 < sizeof(info->filesystem)) {
        info->filesystem[i] = fs[i];
        i++;
    }
    info->filesystem[i] = '\0';

    i = 0;
    while (mount->mountpoint[i] != '\0' && i + 1 < sizeof(info->mountpoint)) {
        info->mountpoint[i] = mount->mountpoint[i];
        i++;
    }
    info->mountpoint[i] = '\0';
    return true;
}

bool exfat_statfs(const char *path,struct fs_info *info) {
    struct fs_scope scope;if(!fs_enter(&scope))return false;
    bool ok=statfs_impl(path,info);fs_leave(&scope);return ok;
}

/* Validate untrusted geometry before shifts, allocation, scanning or writes.
 * Only the single-FAT format is supported; TexFAT needs active-table handling.
 * Use the declared volume extent, not any trailing bytes on its backing device. */
static bool volume_from_boot(const struct exfat_boot_sector *boot, uint64_t backing_size,
    struct exfat_volume *volume) {
    if (boot->bytes_per_sector_shift < 9 || boot->bytes_per_sector_shift > 12 ||
        boot->sectors_per_cluster_shift > 25 - boot->bytes_per_sector_shift ||
        boot->number_of_fats != 1 || (boot->volume_flags & 1) ||
        boot->filesystem_revision != 0x100) return false;
    uint64_t sector = 1ull << boot->bytes_per_sector_shift;
    uint64_t sectors_per_cluster = 1ull << boot->sectors_per_cluster_shift;
    uint64_t count = boot->cluster_count;
    uint64_t fat_end = (uint64_t)boot->fat_offset + boot->fat_length;
    uint64_t heap_end = (uint64_t)boot->cluster_heap_offset + count * sectors_per_cluster;
    if (boot->volume_length < (1u << 20) / sector ||
        boot->volume_length > backing_size / sector ||
        !count || count > 0xfffffff5u || boot->root_directory_cluster < 2 ||
        boot->root_directory_cluster >= count + 2 || boot->fat_offset < 24 ||
        (uint64_t)boot->fat_length * sector < (count + 2) * sizeof(uint32_t) ||
        fat_end > boot->cluster_heap_offset || heap_end > boot->volume_length) return false;
    *volume = (struct exfat_volume){
        .image_size = boot->volume_length * sector, .serial = boot->volume_serial_number,
        .sector_size = sector, .sectors_per_cluster = sectors_per_cluster,
        .cluster_size = sector * sectors_per_cluster,
        .fat_offset_bytes = (uint64_t)boot->fat_offset * sector,
        .cluster_heap_offset_bytes = (uint64_t)boot->cluster_heap_offset * sector,
        .cluster_count = boot->cluster_count, .root_directory_cluster = boot->root_directory_cluster,
        .flags = boot->volume_flags, .write_blocked = (boot->volume_flags & 6u) != 0,
    };
    return true;
}

/* Validate complete boot regions in bounded stack chunks. Geometry is not
 * trusted until its checksum (every repeated checksum word) has been checked. */
static bool read_boot_region(struct exfat_volume *source,uint64_t base,
    unsigned expected_shift,struct exfat_boot_sector *boot,struct exfat_volume *volume) {
    if (!volume_read(source,base,boot,sizeof(*boot)) ||
        boot->bytes_per_sector_shift!=expected_shift ||
        !streqn((const char *)boot->jump_boot,"\xeb\x76\x90",3) ||
        !streqn(boot->filesystem_name,"EXFAT   ",8) || boot->boot_signature!=0xaa55 ||
        (boot->percent_in_use>100 && boot->percent_in_use!=255) ||
        !volume_from_boot(boot,source->image_size,volume)) return false;
    for (unsigned i=0;i<sizeof(boot->must_be_zero);i++) if(boot->must_be_zero[i])return false;
    uint64_t sector=volume->sector_size;
    if (base>source->image_size || 12*sector>source->image_size-base) return false;
    uint32_t sum=0;
    for (uint64_t off=0;off<12*sector;off+=512) {
        uint8_t buffer[512];
        if(off==0) {
            /* Checksum the exact header used for geometry, not a later read. */
            const uint8_t *header=(const void *)boot;
            for(unsigned i=0;i<sizeof(buffer);i++)buffer[i]=header[i];
        } else if(!volume_read(source,base+off,buffer,sizeof(buffer)))return false;
        if(off<11*sector) {
            for(unsigned i=0;i<512;i++) {
                uint64_t at=off+i;
                if(at==106 || at==107 || at==112)continue;
                sum=(sum>>1)|(sum<<31);sum+=buffer[i];
            }
            if(off==9*sector && streqn((const char *)buffer,"SrvrOS-undo-v001",16)) {
                volume->undo_enabled=true;
                volume->undo_version=read_u32(buffer+16);
            }
            uint64_t number=off/sector;
            if(number>=1 && number<=8 && (off+512)%sector==0 &&
                read_u32(buffer+508)!=0xaa550000)return false;
        } else {
            for(unsigned i=0;i<512;i+=4)if(read_u32(buffer+i)!=sum)return false;
        }
    }
    return true;
}

static bool same_boot_geometry(const struct exfat_boot_sector *a,const struct exfat_boot_sector *b) {
    const uint8_t *x=(const void *)a,*y=(const void *)b;
    for(unsigned i=64;i<=110;i++)if(i!=106 && i!=107 && x[i]!=y[i])return false;
    return true;
}

static bool select_boot(struct exfat_volume *source,struct exfat_volume *volume) {
    struct exfat_boot_sector header,main,backup;
    struct exfat_volume primary,secondary;
    bool have_main=volume_read(source,0,&header,sizeof(header)) &&
        header.bytes_per_sector_shift>=9 && header.bytes_per_sector_shift<=12 &&
        read_boot_region(source,0,header.bytes_per_sector_shift,&main,&primary);
    if(have_main) {
        bool have_backup=read_boot_region(source,12*primary.sector_size,
            main.bytes_per_sector_shift,&backup,&secondary);
        *volume=primary;
        /* Backup flags are stale. Only a valid primary can authorize writes;
         * damaged or conflicting backups require offline inspection. */
        bool agree=have_backup && same_boot_geometry(&main,&backup) &&
            primary.undo_enabled==secondary.undo_enabled && primary.undo_version==secondary.undo_version;
        if(!agree)volume->write_blocked=true;
        if(primary.undo_enabled || (have_backup && secondary.undo_enabled)) {
            bool large=primary.undo_version==2;
            bool valid=agree && !secondary.flags && primary.image_size==source->image_size &&
                (large ? primary.fat_offset_bytes>=undo_start(&primary)+8u*1024*1024 :
                 !primary.undo_version && primary.sector_size==UNDO_SECTOR &&
                 primary.fat_offset_bytes==undo_start(&primary)+1024u*1024);
            if(!valid || primary.flags)volume->write_blocked=true;
            if(primary.flags & 2u) {
                if(!valid || primary.flags!=2 || !source->device)return false;
                volume->undo_pending=true;
            }
        }
        return true;
    }
    unsigned found=0;
    /* Do not trust a damaged primary's sector-size byte to locate its backup. */
    for(unsigned shift=9;shift<=12;shift++) {
        if(read_boot_region(source,12ull*(1ull<<shift),shift,&backup,&secondary)) {
            *volume=secondary;found++;
        }
    }
    if(found!=1 || volume->undo_enabled)return false;
    volume->write_blocked=true;
    return true; /* Read-only fallback, without repairing or replaying metadata. */
}

static bool mount_image_impl(const char *mountpoint, const uint8_t *image, uint64_t image_size) {
    if (!valid_mountpoint(mountpoint) || image == NULL || image_size < sizeof(struct exfat_boot_sector)) {
        return false;
    }
    if (mountpoint_in_use(mountpoint)) {
        console_printf("exfat: mountpoint busy: %s\n", mountpoint);
        return false;
    }

    struct exfat_volume source={.image=image,.image_size=image_size},volume;
    if (!select_boot(&source,&volume)) return false;
    struct exfat_mount *mount = alloc_mount();
    if (mount == NULL) {
        console_write("exfat: mount table full\n");
        return false;
    }

    mount->volume = volume;
    mount->volume.image = image;
    remember_mountpoint(mount, mountpoint);
    fs_bind_vfs();

    if (!scan_root_directory(mount)) {
        console_write("exfat: failed to scan root directory\n");
        vfs_unregister_prefix(mountpoint);
        clear_mount(mount);
        return false;
    }
    (void)load_mount_metadata(mount, EXFAT_ADMIT_LEGACY);

    console_printf("exfat: mounted %s files=%u cluster=%u bytes\n",
        mountpoint,
        mount->file_count,
        mount->volume.cluster_size);
    mount->ready=true;
    return true;
}

#ifdef SRVROS_EXFAT_HOST_TEST
/* Private native-inspector mode. Never compiled into the OS. */
static bool host_inspection_readonly;
#endif

/* Prepay a small amount of namespace growth and the sidecar serializer
 * while admission can still fail without touching the medium. VFS slots
 * remain shared. Each mutation rechecks capacity before dirty marking. */
static bool reserve_live_work(struct exfat_mount *mount) {
    struct exfat_volume *v = &mount->volume;
    uint64_t extra = vfs_free_nodes();
    if (extra > 16) extra = 16;
    uint64_t bytes = v->cluster_size;
    if (bytes < 16384) bytes = 16384;
    if (bytes < allocation_bitmap_io_bytes(v)) bytes = allocation_bitmap_io_bytes(v);
    if (bytes > EXFAT_READ_CACHE_BYTES) bytes = EXFAT_READ_CACHE_BYTES;
    v->work = kmalloc(2 * bytes);
    if (!v->work) return false;
    v->work_bytes = bytes;
    return reserve_tables(mount, mount->file_count + extra, mount->dir_count + extra) &&
        reserve_metadata(mount, used_files(mount) + used_dirs(mount) + extra) &&
        vfs_reserve_nodes(extra);
}

static bool mount_block_device(const char *mountpoint, struct block_device *device,
    uint64_t claim, enum exfat_admission admission, bool boot_image) {
    /* Keep replay authority separate from the metadata policy. For an
     * installed system, enforce that policy on the private pre-update view
     * before the first recovery write, including full login metadata. */
    bool installed=admission==EXFAT_ADMIT_ROOT || admission==EXFAT_ADMIT_ROOT_AUTH;
    bool allow_replay=!boot_image && (installed || admission==EXFAT_ADMIT_LEGACY);
    if(installed)admission=admission==EXFAT_ADMIT_ROOT_AUTH?EXFAT_ADMIT_AUTH:EXFAT_ADMIT_CLEAN;
    if(admission==EXFAT_ADMIT_PROBE)admission=EXFAT_ADMIT_LEGACY;
    bool clean = admission != EXFAT_ADMIT_LEGACY;
    bool inspect = admission == EXFAT_ADMIT_INSPECT;
    uint64_t size = block_device_size(device);
    if (!valid_mountpoint(mountpoint) || device == NULL || size < sizeof(struct exfat_boot_sector)) {
        return false;
    }
    if (mountpoint_in_use(mountpoint)) {
        console_printf("exfat: mountpoint busy: %s\n", mountpoint);
        return false;
    }

    for (uint64_t i = 0; i < EXFAT_MAX_VOLUMES; i++) {
        if (mounts[i].used && mounts[i].volume.device == device) {
            console_write("exfat: device already mounted\n");
            return false;
        }
    }

    struct exfat_volume source={.device=device,.image_size=size},volume;
    if (!select_boot(&source,&volume)) return false;
    struct exfat_mount *mount = alloc_mount();
    if (mount == NULL) {
        console_write("exfat: mount table full\n");
        return false;
    }

    mount->volume = volume;
    mount->volume.device = device;
    mount->block_claim = claim;
    mount->boot_image = boot_image;
    mount->portable = admission==EXFAT_ADMIT_MEDIA;
    uint8_t *metadata_pages = NULL;
    bool supported=!mount->portable && device->block_size>=UNDO_SECTOR &&
        volume.sector_size%device->block_size==0 && !device->reclaim &&
        !device->begin_growth && !device->prepare_metadata && !device->prepare_growth;
    if (volume.undo_enabled && !supported)mount->volume.write_blocked=true;
    if (volume.undo_pending) {
        struct block_device *parent=block_parent(device);
        if(!allow_replay || !supported || !block_device_online(device) || !device->write ||
           !parent || !parent->flush || !undo_load(&mount->volume)) {
            if(allow_replay)console_printf("exfat: cannot validate undo log or device on %s\n",mountpoint);
            clear_mount(mount);
            return false;
        }
        /* Only the private scan sees the old bytes until graph and sidecar
         * checks pass. There are no recovery writes on a validation failure. */
        mount->volume.write_blocked=false;
    }
    remember_mountpoint(mount, mountpoint);
    fs_bind_vfs();

    if (!scan_root_directory(mount)) {
        console_write("exfat: failed to scan block root directory\n");
        vfs_unregister_prefix(mountpoint);
        clear_mount(mount);
        return false;
    }
    /* Before sidecar recovery or any user mutation, establish allocation
     * ownership. Unsupported or inconsistent media remains available read-only. */
    uint64_t pages = 1 + (size - 1) / BLOCK_PREPARE_PAGE_BYTES;
    if (!mount->volume.write_blocked) {
        if (clean && !inspect && !mount->portable && device->prepare_metadata) {
            metadata_pages = kcalloc((pages + 7) / 8, 1);
            if (!metadata_pages) goto no_backing;
        }
        struct exfat_check_result check = {0};
        if (!check_mount(mount, &check, metadata_pages)) mount->volume.write_blocked = true;
    }
#ifdef SRVROS_EXFAT_HOST_TEST
    /* Legacy metadata loading must return before parsing/replaying sidecars.
     * The diagnostic caller also supplies no write/flush capabilities. */
    if (host_inspection_readonly) mount->volume.write_blocked = true;
#endif
    if (mount->volume.write_blocked)
        console_printf("exfat: %s requires filesystem recovery or unsupported bitmap; writes disabled\n", mountpoint);
    struct block_device *parent = block_parent(device);
    /* Portable media must not import identities or create path-keyed
     * .srvros sidecars. A managed disk belongs to its original workspace.
     * Leave it read-only, including any pending recovery files. */
    if (mount->portable) {
        char directory[EXFAT_MAX_PATH];
        if (!metadata_directory_path(mount,directory,sizeof directory) ||
            vfs_ascii_name_conflicts(directory,NULL) || !device->write || !parent || !parent->flush)
            mount->volume.write_blocked=true;
    }
    if (clean && !block_device_online(device)) goto reject;
    if (inspect) {
        /* S3 inspects a clean allocation graph with both layers read-only.
         * Never import sidecars or prepare backing for this temporary mount. */
        if (!parent || device->write || device->flush || parent->write || parent->flush ||
            mount->volume.flags || mount->volume.write_blocked) goto reject;
        mount->volume.write_blocked = true;
    } else if (clean && !mount->portable &&
        (mount->volume.write_blocked || !device->write || !parent || !parent->flush ||
         !load_mount_metadata(mount, admission))) goto reject;
    /* Clean admission never replays a sidecar. Prepare only after all
     * validation has passed and before publishing the writable mount. */
    if (metadata_pages) {
        /* Up to 128 KiB of replacement data and two directory clusters.
         * Bound the reserve even for unusual live volume geometries. */
        uint64_t cluster = mount->volume.cluster_size;
        if (cluster > EXFAT_READ_CACHE_BYTES) cluster = EXFAT_READ_CACHE_BYTES;
        uint64_t spares = (128 * 1024 + 2 * cluster + BLOCK_PREPARE_PAGE_BYTES - 1) /
                          BLOCK_PREPARE_PAGE_BYTES;
        if (!reserve_live_work(mount) ||
            !device->prepare_metadata(device, metadata_pages, pages, spares)) goto no_backing;
        console_printf("exfat: reserved %u growth pages and %u work bytes on %s\n",
            spares, 2 * mount->volume.work_bytes, device->name);
        console_printf("exfat: prepared %u metadata pages on %s\n",
            count_used_bitmap_bits(metadata_pages, 0, pages), device->name);
        kfree(metadata_pages);
    }
    if (volume.undo_pending) {
        /* Installed mounts already validated the sidecar above. Normal
         * mounts must also reject pending sidecars instead of replaying them. */
        if (mount->volume.write_blocked || (!clean && !load_mount_metadata(mount,EXFAT_ADMIT_CLEAN))) {
            console_printf("exfat: previous allocation graph or metadata invalid on %s, replay refused\n",mountpoint);
            goto reject;
        }
        if (!undo_commit(&mount->volume)) {
            console_printf("exfat: undo replay or cleanup I/O failed on %s\n",mountpoint);
            goto reject;
        }
        undo_release(&mount->volume);
        mount->volume.undo_pending=false;
        console_printf("exfat: rolled back interrupted update on %s\n",mountpoint);
    } else if (!clean) (void)load_mount_metadata(mount, admission);
    mount->credential_mount=clean && !inspect && streq(mountpoint,"/fat");

    console_printf("exfat: mounted %s from %s files=%u cluster=%u bytes\n",
        mountpoint,
        device->name,
        mount->file_count,
        mount->volume.cluster_size);
    mount->ready=true;
    return true;

no_backing:
    console_write("exfat: insufficient backing for writable metadata\n");
reject:
    if (metadata_pages) kfree(metadata_pages);
    vfs_unregister_prefix(mountpoint);
    clear_mount(mount);
    return false;
}

bool exfat_mount_image(const char *mountpoint,const uint8_t *image,uint64_t size) {
    struct fs_scope scope;if(!fs_enter(&scope))return false;
    bool ok=mount_image_impl(mountpoint,image,size);fs_leave(&scope);return ok;
}
static bool mount_claimed_device(const char *mountpoint, struct block_device *device,
    enum exfat_admission admission, bool boot_image) {
    struct fs_scope scope;if(!fs_enter(&scope))return false;
    uint64_t claim=block_claim_mount(device);
    bool ok=claim && mount_block_device(mountpoint,device,claim,admission,boot_image);
    if(claim && !ok)(void)block_claim_release(claim);
    fs_leave(&scope);return ok;
}
bool exfat_mount_block_device(const char *mountpoint, struct block_device *device) {
    return mount_claimed_device(mountpoint, device, EXFAT_ADMIT_LEGACY, false);
}

bool exfat_mount_inspection(const char *path, struct block_device *device) {
    return device && !device->write && !device->flush &&
        mount_claimed_device(path, device, EXFAT_ADMIT_INSPECT, false);
}

bool exfat_mount_boot_image(const char *mountpoint, struct block_device *device) {
    return device && !device->write &&
        mount_claimed_device(mountpoint, device, EXFAT_ADMIT_LEGACY, true);
}
bool exfat_mount_removable(const char *path, struct block_device *device) {
    return mount_claimed_device(path,device,EXFAT_ADMIT_MEDIA,false);
}

bool exfat_mount_block_device_clean(const char *mountpoint, struct block_device *device) {
    return mount_claimed_device(mountpoint, device, EXFAT_ADMIT_CLEAN, false);
}

bool exfat_mount_block_device_auth(const char *mountpoint, struct block_device *device) {
    return mount_claimed_device(mountpoint, device, EXFAT_ADMIT_AUTH, false);
}

#ifdef SRVROS_EXFAT_HOST_TEST
bool exfat_host_probe_mount(const char *path,struct block_device *device) {
    return mount_claimed_device(path,device,EXFAT_ADMIT_PROBE,false);
}
bool exfat_host_inspect_readonly(const char *path, struct block_device *device, uint16_t *flags) {
    if (!device || device->write || device->flush || !flags || host_inspection_readonly) return false;
    host_inspection_readonly = true;
    bool ok = exfat_mount_block_device(path, device);
    host_inspection_readonly = false;
    struct exfat_mount *mount = ok ? find_mount_for_path(path) : NULL;
    if (!mount || !mount->volume.write_blocked) {
        if (mount) (void)exfat_unmount(path);
        return false;
    }
    *flags = mount->volume.flags;
    return true;
}
#endif

/* The supported entry set must fit one cluster. Reject impossible requests
 * before dirty marking or scratch allocation, including an oversized payload. */
static bool mutation_shape(const char *path,uint64_t size) {
    struct exfat_mount *mount=path?find_mount_for_path(path):NULL;
    if(!mount || size>(uint64_t)mount->volume.cluster_count*mount->volume.cluster_size)return false;
    const char *name=path;
    for(const char *p=path;*p;p++)if(*p=='/')name=p+1;
    return (2+(ascii_length(name)+14)/15)*EXFAT_ENTRY_SIZE<=mount->volume.cluster_size;
}

/* Public mutation boundaries. Failed or interrupted metadata updates are never
 * silently declared clean; recovery is performed offline with a filesystem checker. */
static bool write_file_mode_result(const char *path, const uint8_t *data, uint64_t size,
    uint64_t mode, uint64_t uid, uint64_t gid, bool *retryable) {
    if (retryable) *retryable = false;
    if(mode!=UINT64_MAX && (mode&~07777ull)) return false;
    if(path && exfat_stream_busy(path,false)) return false;
    if (!valid_ascii_basename(path) || !mutation_shape(path,size) || (!data && size) ||
        (!find_file(path) && vfs_ascii_name_conflicts(path, NULL))) return false;
    struct mutation_scope scope;
    struct append_plan plan={.data=data};
    if (!mutation_begin_result(find_mount_for_path(path), &scope, path, find_file(path)?0:1, 0,
        (struct mutation_growth){.payload=size,.write=&plan}, retryable,"write")) return false;
    return mutation_end_result(&scope, mutation_capacity(find_mount_for_path(path), path,
        find_file(path) ? 0 : 1, 0) && exfat_write_file_impl(path, &plan, size,mode,uid,gid), retryable);
}
bool exfat_write_file(const char *path, const uint8_t *data, uint64_t size) {
    return write_file_mode_result(path,data,size,UINT64_MAX,0,0,NULL);
}
bool exfat_write_file_retryable(const char *path, const uint8_t *data, uint64_t size, bool *retryable) {
    return write_file_mode_result(path,data,size,UINT64_MAX,0,0,retryable);
}
bool exfat_write_file_mode(const char *path, const uint8_t *data, uint64_t size,uint64_t mode) {
    return write_file_mode_result(path,data,size,mode,0,0,NULL);
}
bool exfat_write_file_owned(const char *path,const uint8_t *data,uint64_t size,uint64_t mode,uint64_t uid,uint64_t gid) {
    return write_file_mode_result(path,data,size,mode,uid,gid,NULL);
}
bool exfat_create_directory(const char *path) {
    return exfat_create_directory_mode(path,UINT64_MAX);
}
bool exfat_create_directory_mode(const char *path,uint64_t mode) {
    return exfat_create_directory_owned(path,mode,0,0);
}
bool exfat_create_directory_owned(const char *path,uint64_t mode,uint64_t uid,uint64_t gid) {
    if(mode!=UINT64_MAX && (mode&~07777ull)) return false;
    if(path && exfat_stream_busy(path,false)) return false;
    if (!valid_ascii_basename(path) || !mutation_shape(path,0) || vfs_ascii_name_conflicts(path, NULL)) return false;
    struct mutation_scope scope;
    if (!mutation_begin(find_mount_for_path(path), &scope, path, 0, 1,"mkdir")) return false;
    return mutation_end(&scope, mutation_capacity(find_mount_for_path(path), path, 0, 1) &&
        exfat_create_directory_impl(path,mode,uid,gid));
}
bool exfat_delete_file(const char *path) {
    if (!path || exfat_stream_busy(path,false)) return false;
    struct mutation_scope scope;
    if (!mutation_begin(find_mount_for_path(path), &scope, path, 0, 0,"delete-file")) return false;
    return mutation_end(&scope, mutation_capacity(find_mount_for_path(path), path, 0, 0) &&
        exfat_delete_file_impl(path));
}
bool exfat_delete_directory(const char *path) {
    if (!path || exfat_stream_busy(path,true)) return false;
    struct mutation_scope scope;
    if (!mutation_begin(find_mount_for_path(path), &scope, path, 0, 0,"delete-directory")) return false;
    return mutation_end(&scope, mutation_capacity(find_mount_for_path(path), path, 0, 0) &&
        exfat_delete_directory_impl(path));
}
bool exfat_rename(const char *old_path, const char *new_path) {
    if (!old_path || !valid_ascii_basename(new_path) || !mutation_shape(new_path,0) || vfs_ascii_name_conflicts(new_path, old_path) ||
        exfat_stream_busy(old_path,true) || exfat_stream_busy(new_path,true)) return false;
    struct mutation_scope scope;
    if (!mutation_begin_result(find_mount_for_path(old_path), &scope, old_path, 0, 0,
        (struct mutation_growth){.relocate=true}, NULL,"rename")) return false;
    return mutation_end(&scope, mutation_capacity(find_mount_for_path(old_path), old_path, 0, 0) &&
        exfat_rename_impl(old_path, new_path));
}

/* Replace the destination directory record with the source's allocation, then
 * retire the source record. This is serialized runtime rename, not a journal:
 * interrupted media stays dirty/quarantined and needs offline recovery. Keep
 * both original records until publication so a recoverable write error can
 * restore them. Never implement replacement by deleting the target first. */
bool exfat_replace_file(const char *old_path,const char *new_path,bool *published) {
    if(!published) return false;
    *published=false;
    if(!old_path || !new_path || exfat_stream_busy(old_path,true) || exfat_stream_busy(new_path,true)) return false;
    uint64_t source_index=0,target_index=0;
    struct exfat_mount *mount=find_mount_and_index_for_file(old_path,&source_index);
    if(!mount || mount!=find_mount_and_index_for_file(new_path,&target_index) ||
        source_index==target_index || !valid_ascii_basename(new_path)) return false;
    struct exfat_file *source=file_slot(mount,source_index), *target=file_slot(mount,target_index);
    const char *name=new_path;for(const char *p=new_path;*p;p++) if(*p=='/') name=p+1;
    uint8_t entries[EXFAT_ENTRY_SIZE*EXFAT_MAX_FILE_ENTRIES];
    uint8_t old_source[EXFAT_ENTRY_SIZE*EXFAT_MAX_FILE_ENTRIES];
    uint8_t old_target[EXFAT_ENTRY_SIZE*EXFAT_MAX_FILE_ENTRIES];
    uint64_t count,names,source_count=(uint64_t)source->secondary_count+1;
    uint64_t target_count=(uint64_t)target->secondary_count+1;
    if(!build_file_entry_set(entries,name,source->first_cluster,source->size,0x20,
        source->no_fat_chain,&count,&names) || count>target_count ||
        source_count>EXFAT_MAX_FILE_ENTRIES || target_count>EXFAT_MAX_FILE_ENTRIES) return false;
    write_u64(entries + EXFAT_ENTRY_SIZE + 8, source->valid_size);
    write_u16(entries + 2, entry_set_checksum(entries, count));
    struct mutation_scope scope;
    if(!mutation_begin(mount,&scope,old_path,0,0,"replace")) return false;
    bool ok=false;
    uint64_t source_offset=source->file_entry_offset,target_offset=target->file_entry_offset;
    if(!read_entry_run(&mount->volume,source_offset,source_count,old_source) ||
        !read_entry_run(&mount->volume,target_offset,target_count,old_target)) goto done;
    if(!volume_write(&mount->volume,target_offset,entries,count*EXFAT_ENTRY_SIZE) ||
        (count<target_count && !write_inactive_entry_run(&mount->volume,
            target_offset+count*EXFAT_ENTRY_SIZE,target_count-count)) ||
        !volume_flush(&mount->volume) || !write_deleted_entry_set(source) ||
        !volume_flush(&mount->volume)) goto restore;
    if(!vfs_replace_file_path(old_path,new_path,path_slot(mount,source_index),EXFAT_MAX_PATH)) goto restore;
    *published=true;
    struct exfat_file retired=*target;
    source->file_entry_offset=target_offset;
    source->stream_entry_offset=target_offset+EXFAT_ENTRY_SIZE;
    source->secondary_count=(uint8_t)(count-1);
    clear_file_slot(mount,target_index);
    /* Once published, an I/O error can no longer promise unchanged names.
     * Tell the process layer to reconcile open identities even on failure. */
    ok=free_file_clusters(&retired) && exfat_sync_mount_metadata(mount);
    goto done;
restore:
    (void)restore_entry_run(&mount->volume,target_offset,old_target,target_count);
    (void)restore_entry_run(&mount->volume,source_offset,old_source,source_count);
done:
    return mutation_end(&scope,ok);
}

bool exfat_same_mount(const char *first,const char *second) {
    struct exfat_mount *mount=first?find_mount_for_path(first):NULL;
    return mount && second && mount==find_mount_for_path(second);
}

/* Called by the logger before its own filesystem work; snapshot under CPU0 IRQ
 * exclusion, then format without holding that exclusion or storage ownership. */
/* Explicit sync/storage diagnostics only; no output during ordinary I/O. */
uint64_t exfat_metadata_audit_begin(const char *subject,const char *marker) {
    if(!subject || !marker || streq(subject,marker) || ascii_length(subject)>=EXFAT_MAX_PATH || ascii_length(marker)>=EXFAT_MAX_PATH)return 0;
    uint64_t irq=fs_irq_save();bool ok=!metadata_audit_armed && metadata_audit_generation!=UINT64_MAX && !sidecar_stats.active && scheduler_io_active();
    if(ok) {
        copy_cstr(metadata_audit_subject,sizeof(metadata_audit_subject),subject);
        copy_cstr(metadata_audit_marker,sizeof(metadata_audit_marker),marker);
        metadata_audit_result=(struct exfat_metadata_audit){0};metadata_audit_seen=0;metadata_audit_armed=true;metadata_audit_generation++;
    }
    uint64_t token=ok?metadata_audit_generation:0;fs_irq_restore(irq);return token;
}
bool exfat_metadata_audit_end(uint64_t token,struct exfat_metadata_audit *out) {
    if(!out)return false;
    uint64_t irq=fs_irq_save();
    if(!metadata_audit_armed || !token || token!=metadata_audit_generation || !scheduler_io_active()){fs_irq_restore(irq);return false;}
    bool ok=metadata_audit_seen==1 && metadata_audit_result.valid;
    *out=metadata_audit_result;metadata_audit_armed=false;metadata_audit_seen=0;
    fs_irq_restore(irq);return ok;
}
void exfat_sidecar_snapshot(struct exfat_sidecar_trace *out) {
    if(!out)return;
    uint64_t irq=fs_irq_save();
    *out=(struct exfat_sidecar_trace){.checks=sidecar_stats.checks,.equal=sidecar_stats.equal,
        .changed=sidecar_stats.changed,.refused=sidecar_stats.refused,
        .flush_failed=sidecar_stats.flush_failed,.active=sidecar_stats.active,.invalid=sidecar_stats.invalid,
        .shape=sidecar_differences.shape,.last_offset=sidecar_differences.last_offset,
        .retained_bytes=sidecar_stats.retained_bytes};
    for(unsigned i=0;i<10;i++)out->fields[i]=sidecar_differences.field[i];
    fs_irq_restore(irq);
}
void exfat_print_sidecar_equality_at(uint64_t at) {
    struct exfat_sidecar_trace s;exfat_sidecar_snapshot(&s);
    exfat_print_sidecar_trace(at,&s);
}
void exfat_print_sidecar_trace(uint64_t at,const struct exfat_sidecar_trace *s) {
    if(!s || (!s->checks && !s->invalid))return;
    console_printf("exfat-sidecar: version=1 snapshot_us=%u checks=%u equal=%u changed=%u refused=%u retained_bytes=%u flush_failed=%u active=%u invalid=%u\n",
        at,s->checks,s->equal,s->changed,s->refused,
        s->retained_bytes,s->flush_failed,s->active,s->invalid);
    console_printf("exfat-sidecar-diff: version=1 snapshot_us=%u shape=%u path=%u inode=%u mode=%u nlink=%u uid=%u gid=%u atime=%u mtime=%u ctime=%u format=%u last_offset=%u\n",
        at,s->shape,s->fields[0],s->fields[1],s->fields[2],s->fields[3],s->fields[4],s->fields[5],s->fields[6],s->fields[7],s->fields[8],s->fields[9],s->last_offset);
}

void exfat_print_sidecar_equality(void) {
    exfat_print_sidecar_equality_at(timer_monotonic_us());
    exfat_print_append_contiguity();
}
void exfat_print_append_contiguity(void) {
    uint64_t irq=fs_irq_save();struct contiguous_append_stats appends=contiguous_appends;fs_irq_restore(irq);
    console_printf("exfat-append-contiguous: version=1 snapshot_us=%u local_complete=%u links_avoided=%u prefix_bytes=%u invalid=%u\n",
        timer_monotonic_us(),appends.local_complete,appends.links_avoided,appends.prefix_bytes,appends.invalid);
}


void exfat_print_costs(void) {
    struct exfat_cost rows[EXFAT_COST_ROWS];uint64_t irq=fs_irq_save();
    for(unsigned i=0;i<EXFAT_COST_ROWS;i++)rows[i]=slow_costs[i];
    fs_irq_restore(irq);
    for(unsigned i=0;i<EXFAT_COST_ROWS;i++) {
        const struct exfat_cost *c=&rows[i];if(!c->start)continue;
        console_printf("exfat-cost: version=1 start_us=%u end_us=%u elapsed_us=%u operation=%s ok=%u\n",
            c->start,c->end,c->end-c->start,c->operation,(uint64_t)c->ok);
        for(unsigned j=0;j<EXFAT_IO_PHASE_COUNT;j++) {
            const struct exfat_cost_phase *p=&c->phase[j];
            console_printf("exfat-cost-phase: version=1 start_us=%u phase=%u reads=%u read_bytes=%u read_us=%u writes=%u write_bytes=%u write_us=%u flushes=%u flush_us=%u\n",
                c->start,(uint64_t)j,p->reads,p->read_bytes,p->read_us,p->writes,p->write_bytes,p->write_us,p->flushes,p->flush_us);
        }
    }
}

#include "exfat_stream.inc"
#include "exfat_range.inc"

static bool exfat_volume_at(unsigned i,struct fs_volume *out) {
    if(i>=EXFAT_MAX_VOLUMES || !mounts[i].used) return false;
    struct exfat_mount *m=&mounts[i];
    *out=(struct fs_volume){.inodes=&m->vfs_inodes,
        .path=m->mountpoint, .source=m->volume.device?m->volume.device->name:"srvros-image",
        .ready=m->ready, .writable=m->ready && mount_is_writable(m),
        .files=m->file_count, .allocation_unit=m->volume.cluster_size
    };
    return true;
}

static enum fs_probe_result exfat_probe(struct block_device *device) {
    uint8_t signature[8];
    if(!block_read(device,3,signature,sizeof signature)) return FS_PROBE_ERROR;
    for(unsigned i=0;i<sizeof signature;i++)
        if(signature[i]!="EXFAT   "[i]) return FS_NO_MATCH;
    return FS_MATCH;
}

static bool exfat_recognize_backup(struct block_device *device) {
    struct exfat_volume source={.device=device,.image_size=block_device_size(device)},volume;
    return select_boot(&source,&volume) && volume.write_blocked;
}

static bool exfat_admit(const char *path,struct block_device *device,enum fs_admission policy) {
    switch(policy) {
        case FS_NORMAL: return exfat_mount_block_device(path,device);
        case FS_BOOT_IMAGE: return exfat_mount_boot_image(path,device);
        case FS_CLEAN: return exfat_mount_block_device_clean(path,device);
        case FS_INSTALLED: return mount_claimed_device(path,device,EXFAT_ADMIT_ROOT,false);
        case FS_INSTALLED_AUTH: return mount_claimed_device(path,device,EXFAT_ADMIT_ROOT_AUTH,false);
        case FS_VOLATILE_BOOT:
            return mount_claimed_device(path,device,EXFAT_ADMIT_CLEAN,true);
        case FS_AUTHENTICATED: return exfat_mount_block_device_auth(path,device);
        case FS_REMOVABLE: return exfat_mount_removable(path,device);
        case FS_REQUIRE_WRITE: return false; /* Keep existing exFAT admission. */
    }
    return false;
}

static const struct fs_stream_ops exfat_streams={
    .open_read=exfat_stream_open_read, .create=exfat_stream_create_owned,
    .pread=exfat_stream_pread, .append=exfat_stream_append, .stat=exfat_stream_stat,
    .sync=exfat_stream_sync, .close=exfat_stream_close, .busy=exfat_stream_busy
};
const struct fs_driver exfat_driver={
    .name="exfat", .removable_writes=true, .filesystem=SRV_MOUNT_EXFAT, .slots=EXFAT_MAX_VOLUMES,
    .volume=exfat_volume_at, .probe=exfat_probe, .mount=exfat_admit,
    .recognize_backup=exfat_recognize_backup, .check_print=exfat_check_print,
    .mount_image=exfat_mount_image, .unmount=exfat_unmount, .statfs=exfat_statfs,
    .write=write_file_mode_result, .mkdir=exfat_create_directory_owned,
    .unlink=exfat_delete_file, .rmdir=exfat_delete_directory, .rename=exfat_rename,
    .replace=exfat_replace_file, .capacity=exfat_creation_capacity,
    .memory_view=exfat_readonly_memory_view, .streams=&exfat_streams,
    .local_access=exfat_local_access, .metadata_changed=exfat_metadata_changed
};
