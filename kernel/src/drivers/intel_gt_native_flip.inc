/* Display-only path for the Air's post-EFI Broadwell owner. The render
 * engines stay parked. Never execute or recycle an inherited GPU object. */
#include <srvros/intel_bdw_edp_baseline.h>
#include <srvros/intel_bdw_private_frame.h>
#include <srvros/intel_bdw_primary_flip.h>

#ifdef SRVROS_AIR71_SCANOUT
#define NATIVE_SOURCE 0x055502ffu
#define NATIVE_PLANE 0x98000400u
#define NATIVE_STRIDE 5632u
#define NATIVE_PIXELS BDW_AIR71_PRIVATE_PIXELS
#define NATIVE_FRAME_PAGES BDW_AIR71_PRIVATE_PAGES
#define native_check_tree intel_peer_dma_check_air71_scanout
#define native_draw_image intel_bdw_air71_private_frame
#define native_verify_image intel_bdw_air71_private_verify
#else
#define NATIVE_SOURCE 0x059f0383u
#define NATIVE_PLANE 0xd8000400u
#define NATIVE_STRIDE 6144u
#define NATIVE_PIXELS BDW_PRIVATE_PIXELS
#define NATIVE_FRAME_PAGES BDW_PRIVATE_PAGES
#define native_check_tree intel_peer_dma_check_air_scanout
#define native_draw_image intel_bdw_private_frame
#define native_verify_image intel_bdw_private_verify
#endif
#ifdef SRVROS_INTEL_GT_PRESENT
_Static_assert(NATIVE_SOURCE==(((PROGRESS_X-1u)<<16)|(PROGRESS_Y-1u)) &&
    NATIVE_PLANE==PROGRESS_PLANE && NATIVE_STRIDE==4*PROGRESS_PITCH &&
    GT_SCANOUT_FENCE==PROGRESS_FENCE, "panel and progress line must match");
#endif
#define NATIVE_SURFACE 0x10200000u
#define NATIVE_FIRST (NATIVE_SURFACE / 4096u)
#define NATIVE_TABLE (GT_RENDER_TABLE + 4096)
#define NATIVE_GTT (GT_RENDER_BAR + 4096)
#define NATIVE_VA (GT_RANGE_VA + 32*4096ull)
#define NATIVE_PIPE (WAKE_VA + 4096*PIPE_WRITER_SLOT)
#define NATIVE_BYTES (GT_SCANOUT_PAGES * 4096u)
#define NATIVE_DUMMY UINT64_C(0x8c001001)
_Static_assert(GT_SCANOUT_PAGES==NATIVE_FRAME_PAGES && NATIVE_FIRST*8==0x81000 &&
    GT_SCANOUT_PAGES<=3*512 && NATIVE_FIRST>=BOOT_GPU_COMMAND_FIRST+BOOT_RENDER_COUNT,
    "separate scanout translation window");

static struct {
    struct scanout_interval range;
    struct bdw_private_result image,check,after;
    struct intel_bdw_primary_flip flip[2];
    struct bdw_flip_source source[2];
    struct bdw_edp_baseline_report crc[3];
    unsigned tap;
    uint64_t serial,physical,epoch,begin;
    unsigned maps,stage,stores,invalidations,leg,preflight_pages;
    bool published,restored,measured;
} native;
static uint32_t native_linear[NATIVE_PIXELS];
static const struct scanout_space_range native_pages={NATIVE_FIRST,GT_SCANOUT_PAGES};
static const uint64_t native_mmio[]={NATIVE_GTT,NATIVE_GTT+4096,NATIVE_GTT+8192,0xc0101000,0xc0060000,0xc0044000};

#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
#include "../../../tools/intel_gt_scanout_model.inc"
#else
static bool native_map(unsigned i,bool open)
{
    uint64_t pa=native_mmio[i],va=NATIVE_VA+i*4096,actual,root=gt_device.root;
    if (!open)
        return vmm_virt_to_phys_in_space(root,va,&actual) && actual==pa &&
            vmm_unmap_page_in_space(root,va,&actual) && actual==pa &&
            !vmm_virt_to_phys_in_space(root,va,&actual);
    unsigned m,p,e;
    return backing_range_reserved(pa,4096) &&
        x86_cache_page(&gt_bootstrap_native.cache,pa,2,&m,&p,&e) && !e &&
        !vmm_virt_to_phys_in_space(root,va,&actual) &&
        vmm_map_page_in_space(root,va,pa,VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|
            VMM_PAGE_WRITABLE);
}

static volatile uint64_t *native_ptes(void) { return (volatile uint64_t *)NATIVE_VA; }

static bool native_invalidate_idle(void)
{
    return !*(volatile const uint32_t *)(NATIVE_VA+3*4096+8);
}

static bool native_invalidate(void)
{
    volatile uint32_t *reg=(volatile uint32_t *)(NATIVE_VA+3*4096+8);
    if (*reg) return false;
    __asm__ volatile("mfence":::"memory");
    *reg=1;
    __asm__ volatile("mfence":::"memory");
    return !*reg;
}

static uint32_t native_load(uint32_t reg)
{
    return *(volatile const uint32_t *)(reg==0x6001c ? NATIVE_VA+4*4096+28 : NATIVE_PIPE+(reg&4095));
}

static void native_arm(uint32_t value)
{
    __asm__ volatile("mfence":::"memory");
    *(volatile uint32_t *)(NATIVE_PIPE+0x19c)=value;
    __asm__ volatile("mfence":::"memory");
}
static bool native_wait(void) { return timer_delay_us(500); }

static volatile uint32_t *native_crc_reg(uint32_t reg)
{
    return (volatile uint32_t *)(NATIVE_VA+(reg>=0x60000?4:5)*4096+(reg&4095));
}
static uint32_t native_crc_load(uint32_t reg) { return *native_crc_reg(reg); }
static void native_crc_store(uint32_t reg,uint32_t value) { *native_crc_reg(reg)=value; }
static void native_crc_delay(void *ctx,uint32_t us) { (void)ctx; (void)timer_delay_us(us); }
#endif

static bool native_owner(void *ctx)
{
    return ctx==&native && native.serial && native.serial==native.range.serial &&
        native.range.driver==&gt_device && scanout_interval_held(&native.range,result.mmio_base,
            window_result.aperture_base,window_result.aperture_bytes,window_result.endpoint.fence_end,native_pages) &&
        native.physical==seed_dma.physical+SEED_TABLE_PAGES*4096 && native.epoch==gt_device.gpu->engine_epoch &&
        seed_dma.serial==gt_device.serial && !seed_dma.released && seed_dma.control.writes==9 &&
        seed_dma.control.root==seed_dma.physical && seed_dma.control.state==INTEL_PEER_DMA_ACTIVE &&
        downstream.held==AIR_DOWNSTREAM && gt_device_sealed() && wake_irq_off() && context_wp() &&
        bootstrap_parent() && bootstrap_tick();
}

static bool native_tree(void)
{
    return native_owner(&native) && seed_dma_owned() &&
        native_check_tree(seed_dma.arena,seed_dma.physical,seed_dma.used,
            seed_dma.ram,seed_dma.firmware,seed_dma.irta&~4095ull) &&
        bootstrap_guard() && bootstrap_smi_check(BOOT_SMI_PIPE);
}

static bool native_flush(void *ctx,void *ptr,uint32_t bytes)
{
    if (!native_owner(ctx)) return false;
    for (unsigned i=0;i<bytes;i+=64)
        __asm__ volatile("clflush (%0)"::"r"((uint8_t *)ptr+i):"memory");
    __asm__ volatile("mfence":::"memory");
    return true;
}

static bool native_prepare(void)
{
    if (native.stage || gt_device.stage!=DEVICE_MEMORY_DONE || !gt_bootstrap_native.post_bound ||
        !gt_primary.complete || !gt_aux_stable() || gt_aux.blockers[0] || gt_aux.blockers[1] ||
        backing.pte[0]!=NATIVE_DUMMY || !seed_dma_alias() ||
        !scanout_interval_claim_driver_gpu_only(&native.range,&gt_device,result.mmio_base,
            window_result.aperture_base,window_result.aperture_bytes,window_result.endpoint.fence_end,
            backing.ggtt_bytes,native_pages)) return false;
    native.stage=1;
    native.physical=seed_dma.physical+SEED_TABLE_PAGES*4096;
    native.serial=native.range.serial;
    native.epoch=gt_device.gpu->engine_epoch;
    if (!native_tree() || !present_progress(87,"Drawing private image") ||
        !native_draw_image(&native.image,native_linear,seed_dma.arena+SEED_TABLE_PAGES*512,
            NATIVE_BYTES,&native,native_owner,native_flush) ||
        !present_progress(88,"Verifying image mappings") || !native_tree()) return false;
    native.stage=2;
    return true;
}

/* The display owner alone acquires the invalidation alias after memory
 * maintenance. Deny direct writes to the backing of all three PTE pages. */
static bool native_pin(void)
{
    const uint64_t root=gt_device.root;
    const struct vmm_alias_span writers[]={
        {NATIVE_PIPE,result.mmio_base+PIPE_WRITER_PAGE,1},
        {NATIVE_VA,NATIVE_GTT,3},{NATIVE_VA+3*4096,native_mmio[3],1},
        {NATIVE_VA+4*4096,native_mmio[4],1},{NATIVE_VA+5*4096,native_mmio[5],1}};
    if (native.stage!=2 || !gt_page.returned || gt_page.retired || gt_page.mapped!=1 || !native_tree() ||
        !vmm_reserved_guard_exclude_io_range(&slot_widi.guard,root,NATIVE_TABLE,3)) return false;
    for (;native.maps<6;native.maps++)
        if (!native_map(native.maps,true)) return false;
    if (!vmm_reserved_guard_pin_writers(&slot_widi.guard,root,writers,5,&pipe_writer)) return false;
    native.stage=3;
    return true;
}

static bool native_writers_held(void)
{
    uint64_t root=gt_device.root;
    if (!native_owner(&native) || !slot_pipe_writer_held() || pipe_writer.stage!=3 || native.maps!=6)
        return false;
    for (unsigned i=0;i<6;i++)
        if (!vmm_reserved_guard_writer_held(&slot_widi.guard,root,native_mmio[i],NATIVE_VA+i*4096,&pipe_writer) ||
            (i<3 && !vmm_reserved_guard_excludes_io_page(&slot_widi.guard,root,NATIVE_TABLE+i*4096)))
            return false;
    return true;
}

/* Refuse a foreign mapping or pending invalidation while PCI mastering
 * is still off. Repeat the vector read after reopening and before stores. */
static bool native_preflight(void)
{
    if (native.stage!=3 || native.preflight_pages || independent_reopened ||
        gt_device.stage!=DEVICE_MEMORY_DONE || gt_bootstrap_native.command_writes!=1 ||
        gt_bootstrap_native.pci_samples!=3 || !native_tree() || !native_writers_held()) return false;
    uint64_t start=gt_bootstrap_native.last;
    if (!native_invalidate_idle()) return false;
    volatile const uint64_t *pte=native_ptes();
    for (unsigned i=0;i<GT_SCANOUT_PAGES;++i) {
        if (!(i%32) && !native_writers_held()) return false;
        if (pte[i]!=NATIVE_DUMMY) return false;
        ++native.preflight_pages;
    }
    return native_writers_held() && native_invalidate_idle() &&
        native_tree() && gt_bootstrap_native.last>start &&
        gt_bootstrap_native.last-start<=BDW_BOOT_PHASE_US;
}

static bool native_held(void)
{
    return independent_reopened && gt_device.stage==DEVICE_REOPENING &&
        native.preflight_pages==GT_SCANOUT_PAGES && native_writers_held() &&
        gt_bootstrap_native.last-native.begin<=1000000;
}

static uint64_t native_entry(unsigned i,bool bound)
{
    return bound ? (native.physical+i*4096)|1 : NATIVE_DUMMY;
}

static bool native_vector(bool bound)
{
    volatile const uint64_t *pte=native_ptes();
    if (!native_held()) return false;
    for (unsigned i=0;i<GT_SCANOUT_PAGES;i++)
        if (pte[i]!=native_entry(i,bound)) return false;
    return native_held();
}

/* Read the entire old vector before the first store. A lost owner, changed
 * entry, or uncertain result freezes the transaction with both objects
 * pinned. Never overwrite a foreign mapping during error handling. */
static bool native_bind(bool publish)
{
    if (publish==native.published || !native_tree() || !native_vector(!publish) ||
        native_load(0x701ac) || (native_load(0x7019c)&~8u)) return false;
    for (unsigned i=0;i<GT_SCANOUT_PAGES;i++) {
        if (!(i%32) && !native_held()) return false;
        if (intel_bdw_ggtt_exchange(native_ptes()+i,native_entry(i,!publish),
            native_entry(i,publish))!=GT_WRITE_DONE) return false;
        ++native.stores;
    }
    if (!native_held() || !native_invalidate()) return false;
    ++native.invalidations;
    if (!native_vector(publish) || !native_tree()) return false;
    native.published=publish;
    return true;
}

static bool native_proof(void *ctx,const struct bdw_flip_source *s,struct bdw_flip_proof *proof)
{
    const struct bdw_flip_binding *b=&s->binding;
    if (ctx!=&native || s!=&native.source[native.leg] || !native.published || !native_held() ||
        !native.image.digest || !boot_surface_reserved() || !bootstrap_guard() || !native_held()) return false;
    *proof=(struct bdw_flip_proof){s,b->owner,b->provider,b->lifetime,b->from_mapping,b->to_mapping,
        b->root,b->epoch,b->sequence,gt_bootstrap_native.last,BDW_FLIP_REQUIRED,native.flip[native.leg].p.state};
    return true;
}

static bool native_read(void *ctx,uint32_t reg,uint32_t *value)
{
    if (ctx!=&native || !native_held()) return false;
    switch (reg) {
    case 0x6001c: case 0x70040: case 0x70180: case 0x70188: case 0x7019c: case 0x701a4: case 0x701ac:
        *value=native_load(reg);
        return true;
    default:return false;
    }
}

static enum intel_gt_write native_write(void *ctx,uint32_t reg,uint32_t value)
{
    if (ctx!=&native || reg!=0x7019c || value!=(native.leg?0:NATIVE_SURFACE) ||
        !native.published || !native_held() || !bootstrap_smi_check(BOOT_SMI_PIPE)) return GT_WRITE_NONE;
    native_arm(value);
    ++native_plane_stores;
    return native_load(reg)==value ? GT_WRITE_DONE : GT_WRITE_UNCERTAIN;
}

static uint64_t native_now(void *ctx) { return ctx==&native && bootstrap_tick()?gt_bootstrap_native.last:0; }

static bool native_flip(unsigned leg)
{
    const struct bdw_flip_io io={&native,native_proof,native_read,native_write,native_now};
    struct bdw_flip_source *s=&native.source[leg];
    struct intel_bdw_primary_flip *r=&native.flip[leg];
    if (!native_tree() || !native_vector(true)) return false;
    native.leg=leg;
    s->object=s;
    s->binding=(struct bdw_flip_binding){
        .owner=&gt_device,.provider=&native,.lifetime=&gt_bootstrap_native.borrow,
        .from_mapping=leg?&native.range:&boot_surface.interval,
        .to_mapping=leg?&boot_surface.interval:&native.range,
        .root=gt_device.root,.epoch=native.epoch,.sequence=leg+1,.admitted_at=gt_bootstrap_native.last,
        .ggtt_address_bytes=backing.ggtt_bytes*512ull,.mapped_bytes=NATIVE_BYTES,
        .from_gpu=leg?NATIVE_SURFACE:0,.to_gpu=leg?0:NATIVE_SURFACE,
        .vendor=0x8086,.device=0x1626,.source_size=NATIVE_SOURCE,.control=NATIVE_PLANE,.stride=NATIVE_STRIDE};
    if (!(leg ? intel_bdw_primary_flip_rollback(&native.flip[0],r,s) :
        intel_bdw_primary_flip_begin(r,s,io))) return false;
    for (unsigned i=0;i<BDW_FLIP_POLLS;i++) {
        if (!native_wait()) return false;
        enum bdw_flip_status status=intel_bdw_primary_flip_poll(r);
        if (status==BDW_FLIP_WAIT) continue;
        if (status!=BDW_FLIP_DONE) return false;
        /* Keep both bindings through an additional complete refresh. */
        uint32_t frame=r->p.after_frame;
        for (unsigned j=0;j<BDW_FLIP_POLLS;j++) {
            if (!native_wait() || !intel_bdw_primary_flip_recheck(r)) return false;
            if ((uint32_t)(r->p.before_frame-frame)>=2) return native_held();
        }
        return false;
    }
    return false;
}

static bool native_crc_held(void *ctx)
{
    uint32_t base=native.tap==1?NATIVE_SURFACE:0;
    return ctx==&native && native_held() && native.published==(native.tap!=0) &&
        native_load(0x701ac)==base && (native_load(0x7019c)&~8u)==base &&
        native_load(0x70180)==NATIVE_PLANE && native_load(0x70188)==NATIVE_STRIDE &&
        native_load(0x6001c)==NATIVE_SOURCE && !native_load(0x701a4);
}

static bool native_crc_read(void *ctx,uint32_t reg,uint32_t *out)
{
    if (!native_crc_held(ctx)) return false;
    switch (reg) {
    case BDW_EDP_FRAME: *out=native_load(reg);return true;
    case BDW_EDP_PIPE_IMR: case BDW_EDP_PIPE_IIR: case BDW_EDP_PIPE_IER:
    case BDW_EDP_CRC_CTL: case BDW_EDP_CRC_RES:
        *out=native_crc_load(reg);
        return true;
    default:return false;
    }
}

static enum intel_gt_write native_crc_write(void *ctx,uint32_t reg,uint32_t value)
{
    const uint32_t mask=native.crc[native.tap].original_mask;
    if (!native_crc_held(ctx) ||
        !((reg==BDW_EDP_PIPE_IMR && (value==mask || value==(mask&~BDW_EDP_CRC_DONE))) ||
          (reg==BDW_EDP_PIPE_IIR && value==BDW_EDP_CRC_DONE) ||
          (reg==BDW_EDP_CRC_CTL && (!value || value==BDW_EDP_CRC_ENABLE)))) return GT_WRITE_NONE;
    native_crc_store(reg,value);
    return GT_WRITE_DONE;
}

static bool native_sample(unsigned tap)
{
    const struct bdw_edp_baseline_io io={&native,native_crc_held,NULL,native_crc_read,
        native_crc_write,native_now,native_crc_delay};
    native.tap=tap;
    return native_tree() && intel_bdw_primary_crc(&io,&native.crc[tap]) &&
        native.crc[tap].restored && native_crc_held(&native);
}

#ifdef SRVROS_AIR71_SCANOUT
/* Finish all annotations before starting the timed CRC capture. Its own
 * opening reads remain authoritative, even if this snapshot looks idle. */
static unsigned flip_part;
static bool native_note(unsigned part,const char *label)
{
    if (present_step!=99 || present_updates!=64 || part!=flip_part+1 || part>4 ||
        native.stage!=(part<=2 ? 3u : 4u) || native.tap || native.crc[0].writes ||
        native.stores || native.published || !native_held() ||
        !present_paint_checked(99,label,part) || !native_held()) return false;
    flip_part=part;
    return true;
}

static void native_hex(char *out,uint32_t value)
{
    for (unsigned i=0;i<8;i++) out[7-i]="0123456789ABCDEF"[(value>>(4*i))&15];
}

static bool native_preview(void)
{
    if (!native_tree() || !native_held()) return false;
    char plane[]="Size 00000000 Off 00000000";
    native_hex(plane+5,native_load(0x6001c));
    native_hex(plane+18,native_load(0x701a4));
    if (!native_note(3,plane)) return false;

    uint32_t ctl,mask,enable,pending;
    if (!native_crc_read(&native,BDW_EDP_CRC_CTL,&ctl) ||
        !native_crc_read(&native,BDW_EDP_PIPE_IMR,&mask) ||
        !native_crc_read(&native,BDW_EDP_PIPE_IER,&enable) ||
        !native_crc_read(&native,BDW_EDP_PIPE_IIR,&pending) ||
        !native_crc_held(&native)) return false;
    char line[]="C0 M0 E0 I00000000 0000ms";
    line[1]+=(ctl!=0);
    line[4]+=(mask&BDW_EDP_CRC_IRQS)>>28;
    line[7]+=(enable&BDW_EDP_CRC_IRQS)>>28;
    native_hex(line+10,pending);
    unsigned ms=(gt_bootstrap_native.last-native.begin)/1000;
    for (unsigned i=0;i<4;i++,ms/=10) line[22-i]+=ms%10;
    return native_note(4,line);
}
#endif

static bool native_present(void)
{
    if (native.stage!=3 || !bootstrap_tick()) return false;
    native.begin=gt_bootstrap_native.last;
#ifdef SRVROS_AIR71_SCANOUT
    if (!native_note(1,"Checking private image")) return false;
#endif
    if (!native_held() || !native_verify_image(&native.check,
        seed_dma.arena+SEED_TABLE_PAGES*512,NATIVE_BYTES,&native,native_owner) ||
        native.check.digest!=native.image.digest || !native_held()) return false;
#ifdef SRVROS_AIR71_SCANOUT
    if (!native_note(2,"Checking display mappings")) return false;
#endif
    uint32_t start=native_load(0x70040);
    native.stage=4;
    if (!native_vector(false)) return false;
#ifdef SRVROS_AIR71_SCANOUT
    if (!native_preview()) return false;
#endif
    if (!native_sample(0) || !native_bind(true)) return false;
    native.stage=5;
    if (!native_flip(0)) return false;
    native.stage=6;
    bool sampled=native_sample(1);
    /* If the tap was cleanly retired, still return the panel when the
     * measured pixels disagree. Never tear down under an uncertain tap. */
    if (native.crc[1].retained || !native_flip(1)) return false;
    native.stage=7;
    bool returned=native_sample(2);
    if (native.crc[2].retained || !native_bind(false) || !native_verify_image(&native.after,seed_dma.arena+SEED_TABLE_PAGES*512,NATIVE_BYTES,
        &native,native_owner) || native.after.digest!=native.image.digest || !native_held()) return false;
    native_frames=native_load(0x70040)-start;
    native_duration=gt_bootstrap_native.last-native.begin;
    if (!native.crc[1].restored || !native.crc[2].restored) return false;
    native.restored=true;
    native.stage=8;
    /* A bad image comparison is a failed presentation. Finish returning
     * the verified original mappings, DMA root and device leases first. */
    native.measured=sampled && returned && native.crc[0].crc[3]!=native.crc[1].crc[3] &&
        native.crc[0].crc[3]==native.crc[2].crc[3];
    return true;
}

#ifdef SRVROS_AIR71_SCANOUT
/* The comparison is final and all three taps have retired. Never annotate
 * an unmeasured return. A CRC mismatch still needs normal device cleanup. */
static unsigned dma_part;
static bool native_return_paint(unsigned part,const char *label)
{
    if (present_step!=99 || present_updates!=64 || part<5 || part>10 ||
        native.stage!=8 || !native.restored || native.published || native.stores!=2*GT_SCANOUT_PAGES ||
        native.invalidations!=2 || native_plane_stores!=2 ||
        native.flip[0].p.state!=BDW_FLIP_LATCHED || native.flip[1].p.state!=BDW_FLIP_LATCHED ||
        native.crc[0].crc[3]!=native.crc[2].crc[3] || native.crc[0].crc[3]==native.crc[1].crc[3])
        return false;
    for (unsigned i=0;i<3;i++)
        if (!native.crc[i].restored || native.crc[i].retained) return false;
    if (part==5 ? !native_held() : (pipe_writer.stage!=6 || gt_bootstrap_native.pipe_writer_writable))
        return false;
    if (!boot_surface_reserved() || !slot_pipe_writer_live() ||
        !present_paint_checked(99,label,part) || !slot_pipe_writer_live() || !boot_surface_reserved())
        return false;
    return true;
}

static bool native_return_note(unsigned part,const char *label)
{
    if (!native.measured) return true;
    if (part!=flip_part+1 || (part==10 && dma_part!=4) || !native_return_paint(part,label)) return false;
    flip_part=part;
    return true;
}

/* No painting inside a translation transition or PCI command sequence.
 * Time is sampled before the annotation, relative to the original budget. */
static bool native_dma_note(unsigned phase)
{
    if (!native.measured) return true;
    const struct intel_peer_dma_control *c=&seed_dma.control;
    if (flip_part!=9 || phase!=dma_part+1 || phase>4 || !gt_device.pinned || !gt_device.mapped ||
        c->deadline<BDW_BOOT_PHASE_US || !bootstrap_tick() ||
        gt_bootstrap_native.last<c->deadline-BDW_BOOT_PHASE_US ||
        c->state!=(phase==4 ? INTEL_PEER_DMA_RESTORED : INTEL_PEER_DMA_ACTIVE) ||
        c->writes!=(phase==4 ? 16u : 9u) || downstream.returned!=(phase>=3)) return false;
    uint64_t us=gt_bootstrap_native.last-(c->deadline-BDW_BOOT_PHASE_US);
    char line[]="DMA A 00000us";
    line[4]+=phase-1;
    if (us>99999) us=99999;
    for (unsigned i=0;i<5;i++,us/=10) line[10-i]+=us%10;
    if (!native_return_paint(9,line)) return false;
    dma_part=phase;
    return true;
}
#endif

static bool native_release(void)
{
    if (!native.restored || native.published || !slot_widi.closed || native.stage!=8) return false;
    while (native.maps)
        if (!native_map(--native.maps,false)) return false;
    scanout_interval_release(&native.range);
    if (scanout_interval_held(&native.range,result.mmio_base,window_result.aperture_base,
        window_result.aperture_bytes,window_result.endpoint.fence_end,native_pages)) return false;
    native.stage=9;
    return true;
}

static void native_report(void)
{
    console_printf("intel-native-crc: original=%x alternate=%x return=%x\n",
        (uint64_t)native.crc[0].crc[3],(uint64_t)native.crc[1].crc[3],(uint64_t)native.crc[2].crc[3]);
    console_printf("intel-native-scanout: stage=%u pa=%x digest=%x stores=%u invalidations=%u forward=%u back=%u frames=%u us=%u restored=%u\n",
        (uint64_t)native.stage,native.physical,native.image.digest,(uint64_t)native.stores,
        (uint64_t)native.invalidations,(uint64_t)native.flip[0].p.state,(uint64_t)native.flip[1].p.state,
        (uint64_t)native_frames,native_duration,(uint64_t)native.restored);
}
