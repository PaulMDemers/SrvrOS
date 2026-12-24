/* RAM-only adapter for the shared desktop fixture. The hardware grants
 * below are assumptions. No native address may be dereferenced here. */
#ifndef SRVROS_PRO121_DESKTOP_MODEL
#error Host test only
#endif
_Static_assert(DESK_SOURCE==0x09ff063f && DESK_CONTROL==0x98000400 &&
    DESK_STRIDE==10240 && DESK_TILES==4000 && DESK_PAGES==4160 && DESK_DEVICE==0x162b,
    "Pro geometry");

enum { MODEL_ENTRIES=1<<20, MODEL_FENCE=8704, MODEL_RING=16111,
       MODEL_ALIAS=16383, MODEL_APERTURE=65536, MODEL_CANARY=0x79a531bd };
_Alignas(4096) static uint64_t ggtt[MODEL_ENTRIES];
static uint64_t *table[2]; /* Raw test oracle and fault injection only. */
static uint32_t recovery[MODEL_FENCE*1024], ring_image[16*1024];
static uint32_t *allocation[2][3];
static const unsigned pages[]={1400,1400,1360};
#include "pro121_high_ram.h"
/* Retain the original low-address run as a separate regression control. */
static const uint64_t low_pa[2][3]={
    {0x60000000,0x64000000,0x62000000},
    {0x63000000,0x61000000,0x65000000}
};
static const uint64_t (*pa)[3]=pro121_high_pa;
enum { MODEL_CUTS=22, MODEL_FLUSH, MODEL_REVOKE, MODEL_RESTORE_INVALIDATE,
       MODEL_RESTORE_WRITE, MODEL_DRAG, MODEL_ACQUIRE, MODEL_VIEW_LOST,
       MODEL_STALE_TRANSLATION, MODEL_CLOSE_ALIAS, MODEL_TRUNCATED, MODEL_LOW,
       MODEL_SA_WRITE, MODEL_SA_POST, MODEL_NO_FLUSH, MODEL_NO_RETIRE, MODEL_STUCK,
       MODEL_CACHE_DRIFT, MODEL_SA_STALE, MODEL_ENGINE_STALE, MODEL_EXPIRED, MODEL_DIRTY,
       MODEL_PROOF_LOST, MODEL_LATE_STALE,
       MODEL_PAIR_BASELINE, MODEL_PAIR_BIND, MODEL_PAIR_SA, MODEL_PAIR_ENGINE,
       MODEL_PAIR_COPY, MODEL_PAIR_ARM, MODEL_PAIR_WAIT, MODEL_PAIR_RETURN,
       MODEL_PAIR_RESTORE, MODEL_PAIR_RELEASE };
static unsigned published, seen_flushes, cut, mode;
static bool after_store, revoked;
static bool visible=true;
static uint64_t initial_pte(unsigned index) {
    return index<MODEL_ALIAS ? NATIVE_DUMMY+4096ull*index : NATIVE_DUMMY;
}
static bool ranges(uint64_t a,uint64_t b) {
    uint64_t limit=(MODEL_ENTRIES-1ull)*4096;
    return !(a%0x40000 || b%0x40000) && a>=MODEL_APERTURE*4096ull &&
           b>=MODEL_APERTURE*4096ull && a<=limit-DESK_BYTES && b<=limit-DESK_BYTES &&
           (a+DESK_BYTES<=b || b+DESK_BYTES<=a);
}
static unsigned reader_pins;
static void device_seed(void);
#include "pro121_graphics_memory.h"
/* Compute an independent expected entry without calling desk_entry. */
static uint64_t expected_pte(unsigned b,unsigned i,bool bound) {
    if(!bound)return initial_pte(desk_gpu[b]/4096+i);
    unsigned n=i<1400?0:i<2800?1:2;
    return (pa[b][n]+4096ull*(i-1400*n))|1;
}
static uint32_t *model_page(unsigned b,unsigned i) {
    assert(b<2 && i<DESK_PAGES);
    unsigned n=i/1400;
    return allocation[b][n]+(i%1400)*1024;
}
static void model_init(void) {
    assert(!ranges(0x10200000,0x10800000)); /* Air spacing overlaps. */
    assert(!ranges(0x00fc0000,0x05040000)); /* Ubuntu aperture addresses. */
    assert(!ranges(0x20001000,0x22000000) && !ranges(0x20000000,0xff000000));
    assert(ranges(desk_gpu[0],desk_gpu[1]));
    for(unsigned i=0;i<MODEL_ENTRIES;i++)ggtt[i]=initial_pte(i);
    for(unsigned i=0;i<MODEL_FENCE*1024;i++)recovery[i]=0xdeadbeefu^i;
    for(unsigned i=0;i<16*1024;i++)ring_image[i]=MODEL_CANARY^i;
    assert(scanout_interval_protect_boot_framebuffer(MODEL_ENDPOINT));
    assert(scanout_interval_claim_driver(&protected_ring,&desk,MODEL_ENDPOINT,ring_span));
    assert(scanout_interval_borrow_driver(&ring_seed,&protected_ring,&desk,ring_span));
    assert(scanout_interval_seal_driver(&ring_seed,&protected_ring,&desk));
    scanout_interval_release(&ring_seed);
    assert(!pair_available());
    supplied[0]=supplied[1]=HANDOFF_ALL; /* Explicit synthetic provider only. */
    for(unsigned b=0;b<2;b++)table[b]=ggtt+span(b).first;
}
/* Decode the simulated translation independently of the GPU slot and
 * tile number. A truncated or ambiguous physical address has no match. */
static uint32_t *resolve_tile(uint64_t entry) {
    uint32_t *result=NULL;
    if((entry&4095)!=1)return NULL;
    uint64_t physical=entry-1;
    for(unsigned b=0;b<2;b++)for(unsigned n=0;n<DESK_BANDS;n++) {
        uint64_t offset=physical-pa[b][n];
        if(offset>=4096ull*pages[n])continue;
        if(result)return NULL;
        result=allocation[b][n]+offset/sizeof(uint32_t);
    }
    return result;
}
#include "pro121_device_model.h"
static void model_check_frame(const uint32_t *pixels) {
    unsigned b=desk.front;
    /* Resolve each live tile via the simulated GGTT, then compare all pixels. */
    for(unsigned i=0;i<4000;i++) {
        assert(ggtt[live/4096+i]==expected_pte(b,i,true));
        assert(slots[b].translation[i]==expected_pte(b,i,true));
        uint32_t *tile=resolve_tile(slots[b].translation[i]);
        assert(tile==model_page(b,i) && reader_pins==pin(b) && !device.pending);
        tile=device.pixels[b][i];
        for(unsigned y=0;y<8;y++)
            assert(!memcmp(tile+y*128,pixels+(i/20*8+y)*2560+i%20*128,512));
    }
}
static void model_flush(unsigned b,uint32_t *p) {
    uintptr_t a=(uintptr_t)p;
    unsigned hits=0;
    for(unsigned n=0;n<3;n++) {
        uintptr_t start=(uintptr_t)allocation[b][n];
        if(a>=start && a<start+pages[n]*4096u) {
            unsigned page=n*1400+(a-start)/4096;
            assert(!(a%4096) && page<4000 && table[b][page]==expected_pte(b,page,true));
            assert(!dirty[b][page]);
            device_queue(b,page,p);
            dirty[b][page]=true;
            dirty_count++;
            hits++;
        }
    }
    assert(hits==1);
    visible=false;
    if(flushes==1399)pair_interrupt(MODEL_PAIR_COPY);
    if(mode==MODEL_REVOKE && flushes==1399)revoked=true;
}
static void model_preserved(bool success) {
    assert(memory_open && memory_held(&desk));
    for(unsigned i=0;i<MODEL_FENCE*1024;i++)assert(recovery[i]==(0xdeadbeefu^i));
    for(unsigned i=0;i<16*1024;i++)assert(ring_image[i]==(MODEL_CANARY^i));
    for(unsigned i=0;i<MODEL_ENTRIES;i++) {
        if(!success && ((i>=desk_gpu[0]/4096 && i<desk_gpu[0]/4096+DESK_PAGES) ||
                        (i>=desk_gpu[1]/4096 && i<desk_gpu[1]/4096+DESK_PAGES)))continue;
        assert(ggtt[i]==initial_pte(i));
    }
    for(unsigned b=0;b<2;b++)for(unsigned i=4000;i<4160;i++) {
        uint32_t *page=model_page(b,i);
        for(unsigned j=0;j<1024;j++)assert(page[j]==MODEL_CANARY);
    }
}
static void model_finish(bool success) {
    struct service_window window=service_window_begin();
    uint64_t prior=root;
    vmm_switch_address_space(desk.root);
    model_preserved(success);
    if(success) {
        assert(!live && !programmed && !published && visible && seen_flushes==flushes);
        assert(!reader_pins && !device.pending && device.accepted==desk.retired);
        if(pa!=low_pa) {
            assert(desk.invalidations && desk.invalidations<=4 && !(desk.invalidations%2));
            for(unsigned i=0;i<desk.invalidations;i++) {
                const struct model_sync *r=&transactions[i];
                assert(r->verified && r->restoring==(i%2) && r->sa.complete &&
                       r->sa_reads==2 && r->sa_writes==1 && r->run==MODEL_RUNS);
                for(unsigned n=0;n<MODEL_RUNS;n++) {
                    const struct intel_bdw_tlb *t=&r->tlb[n];
                    assert(t->complete && t->completed_mask==31 && t->requested_mask==31);
                    for(unsigned e=0;e<5;e++)assert(t->polls[e]==2);
                }
            }
        }
        assert(memory_close() && !memory_open && !memory_epoch);
        assert(display_present_unprepare_owned(&desk.token) && display_access_unpin(&desk.token));
        assert(display_access_release(&desk.token,true) && display_present_handoff_idle());
    } else {
        assert(desk.fault && poisoned && display_access_pinned(&desk.token));
        assert(!memory_close() && memory_held(&desk));
    }
    vmm_switch_address_space(prior);
    service_window_end(window);
}

/* The model supplies all six allocations independently of the descriptors
 * consumed by the backend. Reject descriptor aliases before the first store. */
static void model_refusals(void) {
    for(unsigned b=0;b<2;b++)for(unsigned n=0;n<3;n++) {
        struct bdw_band *band=&desk.bands[b][n];
        slots[b].ram[n]=MODEL_UC;
        assert(!desk_prepare(0xb0000000,2560,1600));
        slots[b].ram[n]=MODEL_WB;
        band->words=allocation[1-b][n];
        assert(!desk_prepare(0xb0000000,2560,1600));
        band->words=allocation[b][n];
        --band->pages;
        assert(!desk_prepare(0xb0000000,2560,1600));
        ++band->pages;
        desk.band_pa[b][n]=pa[1-b][n];
        assert(!desk_prepare(0xb0000000,2560,1600));
        desk.band_pa[b][n]=pa[b][n];
    }
    for(unsigned b=0;b<2;b++) {
        struct pro_slot *s=&slots[b];
        ++s->grant_id;
        assert(!desk_prepare(0xb0000000,2560,1600));
        --s->grant_id;
        ++s->loan_id;
        assert(!desk_prepare(0xb0000000,2560,1600));
        --s->loan_id;
        for(unsigned j=0;j<VIEWS;j++) {
            struct pro_view saved=s->view[j];
            s->view[j]=slots[1-b].view[j];
            assert(!desk_prepare(0xb0000000,2560,1600));
            s->view[j]=saved;
            s->view[j].cache=MODEL_WB;
            assert(!desk_prepare(0xb0000000,2560,1600));
            s->view[j]=saved;
            s->view[j].root=0x2000;
            assert(!desk_prepare(0xb0000000,2560,1600));
            s->view[j]=saved;
            s->view[j].writable=false;
            assert(!desk_prepare(0xb0000000,2560,1600));
            s->view[j]=saved;
        }
    }
    assert(!desk.stores && !arms && !desk.prepared);
}

/* Isolate each cut in the binding primitive. Reset only the host fixture
 * between cases. No driver recovery is attempted on uncertain state. */
static void model_exchange_cuts(void) {
    uint64_t snapshot[2][DESK_PAGES];
    for(unsigned bound=0;bound<=1;bound++) {
        published=desk.bound=bound;
        for(unsigned b=0;b<2;b++)for(unsigned i=0;i<DESK_PAGES;i++)
            snapshot[b][i]=expected_pte(b,i,bound);
        for(unsigned b=0;b<2;b++) {
            memcpy(slots[b].translation,snapshot[b],sizeof snapshot[b]);
            for(unsigned e=0;e<INTEL_BDW_TLB_ENGINES;e++)
                memcpy(engine_cache[e][b],snapshot[b],sizeof snapshot[b]);
        }
        for(unsigned pos=0;pos<2*DESK_PAGES;pos++)for(unsigned after=0;after<2;after++) {
            for(unsigned b=0;b<2;b++)memcpy(table[b],snapshot[b],sizeof snapshot[b]);
            pending_translation=false;
            cut=pos+1;after_store=after;
            desk.stores=0;
            assert(!desk_bind(!bound));
            assert(desk.stores==pos && !desk.invalidations && !arms && published==bound);
            for(unsigned b=0;b<2;b++)for(unsigned i=0;i<DESK_PAGES;i++) {
                bool changed=b*DESK_PAGES+i<pos+after;
                assert(table[b][i]==expected_pte(b,i,changed?!bound:bound));
            }
        }
    }
    model_preserved(false);
    puts("PASS 33280 private GGTT cuts, before and after bind and restore stores");
}

/* Cross both physical band boundaries and both sides of X-tile edges.
 * Compare old and new surfaces independently of the driver's damage mask. */
static void model_drag(void) {
    assert(display_present_begin(7));
    uint32_t *pixels=display_present_owned_staging(7)->address;
    uint32_t *saved=malloc(4000*4096);
    assert(saved);
    memset(pixels,0,4000*4096);
    unsigned prev=0;
    for(unsigned n=0;n<32;n++) {
        unsigned x=n<16?13+n*81:13+(31-n)*81+1;
        unsigned front=desk.front;
        if(n) {
            model_check_frame(pixels);
            for(unsigned i=0;i<4000;i++)memcpy(saved+i*1024,model_page(front,i),4096);
            display_present_damage(prev,289,1124,890);
        }
        for(unsigned y=289;y<1179;y++) {
            uint32_t *line=pixels+y*2560;
            if(n)memset(line+prev,0,1124*4);
            for(unsigned j=0;j<1124;j++)line[x+j]=0x80000000u|(y<<12)|j;
        }
        display_present_damage(x,289,1124,890);
        assert(display_present_frame(7) && desk.front==n%2 && arms==n+1);
        model_check_frame(pixels);
        if(n)for(unsigned i=0;i<4000;i++)
            assert(!memcmp(saved+i*1024,model_page(front,i),4096));
        prev=x;
    }
    free(saved);
    assert(display_present_end(7) && desk.retired==33 && !live && !programmed);
    model_finish(true);
    puts("PASS 32 moving window frames, all pixels and previous fronts verified");
}

static void model_failure(void) {
    assert(display_present_begin(7));
    if(mode==MODEL_FLUSH || mode==MODEL_REVOKE) {
        assert(!display_present_frame(7) && !arms);
        assert(flushes==(mode==MODEL_REVOKE?1400u:4000u));
    } else {
        assert(display_present_frame(7));
        if(mode==MODEL_RESTORE_WRITE) {cut=2*DESK_PAGES;after_store=true;}
        assert(!display_present_end(7) && arms==2 && !live && !programmed);
        assert(desk.invalidations==(mode==MODEL_RESTORE_WRITE?1u:2u));
        if(mode==MODEL_STALE_TRANSLATION) {
            unsigned last=DESK_PAGES-1;
            assert(published && pending_translation && table[1][last]==NATIVE_DUMMY);
            assert(slots[1].translation[last]==expected_pte(1,last,true));
            puts("PASS stale last translation blocked disposal after reported completion");
        }
    }
    unsigned stores=desk.stores;
    assert(!display_present_begin(7) && !display_present_frame(7) && !display_present_end(7));
    assert(!display_present_unprepare_owned(&desk.token) && desk.stores==stores);
    model_finish(false);
}

static void model_released(void) {
    assert(!memory_open && !memory_epoch && !pending_translation && !desk.stores && !arms);
    for(unsigned b=0;b<2;b++) {
        struct scanout_interval probe={0};
        assert(scanout_interval_claim_gpu_only(&probe,MODEL_ENDPOINT,sizeof ggtt,span(b)));
        scanout_interval_release(&probe);
        for(unsigned j=0;j<VIEWS;j++)assert(!slots[b].view[j].words);
        for(unsigned n=0;n<DESK_BANDS;n++)
            assert(!allocation[b][n] && !desk.bands[b][n].words && !desk.band_pa[b][n]);
    }
}

static void model_high_aliases(void) {
    const uint64_t last=(1ull<<39)-4096;
    const unsigned index=MODEL_ENTRIES-2;
    assert(pa==pro121_high_pa && (uint32_t)pa[0][1]==(uint32_t)pa[1][1]);
    assert(!intel_bdw_ggtt_table_clear(sizeof ggtt,pa[0][1],1,&desk,memory_held,read_table));
    assert(!intel_bdw_model_pro121_clear(sizeof ggtt,0xfffff000,2,&desk,memory_held,read_table));
    assert(!intel_bdw_model_pro121_clear(sizeof ggtt,last,2,&desk,memory_held,read_table));
    assert(!intel_bdw_model_pro121_clear(sizeof ggtt,1ull<<39,1,&desk,memory_held,read_table));
    assert(!intel_bdw_model_pro121_clear(sizeof ggtt-8,last,1,&desk,memory_held,read_table));
    assert(intel_bdw_model_pro121_clear(sizeof ggtt,last,1,&desk,memory_held,read_table));
    /* Same low word, three different physical pages. Only the complete
     * 39-bit address matches. Ignore non-address flags on present entries. */
    ggtt[index]=(uint32_t)pa[0][1]|1;
    assert(backing_clear());
    for(unsigned b=0;b<2;b++) {
        ggtt[index]=pa[b][1]|(1ull<<61)|3;
        assert(!intel_bdw_model_pro121_clear(sizeof ggtt,pa[b][1],1,&desk,memory_held,read_table));
        assert(intel_bdw_model_pro121_clear(sizeof ggtt,pa[1-b][1],1,&desk,memory_held,read_table));
    }
    ggtt[index]=initial_pte(index);
}

static void model_acquisition_tests(void) {
    struct scanout_interval rival={0};
    assert(!scanout_interval_claim(&rival,MODEL_ENDPOINT,ring_span));
    assert(!scanout_interval_borrow_driver(&rival,&protected_ring,&desk,ring_span));
    uint64_t busy=scanout_boot_gate_enter(&rival,MODEL_ENDPOINT);
    assert(busy && !memory_acquire(0) && scanout_boot_gate_leave(&rival,busy));
    for(unsigned a=0;a<=HANDOFF_ALL;a++)for(unsigned b=0;b<=HANDOFF_ALL;b++) {
        supplied[0]=a;
        supplied[1]=b;
        assert(pair_available()==(a==HANDOFF_ALL && b==HANDOFF_ALL));
    }
    for(unsigned b=0;b<2;b++)for(unsigned domain=1;domain<=HANDOFF_CACHE;domain<<=1) {
        assert(outside_request(b,domain));
        assert(!memory_acquire(0) && !slots[0].original[0] && !slots[1].original[0]);
        model_released();
        supplied[b]|=domain;
    }
    uint64_t bad[2][DESK_BANDS];
    memcpy(bad,pa,sizeof bad);
    bad[1][2]=pa[0][2]+4096ull*(pages[2]-1);
    assert(!backing_valid(bad));
    bad[1][2]=0x100000000ull-4096;
    assert(!backing_valid(bad));
    bad[1][2]=pa[1][2]+4096; /* Last page exceeds 39 bits. */
    assert(!backing_valid(bad));
    bad[1][2]=pa[1][2]+1;
    assert(!backing_valid(bad));
    for(unsigned fail=1;fail<=ACQUIRE_STEPS;fail++) {
        assert(!memory_acquire(fail));
        model_released();
    }
    struct scanout_interval other={0};
    for(unsigned b=0;b<2;b++) {
        unsigned end=span(b).first+DESK_PAGES;
        struct scanout_space_range last={end-1,1};
        assert(scanout_interval_claim_gpu_only(&other,MODEL_ENDPOINT,sizeof ggtt,last));
        assert(!memory_acquire(0) && scanout_interval_held(&other,MODEL_ENDPOINT,last));
        scanout_interval_release(&other);
        model_released();
        table[b][DESK_PAGES-1]^=4096;
        assert(!memory_acquire(0));
        table[b][DESK_PAGES-1]^=4096;
        model_released();
        for(unsigned n=0;n<DESK_BANDS;n++) {
            /* A present alias elsewhere in the GPU-only table, including
             * the very last backing page and ignored high attribute bits. */
            ggtt[end+VIEW_WORDS]=(pa[b][n]+4096ull*(pages[n]-1))|1|(1ull<<61);
            assert(!memory_acquire(0));
            ggtt[end+VIEW_WORDS]=initial_pte(end+VIEW_WORDS);
            model_released();
        }
    }
    assert(memory_acquire(0) && !memory_acquire(0));
    model_high_aliases();
    model_cache_tests();
    revoked=true;
    assert(!memory_close() && memory_exchange(0,0,NATIVE_DUMMY,expected_pte(0,0,true))==GT_WRITE_NONE);
    revoked=false;
    uint64_t previous=slots[1].loan_id, prior_generation=memory_epoch;
    assert(!pair_reserve() && !scanout_boot_gate_enter(&rival,MODEL_ENDPOINT));
    for(unsigned b=0;b<2;b++)for(unsigned domain=1;domain<=HANDOFF_CACHE;domain<<=1)
        assert(!outside_request(b,domain));
    for(unsigned b=0;b<2;b++) {
        struct pro_slot *s=&slots[b];
        scanout_interval_release(&s->grant);
        assert(memory_held(&desk));
        assert(!scanout_interval_borrow_driver(&other,&s->grant,&desk,span(b)));
        assert(!scanout_interval_claim_gpu_only(&other,MODEL_ENDPOINT,sizeof ggtt,span(b)));
        struct scanout_space_range neighbor={span(b).first+DESK_PAGES,1};
        assert(scanout_interval_claim_gpu_only(&other,MODEL_ENDPOINT,sizeof ggtt,neighbor));
        for(unsigned i=DESK_PAGES;i<VIEWS*VIEW_WORDS;i++)
            assert(memory_exchange(b,i,NATIVE_DUMMY,1)==GT_WRITE_NONE);
        assert(memory_exchange(b,0,NATIVE_DUMMY,expected_pte(1-b,0,true))==GT_WRITE_NONE);
        assert(memory_exchange(b,0,0,expected_pte(b,0,true))==GT_WRITE_NONE);
        assert(memory_vector(false) && scanout_interval_held(&other,MODEL_ENDPOINT,neighbor));
        scanout_interval_release(&other);
    }
    assert(memory_exchange(2,0,NATIVE_DUMMY,1)==GT_WRITE_NONE);
    assert(memory_close());
    model_released();
    assert(memory_acquire(0) && slots[1].loan_id!=previous);
    assert(memory_epoch>prior_generation && !pair_held(prior_generation) &&
           !pair_lost(prior_generation,1,HANDOFF_DMA) && memory_held(&desk));
    uint64_t current=slots[1].loan_id;
    slots[1].loan_id=previous;
    assert(!memory_close() && memory_exchange(0,0,NATIVE_DUMMY,expected_pte(0,0,true))==GT_WRITE_NONE);
    slots[1].loan_id=current;
    model_preserved(true);
    assert(memory_close());
    model_released();
    assert(display_access_unpin(&desk.token) && display_access_release(&desk.token,true));
    puts("PASS 1024 assurance combinations, competing owners, sealed queue and fresh pair generations");
    puts("PASS 28 acquisition cuts, conflicts, aliases, partial GGTT pages and stale loans");
}

static void model_lifetime_tests(void) {
    assert(display_present_begin(7) && display_present_frame(7));
    if(mode==MODEL_TRUNCATED) {
        unsigned i=1400;
        assert((uint32_t)table[0][i]==(uint32_t)table[1][i] && table[0][i]!=table[1][i]);
        assert(!resolve_tile((uint32_t)table[1][i]));
        /* Corrupt both CPU and device copies identically. Matching each
         * other alone cannot establish that the page still belongs to us. */
        slots[1].translation[i]=table[1][i]=(uint32_t)table[1][i];
        display_present_damage(0,0,1,1);
        assert(!display_present_frame(7) && arms==1 && flushes==DESK_TILES);
        model_finish(false);
        puts("PASS truncated high translation blocked the next copy and retained both slots");
        return;
    }
    if(mode==MODEL_VIEW_LOST) {
        slots[1].view[VIEWS-1].words=NULL;
        display_present_damage(0,0,1,1);
        assert(!display_present_frame(7) && arms==1 && flushes==DESK_TILES);
        model_finish(false);
        puts("PASS missing ninth view stopped rotation before copying or arming");
        return;
    }
    assert(display_present_end(7));
    struct service_window window=service_window_begin();
    uint64_t prior=root;
    vmm_switch_address_space(desk.root);
    /* Even with both spans restored, an external alias prevents disposal. */
    ggtt[MODEL_ENTRIES-2]=expected_pte(1,DESK_PAGES-1,true);
    assert(memory_vector(false) && !memory_close() && memory_layout());
    ggtt[MODEL_ENTRIES-2]=initial_pte(MODEL_ENTRIES-2);
    vmm_switch_address_space(prior);
    service_window_end(window);
    model_finish(true);
    puts("PASS release refused with an external alias, then verified clean retry");
}

static void model_sync_failure(void) {
    bool restore=mode==MODEL_STUCK || mode==MODEL_CACHE_DRIFT || mode==MODEL_ENGINE_STALE;
    if(mode==MODEL_NO_FLUSH)model_flushed&=~1u;
    if(mode==MODEL_NO_RETIRE)model_retired&=~16u;
    if(restore || mode==MODEL_DIRTY || mode==MODEL_LATE_STALE) {
        assert(display_present_begin(7) && display_present_frame(7));
        if(restore)assert(!display_present_end(7) && arms==2 && !live && !programmed);
        else if(mode==MODEL_LATE_STALE) {
            assert(transactions[0].verified);
            engine_cache[1][1][DESK_PAGES-1]=NATIVE_DUMMY;
            display_present_damage(0,0,1,1);
            assert(!display_present_frame(7) && arms==1 && flushes==DESK_TILES);
        } else {
            display_present_damage(0,0,1,1);
            assert(!display_present_frame(7) && arms==1 && dirty_count==1 && dirty[1][2800]);
        }
    } else assert(!display_present_begin(7) && !arms && !flushes);
    struct model_sync *r=&transactions[restore];
    if(mode==MODEL_NO_FLUSH || mode==MODEL_NO_RETIRE) {
        assert(!desk.stores && !desk.invalidations && !r->sequence && !pending_translation);
    } else if(mode!=MODEL_DIRTY && mode!=MODEL_LATE_STALE) {
        assert(!r->verified && pending_translation && r->sequence==desk.invalidations);
        if(mode==MODEL_SA_WRITE)assert(r->sa.p.uncertain && r->sa.retained && r->sa_reads==1);
        if(mode==MODEL_SA_POST)assert(r->sa.p.writes==1 && r->sa.retained && r->sa_reads==1);
        if(mode==MODEL_STUCK) {
            const struct intel_bdw_tlb *t=&r->tlb[stall_run];
            assert(r->run==stall_run && t->retained && t->reason==BDW_TLB_PENDING &&
                   t->polls[stall_engine]==INTEL_BDW_TLB_POLLS && t->completed==stall_engine);
        }
        if(mode==MODEL_PROOF_LOST)assert(r->run==4 && r->tlb[4].retained && r->tlb[4].writes==2);
        if(mode==MODEL_CACHE_DRIFT)assert(r->run==3 && r->tlb[3].retained && r->tlb[3].writes==3);
        if(mode==MODEL_EXPIRED)assert(r->run==5 && r->tlb[5].clock_reason==BDW_TLB_PREPARE_EXPIRED);
        if(mode==MODEL_SA_STALE || mode==MODEL_ENGINE_STALE) {
            assert(r->sa.complete && r->run==MODEL_RUNS && r->tlb[5].complete);
            if(restore)assert(engine_cache[3][0][4000]!=table[0][4000]);
            else assert(slots[0].translation[0]!=table[0][0]);
        }
    }
    unsigned stores=desk.stores,requests=desk.invalidations;
    assert(!display_present_begin(7) && !display_present_frame(7) && !display_present_end(7));
    assert(!display_present_unprepare_owned(&desk.token) && desk.stores==stores &&
           desk.invalidations==requests);
    model_finish(false);
    if(mode==MODEL_STUCK)printf("PASS timeout on run %u engine %u retained both slots\n",stall_run,stall_engine);
    else printf("PASS retained both private slots on cache/invalidation fault %u\n",mode);
}

/* One process per loss. Never reset an uncertain owner to run another case. */
static void model_pair_failure(void) {
    if(mode==MODEL_PAIR_BASELINE) {
        assert(!memory_acquire(0) && !memory_open && !desk.stores);
        assert(slots[0].original[DESK_PAGES-1]==NATIVE_DUMMY && !slots[1].original[0]);
    } else {
        bool begin=display_present_begin(7);
        assert(begin==(mode>=MODEL_PAIR_COPY));
        if(begin) {
            bool drawn=display_present_frame(7);
            assert(drawn==(mode>=MODEL_PAIR_RETURN));
            if(drawn)assert(display_present_end(7)==(mode==MODEL_PAIR_RELEASE));
        }
        interrupts=false;
        vmm_switch_address_space(desk.root);
        if(mode==MODEL_PAIR_RELEASE) {
            assert(!live && !programmed && memory_vector(false) && !memory_close());
        } else assert(desk.fault);
        if(mode==MODEL_PAIR_BIND)assert(desk.stores==DESK_PAGES && !desk.invalidations);
        if(mode==MODEL_PAIR_SA)assert(!transactions[0].sa_writes);
        if(mode==MODEL_PAIR_ENGINE)assert(transactions[0].run==3 && !transactions[0].verified);
        if(mode==MODEL_PAIR_COPY)assert(flushes==1400 && !arms);
        if(mode==MODEL_PAIR_ARM)assert(flushes==DESK_TILES && !arms);
        if(mode==MODEL_PAIR_WAIT)assert(arms==1 && programmed && !live);
        if(mode==MODEL_PAIR_RETURN)assert(arms==1 && live && live==programmed);
        if(mode==MODEL_PAIR_RESTORE)assert(desk.stores==3*DESK_PAGES && desk.invalidations==1);
    }
    assert(pair.lost && supplied[0]==HANDOFF_ALL && supplied[1]==HANDOFF_ALL);
    assert(display_access_pinned(&desk.token) && !memory_held(&desk));
    assert(!memory_close() && !memory_acquire(0) && !memory_unwind());
    assert(scanout_boot_gate_held(&desk,memory_epoch) && memory_epoch==pair.generation);
    struct scanout_interval rival={0};
    for(unsigned b=0;b<2;b++) {
        assert(!outside_request(b,HANDOFF_ALL));
        assert(scanout_interval_held(&slots[b].loan,MODEL_ENDPOINT,span(b)));
        assert(!scanout_interval_claim_gpu_only(&rival,MODEL_ENDPOINT,sizeof ggtt,span(b)));
        for(unsigned n=0;n<DESK_BANDS;n++)
            assert(allocation[b][n] && allocation[b][n]==pair.words[b][n]);
        assert(memory_exchange(b,0,NATIVE_DUMMY,expected_pte(b,0,true))==GT_WRITE_NONE);
    }
    for(unsigned i=0;i<MODEL_FENCE;i++)assert(ggtt[i]==initial_pte(i));
    for(unsigned i=MODEL_RING;i<MODEL_RING+16;i++)assert(ggtt[i]==initial_pte(i));
    printf("PASS transient loss %u retained both slots after rights returned\n",mode);
}
