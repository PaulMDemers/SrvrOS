/* CPU-only rehearsal after the early owners return. The two arrays are
 * kernel BSS, never GPU addresses. No scanout or DMA authority is implied. */
#include <srvros/intel_bdw_private_frame.h>
#include <srvros/intel_bdw_primary_range.h>

_Static_assert(BDW_AIR71_PRIVATE_PAGES==AIR71_OBSERVER_PAGES,"Air7,1 fetch envelope");
static uint32_t air71_stage[BDW_AIR71_PRIVATE_PIXELS];
static _Alignas(4096) uint8_t air71_tiles[BDW_AIR71_PRIVATE_PAGES*4096u];
static struct {
    struct intel_bdw_primary_range range;
    struct bdw_private_result image, replay;
    uint64_t root;
    bool geometry, drawn, complete;
} air71_frame;

static bool air71_geometry(void)
{
    /* Join the saved capture to both sets of ring-time reader registers.
     * These samples cannot substitute for fresh checks during takeover. */
    struct intel_bdw_primary_input in={
        .aperture_bytes=window_result.aperture_bytes,.ggtt_bytes=backing.ggtt_bytes,
        .fence_begin=window_result.endpoint.fence_begin,.fence_end=window_result.endpoint.fence_end,
        .first=GT_RANGE_CANDIDATE,.pages=1,.samples=2
    };
    if (gt_bootstrap_native.display_samples!=2 || entry_check.passes!=2 ||
        gt_range.count[0]!=GT_RANGE_CAPACITY || gt_range.mapped || gt_range.maps!=gt_range.retired)
        return false;
    for (unsigned n=0;n<2;++n) {
        struct intel_bdw_primary_sample *s=&in.sample[n];
        __builtin_memcpy(s->source,result.sample[n].source,sizeof s->source);
        __builtin_memcpy(s->pipe,result.sample[n].pipe,sizeof s->pipe);
        __builtin_memcpy(s->reader,gt_bootstrap_native.display[n],sizeof s->reader);
    }
    struct intel_bdw_primary_range *r=&air71_frame.range;
    return intel_bdw_primary_range_check(&in,r) && !r->begin && r->tiled &&
        r->width==1366 && r->height==768 && r->stride==5632 &&
        r->end==1056u*4096 && r->pte_end==sizeof air71_tiles &&
        intel_bdw_primary_backing_check(r,&backing,gt_range.words[0],GT_RANGE_TAIL,
                                        gt_range.words[0][GT_RANGE_TAIL]);
}

static bool air71_frame_held(void *ctx)
{
    return ctx==&air71_frame && air71_frame.geometry && !air71_frame.complete &&
        air71_frame.root && air71_frame.root==vmm_current_address_space() &&
        wake_irq_off() && context_wp() && !trial_mapping_fault &&
        display_access_allowed() && display_present_handoff_idle();
}

static bool air71_frame_flush(void *ctx,void *ptr,uint32_t bytes)
{
    unsigned page=air71_frame.image.flushed;
    if (!air71_frame_held(ctx) || page>=BDW_AIR71_PRIVATE_PAGES ||
        ptr!=air71_tiles+page*4096u || !bytes || bytes%4096u ||
        bytes>sizeof air71_tiles-page*4096u) return false;
    for (unsigned i=0;i<bytes;i+=64)
        __asm__ volatile("clflush (%0)"::"r"((uint8_t *)ptr+i):"memory");
    __asm__ volatile("mfence":::"memory");
    return true;
}

static void air71_frame_draw(void)
{
    uint32_t eax=1,ebx,ecx,edx;
    __asm__ volatile("cpuid":"+a"(eax),"=b"(ebx),"=c"(ecx),"=d"(edx));
    if (!(edx&(1u<<19)) || ((ebx>>8)&255u)!=8 || air71_frame.root) return;
    air71_frame.root=vmm_current_address_space();
    air71_frame.geometry=air71_geometry();
    if (!air71_frame_held(&air71_frame)) return;
    air71_frame.drawn=intel_bdw_air71_private_frame(&air71_frame.image,air71_stage,
        air71_tiles,sizeof air71_tiles,&air71_frame,air71_frame_held,air71_frame_flush);
}

static void air71_frame_recheck(void)
{
    air71_frame.complete=air71_frame.drawn && air71_peers.passes==2 &&
        intel_bdw_air71_private_verify(&air71_frame.replay,air71_tiles,sizeof air71_tiles,
                                       &air71_frame,air71_frame_held) &&
        air71_frame.replay.digest==air71_frame.image.digest;
}

static void air71_frame_report(void)
{
    if (!air71_frame.root) return;
    const struct bdw_private_result *f=&air71_frame.image;
    const struct intel_bdw_primary_range *r=&air71_frame.range;
    console_printf("intel-panel-frame: geometry=%u reason=%u width=%u height=%u stride=%u copied=%u flushed=%u verified=%u digest=%x rechecked=%u repeat=%x complete=%u gpu_maps=0 flip=0\n",
        (uint64_t)air71_frame.geometry,(uint64_t)r->reason,(uint64_t)r->width,(uint64_t)r->height,
        (uint64_t)r->stride,(uint64_t)f->copied,(uint64_t)f->flushed,(uint64_t)f->verified,
        f->digest,(uint64_t)air71_frame.replay.verified,air71_frame.replay.digest,(uint64_t)air71_frame.complete);
}
