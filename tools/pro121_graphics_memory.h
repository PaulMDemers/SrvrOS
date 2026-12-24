/* Only the synthetic Pro desktop may supply these two GPU-only grants.
 * Registry membership excludes cooperating writers. It cannot grant hardware
 * ownership. All page views below point into the fixture's RAM array. */
#if !__STDC_HOSTED__ || !defined(SRVROS_PRO121_DESKTOP_MODEL) || !defined(SRVROS_SERVICE_WINDOW_HOST_TEST)
#error Pro graphics memory is restricted to the host display fixture
#endif
#include <srvros/intel_bdw_ggtt.h>

enum { VIEW_WORDS=4096/sizeof(uint64_t), VIEWS=(DESK_PAGES+VIEW_WORDS-1)/VIEW_WORDS,
       ACQUIRE_STEPS=2*(2+DESK_BANDS+VIEWS) };
_Static_assert(VIEWS==9 && DESK_PAGES%VIEW_WORDS==64,"partial ninth GGTT page");
#define MODEL_ENDPOINT 0xc0000000ull,0xb0000000ull,MODEL_APERTURE*4096ull,MODEL_FENCE*4096ull

/* Simulated mapping attributes. No host cache or page-table changes. */
enum model_cache { MODEL_WB=0, MODEL_UC=3, CACHE_NONE=255 }; /* PAT indices */
struct pro_view {
    uint64_t *words;
    uint64_t root;
    enum model_cache cache;
    bool writable;
};
struct pro_slot {
    struct scanout_interval grant, loan;
    uint64_t grant_id, loan_id;
    struct pro_view view[VIEWS];
    enum model_cache ram[DESK_BANDS];
    uint64_t original[DESK_PAGES], translation[DESK_PAGES];
};
static struct pro_slot slots[2];
static bool memory_open, pending_translation;
static uint64_t memory_epoch;

static struct scanout_space_range span(unsigned b) {
    return (struct scanout_space_range){desk_gpu[b]/4096,DESK_PAGES};
}

#include "pro121_pair_ownership.h"

/* The full-length child prevents a second borrower or premature parent
 * release. These temporary reservations never seal a boot-driver grant. */
static bool memory_held(void *ctx) {
    if(ctx!=&desk || !pair_held(memory_epoch) || root!=desk.root ||
       interrupts || !display_access_pinned(&desk.token))return false;
    for(unsigned b=0;b<2;b++) {
        const struct pro_slot *s=&slots[b];
        if(!s->grant_id || !s->loan_id || s->grant.serial!=s->grant_id ||
           s->loan.serial!=s->loan_id || s->grant.driver!=ctx || s->loan.driver!=ctx ||
           s->grant.lender || s->loan.lender!=&s->grant || s->grant.sealed || s->loan.sealed ||
           s->grant.firmware || s->loan.firmware ||
           s->grant.address_pages!=MODEL_ENTRIES || s->loan.address_pages!=MODEL_ENTRIES ||
           !scanout_interval_held(&s->grant,MODEL_ENDPOINT,span(b)) ||
           !scanout_interval_held(&s->loan,MODEL_ENDPOINT,span(b)))return false;
    }
    return true;
}

static bool read_table(void *ctx,uint32_t index,uint64_t *value) {
    if(ctx!=&desk || index>=MODEL_ENTRIES)return false;
    *value=ggtt[index];
    return true;
}

/* No band may overlap another, including a tail or padding page in
 * the opposite slot. Select a single policy for the entire acquisition. */
static bool backing_valid(const uint64_t base[2][DESK_BANDS]) {
    uint64_t minimum=pa==low_pa?4096:1ull<<32;
    uint64_t limit=pa==low_pa?1ull<<32:1ull<<39;
    for(unsigned i=0;i<2*DESK_BANDS;i++) {
        uint64_t start=base[i/DESK_BANDS][i%DESK_BANDS];
        uint64_t size=pages[i%DESK_BANDS]*4096ull;
        if(start<minimum || start%4096 || start>limit-size)return false;
        for(unsigned j=0;j<i;j++) {
            uint64_t other=base[j/DESK_BANDS][j%DESK_BANDS];
            if(other<start+size && start<other+pages[j%DESK_BANDS]*4096ull)return false;
        }
    }
    return true;
}

static bool backing_clear(void) {
    bool (*clear)(uint64_t,uint64_t,uint32_t,void *,bool (*)(void *),
                  bool (*)(void *,uint32_t,uint64_t *))=
        pa==low_pa?intel_bdw_ggtt_table_clear:intel_bdw_model_pro121_clear;
    for(unsigned b=0;b<2;b++)for(unsigned n=0;n<DESK_BANDS;n++)
        if(!clear(sizeof ggtt,pa[b][n],pages[n],&desk,memory_held,read_table))return false;
    return true;
}

static uint64_t *memory_word(unsigned b,unsigned i) {
    if(b>=2 || i>=DESK_PAGES)return NULL;
    unsigned page=i/VIEW_WORDS;
    const struct pro_view *view=&slots[b].view[page];
    if(view->words!=ggtt+span(b).first+page*VIEW_WORDS || view->root!=desk.root ||
       view->cache!=MODEL_UC || !view->writable)return NULL;
    return view->words+i%VIEW_WORDS;
}

#include "pro121_cache_model.h"
static bool memory_layout(void) {
    if(!memory_open || !memory_held(&desk) || !cache_held())return false;
    for(unsigned b=0;b<2;b++) {
        for(unsigned j=0;j<VIEWS;j++)if(!memory_word(b,j*VIEW_WORDS))return false;
        for(unsigned n=0;n<DESK_BANDS;n++) {
            const struct bdw_band *band=&desk.bands[b][n];
            if(slots[b].ram[n]!=MODEL_WB || !allocation[b][n] || band->words!=allocation[b][n] ||
               band->pages!=pages[n] || desk.band_pa[b][n]!=pa[b][n])return false;
        }
    }
    return true;
}

static bool memory_vector(bool bound) {
    if(!engines_ready() || !memory_layout() || pending_translation || bound!=published || !visible || dirty_count)return false;
    for(unsigned i=0;i<MODEL_FENCE;i++)if(ggtt[i]!=initial_pte(i))return false;
    for(unsigned i=MODEL_RING;i<MODEL_RING+16;i++)if(ggtt[i]!=initial_pte(i))return false;
    if(ggtt[MODEL_ENTRIES-1]!=initial_pte(MODEL_ENTRIES-1))return false;
    for(unsigned b=0;b<2;b++) {
        const struct pro_slot *s=&slots[b];
        for(unsigned i=0;i<DESK_PAGES;i++) {
            uint64_t word=*memory_word(b,i);
            if(word!=s->translation[i] || word!=desk_entry(b,i,bound) ||
               (!bound && word!=s->original[i]))return false;
        }
        if(pa!=low_pa)for(unsigned e=0;e<INTEL_BDW_TLB_ENGINES;e++)
            if(memcmp(engine_cache[e][b],s->translation,sizeof s->translation))return false;
        /* The mapped tail is observable but outside our write authority. */
        for(unsigned i=DESK_PAGES;i<VIEWS*VIEW_WORDS;i++) {
            unsigned index=span(b).first+i;
            if(ggtt[index]!=initial_pte(index))return false;
        }
    }
    return memory_held(&desk);
}

/* Serialized release is permitted only before exposure or after both
 * original vectors, reader retirement and the translation cache agree. */
static bool memory_unwind(void) {
    /* No callbacks during serialized cleanup. Retain everything on loss,
     * including an interrupted acquisition with no published mappings. */
    if(reader_pins || published || pending_translation || live || programmed || desk.active ||
       desk.bound || desk.events || desk.fault || revoked || arms!=desk.retired ||
       !scanout_boot_gate_held(&desk,memory_epoch) ||
       (pair.generation && !memory_held(&desk)))return false;
    for(unsigned b=2;b--;) {
        struct pro_slot *s=&slots[b];
        for(unsigned j=0;j<VIEWS;j++)s->view[j]=(struct pro_view){0};
        for(unsigned n=0;n<DESK_BANDS;n++) {
            s->ram[n]=CACHE_NONE;
            desk.bands[b][n]=(struct bdw_band){0};
            desk.band_pa[b][n]=0;
            free(allocation[b][n]);
            allocation[b][n]=NULL;
        }
        if(s->loan_id)scanout_interval_release(&s->loan);
        if(s->grant_id)scanout_interval_release(&s->grant);
        assert(!scanout_interval_held(&s->loan,MODEL_ENDPOINT,span(b)) &&
               !scanout_interval_held(&s->grant,MODEL_ENDPOINT,span(b)));
        s->loan_id=s->grant_id=0;
    }
    memset(&pair,0,sizeof pair);
    assert(scanout_boot_gate_leave(&desk,memory_epoch));
    memory_epoch=0;
    memory_open=false;
    return true;
}

static bool memory_close(void) {
    if(revoked || desk.fault || desk.active || desk.bound || desk.events || live || programmed ||
       (desk.prepared && desk.front!=DESK_ORIGINAL) ||
       arms!=desk.retired || !memory_vector(false) || !backing_clear())return false;
    pair_interrupt(MODEL_PAIR_RELEASE);
    return memory_unwind();
}

static bool memory_acquire(unsigned fail) {
    if(memory_open || memory_epoch || revoked || desk.fault || !backing_valid(pa) ||
       !desk.token.epoch || root!=desk.root || interrupts ||
       !display_access_pinned(&desk.token) || !ranges(desk_gpu[0],desk_gpu[1]) ||
       !scanout_interval_boot_framebuffer_matches(MODEL_ENDPOINT))return false;
    memory_epoch=scanout_boot_gate_enter(&desk,MODEL_ENDPOINT);
    if(!memory_epoch)return false;
    unsigned step=0;
    for(unsigned b=0;b<2;b++) {
        struct pro_slot *s=&slots[b];
        if(span(b).first%VIEW_WORDS || ++step==fail ||
           !scanout_interval_claim_driver_gpu_only(&s->grant,&desk,MODEL_ENDPOINT,
                                                    sizeof ggtt,span(b)))goto failed;
        s->grant_id=s->grant.serial;
        if(++step==fail || !scanout_interval_borrow_driver(&s->loan,&s->grant,&desk,span(b)))
            goto failed;
        s->loan_id=s->loan.serial;
        for(unsigned n=0;n<DESK_BANDS;n++) {
            if(++step==fail || pages[n]!=bdw_band_pages(DESK_PANEL,n))goto failed;
            uint32_t *p=aligned_alloc(4096,pages[n]*4096u);
            if(!p)goto failed;
            s->ram[n]=MODEL_WB;
            allocation[b][n]=p;
            desk.bands[b][n]=(struct bdw_band){p,pages[n]};
            desk.band_pa[b][n]=pa[b][n];
        }
    }
    if(!pair_reserve() || !memory_held(&desk))goto failed;
    for(unsigned b=0;b<2;b++) {
        struct pro_slot *s=&slots[b];
        for(unsigned j=0;j<VIEWS;j++) {
            if(++step==fail)goto failed;
            s->view[j]=(struct pro_view){ggtt+span(b).first+j*VIEW_WORDS,root,MODEL_UC,true};
        }
    }
    assert(step==ACQUIRE_STEPS);
    if(!cache_policy(&cache_sample))goto failed;
    admitted_cache=cache_sample;
    if(!memory_held(&desk) || !backing_clear())goto failed;
    for(unsigned b=0;b<2;b++) {
        struct pro_slot *s=&slots[b];
        if(b)pair_interrupt(MODEL_PAIR_BASELINE);
        for(unsigned i=0;i<DESK_PAGES;i++) {
            if(!(i%VIEW_WORDS) && !memory_held(&desk))goto failed;
            uint64_t *word=memory_word(b,i);
            if(!word || *word!=NATIVE_DUMMY)goto failed;
            s->translation[i]=s->original[i]=*word;
            for(unsigned e=0;e<INTEL_BDW_TLB_ENGINES;e++)engine_cache[e][b][i]=*word;
        }
    }
    memory_open=true;
    if(!memory_vector(false))goto failed;
    for(unsigned b=0;b<2;b++)for(unsigned n=0;n<DESK_BANDS;n++)
        for(unsigned j=0;j<pages[n]*1024;j++)allocation[b][n][j]=MODEL_CANARY;
    device_seed();
    return true;
failed:
    memory_unwind();
    return false;
}

static enum intel_gt_write memory_exchange(unsigned b,unsigned i,uint64_t old,uint64_t next) {
    uint64_t *word=memory_word(b,i);
    if(reader_pins || !word || !engines_ready() || (!i && !cache_held()) ||
       revoked || desk.fault || live || programmed || !memory_open ||
       !memory_held(&desk))return GT_WRITE_NONE;
    struct scanout_transfer_manifest m={
        .first=span(b).first,.pages=DESK_PAGES,.original=slots[b].original,
        .aperture_bytes=MODEL_APERTURE*4096ull,.fence_end=MODEL_FENCE*4096ull
    };
    struct intel_bdw_ggtt_page plan;
    unsigned n=i/pages[0];
    uint64_t physical=pa[b][n]+4096ull*(i%pages[0]);
    bool planned=pa==low_pa
        ? intel_bdw_ggtt_plan_gpu_entry(&m,MODEL_ENTRIES,m.first+i,physical,&plan)
        : intel_bdw_model_pro121_entry(&m,m.first+i,physical,&plan);
    if(!planned || plan.physical!=physical || plan.gpu_address!=desk_gpu[b]+4096ull*i ||
       plan.mmio_offset!=0x800000+(word-ggtt)*sizeof(*word) ||
       old!=(published?plan.replacement:plan.original) ||
       next!=(published?plan.original:plan.replacement))return GT_WRITE_NONE;
    if(b==1 && !i)pair_interrupt(published?MODEL_PAIR_RESTORE:MODEL_PAIR_BIND);
    if(!pair_held(memory_epoch))return GT_WRITE_NONE;
    enum intel_gt_write result=intel_bdw_ggtt_exchange(word,old,next);
    if(result!=GT_WRITE_NONE)pending_translation=true;
    return result;
}

#include "pro121_invalidation_model.h"

static bool memory_invalidate(void) {
    if(revoked || desk.fault || !pending_translation || live || programmed || !memory_layout())return false;
    if(pa==low_pa) {
        /* Original low-address regression control only. */
        for(unsigned b=0;b<2;b++)for(unsigned i=0;i<DESK_PAGES;i++)
            slots[b].translation[i]=*memory_word(b,i);
    } else if(!desk.invalidations || desk.invalidations>4 ||
              !invalidate_pair(&transactions[desk.invalidations-1]))return false;
    pending_translation=false;
    published=!published;
    return true;
}
