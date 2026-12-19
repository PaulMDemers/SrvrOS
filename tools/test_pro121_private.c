#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/pmm.h>
#include "../kernel/src/drivers/pro121_fences.h"
#define PRO121_PRIVATE_TEST
#include "../kernel/src/drivers/pro121_private.inc"

static struct private_trial t;
static unsigned allocations,frees,fail_at;
static uint32_t storage[6][1400*1024];
static bool active[6];
static uint64_t base(unsigned n){return 0x100000000ull+0x1000000ull*n;}
static unsigned slot(uint64_t pa) {
    for(unsigned i=0;i<6;i++)if(pa==base(i))return i;
    assert(0);return 3;
}
uint64_t pmm_alloc_frames_above_tagged(uint64_t count,uint64_t min,enum pmm_frame_tag tag) {
    assert(min==base(0) && tag==PMM_FRAME_GENERAL && allocations<6);
    if(allocations+1==fail_at)return 0;
    assert(count==(allocations%3==2?1360:1400));
    active[allocations]=true;
    return base(allocations++);
}
bool pmm_frames_have_tag(uint64_t pa,uint64_t count,enum pmm_frame_tag tag) {
    unsigned n=slot(pa);
    return count==(n%3==2?1360:1400) && tag==(active[n]?PMM_FRAME_GENERAL:PMM_FRAME_FREE);
}
void *pmm_phys_to_virt(uint64_t pa){assert(active[slot(pa)]);return storage[slot(pa)];}
void pmm_free_frame_range(uint64_t pa,uint64_t count) {
    assert(slot(pa)==5-frees && pmm_frames_have_tag(pa,count,PMM_FRAME_GENERAL));
    active[slot(pa)]=false;++frees;
}
static void reset(void) {
    memset(&t,0,sizeof(t));memset(active,0,sizeof(active));allocations=frees=fail_at=0;
}
static void classify(void) {
    static uint64_t words[P121_MAX_TABLE];
    const uint64_t hi=1ull<<38;
    const uint64_t ref=hi|1;
    for(unsigned i=P121_APERTURE;i<P121_MAX_TABLE;i++)words[i]=ref;
    struct private_shared m=private_locate(words,hi,hi+4096);
    assert(m.valid && m.guard && m.guard_present && !m.total && !m.runs);
    words[P121_MAX_TABLE-1]=0;
    words[0]=words[3999]=words[4000]=words[4127]=words[4128]=words[65535]=ref;
    words[1]=hi; /* absent even with matching address bits */
    m=private_locate(words,hi,hi+4096);
    assert(m.valid && !m.guard_present && !m.guard && m.total==6 && m.runs==4);
    assert(!m.ranges[0].first && m.ranges[0].end==1);
    assert(m.ranges[1].first==3999 && m.ranges[1].end==4001);
    assert(m.ranges[2].first==4127 && m.ranges[2].end==4129);
    assert(m.ranges[3].first==65535 && m.ranges[3].end==65536);
    words[P121_MAX_TABLE-1]=ref+4096;
    m=private_locate(words,hi,hi+4096);
    assert(m.valid && !m.guard && m.guard_present);
    words[P121_MAX_TABLE-1]=ref|2;
    assert(!private_locate(words,hi,hi+4096).valid);
    words[P121_MAX_TABLE-1]=ref;
    words[0]=ref|2;
    assert(!private_locate(words,hi,hi+4096).valid);
    memset(words,0,P121_APERTURE*sizeof(*words));
    assert(!private_locate(words,0,hi).valid);
    words[P121_MAX_TABLE-2]=ref+4096;
    assert(!private_locate(words,hi,hi+4096).valid);
    words[P121_MAX_TABLE-2]=ref;
    for(unsigned i=0;i<32;i++)words[2*i]=ref;
    assert(private_locate(words,hi,hi+4096).valid);
    words[64]=ref;
    assert(!private_locate(words,hi,hi+4096).valid);
    memset(words,0,sizeof(words));
    const uint64_t sample[]={0,0x12345000,0x3001,hi|1,hi|1,0x1001,0x3003,0x4001,
                             hi|1,0x5001,0x5001};
    words[1]=0x1001; /* aperture alias */
    memcpy(words+P121_APERTURE,sample,sizeof(sample));
    struct private_classes c=private_classify(words,P121_APERTURE+11,0x3000,0x5000);
    assert(c.zero==1 && c.invalid==1 && c.single==1 && !c.unknown);
    assert(c.uniform==5 && c.mixed==2 && c.groups==4 && c.largest==3 && c.flags==1);
    assert(c.cross==2 && c.stolen==3 && c.longest==2);
    for(unsigned i=0;i<P121_MAX_TABLE;i++)words[i]=hi|0x11;
    c=private_classify(words,P121_MAX_TABLE,0,4096);
    assert(c.groups==1 && c.uniform==983039 && c.cross==983039 && c.largest==983039);
    assert(c.longest==983039 && c.flags==0x11 && !c.mixed && !c.stolen);
    memset(words,0,sizeof(words));
    words[P121_APERTURE]=1ull<<39|1;
    c=private_classify(words,P121_MAX_TABLE,0,4096);
    assert(c.unknown==1 && c.zero==983038 && !c.groups);
}
static uint64_t table[P121_MAX_TABLE];
static const uint64_t lo=0x80000000,hi=0x84000000;

static void prepare(void) {
    for(unsigned i=0;i<P121_MAX_TABLE;i++)table[i]=(lo+(i<16383?4096ull*i:0))|1;
    t.watch.baseline=table;
    t.watch.passes=4;
    t.watch.entries=P121_MAX_TABLE;
    for(unsigned i=0;i<6;i++){
        struct private_band *b=&t.band[i];
        assert(scanout_memory_hold_begin(&b->memory,&b->token,&b->hold[1]));
    }
}
static void negative(const char *mode) {
    struct scanout_interval competitor={0};
    if(!strcmp(mode,"collision")) {
        assert(scanout_interval_protect_boot_framebuffer(0xc0000000,0xb0000000,0x10000000,PAIR_FENCE));
        assert(scanout_interval_claim_gpu_only(&competitor,0xc0000000,0xb0000000,0x10000000,
            PAIR_FENCE,0x800000,pair_range(1)));
        assert(!pair_begin(&t,lo,hi) && !pair.mapped && pair_registered(&competitor,1));
        return;
    }
    if(!strcmp(mode,"drift")) {
        table[pair_index(8319)]^=4096;
        assert(!pair_begin(&t,lo,hi) && !pair.gate && !pair.mapped);
        return;
    }
    assert(pair_begin(&t,lo,hi) && !pair_begin(&t,lo,hi));
    assert(!scanout_boot_gate_enter(&competitor,0xc0000000,0xb0000000,0x10000000,PAIR_FENCE));
    for(unsigned i=0;i<2;i++)
        assert(!scanout_interval_claim_gpu_only(&competitor,0xc0000000,0xb0000000,0x10000000,
            PAIR_FENCE,0x800000,(struct scanout_space_range){pair_range(i).first+4159,1}));
    for(unsigned i=0;i<6;i++)assert(!scanout_memory_hold_end(&t.band[i].hold[1]));
    if(!strcmp(mode,"partial")) {
        assert(!pair_forward(&t,4161) && pair.mapped==4161);
        assert(pair_restore(&t) && pair.restored==4161 && !pair_retired(&t));
        return;
    }
    assert(pair_forward(&t,8320) && !pair_forward(&t,8320));
    assert(pair.shadow[0]==(base(0)|1) && pair.shadow[4159]==(base(2)+1359*4096+1));
    assert(pair.shadow[4160]==(base(3)|1) && pair.shadow[8319]==(base(5)+1359*4096+1));
    if(!strcmp(mode,"corrupt"))pair.shadow[4159]^=4096;
    else if(!strcmp(mode,"stale"))pair.loan[1].serial++;
    else if(!strcmp(mode,"lost"))t.band[5].hold[1].fault=true;
    else if(!strcmp(mode,"guard"))t.watch.drift=1;
    else assert(0);
    assert(!pair_restore(&t) && !pair_retired(&t));
    assert(scanout_boot_gate_held(&t,pair.gate) && pair_registered(&pair.loan[0],0));
    assert(!scanout_memory_hold_end(&t.band[0].hold[1]));
}
int main(int argc,char **argv) {
    classify();
    for(unsigned i=1;i<=6;i++) {
        reset();fail_at=i;assert(!private_create(&t) && t.created==i-1);
        assert(!private_fill(&t,0) && !private_return(&t) && !frees);
    }
    reset();assert(private_create(&t) && !private_create(&t));
    assert(!private_fill(&t,0) && !private_return(&t));
    for(unsigned i=0;i<6;i++) {
        struct private_band *b=&t.band[i];
        assert(scanout_memory_hold_begin(&b->memory,&b->token,&b->hold[0]));
    }
    memset(storage,0xcc,sizeof(storage));
    t.watch.passes=2;
    assert(!private_finish_scan(&t,1,true,lo,hi));
    assert(private_finish_scan(&t,0,true,lo,hi));
    assert(t.scanned==1 && t.phase==3 && t.verified==6);
    assert(!private_finish_scan(&t,0,true,lo,hi) && !private_fill(&t,0));
    assert(storage[2][1200*1024-1]==private_pattern(4095999));
    assert(!storage[2][1360*1024-1] && storage[2][1360*1024]==0xcccccccc);
    assert(!private_return(&t));
    assert(storage[3][0]==private_pattern(4096000) && storage[5][1200*1024-1]==private_pattern(8191999));
    assert(!storage[5][1360*1024-1] && storage[5][1360*1024]==0xcccccccc);
    prepare();
    /* A complete table and all six holds cannot substitute for scan two. */
    assert(!pair_begin(&t,lo,hi) && !pair.owner);
    if(argc==2) {
        t.scanned=2; /* Isolated fault injection at the pair boundary. */
        negative(argv[1]);
        t.phase=4;t.scanned=2;
        assert(!private_return(&t) && !frees);
        return 0;
    }
    t.watch.hits=1;
    assert(!private_finish_scan(&t,1,true,lo,hi) && !pair.owner && !frees);
    t.watch.hits=0;
    assert(private_finish_scan(&t,1,true,lo,hi) && pair_retired(&t));
    assert(t.scanned==2 && t.phase==6 && t.returned==6 && frees==6);
    for(unsigned i=0;i<P121_MAX_TABLE;i++)assert(table[i]==((lo+(i<16383?4096ull*i:0))|1));
    assert(!pair_restore(&t) && !pair_registered(&pair.parent[0],0) && !pair_registered(&pair.parent[1],1));
    assert(!scanout_boot_gate_held(&t,pair.gate));
    for(unsigned i=0;i<6;i++)assert(!t.band[i].hold[1].active);
    assert(!private_finish_scan(&t,1,true,lo,hi) && !private_return(&t) && frees==6);
    assert(!private_fill(&t,0) && !private_create(&t));
    puts("Pro12,1 private RAM PASS 8320 shadow entries restored, allocation failures, holds, pixels, tail, exposure refusal and single release");
}
