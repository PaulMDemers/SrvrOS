/* Adapt only the host allocator and ownership check of the pinned Pro
 * fixture. Keep its GGTT, cache, reader, flip and pixel oracles intact. */
#include <stdlib.h>
#include "bridge.h"
#include "exposure.h"

static const struct early_pair *loan;
static unsigned borrowed, returned;
static void *borrow(size_t alignment,size_t bytes);
static void give_back(void *address);
#define aligned_alloc borrow
#define free give_back
#define pmm_alloc_frames_tagged staging_alloc
#define pmm_phys_to_virt staging_address
#define pmm_free_frame_range staging_free
#define display_access_pinned(t) (early_held(loan) && display_access_pinned(t))
#define main standalone_desktop
#include "test_intel_bdw_desktop.c"
#undef main
#undef display_access_pinned
#undef pmm_free_frame_range
#undef pmm_phys_to_virt
#undef pmm_alloc_frames_tagged
#undef free
#undef aligned_alloc

static void *borrow(size_t alignment,size_t bytes) {
    if(!early_held(loan) || borrowed>=6 || alignment!=4096 ||
       loan->bytes[borrowed]!=bytes)return NULL;
    return loan->cpu[borrowed++];
}
static void give_back(void *address) {
    for(unsigned i=0;i<borrowed;i++)if(address==loan->cpu[i]) {
        assert(early_held(loan) && !(returned & (1u<<i)));
        returned|=1u<<i; /* End this view only. The fixture retains the backing. */
        return;
    }
    free(address);
}

static bool translation_verified(unsigned stage) {
    const struct model_sync *r=&transactions[stage];
    if(desk.invalidations!=stage+1 || !r->verified || r->restoring!=(stage==1) ||
       !r->sa.complete || r->sa_reads!=2 || r->sa_writes!=1 || r->run!=MODEL_RUNS)return false;
    for(unsigned i=0;i<MODEL_RUNS;i++) {
        const struct intel_bdw_tlb *t=&r->tlb[i];
        if(!t->complete || t->completed_mask!=31 || t->requested_mask!=31)return false;
    }
    return true;
}

#include "seed_image.h"

bool run_desktop(const struct early_pair *p,enum scenario trial) {
    if(loan || !early_held(p))return false;
    loan=p;
    pa=p->physical;
    desk.token=p->token;
    desk.root=root;
    interrupts=false;
    const unsigned modes[]={MODEL_DRAG,MODEL_PAIR_BIND,MODEL_PAIR_COPY,
                            MODEL_PAIR_SA,MODEL_PAIR_ENGINE,MODEL_PAIR_RESTORE,MODEL_PAIR_RELEASE,
                            DEV_LATE_DATA,DEV_ENGINE_BUSY,DEV_ENGINE_DIRTY,DEV_WRONG_SEQUENCE,
                            DEV_EXIT_STALL};
    if((unsigned)trial>=sizeof modes/sizeof *modes)return false;
    fault_slot=(trial==DIRTY_READER || trial==EXIT_READER);
    fault_engine=4;
    mode=modes[trial];
    if(seed.p) {
        if(!boot_return_intact(p,HB_CLEAN))return false;
        supplied[0]=supplied[1]=HANDOFF_ALL; /* New cooperative model grants. */
    } else model_init();
    const struct exposure_layout layout={0xb000000c,1,{desk_gpu[0]/4096,desk_gpu[1]/4096}};
    if(!no_extra_alias(&layout,p,ggtt,MODEL_ENTRIES,false))return false;
    struct limine_framebuffer fb={.address=recovery,.width=DESK_WIDTH,.height=DESK_HEIGHT,
        .pitch=DESK_STRIDE,.bpp=32,.memory_model=LIMINE_FRAMEBUFFER_RGB,.red_mask_size=8,
        .red_mask_shift=16,.green_mask_size=8,.green_mask_shift=8,.blue_mask_size=8};
    if(!memory_acquire(0) || borrowed!=6 ||
       !display_present_prepare_owned(&fb,&desk_backend,&desk.token))return false;
    interrupts=true;
    root=0x2000;
    if(trial>=BIND_LOSS && trial<=RELEASE_LOSS) {
        model_pair_failure();
        return false;
    }
    if(!display_present_begin(7) || !translation_verified(0))return false;
    if(!no_extra_alias(&layout,p,ggtt,MODEL_ENTRIES,true))return false;
    uint32_t *pixels=display_present_owned_staging(7)->address;
    memset(pixels,0,4000*4096);
    /* Reuse each front across both physical band boundaries and reverse. */
    const unsigned positions[]={13,207,1061,1374,392,14};
    unsigned prev=0;
    for(unsigned i=0;i<sizeof positions/sizeof positions[0];i++) {
        if(!early_checkpoint(p,PRESENT,i))return false;
        unsigned x=positions[i];
        if(i)display_present_damage(prev,289,1124,890);
        for(unsigned y=289;y<1179;y++) {
            uint32_t *line=pixels+y*2560;
            memset(line+prev,0,1124*4);
            for(unsigned j=0;j<1124;j++)line[x+j]=0x80000000u|(y<<12)|j;
        }
        display_present_damage(x,289,1124,890);
        if(!early_publish(p,i))return false;
        if(!display_present_frame(7)) {
            assert(trial>=PIXEL_LOSS && trial<EXIT_READER && device.injected);
            return false;
        }
        if(device.pending || device.accepted!=desk.retired || !early_retired(p,i,desk.retired))return false;
        assert(desk.front==i%2 && arms==i+1);
        model_check_frame(pixels);
        prev=x;
    }
    if(!early_checkpoint(p,RESTORE,0))return false;
    if(!display_present_end(7)) {
        assert(trial==EXIT_READER && device.injected);
        return false;
    }
    if(!translation_verified(1) || !no_extra_alias(&layout,p,ggtt,MODEL_ENTRIES,false))return false;
    interrupts=false;
    vmm_switch_address_space(desk.root);
    model_preserved(true);
    assert(!live && !programmed && !published && visible && seen_flushes==flushes);
    assert(!reader_pins && !device.pending && device.accepted==desk.retired && desk.retired==7);
    assert(desk.invalidations==2 && transactions[0].verified && transactions[1].verified);
    return early_retired(p,6,desk.retired) && early_checkpoint(p,RESTORE,1);
}

bool close_desktop(const struct early_pair *p) {
    return loan==p && early_held(p) && memory_close() && returned==63 &&
           display_present_unprepare_owned(&desk.token);
}
