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
static uint64_t ggtt[MODEL_ENTRIES], *table[2];
static uint32_t recovery[MODEL_FENCE*1024], ring_image[16*1024];
static uint32_t *allocation[2][3];
static const unsigned pages[]={1400,1400,1360};
/* Deliberately interleave nonadjacent physical runs across the two slots. */
static const uint64_t pa[2][3]={
    {0x60000000,0x64000000,0x62000000},
    {0x63000000,0x61000000,0x65000000}
};
enum { MODEL_CUTS=22, MODEL_FLUSH, MODEL_REVOKE, MODEL_RESTORE_INVALIDATE,
       MODEL_RESTORE_WRITE, MODEL_DRAG };
static unsigned published, seen_flushes, claimed, cut, mode;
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
static bool model_layout(void) {
    if(claimed!=3 || !ranges(desk_gpu[0],desk_gpu[1]))return false;
    for(unsigned b=0;b<2;b++) {
        if(table[b]!=ggtt+desk_gpu[b]/4096)return false;
        for(unsigned i=0;i<3;i++) {
            const struct bdw_band *band=&desk.bands[b][i];
            if(!allocation[b][i] || band->words!=allocation[b][i] ||
               band->pages!=pages[i] || desk.band_pa[b][i]!=pa[b][i])return false;
        }
    }
    return true;
}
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
    for(unsigned b=0;b<2;b++) {
        table[b]=ggtt+desk_gpu[b]/4096;
        for(unsigned n=0;n<3;n++) {
            uint32_t *p=aligned_alloc(4096,pages[n]*4096u);
            assert(p && pages[n]==bdw_band_pages(DESK_PANEL,n));
            allocation[b][n]=p;
            for(unsigned j=0;j<pages[n]*1024;j++)p[j]=MODEL_CANARY;
            desk.bands[b][n]=(struct bdw_band){p,pages[n]};
            desk.band_pa[b][n]=pa[b][n];
        }
        claimed|=1u<<b;
    }
    assert(model_layout());
}
static void model_check_frame(const uint32_t *pixels) {
    unsigned b=desk.front;
    /* Resolve each live tile via the simulated GGTT, then compare all pixels. */
    for(unsigned i=0;i<4000;i++) {
        assert(ggtt[live/4096+i]==expected_pte(b,i,true));
        uint32_t *tile=model_page(b,i);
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
            hits++;
        }
    }
    assert(hits==1);
    visible=false;
    if(mode==MODEL_REVOKE && flushes==1399)revoked=true;
}
static void model_preserved(bool success) {
    assert(model_layout());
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
    model_preserved(success);
    if(success) {
        assert(!live && !programmed && !published && visible && seen_flushes==flushes);
        for(unsigned b=0;b<2;b++)for(unsigned n=0;n<3;n++)free(allocation[b][n]);
        claimed=0;
    } else assert(desk.fault && poisoned && display_access_pinned(&desk.token));
}


/* The model supplies all six allocations independently of the descriptors
 * consumed by the backend. Reject descriptor aliases before the first store. */
static void model_refusals(void) {
    for(unsigned b=0;b<2;b++)for(unsigned n=0;n<3;n++) {
        struct bdw_band *band=&desk.bands[b][n];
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
    claimed=1;
    assert(!desk_prepare(0xb0000000,2560,1600));
    claimed=3;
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
        for(unsigned pos=0;pos<2*DESK_PAGES;pos++)for(unsigned after=0;after<2;after++) {
            for(unsigned b=0;b<2;b++)memcpy(table[b],snapshot[b],sizeof snapshot[b]);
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
    assert(display_present_unprepare_owned(&desk.token) && display_access_unpin(&desk.token));
    assert(display_access_release(&desk.token,true) && display_present_handoff_idle());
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
    }
    unsigned stores=desk.stores;
    assert(!display_present_begin(7) && !display_present_frame(7) && !display_present_end(7));
    assert(!display_present_unprepare_owned(&desk.token) && desk.stores==stores);
    model_finish(false);
}
