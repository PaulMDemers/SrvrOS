/* Peer DRHD only. TES and global DR/DW do not retire GPU cache lines or
 * prove delivery of old posted BAR writes. Never convert this into a grant. */
#include <srvros/intel_peer_dma_tables.h>
_Static_assert(GT_COMMAND_FRAMES==AIR_BOOT_FRAMES,"command image must fit the DMA exclusion");
#ifdef SRVROS_INTEL_GT_SCANOUT
#define SEED_TABLE_PAGES AIR_SCANOUT_TABLE_PAGES
#define SEED_ALLOCATION_PAGES (SEED_TABLE_PAGES + GT_SCANOUT_PAGES)
#else
#define SEED_TABLE_PAGES 16u
#define SEED_ALLOCATION_PAGES SEED_TABLE_PAGES
#endif
static struct {
    struct intel_peer_dma_control control;
    uint64_t *arena;
    uint64_t physical, firmware, irta, ram, serial;
    size_t used;
    unsigned checks, reset_checks;
    uint64_t before, after;
    bool released;
} seed_dma;

static bool seed_dma_owned(void)
{
    if (!seed_dma.arena || seed_dma.released || seed_dma.serial!=gt_device.serial ||
        seed_dma.ram!=command_slots.physical || !command_ram_owned() ||
        seed_dma.firmware!=gt_device.peer.original_root || seed_dma.irta!=gt_device.peer.original_irta ||
        gt_device.peer.state!=INTEL_PEER_DMA_MEMORY_DRAINED || !gt_peer_owner()) return false;
#ifndef SRVROS_INTEL_DISPLAY_HOST_TEST
    if (seed_dma.arena!=pmm_phys_to_virt(seed_dma.physical) ||
        !pmm_frame_has_tag(seed_dma.firmware,PMM_FRAME_RESERVED) ||
        !pmm_frame_has_tag(seed_dma.irta&~4095ull,PMM_FRAME_RESERVED)) return false;
    if (!pmm_frames_have_tag(seed_dma.physical,SEED_ALLOCATION_PAGES,PMM_FRAME_DMA)) return false;
#endif
    return true;
}

static bool seed_dma_alias(void)
{
    if (!seed_dma_owned() || !bootstrap_tick()) return false;
#ifndef SRVROS_INTEL_DISPLAY_HOST_TEST
    struct vmm_alias_observation a;
    struct vmm_alias_inventory inventory;
    const struct vmm_alias_span span={(uintptr_t)seed_dma.arena,seed_dma.physical,SEED_ALLOCATION_PAGES};
    unsigned m,p,e,checks;
    if (!dma_table_current() || !dma_resource_at(INTEL_DMA_AIR_PEER_UNIT) ||
        !vmm_diagnostic_kernel_alias(gt_device.root,(uintptr_t)seed_dma.arena,seed_dma.physical,
            SEED_ALLOCATION_PAGES,39,&a,NULL) || !a.writable || a.user || a.pages!=SEED_ALLOCATION_PAGES ||
        !x86_cache_range(&gt_bootstrap_native.cache,seed_dma.physical,SEED_ALLOCATION_PAGES,a.pat_index,
            &m,&p,&e,&checks) || m!=6 || p!=6 || e!=6 ||
        !vmm_diagnostic_unique_kernel_aliases(gt_device.root,&span,1,39,slot_widi.ram.ranges,
            slot_widi.ram.count,&inventory,NULL)) return false;
#endif
    return true;
}

#if defined(SRVROS_AIR71_SCANOUT)
#define seed_tree_build intel_peer_dma_build_air71_scanout_identity
#define seed_tree_check intel_peer_dma_check_air71_scanout
#elif defined(SRVROS_INTEL_GT_SCANOUT)
#define seed_tree_build intel_peer_dma_build_air_scanout_identity
#define seed_tree_check intel_peer_dma_check_air_scanout
#elif defined(SRVROS_INTEL_GT_EARLY)
#define seed_tree_build intel_peer_dma_build_air_fresh_identity
#define seed_tree_check intel_peer_dma_check_air_fresh
#else
#define seed_tree_build intel_peer_dma_build_air_seed_identity
#define seed_tree_check intel_peer_dma_check_air_seed
#endif

static bool seed_dma_decode(void)
{
    ++seed_dma.checks;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    intel_display_test_dma_tree(seed_dma.checks,seed_dma.arena);
#endif
    return command_ram_check(false) && seed_tree_check(seed_dma.arena,seed_dma.physical,seed_dma.used,
        seed_dma.ram,seed_dma.firmware,seed_dma.irta&~4095ull) && bootstrap_tick();
}

static bool seed_dma_tree(void)
{
    return seed_dma_alias() && seed_dma_decode();
}

static void seed_dma_sync(bool clear)
{
    volatile uint64_t *words=seed_dma.arena;
    if (clear) for (unsigned i=0;i<SEED_TABLE_PAGES*512;i++) words[i]=0;
#ifndef SRVROS_INTEL_DISPLAY_HOST_TEST
    for (unsigned i=0;i<SEED_TABLE_PAGES*512;i+=8) __asm__ volatile("clflush (%0)"::"r"(words+i):"memory");
    __asm__ volatile("mfence":::"memory");
#endif
}

static bool seed_dma_guard(void *ctx,const struct intel_peer_dma_control *c,bool stopped)
{
    return ctx==&gt_device && c==&seed_dma.control && c->self==c && !stopped && c->identity &&
        !c->equivalent && !c->boot_handoff && c->root==seed_dma.physical &&
        c->original_root==seed_dma.firmware && c->state==INTEL_PEER_DMA_TRANSITION &&
        gt_device.mapped && gt_device.pinned && seed_dma_owned() && gt_peer_access_guard(c) &&
        vmm_reserved_guard_writer_held(&slot_widi.guard,gt_device.root,
            INTEL_DMA_AIR_PEER_UNIT,GT_MEMORY_VA,&gt_device);
}

static bool seed_dma_word(uint32_t off,uint32_t *out)
{
    switch (off) {
    case 0: case 8: case 12: case 16: case 20: case 28: case 32: case 36:
    case 44: case 52: case 0x64: case 0xb8: case 0xbc: case 0x10c: break;
    default:return false;
    }
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    return intel_display_test_dma_read(off,out);
#else
    __asm__ volatile("mfence":::"memory");
    *out=*(volatile const uint32_t *)(GT_MEMORY_VA+off);
    __asm__ volatile("mfence":::"memory");
    return true;
#endif
}

static bool seed_dma_read(void *ctx,uint32_t off,uint32_t *out)
{
    return out && seed_dma_guard(ctx,&seed_dma.control,false) && seed_dma_word(off,out);
}

static bool seed_dma_registers(uint64_t root,bool active)
{
    uint32_t v;
    return gt_device.mapped && gt_device.pinned &&
        vmm_reserved_guard_writer_held(&slot_widi.guard,gt_device.root,
            INTEL_DMA_AIR_PEER_UNIT,GT_MEMORY_VA,&gt_device) &&
        seed_dma_word(28,&v) && v==(active?0xc1000000u:0x41000000u) &&
        seed_dma_word(32,&v) && v==root && seed_dma_word(36,&v) && !v &&
        seed_dma_word(0xb8,&v) && v==seed_dma.irta && seed_dma_word(0xbc,&v) && !v &&
        seed_dma_word(52,&v) && !v && bootstrap_tick();
}

static bool seed_dma_snapshot(uint64_t root,bool active)
{
    return seed_dma_owned() && bootstrap_guard() && seed_dma_registers(root,active);
}

static bool seed_dma_write(void *ctx,uint32_t off,uint32_t value)
{
    const struct intel_peer_dma_control *c=&seed_dma.control;
    unsigned n=c->writes;
    static const uint16_t offsets[]={0,32,36,24,44,0x10c,24,0x10c,0x10c,0x10c,0x10c,24,32,36,24,44,0x10c};
    uint32_t expected=off==32 ? (uint32_t)(n==1?seed_dma.physical:seed_dma.firmware) :
        off==36 ? 0 : off==44 ? 0xa0000000 : off==0x10c ? INTEL_VTD_DRAIN_REQUEST :
        n==6 ? 0x80000000 : n==11 ? 0 : 0x40000000;
    if (!n || n>16 || off!=offsets[n] || value!=expected ||
        gt_device.stage!=(n<=7?DEVICE_CLAIMED:n==8?DEVICE_SEALED:
                          n==9?DEVICE_PEER_DRAINED:DEVICE_REOPENING) ||
        (n>=10)!=independent_reopened || !seed_dma_guard(ctx,c,false) ||
        ((n==6 || n==11) && !seed_dma_decode()) ||
        !seed_dma_snapshot(n==1 || n>=13?seed_dma.firmware:seed_dma.physical,n>=7 && n<=11) ||
        !bootstrap_smi_check(BOOT_SMI_TRANSLATION) || !bootstrap_tick() ||
        gt_bootstrap_native.last>=c->deadline) return false;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    return intel_display_test_dma_write(n,off,value);
#else
    __asm__ volatile("mfence":::"memory");
    *(volatile uint32_t *)(GT_MEMORY_VA+off)=value;
    __asm__ volatile("mfence":::"memory");
    return true;
#endif
}

#ifdef SRVROS_INTEL_GT_EARLY
#include "intel_gt_downstream.inc"
#include "intel_gt_fresh.inc"
#endif

static bool seed_dma_start(void)
{
    if (seed_dma.arena || !gt_peer_owner() || !command_ram_owned() ||
        !present_progress(54,"Allocating DMA pages")) return false;
    seed_dma.firmware=gt_device.peer.original_root;
    seed_dma.irta=gt_device.peer.original_irta;
    seed_dma.serial=gt_device.serial;
    seed_dma.ram=command_slots.physical;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    seed_dma.arena=intel_display_test_dma_alloc(&seed_dma.physical);
#else
    seed_dma.physical=pmm_alloc_frames_tagged(SEED_ALLOCATION_PAGES,PMM_FRAME_DMA);
    if (!seed_dma.physical || !intel_scanout_trial_ram(seed_dma.physical,SEED_ALLOCATION_PAGES)) return false;
    seed_dma.arena=pmm_phys_to_virt(seed_dma.physical);
#endif
    /* Do not touch an allocation above the low, unremapped DRAM window. */
    if (!seed_dma.arena || !present_progress(55,"Checking DMA aliases") ||
        seed_dma.physical<0x100000 || seed_dma.physical>INTEL_DMA_RMRR_BEGIN-SEED_ALLOCATION_PAGES*4096 ||
        seed_dma.ram>INTEL_DMA_RMRR_BEGIN-AIR_HANDOFF_FRAMES*4096 ||
        seed_dma.firmware>=INTEL_DMA_RMRR_BEGIN || seed_dma.irta>=INTEL_DMA_RMRR_BEGIN ||
        !seed_dma_alias() || ((uintptr_t)seed_dma.arena&4095)) return false;
    const struct intel_peer_dma_layout l={seed_dma.arena,seed_dma.physical,SEED_TABLE_PAGES,
        0x8c001000ull,0x8c001000ull+GT_SCANOUT_PAGES*4096};
    if (!present_progress(56,"Building DMA tables")) return false;
    seed_dma_sync(true);
    seed_dma.used=seed_tree_build(&l,seed_dma.ram,
        seed_dma.firmware,seed_dma.irta&~4095ull);
    seed_dma_sync(false);
    const struct intel_peer_dma_control_io io={&gt_device,seed_dma_guard,seed_dma_read,
        seed_dma_write,gt_device_now};
    return seed_dma_tree() && present_progress(57,"Activating DMA tables") &&
        seed_dma_snapshot(seed_dma.firmware,false) &&
        gt_bootstrap_native.last<=UINT64_MAX-BDW_BOOT_PHASE_US &&
        intel_peer_dma_enable_identity(&seed_dma.control,io,seed_dma.firmware,
            seed_dma.physical,gt_bootstrap_native.last+BDW_BOOT_PHASE_US) &&
        intel_peer_dma_drain_memory(&seed_dma.control,seed_dma.irta) &&
        seed_dma_snapshot(seed_dma.physical,true) && seed_dma_tree();
}

static bool seed_dma_checkpoint(unsigned stage)
{
    struct intel_peer_dma_control *c=&seed_dma.control;
    if (gt_device.stage!=stage || c->state!=INTEL_PEER_DMA_ACTIVE ||
        c->writes!=(stage==DEVICE_SEALED?7u:stage==DEVICE_PEER_DRAINED?8u:9u) || !seed_dma_tree() ||
        !gt_device_peer_alias(true) || !vmm_reserved_guard_pin_writer(&slot_widi.guard,
            gt_device.root,INTEL_DMA_AIR_PEER_UNIT,GT_MEMORY_VA,&gt_device)) return false;
    gt_device.pinned=true;
    if (!seed_dma_snapshot(seed_dma.physical,true) ||
        gt_bootstrap_native.last>UINT64_MAX-BDW_BOOT_PHASE_US ||
        !intel_peer_dma_active(c,gt_bootstrap_native.last+BDW_BOOT_PHASE_US)) return false;
    bool restore=stage==DEVICE_REOPENING;
    if (stage==DEVICE_SEALED && (c->first<gt_bootstrap_native.post.end_us ||
        !intel_peer_dma_drain_commands(c,seed_dma.irta))) return false;
    if (stage==DEVICE_PEER_DRAINED && !intel_peer_dma_drain_render(c,seed_dma.irta)) return false;
#ifdef SRVROS_INTEL_GT_EARLY
#ifdef SRVROS_AIR71_SCANOUT
    if (restore && !native_dma_note(1)) return false;
#endif
    if (!fresh_checkpoint(stage)) return false;
#ifdef SRVROS_AIR71_SCANOUT
    if (restore && !native_dma_note(2)) return false;
#endif
    if (restore && !downstream_transition(true)) return false;
#ifdef SRVROS_AIR71_SCANOUT
    if (restore && !native_dma_note(3)) return false;
#endif
#endif
    if (restore && (!intel_peer_dma_restore(c,c->deadline) || c->writes!=16 ||
        c->state!=INTEL_PEER_DMA_RESTORED)) return false;
#ifdef SRVROS_AIR71_SCANOUT
    if (restore && !native_dma_note(4)) return false;
#endif
    if (!seed_dma_snapshot(restore?seed_dma.firmware:seed_dma.physical,!restore) ||
        !seed_dma_tree() || !bootstrap_smi_check(BOOT_SMI_TRANSLATION) ||
        !vmm_reserved_guard_unpin_writer(&slot_widi.guard,gt_device.root,
            INTEL_DMA_AIR_PEER_UNIT,GT_MEMORY_VA,&gt_device)) return false;
    gt_device.pinned=false;
    if (!gt_device_peer_alias(false)) return false;
    if (restore) {
        seed_dma_sync(true);
#ifndef SRVROS_INTEL_DISPLAY_HOST_TEST
        pmm_free_frame_range(seed_dma.physical,SEED_TABLE_PAGES);
#endif
        seed_dma.released=true;
    }
    return true;
}

/* Read the live peer unit before each reset pulse and again after the
 * preserved-display check. No device command is issued in this interval. */
static bool seed_reset_bound(void)
{
    const struct intel_peer_dma_control *c=&seed_dma.control;
    const struct intel_bdw_gt_bootstrap *r=&gt_bootstrap_native.reset;
    unsigned n=seed_dma.reset_checks;
    if (n>2 || r->reset_completed!=n || r->reset_writes!=n ||
        (n<2 ? !r->registered || r->stage!=BDW_BOOT_RESET || r->index!=n :
               !r->complete || !r->preserved || r->registered) ||
        gt_device.stage!=DEVICE_CLAIMED || !gt_device_identity() ||
        gt_device.gpu->engine_epoch!=gt_device.epoch+1 || !gt_bootstrap_native.epoch_calls ||
        gt_retirement.inventories!=1 || gt_retirement.firmware!=3 ||
        seed_dma.serial!=gt_device.serial || seed_dma.checks!=3 || seed_dma.released ||
        c->self!=c || !c->identity || c->state!=INTEL_PEER_DMA_ACTIVE || c->writes!=7 ||
        c->root!=seed_dma.physical || c->drained_root!=c->root ||
        c->drained_irta!=gt_device.peer.original_irta || c->drained_irta!=seed_dma.irta ||
        c->original_root!=gt_device.peer.original_root || c->last<gt_device.peer.last ||
        c->last>gt_bootstrap_native.last || !context_wp() ||
        !bootstrap_smi_check(BOOT_SMI_TRANSLATION) || !seed_me_decode() ||
#ifdef SRVROS_INTEL_GT_EARLY
        downstream.sweeps!=2+n || !downstream_sweep(true,false) ||
#endif
        !seed_dma_registers(c->root,true) || !bootstrap_smi_check(BOOT_SMI_TRANSLATION))
        return false;
    if (!n) seed_dma.before=gt_bootstrap_native.last;
    ++seed_dma.reset_checks;
    return true;
}

static bool seed_reset_close(void)
{
    if (!seed_reset_bound() || seed_dma.reset_checks!=3 ||
        gt_bootstrap_native.last<=seed_dma.before ||
        !vmm_reserved_guard_unpin_writer(&slot_widi.guard,gt_device.root,
            INTEL_DMA_AIR_PEER_UNIT,GT_MEMORY_VA,&gt_device)) return false;
    seed_dma.after=gt_bootstrap_native.last;
    gt_device.pinned=false;
    return gt_device_peer_alias(false);
}

#undef seed_tree_build
#undef seed_tree_check
