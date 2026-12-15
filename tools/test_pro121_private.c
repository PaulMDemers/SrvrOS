#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/pmm.h>
#include "../kernel/src/drivers/pro121_fences.h"
#define PRO121_PRIVATE_TEST
#include "../kernel/src/drivers/pro121_private.inc"

static struct private_trial t;
static unsigned allocations,frees,fail_at;
static uint32_t storage[3][1400*1024];
static bool active[3];
static uint64_t base(unsigned n){return 0x100000000ull+0x1000000ull*n;}
static unsigned slot(uint64_t pa) {
    for(unsigned i=0;i<3;i++)if(pa==base(i))return i;
    assert(0);return 3;
}
uint64_t pmm_alloc_frames_above_tagged(uint64_t count,uint64_t min,enum pmm_frame_tag tag) {
    assert(min==base(0) && tag==PMM_FRAME_GENERAL && allocations<3);
    if(allocations+1==fail_at)return 0;
    assert(count==(allocations==2?1360:1400));
    active[allocations]=true;
    return base(allocations++);
}
bool pmm_frames_have_tag(uint64_t pa,uint64_t count,enum pmm_frame_tag tag) {
    unsigned n=slot(pa);
    return count==(n==2?1360:1400) && tag==(active[n]?PMM_FRAME_GENERAL:PMM_FRAME_FREE);
}
void *pmm_phys_to_virt(uint64_t pa){assert(active[slot(pa)]);return storage[slot(pa)];}
void pmm_free_frame_range(uint64_t pa,uint64_t count) {
    assert(slot(pa)==2-frees && pmm_frames_have_tag(pa,count,PMM_FRAME_GENERAL));
    active[slot(pa)]=false;++frees;
}
static void reset(void) {
    memset(&t,0,sizeof(t));memset(active,0,sizeof(active));allocations=frees=fail_at=0;
}
int main(void) {
    for(unsigned i=1;i<=3;i++) {
        reset();fail_at=i;assert(!private_create(&t) && t.created==i-1);
        assert(!private_fill(&t,0) && !private_return(&t) && !frees);
    }
    reset();assert(private_create(&t) && !private_create(&t));
    assert(!private_fill(&t,0) && !private_return(&t));
    struct private_band *b=&t.band[0];
    assert(scanout_memory_hold_begin(&b->memory,&b->token,&b->hold[0]));
    t.phase=3;t.scanned=1;
    assert(!private_fill(&t,0) && scanout_memory_hold_end(&b->hold[0]));
    memset(storage,0xcc,sizeof(storage));
    for(unsigned n=0;n<3;n++)assert(private_fill(&t,n) && !private_fill(&t,n));
    assert(storage[2][1200*1024-1]==private_pattern(4095999));
    assert(!storage[2][1360*1024-1] && storage[2][1360*1024]==0xcccccccc);
    assert(!private_return(&t));
    t.phase=4;t.scanned=2;t.watch.hits=1;assert(!private_return(&t));
    t.watch.hits=0;assert(private_return(&t) && !private_return(&t) && frees==3);
    assert(!private_fill(&t,0) && !private_create(&t));
    puts("Pro12,1 private RAM PASS 4160 pages, allocation failures, holds, pixels, tail, exposure refusal and single release");
}
