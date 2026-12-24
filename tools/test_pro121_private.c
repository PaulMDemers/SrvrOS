#if defined(SRVROS_PRO121_PATHS) && !defined(SRVROS_PRO121_HYBRID) && defined(__linux__)
#define _POSIX_C_SOURCE 200809L
#include <time.h>
#define PRO121_PATHS_HOST_CLOCK
static int time_updates;
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/pmm.h>
#include <srvros/intel_bdw_ggtt.h>
#include "pro121_high_ram.h"
#include "../kernel/src/drivers/pro121_fences.h"
#define PRO121_PRIVATE_TEST
#ifdef SRVROS_PRO121_CACHE_INVENTORY
#include "pro121_cache_fixture.inc"
#endif
#include "../kernel/src/drivers/pro121_private.inc"

#ifdef SRVROS_PRO121_CACHE_INVENTORY
static void check_census(struct private_trial *trial,unsigned n) {
    struct pro121_cpu cpu={0};
    const struct x86_cache_io io={NULL,read_cpu,read_msr,now};
    struct cache_sample *r=&census[n];
    assert(x86_cache_snapshot(&cpu.before,&io));
    for(unsigned i=0;i<6;i++) {
        struct scanout_memory_hold *h=&trial->band[i].hold[n];
        h->fault=true;
        assert(!cache_holds(trial,n));
        h->fault=false;
    }
    for(fault=1;fault<=10;fault++) {
        *r=(struct cache_sample){0};
        walks=reads=roots=0;
        assert(!private_cpu_views(trial,&cpu,4096) && !r->complete);
    }
    *r=(struct cache_sample){0};
    walks=reads=roots=fault=0;
    assert(private_cpu_views(trial,&cpu,4096) && r->complete && r->done==6);
    assert(r->pages==37 && r->strict==0x88 && r->effective==255 && walks==3);
    assert(!private_cpu_views(trial,&cpu,4096));
    if(n) {
        struct cache_sample bad=*r;
        bad.root+=4096;
        assert(!cache_same(census,&bad));
        for(unsigned i=0;i<6;i++) {
            bad=*r;
            ++bad.run[i].epoch;
            assert(!cache_same(census,&bad));
            bad=*r;
            bad.run[i].serial=census->run[i].serial;
            assert(!cache_same(census,&bad));
            bad=*r;
            bad.run[i].leaf.no_execute^=1;
            assert(!cache_same(census,&bad));
        }
        puts("PASS cache checkpoints, 8320 high RAM pages, 37 distinct prospective pages and refusal paths");
    }
}
#endif
static struct private_trial t;
static unsigned allocations,frees,fail_at;
static _Alignas(4096) uint32_t storage[6][1400*1024];
static bool active[6];
static uint64_t base(unsigned n){return pro121_high_pa[n/3][n%3];}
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
/* Compare every physical address from the allocator and its original
 * RAM-only rehearsal with the shared planner used by the desktop. */
static void check_high_entries(void) {
    unsigned checked=0;
    for(unsigned b=0;b<2;b++) {
        struct scanout_transfer_manifest m={
            .first=pair_range(b).first,.pages=P121_SPAN,.aperture_bytes=0x10000000,
            .fence_end=PAIR_FENCE,.original=table+pair_range(b).first
        };
        unsigned i=0;
        struct intel_bdw_ggtt_page plan;
        for(unsigned n=0;n<P121_BANDS;n++) {
            struct private_band *band=&t.band[b*P121_BANDS+n];
            const struct scanout_memory_hold *hold=&band->hold[1];
            assert(scanout_memory_hold_live(hold) && hold->physical==band->base);
            assert(hold->bytes==band->pages*4096ull);
            for(unsigned j=0;j<band->pages;j++,i++) {
                uint64_t physical=hold->physical+4096ull*j;
                assert(!intel_bdw_ggtt_plan_gpu_entry(&m,P121_MAX_TABLE,m.first+i,physical,&plan));
                assert(intel_bdw_model_pro121_entry(&m,m.first+i,physical,&plan));
                assert(plan.physical==physical && plan.replacement==pair_word(&t,b*P121_SPAN+i));
                assert(plan.index==m.first+i && plan.gpu_address==4096ull*(m.first+i));
                assert(plan.original==table[plan.index] && plan.mmio_offset==0x800000+8*plan.index);
                ++checked;
            }
        }
        assert(i==P121_SPAN);
        assert(!intel_bdw_model_pro121_entry(&m,m.first-1,base(0),&plan));
        assert(!intel_bdw_model_pro121_entry(&m,m.first+i,base(0),&plan));
        const uint64_t bad[]={0,0xfffff000,base(0)+1,1ull<<39,UINT64_MAX-4095};
        for(unsigned j=0;j<sizeof bad/sizeof bad[0];j++)
            assert(!intel_bdw_model_pro121_entry(&m,m.first,bad[j],&plan));
        for(uint64_t high=1;high<128;high++) {
            uint64_t physical=(high<<32)|0x12345000;
            assert(intel_bdw_model_pro121_entry(&m,m.first,physical,&plan));
            assert(plan.replacement==(physical|1) && plan.physical==physical);
        }
        m.first=P121_MAX_TABLE-P121_SPAN; /* Includes the final guard. */
        assert(!intel_bdw_model_pro121_entry(&m,m.first,base(0),&plan));
    }
    assert(checked==PAIR_WORDS);
    puts("PASS 8320 high allocator pages match the Pro pair rehearsal, ordinary planner refused all");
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
#ifdef SRVROS_PRO121_SELECT
static void check_selective(void) {
#ifdef SRVROS_PRO121_SHAPES
#include "../kernel/diagnostics/pro121_shape_checks.inc"
    assert(!sel_trial(&t));
    puts("PASS reversed trace, 240 matched pairs and baseline restore");
#elif defined(SRVROS_PRO121_DAMAGE)
    assert(sel.done==1272 && !sel.failed && !sel_trial(&t));
    assert(!sel.pending.full[0] && !sel.pending.full[1]);
    unsigned rectangles=0,fragmented=0;
    for(unsigned i=0;i<SEL_STEPS;i++) {
        const struct sel_step *a=&sel.step[i],*b=a+SEL_STEPS;
        assert(a->precise && !b->precise && !b->whole && a->lines<=b->lines &&
               a->tiles==b->tiles && a->rows==b->rows);
        if(i<625) {
            rectangles+=sel_count(i);
            fragmented+=sel_count(i)>1;
        }
    }
    assert(rectangles==933 && fragmented==145);
    assert(sel.step[1].whole && sel.step[628].lines==243200 && sel.step[628].tiles==4000);
    assert(sel.step[630].lines==255840 && sel.step[631].lines==255840);
    assert(!sel.step[632].whole && sel.step[632].lines==256000);
    for(unsigned j=0;j<SEL_WORDS;j++)assert(!sel.version[j]);
    puts("PASS 625 updates, 933 rectangles, 145 fragmented updates, four pressure cases, two policies");
#else
    static const unsigned counts[9][2]={{48,8},{94,12},{99,15},{44124,767},{46510,784},
        {45898,778},{0,0},{256000,4000},{256000,4000}};
#ifdef SRVROS_PRO121_HYBRID
    assert(SEL_COMPARE==378 && SEL_TOTAL==384);
#elif defined(SRVROS_PRO121_BALANCED)
    assert(SEL_TOTAL==378);
#else
    assert(SEL_TOTAL==18);
#endif
    assert(sel.done==SEL_TOTAL && !sel.failed && !sel_trial(&t));
    for(unsigned i=0;i<SEL_TOTAL;i++) {
        const struct sel_step *r=&sel.step[i];
        bool lines=i%36>=9 && i%36<27;
#ifdef SRVROS_PRO121_HYBRID
        if(i>=SEL_COMPARE) {
            static const unsigned extra[6][3]={{48,8,4},{256000,4000,200},{256000,4000,200},
                {1,1,1},{256000,4000,200},{256000,4000,200}};
            const unsigned *wanted=extra[i-SEL_COMPARE];
            assert(r->precise && r->whole==(wanted[1]==4000));
            assert(r->lines==wanted[0] && r->flushed==wanted[0] &&
                   r->tiles==wanted[1] && r->rows==wanted[2]);
            continue;
        }
        assert(r->whole==(lines && i%9>=7));
#endif
        assert(r->tiles==counts[i%9][1]);
#ifdef SRVROS_PRO121_PATHS
        static const unsigned rows[]={4,8,11,93,94,94,0,200,200};
        assert(!path_active && r->rows==rows[i%9]);
        assert(r->lines==(lines?counts[i%9][0]:64*r->tiles));
#else
        assert(r->lines==counts[i%9][0]);
#endif
        assert(r->precise==lines && r->flushed==(lines?r->lines:r->tiles*64));
    }
    static struct sel_damage damage;
    assert(!memcmp(&damage,&sel.pending,sizeof damage));
    assert(!sel_add(&damage,(struct sel_rect){0,0,0,1}));
    assert(!sel_add(&damage,(struct sel_rect){1,1,2,0}));
    assert(!sel_add(&damage,(struct sel_rect){2560,0,1,1}));
    assert(!sel_add(&damage,(struct sel_rect){0,UINT32_MAX,1,1}));
    assert(!memcmp(&damage,&sel.pending,sizeof damage));
    /* Reference: mark each affected pixel using the original X-tile
     * index, then compare every physical cache line on both slots. */
    static uint64_t expected[2][4000];
    unsigned seed=117;
    for(unsigned n=0;n<512;n++) {
        unsigned val[4];
        for(unsigned j=0;j<4;j++)val[j]=(seed=seed*1664525u+1013904223u)>>4;
        struct sel_rect r={val[0]%2560,val[1]%1600,1+val[2]%201,1+val[3]%35};
        if(!n)r=(struct sel_rect){2559,1599,UINT32_MAX,UINT32_MAX};
        assert(sel_add(&damage,r) && sel_add(&damage,r));
        for(unsigned y=r.y;y<1600 && y-r.y<r.h;y++)
            for(unsigned x=r.x;x<2560 && x-r.x<r.w;x++) {
                unsigned word=pro121_tile_word(x,y);
                for(unsigned i=0;i<2;i++)expected[i][word/1024]|=1ull<<(word%1024/16);
            }
        assert(!memcmp(expected,damage.lines,sizeof expected));
        if(n%5==0) {
            unsigned slot=n%2;
            memset(expected[slot],0,sizeof expected[slot]);
            memset(damage.lines[slot],0,sizeof damage.lines[slot]);
            memset(damage.tiles.bits[slot],0,sizeof damage.tiles.bits[slot]);
        }
    }
#ifdef SRVROS_PRO121_HYBRID
    /* Every possible contiguous span within a 128x8 tile. */
    memset(&damage,0,sizeof damage);
    for(unsigned top=0;top<8;top++)for(unsigned bottom=top;bottom<8;bottom++)
        for(unsigned left=0;left<8;left++)for(unsigned right=left;right<8;right++) {
            struct sel_rect r={16*left+1,top,16*(right-left)+1,bottom-top+1};
            assert(sel_add(&damage,r));
            uint64_t want=0;
            for(unsigned y=top;y<=bottom;y++)for(unsigned x=left;x<=right;x++)
                want|=1ull<<(8*y+x);
            for(unsigned slot=0;slot<2;slot++) {
                assert(damage.lines[slot][0]==want);
                damage.lines[slot][0]=0;
            }
        }
    assert(sel_add(&damage,(struct sel_rect){0,0,2559,1600}));
    assert(!damage.full[0] && !damage.full[1]);
    assert(sel_add(&damage,(struct sel_rect){0,0,UINT32_MAX,UINT32_MAX}));
    assert(sel_add(&damage,(struct sel_rect){0,0,2560,1600}));
    for(unsigned slot=0;slot<2;slot++) {
        assert(damage.full[slot]);
        for(unsigned i=0;i<4000;i++)assert(!damage.lines[slot][i]);
    }
    damage.full[1]=false;
    memset(damage.tiles.bits[1],0,sizeof damage.tiles.bits[1]);
    assert(sel_add(&damage,(struct sel_rect){2559,1599,1,1}));
    assert(damage.full[0] && !damage.full[1] && !damage.lines[0][3999] &&
           damage.lines[1][3999]==(1ull<<63));
    puts("PASS 1296 tile masks, repeated full damage, isolated catch-up and partial recovery");
#endif
    printf("PASS selective CPU coverage, %u updates, 512 rectangle unions and independent slots\n",
           (unsigned)SEL_TOTAL);
#endif
}
#endif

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
#ifdef SRVROS_PRO121_CACHE_INVENTORY
    check_census(&t,0);
#ifdef SRVROS_PRO121_PUBLISH
    assert(publish_supported() && !publish_features(0,~0u) && !publish_features(8<<8,0));
    t.watch.entries=P121_MAX_TABLE;
    t.watch.baseline=table;
    t.watch.passes=2;
    for(unsigned i=0;i<4000;i++)table[i]=(lo+4096ull*i)|1;
    table[3999]^=4096;
    assert(!publish_primary(&t,0,lo,hi));
    table[3999]^=4096;
    fault=10;
    assert(!publish_primary(&t,0,lo,hi));
    fault=0;
#endif
#endif
    memset(storage,0xcc,sizeof(storage));
    t.watch.passes=2;
    assert(!private_finish_scan(&t,1,true,lo,hi));
#ifdef PRO121_PATHS_HOST_CLOCK
    bool benchmark=argc==2 && !strcmp(argv[1],"--timing");
    if(benchmark) {
        time_updates=1;
        argc=1;
    }
#endif
    bool finished=private_finish_scan(&t,0,true,lo,hi);
#ifdef PRO121_PATHS_HOST_CLOCK
    time_updates=0;
    if(benchmark && !finished) {
        fprintf(stderr,"host update refused after %u baseline passes and %u complete updates\n",
                publication.done,sel.done);
        if(sel.done<SEL_TOTAL && publication.done==12) {
            const struct sel_step *r=&sel.step[sel.done];
            fprintf(stderr,"begin=%llu marked=%llu fenced=%llu end=%llu prior=%llu rows=%u\n",
                    (unsigned long long)r->begin,(unsigned long long)r->marked,
                    (unsigned long long)r->fenced,(unsigned long long)r->end,
                    (unsigned long long)(sel.done?sel.step[sel.done-1].end:publication.runs[11].end),
                    r->rows);
        }
        return 1;
    }
#endif
    assert(finished);
    assert(t.scanned==1 && t.phase==3 && t.verified==6);
#ifdef SRVROS_PRO121_SELECT
    check_selective();
#endif
#ifdef SRVROS_PRO121_PUBLISH
    assert(publication.done==12 && !publication.complete && !publish_primary(&t,0,lo,hi));
    assert(publication.flags_and==1 && publication.flags_or==1);
    for(unsigned i=0;i<12;i++) {
        const struct publish_run *r=&publication.runs[i];
        assert(r->pixels==((i/2)%3==2?1200u:1400u)*1024);
        assert(r->lines==t.band[i/2].pages*64 && r->padding+r->pixels==r->lines*16);
    }
#endif
    assert(!private_finish_scan(&t,0,true,lo,hi) && !private_fill(&t,0));
    assert(storage[2][1200*1024-1]==private_pattern(4095999));
    assert(!storage[2][1360*1024-1] && storage[2][1360*1024]==0xcccccccc);
    assert(!private_return(&t));
    assert(storage[3][0]==private_pattern(4096000) && storage[5][1200*1024-1]==private_pattern(8191999));
    assert(!storage[5][1360*1024-1] && storage[5][1360*1024]==0xcccccccc);
    prepare();
#ifdef SRVROS_PRO121_CACHE_INVENTORY
    check_census(&t,1);
#ifdef SRVROS_PRO121_PUBLISH
    table[3999]^=8;
    assert(!publish_primary(&t,1,lo,hi) && !publication.complete);
    table[3999]^=8;
    --publication.done;
    assert(!publish_primary(&t,1,lo,hi) && !publication.complete);
    ++publication.done;
#endif
#endif
    /* A complete table and all six holds cannot substitute for scan two. */
    assert(!pair_begin(&t,lo,hi) && !pair.owner);
    if(argc==2) {
        t.scanned=2; /* Isolated fault injection at the pair boundary. */
        negative(argv[1]);
        t.phase=4;t.scanned=2;
        assert(!private_return(&t) && !frees);
        return 0;
    }
    check_high_entries();
    t.watch.hits=1;
    assert(!private_finish_scan(&t,1,true,lo,hi) && !pair.owner && !frees);
    t.watch.hits=0;
    assert(private_finish_scan(&t,1,true,lo,hi) && pair_retired(&t));
    assert(t.scanned==2 && t.phase==6 && t.returned==6 && frees==6);
#ifdef SRVROS_PRO121_PUBLISH
    assert(publication.complete && publication.done==12);
    puts("PASS two patterns, 1064960 line flushes and CPU readback of both unbound surfaces");
#endif
    for(unsigned i=0;i<P121_MAX_TABLE;i++)assert(table[i]==((lo+(i<16383?4096ull*i:0))|1));
    assert(!pair_restore(&t) && !pair_registered(&pair.parent[0],0) && !pair_registered(&pair.parent[1],1));
    assert(!scanout_boot_gate_held(&t,pair.gate));
    for(unsigned i=0;i<6;i++)assert(!t.band[i].hold[1].active);
    assert(!private_finish_scan(&t,1,true,lo,hi) && !private_return(&t) && frees==6);
    assert(!private_fill(&t,0) && !private_create(&t));
#ifdef PRO121_PATHS_HOST_CLOCK
    if(benchmark)for(unsigned i=0;i<SEL_TOTAL;i++) {
        const struct sel_step *r=&sel.step[i];
        printf("host-paths: %u %u %llu %llu %llu\n",i,(unsigned)r->precise,
               (unsigned long long)(r->marked-r->begin),(unsigned long long)(r->fenced-r->begin),
               (unsigned long long)(r->end-r->fenced));
    }
#endif
    puts("Pro12,1 private RAM PASS 8320 shadow entries restored, allocation failures, holds, pixels, tail, exposure refusal and single release");
}
