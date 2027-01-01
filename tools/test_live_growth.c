/* Run real block, RAM overlay, exFAT and VFS code with a bounded host PMM. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <srvros/block.h>
#include <srvros/exfat.h>
#include <srvros/exfat_stream.h>
#include <srvros/heap.h>
#include <srvros/pmm.h>
#include <srvros/syscall_numbers.h>
#include <srvros/vfs.h>
#include "../kernel/src/fs/file_range.h"

#define FRAMES 256
static _Alignas(uint64_t) uint8_t frames[FRAMES][PMM_FRAME_SIZE];
static bool occupied[FRAMES], interrupts=true, deny_heap, fail_write;
static unsigned used, limit=FRAMES, depth, writes;
static block_write_fn original_write;
uint64_t block_test_irq_save(void) { bool old=interrupts; interrupts=false; return old; }
void block_test_irq_restore(uint64_t f) { interrupts=f!=0; }
bool scheduler_io_begin(void) { ++depth; return true; }
bool scheduler_io_active(void) { return depth!=0; }
void scheduler_io_end(void) { assert(depth); --depth; }
bool scheduler_io_yield(void) { return false; }
bool process_has_open_vfs_prefix(const char *path) { (void)path; return false; }
uint64_t timer_ticks(void) { return 100; }
uint64_t timer_monotonic_us(void) { return 0; }
bool timer_reference_ready(void) { return true; }
int64_t timer_realtime_us(void) { return 1792326896000000LL; }
void console_write(const char *s) { (void)s; }
void console_printf(const char *fmt, ...) { (void)fmt; }
void *kmalloc(size_t n) { return deny_heap ? NULL : malloc(n); }
void *kcalloc(size_t n,size_t size) { return deny_heap ? NULL : calloc(n,size); }
void kfree(void *p) { free(p); }

uint64_t pmm_alloc_frames(uint64_t n) {
    assert(n==1);
    if (used>=limit) return 0;
    for (unsigned i=0;i<FRAMES;i++) if (!occupied[i]) {
        occupied[i]=true;
        ++used;
        return (i+1)*PMM_FRAME_SIZE;
    }
    abort();
}
void *pmm_phys_to_virt(uint64_t frame) {
    assert(frame && !(frame%PMM_FRAME_SIZE) && frame<=sizeof(frames));
    unsigned i=frame/PMM_FRAME_SIZE-1;
    assert(occupied[i]);
    return frames[i];
}
void pmm_free_frame_range(uint64_t frame,uint64_t n) {
    assert(n==1 && used);
    memset(pmm_phys_to_virt(frame),0xcc,PMM_FRAME_SIZE);
    occupied[frame/PMM_FRAME_SIZE-1]=false;
    --used;
}
static bool count_write(struct block_device *d,uint64_t at,const void *p,uint64_t n) {
    ++writes;
    if (fail_write) return false;
    return original_write(d,at,p,n);
}
static void check_clean(struct block_device *d) {
    uint8_t flags;
    assert(block_read(d,106,&flags,1) && !(flags&2));
    assert(!vfs_lookup("/vol/.srvros/meta.tmp") && exfat_is_writable("/vol"));
    assert(!depth && interrupts);
}
static void verify(const char *path,const uint8_t *expected,size_t size) {
    const struct vfs_node *node=vfs_lookup(path);
    const uint8_t *data;
    uint64_t len;
    assert(node && vfs_read_all(node,&data,&len));
    assert(len==size && !memcmp(data,expected,len));
    vfs_release_data(node,data);
}
static bool (*original_begin)(struct block_device *,uint64_t,uint64_t);
static uint64_t payload_pages, admissions;
static bool count_begin(struct block_device *d,uint64_t payload,uint64_t metadata) {
    ++admissions;
    payload_pages=payload;
    return original_begin(d,payload,metadata);
}

static void estimate_writes(struct block_device *d,uint8_t *snapshot,size_t length) {
    static uint8_t bytes[8192+1024];
    for (size_t i=0;i<sizeof(bytes);i++) bytes[i]=(uint8_t)(i*37+5);
    int64_t handle=exfat_stream_create("/vol/suffix",0600);
    assert(handle>=0);
    /* Each fresh cluster has two pages, but a partial append writes only
     * the bytes up to EOF. The next chunk shares the private first page. */
    limit=used+1;
    assert(exfat_stream_append(handle,bytes,512)==512 && payload_pages==1);
    limit=used;
    assert(exfat_stream_append(handle,bytes+512,512)==512 && payload_pages==0);
    assert(exfat_stream_close(handle)==0);
    verify("/vol/suffix",bytes,1024);

    unsigned before=writes;
    bool retry=false;
    bytes[1023]^=1;
    assert(!exfat_write_file_retryable("/vol/suffix",bytes,4096,&retry) && retry);
    assert(payload_pages==2 && writes==before);
    bytes[1023]^=1;
    verify("/vol/suffix",bytes,1024);
    assert(exfat_write_file_retryable("/vol/suffix",bytes,4096,&retry) && !retry);
    assert(payload_pages==0);
    before=writes;
    assert(!exfat_write_file_retryable("/vol/suffix",bytes,8192,&retry) && retry);
    assert(payload_pages==1 && writes==before);
    verify("/vol/suffix",bytes,4096);
    limit=used+1;
    assert(exfat_write_file("/vol/suffix",bytes,8192) && payload_pages==1);

    /* Force a gap before the new extent, then append from a FAT-backed
     * tail. The previous extent must never be charged a second time. */
    limit=FRAMES;
    assert(exfat_write_file("/vol/gap",bytes,8192));
    limit=used+1;
    assert(exfat_write_file("/vol/suffix",bytes,8704) && payload_pages==1);
    limit=used;
    assert(exfat_write_file("/vol/suffix",bytes,sizeof(bytes)) && payload_pages==0);
    struct file_cursor cursor={0};
    uint8_t patch[2]={0x4e,0x61};
    assert(!exfat_range(vfs_lookup("/vol/suffix"),&cursor,RANGE_WRITE,8191,patch,2));
    assert(payload_pages==0);
    memcpy(bytes+8191,patch,2);
    verify("/vol/suffix",bytes,sizeof(bytes));
    check_clean(d);
    limit=FRAMES;
    assert(exfat_unmount("/vol"));
    assert(exfat_mount_block_device_clean("/vol",d));
    verify("/vol/suffix",bytes,sizeof(bytes));
    bytes[8191]=(uint8_t)(8191*37+5);
    verify("/vol/gap",bytes,8192);
    assert(block_read(d,0,snapshot,length));
    assert(exfat_delete_file("/vol/suffix") && exfat_delete_file("/vol/gap"));
    puts("live-estimates: PASS private edits, tail reuse, one-page growth and changed-prefix refusal");
}
/* Treat the earlier disk snapshot as a fresh immutable boot image. */
static void imported_ranges(uint8_t *snapshot,size_t size) {
    block_init();
    memset(occupied,0,sizeof(occupied));
    used=0;
    limit=FRAMES;
    fail_write=false;
    struct block_device *d=block_register_boot_ram("import",snapshot,size);
    assert(d && d->begin_growth==original_begin && d->write==original_write);
    d->begin_growth=count_begin;
    d->write=count_write;
    assert(exfat_mount_block_device_clean("/vol",d));
    const struct vfs_node *node=vfs_lookup("/vol/gap");
    struct file_cursor cursor={0};
    uint8_t pair[2]={17,42},expected[8192];
    for (size_t i=0;i<sizeof(expected);i++) expected[i]=(uint8_t)(i*37+5);

    unsigned before=writes, held=used;
    limit=used+1;
    assert(exfat_range(node,&cursor,RANGE_WRITE,4095,pair,2)==SRV_ERR_NOMEM);
    assert(payload_pages==2 && writes==before && used==held);
    check_clean(d);
    verify("/vol/gap",expected,sizeof(expected));
    assert(!exfat_range(node,&cursor,RANGE_WRITE,4095,pair,1) && payload_pages==1);
    limit=used+1;
    assert(!exfat_range(node,&cursor,RANGE_WRITE,4095,pair,2) && payload_pages==1);
    limit=used;
    assert(!exfat_range(node,&cursor,RANGE_WRITE,4095,pair,2) && payload_pages==0);
    memcpy(expected+4095,pair,2);
    check_clean(d);

    /* Overwrite through a fragmented EOF, then extend across a fresh
     * cluster. Both halves share the page containing the old EOF. */
    const struct vfs_node *suffix=vfs_lookup("/vol/suffix");
    struct file_cursor mixed={0};
    uint8_t original[9216], extended[16386];
    for (size_t i=0;i<sizeof(original);i++) original[i]=(uint8_t)(i*37+5);
    original[8191]=0x4e;
    original[8192]=0x61;
    memcpy(extended,original,8191);
    memset(extended+8191,0xa6,sizeof(extended)-8191);
    before=writes;
    held=used;
    for (unsigned extra=0;extra<4;extra++) {
        limit=held+extra;
        uint64_t start=admissions;
        assert(exfat_range(suffix,&mixed,RANGE_WRITE,8191,extended+8191,8194)==SRV_ERR_NOMEM);
        assert(payload_pages==4 && admissions==start+1 && writes==before && used==held);
        assert(!mixed.cluster && !mixed.index && !mixed.stride && suffix->size==sizeof(original));
        verify("/vol/suffix",original,sizeof(original));
        check_clean(d);
    }
    limit=held+4;
    uint64_t start=admissions;
    deny_heap=true;
    assert(!exfat_range(suffix,&mixed,RANGE_WRITE,8191,extended+8191,8194));
    assert(admissions==start+1 && payload_pages==4 && suffix->size==16385);
    limit=used;
    extended[16384]=0x1f;
    extended[16385]=0xbc;
    assert(!exfat_range(suffix,&mixed,RANGE_WRITE,16384,extended+16384,2));
    assert(admissions==start+2 && payload_pages==0);
    deny_heap=false;
    verify("/vol/suffix",extended,sizeof(extended));
    check_clean(d);
    limit=FRAMES;
    assert(exfat_unmount("/vol") && exfat_mount_block_device_clean("/vol",d));
    verify("/vol/gap",expected,sizeof(expected));
    verify("/vol/suffix",extended,sizeof(extended));
    struct exfat_check_result check={0};
    assert(exfat_check("/vol",&check) && !check.errors && !check.leaked_clusters);
    assert(exfat_unmount("/vol"));
    puts("live-extend: PASS one admission, no partial overwrite on refusal, shared EOF page and remount");
    kfree(d->private_data);
    puts("live-estimates: PASS immutable, mixed and fully private cross-page edits");
}

int main(int argc,char **argv) {
    assert(argc==2);
    /* Pad the small synthetic volume to exercise the lazy boot disk. */
    size_t size=129u*1024*1024;
    uint8_t *image=calloc(1,size);
    FILE *in=fopen(argv[1],"rb");
    uint8_t *snapshot=calloc(1,size);
    assert(snapshot && image && in);
    size_t length=fread(image,1,size,in);
    assert(length && feof(in));
    fclose(in);
    block_init();
    static char other[225][32];
    for (unsigned i=0;i<225;i++) {
        snprintf(other[i],sizeof(other[i]),"/outside-%u",i);
        assert(vfs_register_directory(other[i]));
    }
    struct block_device *d=block_register_boot_ram("pressure",image,size);
    assert(d && d->begin_growth && d->end_growth);
    original_begin=d->begin_growth;
    d->begin_growth=count_begin;
    original_write=d->write;
    d->write=count_write;
    assert(exfat_mount_block_device_clean("/vol",d));
    estimate_writes(d,snapshot,length);
    static const uint8_t anchor[]="unchanged", payload[8192]={42};
    assert(exfat_write_file("/vol/anchor",anchor,sizeof(anchor)));
    assert(exfat_write_file("/vol/release",payload,sizeof(payload)));
    int64_t token=exfat_stream_create("/vol/stream",0600);
    assert(token>=0);
    /* Exhaust normal frames, then consume the protected reserve with
     * persistent directory contents. The final attempt must do no I/O. */
    limit=used;
    char path[48];
    unsigned made=0;
    for (;made<64;made++) {
        snprintf(path,sizeof(path),"/vol/d%u",made);
        unsigned before=writes;
        if (!exfat_create_directory(path)) {
            assert(writes==before && !vfs_lookup(path));
            break;
        }
    }
    assert(made>=3 && made<64);
    check_clean(d);
    unsigned before=writes, held=used;
    struct file_cursor cursor={0};
    uint8_t changed='U';
    for (unsigned i=0;i<8;i++) {
        bool retry=false;
        assert(!exfat_write_file_retryable("/vol/new",payload,sizeof(payload),&retry) && retry);
        assert(exfat_stream_append(token,payload,sizeof(payload))==SRV_ERR_NOMEM);
        assert(writes==before && used==held && !vfs_lookup("/vol/new"));
    }
    check_clean(d);
    /* Existing private backing permits an edit even at the frame cap. */
    assert(!exfat_range(vfs_lookup("/vol/anchor"),&cursor,RANGE_WRITE,0,&changed,1));
    assert(payload_pages==0 && used==held);
    verify("/vol/anchor",(const uint8_t *)"Unchanged",sizeof(anchor));
    /* Reclamation refills the reserve even with no heap or PMM headroom. */
    deny_heap=true;
    assert(vfs_chmod("/vol/anchor",0600));
    assert(exfat_delete_directory("/vol/d0"));
    for (unsigned i=0;i<32;i++) {
        assert(exfat_create_directory(path));
        assert(exfat_delete_directory(path));
        assert(used==held);
    }
    assert(exfat_create_directory(path));
    deny_heap=false;
    check_clean(d);
    assert(exfat_delete_file("/vol/release"));
    /* Partial admission must also roll back every temporary frame. */
    limit=used+1;
    before=writes;
    held=used;
    bool retry=false;
    assert(!exfat_write_file_retryable("/vol/new",payload,sizeof(payload),&retry) && retry);
    assert(used==held && before==writes);
    limit=FRAMES;
    assert(exfat_write_file_retryable("/vol/new",payload,sizeof(payload),&retry) && !retry);
    assert(exfat_stream_append(token,payload,sizeof(payload))==sizeof(payload));
    assert(exfat_stream_close(token)==0);
    /* Cross VFS block, parent directory and sidecar cluster boundaries.
     * Retry the first heap refusal with memory available. */
    char long_path[192];
    bool retried_heap=false;
    deny_heap=true;
    for (unsigned i=0;i<56;i++) {
        snprintf(long_path,sizeof(long_path),"/vol/long-%0130u",i);
        before=writes;
        if (!exfat_create_directory(long_path)) {
            assert(deny_heap && writes==before && !vfs_lookup(long_path));
            check_clean(d);
            deny_heap=false;
            retried_heap=true;
            assert(exfat_create_directory(long_path));
        }
    }
    assert(retried_heap && vfs_lookup("/vol/.srvros/meta")->size>8192);
    check_clean(d);
    assert(exfat_unmount("/vol"));
    assert(exfat_mount_block_device_clean("/vol",d));
    verify("/vol/anchor",(const uint8_t *)"Unchanged",sizeof(anchor));
    verify("/vol/new",payload,sizeof(payload));
    verify("/vol/stream",payload,sizeof(payload));
    assert(vfs_lookup(long_path));
    assert(vfs_lookup(path) && !vfs_lookup("/vol/d0") && !vfs_lookup("/vol/release"));
    struct exfat_check_result check={0};
    assert(exfat_check("/vol",&check) && !check.errors && !check.leaked_clusters);
    assert((vfs_lookup("/vol/anchor")->metadata.mode&07777)==0600);
    /* A real failure of the initial dirty marker still quarantines the
     * mount and must release every unused payload frame. */
    fail_write=true;
    held=used;
    before=writes;
    assert(!exfat_write_file_retryable("/vol/bad",payload,sizeof(payload),&retry));
    assert(!retry && !exfat_is_writable("/vol") && writes>before && used==held);
    assert(exfat_unmount("/vol"));
    kfree(d->private_data);
    free(image);
    imported_ranges(snapshot,size);
    free(snapshot);
    printf("live-growth: PASS %u directories, clean refusal, deletion, retry and remount\n",made);
}
