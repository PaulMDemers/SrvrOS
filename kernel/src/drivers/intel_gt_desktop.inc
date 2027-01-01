/* Fixed Air7,1 or Air7,2 profile. No boot-time forcewake, PCI or DMA lease is extended into
 * the scheduler. Normal device drivers own their DMA allocations. This
 * backend is the sole graphics client and never submits an engine job. */
#ifdef SRVROS_AIR72_DIM
#include <srvros/battery_service.h>
#include <srvros/smc.h>
static bool desk_idle_dim(bool dim);
static bool desk_blank(bool blank);
static bool desk_dim_end(void);
static int desk_brightness(unsigned percent);
static bool desk_dim_allowed(void)
{
    struct battery_service_status b;
    smc_battery_status(&b);
    unsigned mask=BATTERY_CACHE_VALID|BATTERY_CACHE_FRESH|BATTERY_CACHE_STALE|BATTERY_CACHE_AC_PRESENT;
    return b.state==BATTERY_SERVICE_ACTIVE &&
           (b.flags&mask)==(BATTERY_CACHE_VALID|BATTERY_CACHE_FRESH);
}
#elif defined(SRVROS_AIR71_SERVICES)
/* Share only guarded manual PWM and exact handback with Air7,2. */
static bool desk_dim_allowed(void) { return false; }
static int desk_brightness(unsigned percent);
static bool desk_dim_end(void);
#endif
#include "intel_bdw_desktop.inc"

_Static_assert(DESK_PAGES==NATIVE_FRAME_PAGES && DESK_CONTROL==NATIVE_PLANE &&
               DESK_SOURCE==NATIVE_SOURCE && DESK_STRIDE==NATIVE_STRIDE,
               "Desktop must match the qualified panel");
#define DESK_BASE (CAPTURE_VA+0x300000ull)
static const uint32_t desk_pages[]={
    0x70000,0x71000,0x72000,0x60000,0x41000,0x43000,0x6f000,0x7f000,
    0x100000,0x101000,0x44000,0x800000,0x801000,0x802000,
    0x881000,0x882000,0x883000,0x884000,0x885000,0x886000,
#ifdef SRVROS_AIR72_RC6
    0x130000,0x138000
#elif defined(SRVROS_AIR72_DIM) || defined(SRVROS_AIR71_SERVICES)
    0x48000,0xc8000
#ifdef SRVROS_AIR72_S3_HOME
    ,0x42000,0x45000,0x46000,0x64000,0x65000,0x68000,0xc2000,0xc7000,0x130000
#endif
#endif
};
enum { DESK_INVALIDATE=9, DESK_IRQ=10, DESK_BOOT=11, DESK_GTT=14,
       DESK_MAPS=sizeof(desk_pages)/sizeof(desk_pages[0]) };
static struct {
    struct backing_adapter adapter;
    struct scanout_interval range[2];
    uint64_t serial[2];
    unsigned maps,claims,step,mismatch;
    uint64_t expected,observed;
    bool ready,registered;
} air_display;

#ifdef SRVROS_AIR72_S3_HOME
#include <srvros/initramfs.h>
static bool desk_s3;
static unsigned desk_map_count(void) { return desk_s3 ? DESK_MAPS : DESK_GTT+8; }
#else
static unsigned desk_map_count(void) { return DESK_MAPS; }
#endif

static uint64_t desk_va(unsigned index) { return DESK_BASE+4096ull*index; }
static bool desk_writable(unsigned i) {
#ifdef SRVROS_AIR72_S3_HOME
    if (desk_s3 && (i==3 || i==6 || i==7 || i==8 || (i>=DESK_BOOT && i<DESK_GTT) ||
        (i>DESK_GTT+8 && i<DESK_MAPS-1))) return true;
#endif
#if defined(SRVROS_AIR72_DIM) || defined(SRVROS_AIR71_SERVICES)
    if (i==DESK_GTT+7) return true;
#endif
    return !i || i==DESK_INVALIDATE || i==DESK_IRQ || (i>=DESK_GTT && i<DESK_GTT+6);
}
static bool desk_alias(unsigned i)
{
    return vmm_kernel_mmio_page_matches(desk.root,desk_va(i),
        result.mmio_base+desk_pages[i],39,desk_writable(i));
}

static bool desk_map(unsigned i)
{
    unsigned m,p,e;
    uint64_t old,physical=result.mmio_base+desk_pages[i];
    if (vmm_virt_to_phys_in_space(desk.root,desk_va(i),&old) ||
        !backing_range_reserved(physical,4096) ||
        !x86_cache_page(&gt_bootstrap_native.cache,physical,2,&m,&p,&e) || e ||
        !vmm_map_page_in_space(desk.root,desk_va(i),physical,VMM_PAGE_NO_EXECUTE|
            VMM_PAGE_CACHE_DISABLE|(desk_writable(i)?VMM_PAGE_WRITABLE:0))) return false;
    ++air_display.maps;
    return desk_alias(i);
}

static volatile uint32_t *desk_reg(unsigned page,unsigned offset)
{
    return (volatile uint32_t *)(desk_va(page)+(offset&4095));
}

static uint32_t desk_load(uint32_t offset)
{
    for (unsigned i=0;i<DESK_BOOT;i++)
        if (desk_pages[i]==(offset&~4095u)) return *desk_reg(i,offset);
    return UINT32_MAX;
}

static uint64_t desk_clock(void) { return timer_monotonic_us(); }
static bool desk_wait(void) { return timer_delay_us(500); }
static void desk_fence(void) { __asm__ volatile("mfence":::"memory"); }
static void desk_flush(uint32_t *p)
{
    for (unsigned i=0;i<1024;i+=16) __asm__ volatile("clflush (%0)"::"r"(p+i):"memory");
}

static struct scanout_space_range desk_span(unsigned i)
{
    return (struct scanout_space_range){desk_gpu[i]/4096,DESK_PAGES};
}

static bool desk_guard(void)
{
    if (desk.fault || !air_display.ready || !wake_irq_off() || !context_wp() ||
        vmm_current_address_space()!=desk.root || !display_access_pinned(&desk.token) ||
        air_display.maps!=desk_map_count() || air_display.claims!=2 || trial_mapping_fault ||
        !intel_boot_check(INTEL_BOOT_OBSERVER,air_display.adapter.common.gpu)) return false;
    for (unsigned i=0;i<2;i++) {
        const struct scanout_interval *r=&air_display.range[i];
        if (r->driver!=&desk || r->serial!=air_display.serial[i] ||
            !scanout_interval_held(r,result.mmio_base,window_result.aperture_base,
                window_result.aperture_bytes,window_result.endpoint.fence_end,desk_span(i))) return false;
    }
    return true;
}

#ifdef SRVROS_AIR72_RC6
#include "intel_air72_rc6.inc"
#elif defined(SRVROS_AIR72_DIM) || defined(SRVROS_AIR71_SERVICES)
#include "intel_air72_dim.inc"
#endif

static bool desk_readers(void)
{
    const struct pci_device *gpu=air_display.adapter.common.gpu;
    if (pci_read_config16(gpu,4)!=7 || (pci_read_config32(gpu,0x10)&~15u)!=result.mmio_base ||
        pci_read_config32(gpu,0x14) || !desk_alias(0)) return false;
    uint32_t aux[AUX_WORDS];
    for (unsigned i=0;i<AUX_WORDS;i++) aux[i]=desk_load(gt_aux_registers[i]);
    if (gt_aux_blockers(aux)) return false;
    for (unsigned pipe=0;pipe<3;pipe++) for (unsigned i=0;i<13;i++) {
        if (!pipe && (i==1 || i==2)) continue;
#ifdef SRVROS_AIR72_S3_HOME
        if (!pipe && !i && desk.reset_plane) {
            if (*desk_reg(0,0x180)!=desk_control()) return false;
        } else
#endif
        if (*desk_reg(pipe,gt_pipe_reader_regs[i])!=gt_primary.input.sample[1].reader[pipe][i])
            return false;
    }
    return true;
}

static bool desk_event_alias(void) { return desk_alias(DESK_IRQ); }

static void desk_event_post(uint32_t reg,uint32_t value)
{
    desk_fence();
    *desk_reg(DESK_IRQ,reg)=value;
    desk_fence();
}

static enum intel_gt_write desk_arm(uint32_t surface)
{
    desk_fence();
    *desk_reg(0,0x19c)=surface;
    desk_fence();
    return (desk_load(0x7019c)&~8u)==surface ? GT_WRITE_DONE : GT_WRITE_UNCERTAIN;
}

static volatile uint64_t *desk_table(unsigned slot)
{
    return (volatile uint64_t *)desk_va(DESK_GTT+slot*3);
}

/* Both GPU ranges must still match before the first store. An unexpected
 * existing translation is never borrowed, even on the second surface. */
static bool desk_vector(bool bound)
{
    if (!desk_guard()) return false;
    for (unsigned i=0;i<desk_map_count();i++) if (!desk_alias(i)) return false;
    if (!desk_readers() || *desk_reg(DESK_INVALIDATE,8)) return false;
    volatile const uint64_t *original=(volatile const uint64_t *)desk_va(DESK_BOOT);
    volatile const uint64_t *fences=(volatile const uint64_t *)desk_va(8);
    for (unsigned i=0;i<32;i++) if (fences[i]!=backing.sample[1].fence[i]) return false;
    for (unsigned i=0;i<DESK_PAGES;i++)
        if (original[i]!=NATIVE_DUMMY+4096ull*i) return false;
    for (unsigned b=0;b<2;b++) {
        if (!pmm_frames_have_tag(desk.physical[b],DESK_PAGES,PMM_FRAME_DMA)) return false;
        for (unsigned i=0;i<DESK_PAGES;i++) {
            uint64_t actual=desk_table(b)[i],expected=desk_entry(b,i,bound);
            if (actual!=expected) {
                air_display.mismatch=desk_span(b).first+i;
                air_display.expected=expected;
                air_display.observed=actual;
                return false;
            }
        }
    }
    return desk_guard();
}

static enum intel_gt_write desk_exchange(unsigned slot,unsigned i,uint64_t old,uint64_t next)
{
    return intel_bdw_ggtt_exchange(desk_table(slot)+i,old,next);
}

static bool desk_invalidate(void)
{
    volatile uint32_t *invalidate=desk_reg(DESK_INVALIDATE,8);
    if (!desk_live(DESK_ORIGINAL) || !desk_alias(DESK_INVALIDATE) || *invalidate) return false;
    desk_fence();
    *invalidate=1;
    desk_fence();
    ++desk.invalidations;
    return !*invalidate;
}

/* Before APs, user roots and peripheral startup, validate the permanent
 * allocations and make kernel-only UC views. No display store here. */
static bool desk_reserve(void)
{
    air_display.step=1;
    if (desk.root || !wake_irq_off() || !context_wp() || !native.measured ||
        !intel_early_seed_returned() || !trial_adapter(&air_display.adapter) ||
        result.mmio_base!=0xc0000000 || backing.ggtt_bytes!=0x800000 ||
        backing.count!=DESK_TILES || backing.pte[0]!=NATIVE_DUMMY || !gt_primary.complete ||
        !gt_aux_stable() || !slot_widi.closed || !display_present_handoff_idle()) return false;
    desk.root=vmm_kernel_address_space();
    if (desk.root!=gt_bootstrap_native.root || desk.root!=vmm_current_address_space()) return false;
    air_display.step=2;
    desk.physical[0]=native.physical;
    desk.physical[1]=pmm_alloc_frames_tagged(DESK_PAGES,PMM_FRAME_DMA);
    struct vmm_alias_span ram[2];
    for (unsigned b=0;b<2;b++) {
        uint64_t pa=desk.physical[b];
        if (!intel_scanout_trial_ram(pa,DESK_PAGES) ||
            !pmm_frames_have_tag(pa,DESK_PAGES,PMM_FRAME_DMA)) return false;
        desk.image[b]=pmm_phys_to_virt(pa);
        ram[b]=(struct vmm_alias_span){(uintptr_t)desk.image[b],pa,DESK_PAGES};
        struct vmm_alias_observation a;
        unsigned m,p,e,checks;
        if (!vmm_diagnostic_kernel_alias(desk.root,ram[b].virtual_base,pa,DESK_PAGES,39,&a,NULL) ||
            a.user || !a.writable || a.pages!=DESK_PAGES ||
            !x86_cache_range(&gt_bootstrap_native.cache,pa,DESK_PAGES,a.pat_index,
                &m,&p,&e,&checks) || m!=6 || p!=6 || e!=6) return false;
    }
    air_display.step=3;
    struct vmm_alias_inventory inventory;
    const struct vmm_physical_span excluded[]={{NATIVE_TABLE,6},{NATIVE_GTT,6}};
    if (!vmm_diagnostic_unique_kernel_aliases(desk.root,ram,2,39,slot_widi.ram.ranges,
            slot_widi.ram.count,&inventory,NULL) ||
        !vmm_diagnostic_kernel_physical_unmapped(desk.root,excluded,2,39,slot_widi.ram.ranges,
            slot_widi.ram.count,&inventory,NULL)) return false;
    air_display.step=4;
    for (unsigned b=0;b<2;b++) {
        if (desk_pages[DESK_GTT+3*b]!=0x800000+desk_span(b).first*8 ||
            !scanout_interval_claim_driver_gpu_only(&air_display.range[b],&desk,result.mmio_base,
            window_result.aperture_base,window_result.aperture_bytes,window_result.endpoint.fence_end,
            backing.ggtt_bytes,desk_span(b))) return false;
        air_display.serial[b]=air_display.range[b].serial;
        ++air_display.claims;
        __builtin_memset(desk.image[b],0,DESK_BYTES);
        for (unsigned i=0;i<DESK_PAGES;i++) desk_flush(desk.image[b]+1024*i);
    }
    desk_fence();
    air_display.step=5;
#ifdef SRVROS_AIR72_S3_HOME
    const struct initramfs_file *entry=initramfs_find("/Air72-S3.entry");
    desk_s3=entry && entry->size==1 && entry->data[0]=='1';
#endif
    for (unsigned i=0;i<desk_map_count();i++) if (!desk_map(i)) return false;
    air_display.ready=true;
    air_display.step=6;
    return true;
}

/* The qualification image remains owned by the seed allocator. Only the
 * second allocation, kernel views and GPU intervals belong to this driver.
 * Never dismantle them after an ambiguous device write. */
static bool desk_dispose(void)
{
    if (desk.fault || desk.active || desk.bound || air_display.registered ||
        !wake_irq_off() || !desk.root || vmm_current_address_space()!=desk.root) return false;
    air_display.ready=desk.prepared=false;
    while (air_display.maps) {
        unsigned i=air_display.maps-1;
        uint64_t physical;
        if (!desk_alias(i) || !vmm_unmap_page_in_space(desk.root,desk_va(i),&physical) ||
            physical!=result.mmio_base+desk_pages[i] ||
            vmm_virt_to_phys_in_space(desk.root,desk_va(i),&physical)) return desk_fail();
        --air_display.maps;
    }
    while (air_display.claims) {
        unsigned i=air_display.claims-1;
        struct scanout_interval *r=&air_display.range[i];
        if (r->driver!=&desk || r->serial!=air_display.serial[i]) return desk_fail();
        scanout_interval_release(r);
        if (scanout_interval_held(r,result.mmio_base,window_result.aperture_base,
            window_result.aperture_bytes,window_result.endpoint.fence_end,desk_span(i))) return desk_fail();
        --air_display.claims;
    }
    if (desk.physical[1]) {
        if (!pmm_frames_have_tag(desk.physical[1],DESK_PAGES,PMM_FRAME_DMA)) return desk_fail();
        pmm_free_frame_range(desk.physical[1],DESK_PAGES);
        desk.physical[1]=0;
    }
    desk.image[0]=desk.image[1]=NULL;
    return true;
}

bool intel_air_desktop_reserve(void)
{
    if (desk.root) return false;
    if (desk_reserve()) return true;
    if (desk.root) (void)desk_dispose();
    return false;
}

bool intel_air_desktop_open(struct limine_framebuffer *fb)
{
    struct service_window service=service_window_begin();
    bool ok=desk_claim_display(&service,&air_display.ready);
    if (ok) {
        air_display.step=7;
        if (!display_access_pin(&desk.token)) {
            ok=false;
            if (!display_access_release(&desk.token,true)) desk.fault=true;
        } else if (display_present_prepare_owned(fb,&desk_backend,&desk.token)) {
            air_display.registered=true;
            air_display.step=8;
        } else {
            ok=false;
            if (!display_access_unpin(&desk.token) || !display_access_release(&desk.token,true)) desk.fault=true;
        }
    }
    if (!ok && air_display.ready) (void)desk_dispose();
    service_window_end(service);
    return ok;
}

bool intel_air_desktop_close(void)
{
    struct service_window service=service_window_begin();
    bool ok=air_display.registered && !desk.active && !desk.bound && !desk.fault &&
        desk_live(DESK_ORIGINAL) && desk_vector(false) &&
        display_present_unprepare_owned(&desk.token) && display_access_unpin(&desk.token) &&
        display_access_release(&desk.token,true);
    if (ok) {
        air_display.registered=false;
#ifdef SRVROS_AIR_DESKTOP
        /* The original surface and GGTT are restored. Keep the detached
         * backing and MMIO reservations for the next Home login. */
        desk.prepared=false;
        desk_checkpoint(NULL,NULL);
#else
        ok=desk_dispose();
#endif
        if (ok) air_display.step=9;
    }
    service_window_end(service);
    return ok;
}

#ifdef SRVROS_AIR_DESKTOP
bool intel_air_desktop_recent_frame(void)
{
    if (!desk.active || !desk.bound || desk.fault || !desk.last_latch) return false;
    uint64_t now=desk_clock();
    return now>=desk.last_latch && now-desk.last_latch<100000;
}
#endif

void intel_air_desktop_report(void)
{
#if defined(SRVROS_AIR71_INPUT) || defined(SRVROS_AIR72_INPUT)
#ifdef SRVROS_AIR72_INPUT
    console_printf("air72-trackpad: "
#else
    console_printf("air71-input: "
#endif
        "waits=%u scans=%u uploads=%u blocked=%u served=%u during_wait=%u pairs=%u rearmed=%u longest_us=%u\n",
        desk_input.waits,desk_input.scans,desk_input.uploads,desk_input.blocked,desk_input.served,
        desk_input.during_wait,desk_input.pairs,desk_input.rearmed,desk_input.longest);
#endif
#if defined(SRVROS_AIR72_DIM) || defined(SRVROS_AIR71_SERVICES)
#ifdef SRVROS_AIR71_SERVICES
    console_printf("air71-brightness: "
#else
    console_printf("air72-brightness: "
#endif
        "changes=%u initial=%u selected=%u returned=%u errors=%u\n",
        (uint64_t)desk_pwm.changes,(uint64_t)(desk_pwm.initial&65535),(uint64_t)(desk_pwm.selected&65535),
        (uint64_t)desk_pwm.returned,(uint64_t)desk_pwm.errors);
#endif
#ifdef SRVROS_AIR72_DIM
    console_printf("air72-backlight: saved=%u lower=%u dims=%u restores=%u refused=%u pending=%u handback=%u\n",
        (uint64_t)(desk_pwm.saved&65535),(uint64_t)(desk_pwm.lower&65535),
        (uint64_t)desk_pwm.dims,(uint64_t)desk_pwm.restores,(uint64_t)desk_pwm.refused,
        (uint64_t)desk_pwm.pending,(uint64_t)desk_pwm.handback);
#endif
    console_printf("intel-desktop-claim: yields=%u\n",(uint64_t)desk.claim_yields);
    if (air_display.step!=9) {
        console_printf("intel-desktop-refusal: maps=%u claims=%u ggtt=%u expected=%x actual=%x arm=%u reason=%u polls=%u live=%x\n",
            (uint64_t)air_display.maps,(uint64_t)air_display.claims,(uint64_t)air_display.mismatch,
            air_display.expected,air_display.observed,desk.sequence,(uint64_t)desk.flip.reason,
            (uint64_t)desk.flip.p.polls,(uint64_t)desk.flip.p.live[1]);
    }
    uint64_t kept=desk.exceptions<DESK_TRACE_LIMIT ? desk.exceptions : DESK_TRACE_LIMIT;
    console_printf("intel-desktop-trace: session=%u requests=%u noops=%u exceptions=%u dropped=%u\n",
        desk.sessions,desk.requests,desk.noops,desk.exceptions,desk.exceptions-kept);
    for (uint64_t i=0;i<kept;i++) {
        const struct desk_gap *g=&desk.trace[i];
        console_printf("intel-desktop-gap: seq=%u delta=%u prev_us=%u start_us=%u arm_us=%u latch_us=%u tiles=%u wait_checkpoint_max_us=%u\n",
            g->request,(uint64_t)g->delta,g->previous,g->start,g->arm,g->latch,g->tiles,g->checkpoint_max);
    }
    console_printf("intel-desktop-run: session=%u consecutive_intervals=%u elapsed_us=%u\n",
        desk.sessions,desk.longest,desk.longest_us);
    console_printf("intel-desktop-cadence: submitted_8333us=%u one=%u gap_us=%u prep_us=%u prep_max_us=%u\n",
        desk.early_frames,desk.early_single,desk.early_us,desk.prep_us,desk.prep_max);
    console_printf("intel-desktop-pace: fast=%u slow=%u acks=%u masks=%u polling=%u fallback=%u imr=%x ier=%x gaps=%u gap_us=%u one=%u two=%u wait_us=%u\n",
        desk.fast,desk.slow,desk.acknowledgements,desk.mask_writes,(uint64_t)desk.events,
        (uint64_t)desk.fallback,(uint64_t)desk.mask,(uint64_t)desk.enable,desk.gaps,desk.gap_us,
        desk.single,desk.double_refresh,desk.wait_us);
    console_printf("intel-desktop: v=1 step=%u sessions=%u frames=%u retired=%u tiles=%u stores=%u invalidations=%u front=%u bound=%u active=%u fault=%u released=%u\n",
        (uint64_t)air_display.step,desk.sessions,desk.frames,desk.retired,desk.tiles,desk.stores,desk.invalidations,
        (uint64_t)desk.front,(uint64_t)desk.bound,(uint64_t)desk.active,(uint64_t)desk.fault,
        (uint64_t)(air_display.step==9));
}

#ifdef SRVROS_AIR72_S3_HOME
#include "intel_air72_s3.inc"
#endif
