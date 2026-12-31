#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <srvros/block.h>
#include <srvros/pmm.h>
#include <srvros/heap.h>
#define SRVROS_EXFAT_HOST_TEST
#include "../kernel/src/fs/exfat.c"
static unsigned fail, allocations, frees, frame_frees, heap_calls, frame_calls;
static _Alignas(uint64_t) uint8_t frames[8 * PMM_FRAME_SIZE];
static unsigned used, limit = 8;
static bool busy[8], irq_enabled = true, in_io;
uint64_t block_test_irq_save(void) { bool old=irq_enabled;irq_enabled=false;return old; }
void block_test_irq_restore(uint64_t flags) { irq_enabled=flags!=0; }
void console_printf(const char *fmt, ...) { (void)fmt; }
bool scheduler_io_begin(void) { assert(!irq_enabled && !in_io);return in_io=true; }
bool scheduler_io_active(void) { return in_io; }
void scheduler_io_end(void) { assert(in_io);in_io=false; }
bool scheduler_io_yield(void) { return false; }
uint64_t timer_monotonic_us(void) { return 0; }
bool timer_reference_ready(void) { return true; }
static void reset(void) {
    memset(busy,0,sizeof(busy));
    used=0;
    block_init();
}
static void full_registry(void) {
    static const uint8_t bytes[512];
    reset();
    for(unsigned i=0;i<BLOCK_MAX_DEVICES;i++)
        assert(block_register_memory("slot",bytes,sizeof(bytes),512));
}
void *kmalloc(size_t size) { heap_calls++;if(fail==1)return NULL;allocations++;return malloc(size); }
void *kcalloc(size_t n,size_t size) {
    assert(!size || n<=SIZE_MAX/size);
    void *data=kmalloc(n*size);
    return data ? memset(data,0,n*size) : NULL;
}
void kfree(void *p) { frees++;free(p); }
uint64_t pmm_alloc_frames(uint64_t count) {
    frame_calls++;
    assert(count && count<=2);
    if(fail==2 || used+count>limit)return 0;
    for(unsigned i=0;i+count<=8;i++) {
        if(busy[i] || (count==2 && busy[i+1]))continue;
        for(unsigned j=0;j<count;j++)busy[i+j]=true;
        used+=count;
        return (i+1)*PMM_FRAME_SIZE;
    }
    return 0;
}
void *pmm_phys_to_virt(uint64_t addr) {
    assert(addr && !(addr%PMM_FRAME_SIZE) && addr<=sizeof(frames));
    assert(busy[addr/PMM_FRAME_SIZE-1]);
    return frames+addr-PMM_FRAME_SIZE;
}
void pmm_free_frame_range(uint64_t addr,uint64_t count) {
    assert(count && count<=used);
    for(unsigned i=0;i<count;i++) {
        memset(pmm_phys_to_virt(addr),0xcc,PMM_FRAME_SIZE);
        busy[addr/PMM_FRAME_SIZE-1]=false;
        addr+=PMM_FRAME_SIZE;
    }
    used-=count;
    frame_frees++;
}
static void live_volume(void) {
    const uint64_t size=256ull*1024*1024;
    uint8_t *source=calloc(1,size);
    assert(source);
    uint8_t data[2*PMM_FRAME_SIZE+2], out[sizeof(data)];
    memset(data,0xa7,sizeof(data));
    const uint64_t boundary=size/2;
    source[boundary-2]=0x17;
    source[boundary+1]=0x31;
    source[size-1]=0x56;
    assert(!block_register_boot_ram("large",source,size+512));
    assert(!block_register_boot_ram("short",source,size-1));
    assert(!block_register_boot_ram("missing",NULL,size));
    fail=1;
    assert(!block_register_boot_ram("oom",source,size));
    fail=0;full_registry();
    assert(!block_register_boot_ram("full",source,size));
    assert(!used && allocations==frees);
    reset();
    struct block_device *dev=block_register_boot_ram("live",source,size);
    assert(dev && dev->block_count==524288 && dev->block_size==512 && !used);
    uint64_t missing;
    assert(dev->missing_pages && dev->missing_pages(dev,size,0,&missing) && !missing);
    assert(!dev->missing_pages(dev,size-1,2,&missing));
    assert(!dev->missing_pages(dev,0,1,NULL));
    assert(dev->missing_pages(dev,boundary-1,2,&missing) && missing==2 && !used);
    assert(dev->read(dev,boundary-2,out,4) && !memcmp(out,source+boundary-2,4));
    assert(!dev->write(dev,size-1,data,2) && !dev->read(dev,UINT64_MAX,out,2));
    assert(!dev->write(dev,1,data,UINT64_MAX) && !dev->read(dev,0,NULL,1));
    assert(dev->write(dev,size-1,data,0) && !used);
    assert(dev->write(dev,boundary-1,data,1) && used==1);
    assert(dev->missing_pages(dev,boundary-1,2,&missing) && missing==1 && used==1);
    assert(dev->read(dev,boundary-2,out,4) && out[0]==0x17 && out[1]==0xa7 && out[2]==0 && out[3]==0x31);
    /* Fail the third new page after reserving two. The existing private
     * byte and both untouched source pages must survive the failed write. */
    limit=3;
    data[0]=0x55;
    assert(!dev->write(dev,boundary-1,data,sizeof(data)) && used==1);
    assert(dev->read(dev,boundary-1,out,sizeof(out)) && out[0]==0xa7);
    assert(!memcmp(out+1,source+boundary,sizeof(out)-1));
    limit=8;
    assert(dev->write(dev,boundary-1,data,sizeof(data)) && used==4);
    assert(dev->read(dev,boundary-1,out,sizeof(out)) && !memcmp(out,data,sizeof(data)));
    assert(dev->write(dev,boundary-1,data,sizeof(data)) && used==4);
    assert(!source[boundary-1] && source[boundary+1]==0x31);
    assert(dev->write(dev,size-1,data,1) && used==5 && dev->flush(dev));
    assert(dev->read(dev,size-1,out,1) && *out==0x55 && source[size-1]==0x56);
    /* Populate the real cache, then reclaim only the complete middle pages. */
    assert(dev->reclaim && block_read(dev,boundary,out,1) && *out==0xa7);
    dev->reclaim(dev,1,UINT64_MAX);
    dev->reclaim(dev,boundary+1,PMM_FRAME_SIZE-1);
    dev->reclaim(dev,size-1,2);
    assert(used==5 && irq_enabled);
    dev->reclaim(dev,boundary-1,sizeof(data));
    assert(used==3 && irq_enabled);
    assert(dev->missing_pages(dev,boundary-1,sizeof(data),&missing) && missing==2);
    dev->reclaim(dev,boundary-1,sizeof(data));
    assert(used==3 && block_read(dev,boundary-1,out,sizeof(out)));
    assert(out[0]==0x55 && out[sizeof(out)-1]==0xa7);
    for(unsigned i=1;i<sizeof(out)-1;i++)assert(!out[i]);
    /* A failed reservation must leave discarded pages zero, then a partial
     * write may reuse a poisoned frame without exposing either old source. */
    limit=4;
    assert(!dev->write(dev,boundary,data,2*PMM_FRAME_SIZE) && used==3);
    assert(dev->read(dev,boundary+1,out,1) && !*out && source[boundary+1]==0x31);
    limit=8;
    assert(block_write(dev,boundary,data,1) && used==4);
    assert(block_read(dev,boundary,out,2) && out[0]==0x55 && !out[1]);
    dev->reclaim(dev,0,size);
    assert(!used && irq_enabled && block_read(dev,size-1,out,1) && !*out);
    assert(source[size-1]==0x56 && source[boundary+1]==0x31);
    kfree(dev->private_data);
    reset();
    dev=block_register_boot_ram("partial",source,boundary+512);
    assert(dev && dev->write(dev,boundary+511,data,1) && used==1);
    assert(dev->read(dev,boundary+1,out,1) && *out==0x31);
    assert(!dev->read(dev,boundary+512,out,1));
    dev->reclaim(dev,boundary,512);
    assert(!used && dev->read(dev,boundary+511,out,1) && !*out);
    kfree(dev->private_data);
    free(source);
    puts("live-ram: PASS partial edges, frame return, cache invalidation, zero reuse and OOM");
    puts("live-ram: PASS lazy pages, cross-128 MiB transfer, atomic reservation failure, reuse and last sector");
}
/* Use the real filesystem release, block cache and live RAM overlay with
 * a full frame pool. Dirty FAT and bitmap pages already have backing, as
 * they do after allocating the file. No heap or frame requests may follow. */
static void fragmented_release(void) {
    reset();
    const uint64_t size=256ull*1024*1024;
    uint8_t *source=calloc(1,size);
    assert(source);
    struct block_device *d=block_register_boot_ram("pressure",source,size);
    assert(d && d->reclaim);
    struct exfat_volume v={.device=d,.image_size=size,.sector_size=512,.cluster_size=8192,
        .cluster_count=32750,.allocation_bitmap_cluster=2,.allocation_bitmap_size=4094,
        .cluster_heap_offset_bytes=280*512,.fat_offset_bytes=24*512,.mutation_depth=1};
    const uint32_t chain[]={10,3,8,5,6};
    struct exfat_file f={.volume=&v,.first_cluster=chain[0],.allocated_clusters=5};
    uint64_t keep;
    assert(cluster_offset(&v,4,&keep));
    const uint8_t marker=0x79;
    assert(block_write(d,keep,&marker,1));
    for(unsigned pass=0;pass<2;pass++) {
        uint8_t bits[2]={5,0}; /* bitmap and surviving neighbour */
        for(unsigned i=0;i<5;i++) {
            uint64_t pos;
            assert(cluster_offset(&v,chain[i],&pos));
            assert(block_write(d,pos,&marker,1));
            bitmap_set_bit(bits,chain[i]-2);
            uint8_t cell[4];
            write_u32(cell,i==4?0xffffffffu:chain[i+1]);
            assert(block_write(d,v.fat_offset_bytes+chain[i]*4,cell,4));
        }
        assert(block_write(d,v.cluster_heap_offset_bytes,bits,sizeof(bits)));
        assert(used==limit && used==8);
        mutation_reads_reset(&v);
        mutation_reads.next=EXFAT_READ_CACHE_ROWS-1;
        uint8_t value;
        assert(volume_read(&v,keep,&value,1) && value==marker);
        unsigned heap_before=heap_calls, frames_before=frame_calls;
        fail=1;
        assert(free_file_clusters(&f));
        fail=0;
        assert(!mutation_reads.reclaim_busy && used==3 && irq_enabled);
        assert(heap_calls==heap_before && frame_calls==frames_before);
        assert(volume_read(&v,keep,&value,1) && value==marker);
        assert(block_read(d,v.cluster_heap_offset_bytes,bits,2) && bits[0]==5 && !bits[1]);
        for(unsigned i=0;i<5;i++) {
            uint64_t pos;
            assert(cluster_offset(&v,chain[i],&pos));
            assert(block_read(d,pos,&value,1) && !value);
        }
        mutation_reads_reset(NULL);
    }
    d->reclaim(d,0,size);
    assert(!used);
    kfree(d->private_data);
    free(source);
    puts("exfat-ram: PASS fragmented release twice at full frame capacity without heap or frame allocation");
}

/* A fragmented root (3 -> 6), subdirectory (8), bitmap (2), upcase (7)
 * and file (5 -> 4). Leave every metadata page cold until mount preparation. */
static void metadata_pressure(void) {
    reset();
    const uint64_t size=256ull*1024*1024, pages=size/PMM_FRAME_SIZE;
    const uint64_t fat=12288, heap=32768;
    uint8_t *source=calloc(1,size), *map=calloc(1,pages/8);
    assert(source && map);
    source[heap]=0x7f;
    for(unsigned i=2;i<=7;i++)write_u32(source+fat+4*i,i==3 ? 6 : i==5 ? 4 : 0xffffffffu);
    const uint64_t entry=heap+4*4096;
    source[entry]=EXFAT_ENTRY_FILE;
    struct block_device *d=block_register_boot_ram("metadata",source,size);
    assert(d && d->prepare_metadata);
    struct exfat_mount *m=&mounts[0];
    struct exfat_volume *v=&m->volume;
    *v=(struct exfat_volume){.device=d,.image_size=size,.sector_size=512,.cluster_size=4096,
        .cluster_count=512,.allocation_bitmap_cluster=2,.allocation_bitmap_size=64,
        .upcase_table_cluster=7,.upcase_table_size=60,.cluster_heap_offset_bytes=heap,
        .fat_offset_bytes=fat,.root_directory_cluster=3};
    struct exfat_directory dirs[2]={{.path="/",.first_cluster=3},
        {.path="/sub",.first_cluster=8,.allocated_clusters=1,.data_length=4096,.no_fat_chain=true}};
    struct exfat_file_slot slot={.path="/test",.file={.volume=v,.first_cluster=5,
        .allocated_clusters=2,.size=8192,.valid_size=8192,.file_entry_offset=entry,.secondary_count=2}};
    m->dir_blocks[0]=dirs;m->dir_count=2;
    m->file_blocks[0]=&slot;m->file_count=1;
    struct exfat_check_result check={0};
    assert(check_mount(m,&check,map) && !used);
    assert(count_used_bitmap_bits(map,0,pages)==7);
    assert(!bitmap_bit_is_set(map,heap/4096+2) && !bitmap_bit_is_set(map,heap/4096+3));

    /* Partial reservation must preserve a preexisting private payload. */
    uint8_t marker=0x51, value;
    assert(block_write(d,heap+3*4096,&marker,1) && used==1);
    assert(!d->prepare_metadata(d,NULL,pages,0) && !d->prepare_metadata(d,map,pages-1,0));
    for(limit=1;limit<8;limit++) {
        assert(!d->prepare_metadata(d,map,pages,0) && used==1 && irq_enabled);
        assert(d->read(d,heap+3*4096,&value,1) && value==marker);
        assert(d->read(d,entry,&value,1) && value==EXFAT_ENTRY_FILE);
    }
    assert(d->prepare_metadata(d,map,pages,0) && used==limit);
    free(map);
    unsigned heap_before=heap_calls, frames_before=frame_calls;
    fail=1;
    assert(write_volume_flags(v,2));
    assert(write_deleted_entry_set(&slot.file) && volume_flush(v));
    slot.path[0]=0;
    assert(free_file_clusters(&slot.file) && used==7);
    assert(write_volume_flags(v,0) && !v->write_blocked);
    assert(frame_calls==frames_before && heap_calls==heap_before);
    fail=0;
    block_forget(d);
    assert(block_read(d,106,&value,1) && !value);
    assert(block_read(d,entry,&value,1) && value==(EXFAT_ENTRY_FILE&0x7f));
    assert(block_read(d,heap,&value,1) && value==0x73);
    assert(block_read(d,fat+5*4,&value,1) && !value);
    assert(source[heap]==0x7f && source[entry]==EXFAT_ENTRY_FILE && source[fat+5*4]==4);
    d->reclaim(d,0,size);
    assert(!used);
    memset(m,0,sizeof(*m));
    kfree(d->private_data);
    free(source);
    puts("exfat-ram: PASS metadata-only preparation, atomic exhaustion rollback and allocation-free deletion writes");
}

static void growth_pressure(void) {
    reset();
    const uint64_t size=256ull*1024*1024, pages=size/PMM_FRAME_SIZE;
    uint8_t *source=calloc(1,size), *map=calloc(1,pages/8);
    assert(source && map);
    struct block_device *d=block_register_boot_ram("growth",source,size);
    assert(d && d->prepare_growth);
    map[0]=3;
    for(limit=1;limit<6;limit++)
        assert(!d->prepare_metadata(d,map,pages,4) && !used && irq_enabled);
    assert(d->prepare_metadata(d,map,pages,4) && used==6);
    uint8_t byte=0x85;
    const uint64_t at=8*PMM_FRAME_SIZE, span=4*PMM_FRAME_SIZE;
    assert(!d->write(d,at,&byte,1)); /* payload cannot borrow */
    assert(!d->prepare_growth(d,size-1,2));
    assert(!d->prepare_growth(d,at,span+1)); /* return all borrowed frames */
    for(unsigned pass=0;pass<3;pass++) {
        assert(d->prepare_growth(d,at,span) && used==6);
        assert(!d->prepare_growth(d,at+span,1));
        uint8_t saved;
        assert(d->read(d,at,&saved,1) && !saved);
        assert(d->write(d,at,&byte,1) && !source[at]);
        d->reclaim(d,at,span);
        assert(used==6 && irq_enabled);
    }
    /* A transaction can top up the reserve, but the two budgets must
     * remain isolated even after a failed multi-page transfer. */
    limit=8;
    assert(d->begin_growth && d->end_growth);
    assert(!d->begin_growth(d,UINT64_MAX,1) && !d->begin_growth(d,1,UINT64_MAX));
    assert(!d->begin_growth(d,2,5) && used==6);
    assert(d->begin_growth(d,1,5) && used==8);
    assert(!d->begin_growth(d,0,0));
    uint8_t pair[2]={1,2};
    assert(!d->write(d,at-1,pair,2)); /* return the payload credit */
    assert(!d->prepare_growth(d,at,span+PMM_FRAME_SIZE+1));
    assert(d->prepare_growth(d,at,span+PMM_FRAME_SIZE));
    assert(!d->prepare_growth(d,at-1,1)); /* payload credit is protected */
    assert(d->write(d,at-1,&byte,1));
    d->end_growth(d);
    assert(used==8);
    d->reclaim(d,at-PMM_FRAME_SIZE,span+2*PMM_FRAME_SIZE);
    assert(used==6);
    assert(d->begin_growth(d,2,4) && used==8);
    d->end_growth(d);
    assert(used==6 && irq_enabled);
    /* Mix a normal allocation and borrowed pages in a failed reservation. */
    assert(!d->prepare_growth(d,at,span+2*PMM_FRAME_SIZE+1) && used==6);
    assert(d->prepare_growth(d,at,span+2*PMM_FRAME_SIZE) && used==8);
    d->reclaim(d,at,span+2*PMM_FRAME_SIZE);
    assert(used==6);
    kfree(d->private_data);
    free(source);free(map);
    reset();
    puts("exfat-ram: PASS protected growth reserve, failed partial admission, mixed rollback and repeated refill");
}

int main(void) {
    uint8_t source[4608], original[4608], data[1024];
    for(unsigned i=0;i<sizeof(source);i++)source[i]=i;
    memcpy(original,source,sizeof(source));
    assert(!block_register_ram_copy("bad",source,513));
    assert(!block_register_ram_copy("bad",source,128ull*1024*1024+512));
    assert(!block_register_ram_copy("bad",NULL,512));
    for(fail=1;fail<=2;fail++)assert(!block_register_ram_copy("fault",source,sizeof(source)));
    fail=0;full_registry();
    assert(!block_register_ram_copy("fault",source,sizeof(source)));
    reset();
    assert(allocations==2 && frees==2 && frame_frees==1);
    fail=0;struct block_device *dev=block_register_ram_copy("scratch",source,sizeof(source));assert(dev);
    assert(!dev->reclaim && !dev->prepare_metadata && dev->block_size==512 && dev->block_count==9);
    assert(dev->read(dev,3584,data,1024) && !memcmp(data,source+3584,1024));
    memset(data,0x42,sizeof(data));assert(dev->write(dev,3584,data,1024));
    assert(!memcmp(source,original,sizeof(source)));
    memset(data,0,sizeof(data));assert(dev->read(dev,3584,data,1024));
    for(unsigned i=0;i<sizeof(data);i++)assert(data[i]==0x42);
    assert(!dev->write(dev,4608,data,1) && !dev->read(dev,4608,data,1));
    assert(!dev->write(dev,UINT64_MAX,data,2) && !dev->read(dev,1,data,UINT64_MAX));
    assert(dev->flush(dev));kfree(dev->private_data);
    reset();
    live_volume();
    fragmented_release();
    metadata_pressure();
    growth_pressure();
    puts("ram-copy: PASS independent bytes, cross-page writes, exact bounds, overflow, allocation/registry cleanup");
}
