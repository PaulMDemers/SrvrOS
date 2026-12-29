/* Bitmap ownership, invalid stale FAT and required full-chain publication. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SRVROS_SYNC_CONTENT_DISABLED_HOST_TEST
#include "../kernel/src/fs/exfat.c"
static uint8_t disk[4*1024*1024], before[sizeof(disk)];
static unsigned calls, reject_at, allocations;
static bool oom;
static unsigned heap_calls;
uint64_t timer_monotonic_us(void){return 0;}
void *kmalloc(uint64_t n){heap_calls++;void *p=oom?NULL:malloc(n);if(p)allocations++;return p;}
void kfree(void *p){if(p){assert(allocations);allocations--;free(p);}}
bool block_read(struct block_device *d,uint64_t off,void *p,uint64_t n){
 (void)d;assert(off<=sizeof(disk)&&n<=sizeof(disk)-off);memcpy(p,disk+off,n);return true;
}
bool block_write(struct block_device *d,uint64_t off,const void *p,uint64_t n){
 (void)d;assert(off<=sizeof(disk)&&n<=sizeof(disk)-off);
 if(++calls==reject_at)return false;
 memcpy(disk+off,p,n);return true;
}
static void reset(struct exfat_volume *v,struct block_device *d,unsigned cluster){
 memset(disk,0xa5,sizeof(disk));memset(disk+131072,0,cluster);
 disk[131072]=1;calls=reject_at=0;oom=false;
 *v=(struct exfat_volume){.device=d,.image_size=sizeof(disk),.cluster_size=cluster,
 .cluster_count=512,.allocation_bitmap_cluster=2,.allocation_bitmap_size=64,
 .cluster_heap_offset_bytes=131072,.fat_offset_bytes=4096};
 memcpy(before,disk,sizeof(disk));
}
static unsigned hints;
static uint64_t offsets[2], lengths[2];
static void reclaimed(struct block_device *device,uint64_t offset,uint64_t length) {
    (void)device;
    assert(hints < 2 && !(offset%4096) && length && !(length%4096));
    /* The allocator must already have published every released bit. */
    for(uint64_t n=0;n<length;n+=4096)
        assert(!bitmap_bit_is_set(disk+131072,(offset+n-131072)/4096));
    offsets[hints]=offset;
    lengths[hints++]=length;
}
static void test_reclaim(void) {
    struct block_device d={.block_size=512,.reclaim=reclaimed};
    struct exfat_volume *v=&mounts[0].volume;
    struct exfat_file f={.volume=v,.first_cluster=3,.allocated_clusters=2,.no_fat_chain=true};
    reset(v,&d,4096);
    disk[131072]=7;
    struct exfat_file_slot alias={.file=f,.path="/alias"};
    mounts[0].used=true;
    mounts[0].file_count=1;
    mounts[0].file_blocks[0]=&alias;
    assert(free_file_clusters(&f) && !calls && !hints && disk[131072]==7);
    alias.path[0]=0;
    assert(free_file_clusters(&f) && hints==1 && disk[131072]==1);
    assert(offsets[0]==131072+4096 && lengths[0]==8192);
    mounts[0].used=false;
    mounts[0].file_blocks[0]=NULL;

    /* A non-monotonic chain 7 -> 3 -> 4 brackets allocated cluster 5
     * and already-free cluster 6. Neither belongs to this release. */
    f.no_fat_chain=false;
    f.first_cluster=7;
    f.allocated_clusters=3;
    for(unsigned scenario=0;scenario<4;scenario++) {
        reset(v,&d,4096);
        disk[131072]=0x2f;
        write_u32(disk+4096+7*4,3);
        write_u32(disk+4096+3*4,4);
        write_u32(disk+4096+4*4,0xffffffffu);
        hints=0;
        if(scenario==1)reject_at=2; /* FAT write */
        if(scenario==2)reject_at=4; /* bitmap write */
        oom=scenario==3;
        heap_calls=0;
        v->mutation_depth=1;
        mutation_reads_reset(v);
        mutation_reads.next=EXFAT_READ_CACHE_ROWS-1;
        bool ok=free_file_clusters(&f);
        assert(ok==!reject_at && !allocations && !heap_calls);
        assert(!mutation_reads.reclaim_busy);
        mutation_reads_reset(NULL);
        if(!ok)assert(v->write_blocked && disk[131072]==0x2f);
        else assert(disk[131072]==9);
        if(reject_at)assert(!hints);
        else {
            assert(hints==2 && offsets[0]==131072+4096 && lengths[0]==8192);
            assert(offsets[1]==131072+5*4096 && lengths[1]==4096);
        }
    }
    oom=false;
    puts("exfat-reclaim: PASS final alias, fragmented runs, publication failures and zero-heap release");
}
/* Two disjoint bitmap clusters. The file spans both halves of the map.
 * Only the FAT and bitmap are accessed on this sparse test volume. */
enum { HEAP_BASE=1024*1024, SECOND_MAP=HEAP_BASE+3*4096, HIGH_BIT=65499 };
static void wide_hint(struct block_device *device,uint64_t offset,uint64_t length) {
    (void)device;
    assert(!bitmap_bit_is_set(disk+HEAP_BASE,1));
    assert(!bitmap_bit_is_set(disk+SECOND_MAP,HIGH_BIT-32768));
    assert(hints<2 && length==4096);
    assert(offset==HEAP_BASE+4096ull*(hints ? HIGH_BIT : 1));
    ++hints;
}
static void test_split_bitmap(void) {
    struct block_device d={.block_size=512,.reclaim=wide_hint};
    for(unsigned fault=0;fault<2;fault++) {
        struct exfat_volume v={.device=&d,.image_size=HEAP_BASE+65500ull*4096,
            .cluster_size=4096,.sector_size=512,.cluster_count=65500,.mutation_depth=1,
            .allocation_bitmap_cluster=2,.allocation_bitmap_size=8188,
            .cluster_heap_offset_bytes=HEAP_BASE,.fat_offset_bytes=4096};
        struct exfat_file f={.volume=&v,.first_cluster=HIGH_BIT+2,.allocated_clusters=2};
        memset(disk,0,sizeof(disk));
        write_u32(disk+4096+2*4,5);
        write_u32(disk+4096+5*4,0xffffffffu);
        write_u32(disk+4096+(HIGH_BIT+2)*4,3);
        write_u32(disk+4096+3*4,0xffffffffu);
        disk[HEAP_BASE]=15; /* bitmap, low file extent, neighbour, second map */
        bitmap_set_bit(disk+SECOND_MAP,HIGH_BIT-32768);
        calls=hints=heap_calls=0;
        oom=true;
        reject_at=fault ? 4 : 0;
        mutation_reads_reset(&v);
        assert(free_file_clusters(&f)==!fault);
        assert(!heap_calls && !mutation_reads.reclaim_busy && calls==4);
        assert(disk[HEAP_BASE]==13 && hints==(fault ? 0u : 2u));
        assert(v.write_blocked==!!fault);
        assert(bitmap_bit_is_set(disk+SECOND_MAP,HIGH_BIT-32768)==!!fault);
        mutation_reads_reset(NULL);
    }
    oom=false;
    puts("exfat-reclaim: PASS split bitmap, descending chain and failed second publication");
}
int main(void){
 struct block_device d={0};struct exfat_volume v;uint32_t first;bool nofat;
 for(unsigned c=0;c<2;c++)for(unsigned b=0;b<2;b++){
  d.block_size=b?4096:512;reset(&v,&d,c?131072:4096);v.sector_size=b?4096:512;
  assert(allocate_clusters(&v,130,&first,&nofat)&&first==3&&nofat&&calls==1&&!allocations);
  assert(!memcmp(disk+4096,before+4096,4096));
  for(unsigned i=0;i<512;i++)assert(bitmap_bit_is_set(disk+131072,i)==(i<131));
  struct exfat_file f={.volume=&v,.first_cluster=first,.allocated_clusters=130,.no_fat_chain=true};
  assert(free_file_clusters(&f)&&calls==2&&!allocations);
  assert(!memcmp(disk,before,sizeof(disk)));
  assert(allocate_contiguous_clusters(&v,1,&first)&&first==3);
  assert(read_u32(disk+4096+first*4)==0xffffffffu);
 }
 for(unsigned start=127;start<=128;start++)for(unsigned n=1;n<=130;n+=129){
  reset(&v,&d,4096);
  assert(write_linked_fat_range(&v,start,n,true));
  for(unsigned i=0;i<n;i++)assert(read_u32(disk+4096+(start+i)*4)==(i+1==n?0xffffffffu:start+i+1));
  unsigned begin=4096+start*4,end=begin+n*4;
  assert(!memcmp(disk,before,begin)&&!memcmp(disk+end,before+end,sizeof(disk)-end));
 }
 reset(&v,&d,4096);assert(write_linked_fat_range(&v,513,1,true));
 assert(read_u32(disk+4096+513*4)==0xffffffffu);
 assert(!write_linked_fat_range(&v,513,2,true)&&!write_linked_fat_range(&v,2,0,true));
 reset(&v,&d,4096);oom=true;
 assert(!allocate_clusters(&v,2,&first,&nofat)&&!calls&&!allocations&&!memcmp(disk,before,sizeof(disk)));
 reset(&v,&d,4096);reject_at=1;
 assert(!allocate_clusters(&v,2,&first,&nofat)&&v.write_blocked&&calls==1&&!allocations);
 assert(!allocate_clusters(&v,2,&first,&nofat)&&calls==1);
 for(unsigned fail=1;fail<=3;fail++){
  reset(&v,&d,4096);reject_at=fail;
  assert(!write_linked_fat_range(&v,127,130,true)&&v.write_blocked&&calls==fail);
  assert(!write_linked_fat_range(&v,2,1,true)&&calls==fail);
 }
 test_reclaim();
 test_split_bitmap();
 puts("exfat-nofat: PASS stale FAT preserved, exact bitmap, directory EOC, complete conversion links/terminal, neighbours, boundaries, OOM and required-write quarantine");
}
