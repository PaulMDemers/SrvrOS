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
int main(int argc,char **argv) {
    assert(argc==2);
    /* Pad the small synthetic volume to exercise the lazy boot disk. */
    size_t size=129u*1024*1024;
    uint8_t *image=calloc(1,size);
    FILE *in=fopen(argv[1],"rb");
    assert(image && in && fread(image,1,size,in)>0 && feof(in));
    fclose(in);
    block_init();
    static char other[225][32];
    for (unsigned i=0;i<225;i++) {
        snprintf(other[i],sizeof(other[i]),"/outside-%u",i);
        assert(vfs_register_directory(other[i]));
    }
    struct block_device *d=block_register_boot_ram("pressure",image,size);
    assert(d && d->begin_growth && d->end_growth);
    original_write=d->write;
    d->write=count_write;
    assert(exfat_mount_block_device_clean("/vol",d));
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
        assert(exfat_range(vfs_lookup("/vol/anchor"),&cursor,RANGE_WRITE,0,&changed,1)==SRV_ERR_NOMEM);
        assert(writes==before && used==held && !vfs_lookup("/vol/new"));
    }
    check_clean(d);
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
    verify("/vol/anchor",anchor,sizeof(anchor));
    assert(exfat_range(vfs_lookup("/vol/anchor"),&cursor,RANGE_WRITE,0,&changed,1)==0);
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
    printf("live-growth: PASS %u directories, clean refusal, deletion, retry and remount\n",made);
}
