/* Air boot CPU. One owner from before PCI inhibition until the restored
 * requester, engine queues and original panel have all been checked. */
#include <srvros/intel_peer_dma_control.h>
#include <srvros/intel_dma_observe.h>
enum gt_device_stage {
    DEVICE_EMPTY, DEVICE_CLAIMED, DEVICE_SEALED, DEVICE_PEER_DRAINED,
    DEVICE_MEMORY_DONE, DEVICE_REOPENING, DEVICE_RETURNED
};
static struct {
    const struct intel_gt_access *gpu;
    const struct intel_gt_borrow *borrow;
    struct intel_peer_dma_control peer;
    uint64_t root, guard, serial, display, epoch, slot, begin, end;
    unsigned stage, queues, checks;
    bool mapped, pinned, memory_pinned, memory_returned;
} gt_device;
_Static_assert((unsigned)BOOT_GPU_COMMAND_FIRST==BDW_RENDER_FIRST && BOOT_RENDER_COUNT==32,
               "Air render bootstrap reservation");

#include "intel_gt_rcs_seed.inc"

static bool gt_device_identity(void)
{
    if (!gt_device.stage) return !gt_device.gpu;
    if (gt_device.stage==DEVICE_RETURNED)
        return gt_device.end && gt_seed.released && !gt_device.mapped && !gt_device.pinned && !gt_device.memory_pinned && gt_device.memory_returned &&
            gt_bootstrap_native.command_writes==2 && !boot_gpu_commands_held();
    if (gt_device.stage>=DEVICE_SEALED && (gt_bootstrap_native.engine_ro_mask!=31 ||
        slot_ports_pinned!=INTEL_ENGINE_COUNT || !context_wp())) return false;
    const struct intel_gt_access *g=gt_bootstrap_native.g;
    const struct scanout_interval *r=&boot_gpu_commands.interval;
    return g && gt_seed_live() && gt_render_held() && gt_device.gpu==g && gt_device.borrow==&gt_bootstrap_native.borrow &&
        gt_device.root==gt_bootstrap_native.root && gt_device.guard==slot_widi.guard.epoch &&
        gt_device.display==g->exclusion.epoch && display_access_pinned(&g->exclusion) &&
        gt_device.epoch==gt_bootstrap_native.epoch && gt_device.slot==boot_driver_slot.serial &&
        gt_device.serial==r->serial && r->driver==&gt_device && !r->firmware && !r->lender &&
        !r->sealed && boot_driver_slot_held() && boot_gpu_commands_held();
}

/* Before GDRST the five reset controls must still be writable. This
 * admission is only for the peer DRHD, never for graphics maintenance. */
#ifdef SRVROS_INTEL_GT_SEED_DMA
enum { GT_EXTRA_INVENTORY=1 };
static bool gt_device_prepared(void)
{
    return gt_device.stage==DEVICE_CLAIMED && gt_device_identity() && context_wp() &&
        gt_slot_live() && wake_irq_off() && bootstrap_parent() &&
        gt_device.gpu->engine_epoch==gt_device.epoch && !gt_bootstrap_native.reset.object &&
        !gt_bootstrap_native.epoch_calls && !gt_bootstrap_native.post_bound &&
        gt_bootstrap_native.command_writes==1 && gt_bootstrap_native.pci_samples==2 &&
        gt_bootstrap_native.prepared==5 && gt_bootstrap_native.issued==5 &&
        boot_gpu_commands.complete[2] && !independent_reopened;
}
#else
enum { GT_EXTRA_INVENTORY=0 };
#endif

static bool gt_peer_owner(void)
{
#ifdef SRVROS_INTEL_GT_SEED_DMA
    if (gt_device.stage==DEVICE_CLAIMED) return gt_device_prepared();
#endif
    return gt_device_sealed();
}

#include "intel_gt_retirement.inc"

static bool gt_device_claim(void)
{
    struct scanout_interval *r=&boot_gpu_commands.interval;
    if (gt_device.stage || !bootstrap_parent() || !bootstrap_guard() ||
        !boot_driver_slot_held() || !slot_widi.guard.epoch || !bootstrap_tick() ||
        window_result.endpoint.ggtt_bytes!=backing.ggtt_bytes ||
        !scanout_interval_claim_driver_gpu_only(r,&gt_device,result.mmio_base,
            window_result.aperture_base,window_result.aperture_bytes,window_result.endpoint.fence_end,
            backing.ggtt_bytes,(struct scanout_space_range){BOOT_GPU_COMMAND_FIRST,BOOT_RENDER_COUNT}))
        return false;
    gt_device.gpu=gt_bootstrap_native.g;
    gt_device.borrow=&gt_bootstrap_native.borrow;
    gt_device.root=gt_bootstrap_native.root;
    gt_device.guard=slot_widi.guard.epoch;
    gt_device.display=gt_device.gpu->exclusion.epoch;
    gt_device.serial=r->serial;
    gt_device.slot=boot_driver_slot.serial;
    gt_device.epoch=gt_bootstrap_native.epoch;
    gt_device.begin=gt_bootstrap_native.last;
    gt_device.stage=DEVICE_CLAIMED;
    return gt_seed_prepare() && present_progress(35,"Checking firmware routes") &&
        gt_device_firmware() && gt_seed_check(0) && present_progress(36,"Checking render slots") &&
        boot_gpu_commands_sample(2);
}

static bool gt_device_sealed(void)
{
    if (gt_device.stage<DEVICE_SEALED || gt_device.stage>DEVICE_REOPENING ||
        !gt_device_identity() || !slot_queue_owner_live() ||
        gt_device.gpu->engine_epoch!=gt_device.epoch+1 ||
        !boot_gpu_commands.complete[2] || gt_bootstrap_native.command_writes!=
            (gt_device.stage==DEVICE_REOPENING && independent_reopened ? 2u : 1u)) return false;
    uint64_t ports[INTEL_ENGINE_COUNT];
    for (unsigned i=0;i<INTEL_ENGINE_COUNT;++i)
        ports[i]=result.mmio_base+intel_bdw_submission_ports[i];
    return vmm_reserved_guard_readonly_registers_held(&slot_widi.guard,gt_device.root,
        ports,INTEL_ENGINE_COUNT);
}

static bool gt_device_queues(void)
{
    struct slot_queue_sample s;
    if (!gt_device_sealed() || !bootstrap_guard() || !bootstrap_smi_check(BOOT_SMI_ENGINE)) return false;
#ifdef SRVROS_INTEL_GT_EARLY
    /* Order this CPU's stores before the protected BAR0 posting read.
     * The first group starts with RCS RING_TAIL (0x2030). Compare its
     * value with the reset epoch below. This cannot order peer stores. */
    if (wake_pages[3]!=0x2000 || intel_engine_pages[0]!=0x2000 || intel_engine_offsets[0]!=0x30 ||
        !completion_mapping(gt_bootstrap_native.a,3)) return false;
    __asm__ volatile("mfence":::"memory");
#endif
    if (!completion_snapshot_groups(gt_bootstrap_native.a,s.words,s.context)) return false;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    intel_display_test_device_queue(gt_device.queues,s.words,s.context);
#endif
    if (!slot_queue_matches_post(&s) || !gt_device_sealed() || !gt_device_firmware() || !bootstrap_tick()) return false;
    ++gt_device.queues;
    return true;
}

static bool gt_device_peer_alias(bool open)
{
    const uint64_t page=INTEL_DMA_AIR_PEER_UNIT;
    bool owned=gt_peer_owner();
#ifdef SRVROS_INTEL_GT_SEED_DMA
    if (!open && gt_device.stage==DEVICE_CLAIMED && gt_bootstrap_native.reset.complete)
        owned=gt_device_identity() && gt_device.gpu->engine_epoch==gt_device.epoch+1;
#endif
    if (gt_device.mapped==open || gt_device.pinned || !owned || !bootstrap_tick())
        return false;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    if (!intel_display_test_device_alias(page,open)) return false;
#else
    uint64_t pa,root=gt_device.root;
    if (open) {
        unsigned m,p,e;
        if (!dma_resource_at(page) || !dma_table_current() ||
            !x86_cache_page(&gt_bootstrap_native.cache,page,2,&m,&p,&e) || e ||
            vmm_virt_to_phys_in_space(root,GT_MEMORY_VA,&pa) ||
            !vmm_map_page_in_space(root,GT_MEMORY_VA,page,
                VMM_PAGE_WRITABLE|VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE)) return false;
    } else if (!vmm_virt_to_phys_in_space(root,GT_MEMORY_VA,&pa) || pa!=page ||
        !vmm_unmap_page_in_space(root,GT_MEMORY_VA,&pa) || pa!=page ||
        vmm_virt_to_phys_in_space(root,GT_MEMORY_VA,&pa)) return false;
#endif
    gt_device.mapped=open;
    return true;
}

/* The peer controller calls guard, clock, then read for each dword. In
 * the present trial the boot CPU holds the peer mapping and the device
 * reservation continuously with interrupts off. Recheck the live lease,
 * SMI counter and deadline on each access. Audit the entire GPU aperture
 * at admission, before every store and again on leaving the transaction. */
static bool gt_peer_access_guard(const struct intel_peer_dma_control *p)
{
#ifdef SRVROS_INTEL_GT_PRESENT
    if (!p->first && !bootstrap_guard()) return false;
    return bootstrap_parent() && wake_irq_off() && !trial_mapping_fault && context_wp() &&
        vmm_current_address_space()==gt_device.root && joint_fast() &&
        intel_boot_check(INTEL_BOOT_OBSERVER,gt_bootstrap_native.a->fw.gt.a.common.gpu) &&
        bootstrap_smi_check(BOOT_SMI_TRANSLATION) && bootstrap_tick() &&
        gt_bootstrap_native.last<p->deadline;
#else
    (void)p;
    return bootstrap_guard();
#endif
}

static bool gt_device_peer_guard(void *ctx,const struct intel_peer_dma_control *p,bool stopped)
{
    if (ctx!=&gt_device || p!=&gt_device.peer || p->self!=p || stopped ||
        p->state!=INTEL_PEER_DMA_TRANSITION || p->writes>1 ||
        gt_device.stage!=(GT_EXTRA_INVENTORY?DEVICE_CLAIMED:DEVICE_SEALED) || !gt_device.mapped || !gt_device.pinned ||
        !gt_peer_owner() || !gt_peer_access_guard(p) || !bootstrap_tick() ||
        !vmm_reserved_guard_writer_held(&slot_widi.guard,gt_device.root,
            INTEL_DMA_AIR_PEER_UNIT,GT_MEMORY_VA,&gt_device)) return false;
    ++gt_device.checks;
    return true;
}

static uint64_t gt_device_now(void *ctx)
{
    return ctx==&gt_device && bootstrap_tick() ? gt_bootstrap_native.last : 0;
}

static bool gt_device_peer_read(void *ctx,uint32_t off,uint32_t *out)
{
    switch (off) {
    case 0: case 8: case 12: case 16: case 20: case 28: case 32: case 36:
    case 44: case 52: case 0x64: case 0xb8: case 0xbc: case 0x10c: break;
    default:return false;
    }
    if (!out || !gt_device_peer_guard(ctx,&gt_device.peer,false)) return false;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    return intel_display_test_device_read(off,out);
#else
    __asm__ volatile("mfence":::"memory");
    *out=*(volatile const uint32_t *)(GT_MEMORY_VA+off);
    __asm__ volatile("mfence":::"memory");
    return true;
#endif
}

static bool gt_device_peer_write(void *ctx,uint32_t off,uint32_t value)
{
    if (ctx!=&gt_device || off!=0x10c || value!=INTEL_VTD_DRAIN_REQUEST ||
        gt_device.peer.writes!=1 || gt_device.peer.stage!=INTEL_PEER_DMA_DRAIN ||
        !(GT_EXTRA_INVENTORY ? gt_device_firmware() : gt_device_queues()) ||
#ifdef SRVROS_INTEL_GT_PRESENT
        !bootstrap_guard() ||
#endif
        !gt_device_peer_guard(ctx,&gt_device.peer,false) ||
        !bootstrap_smi_check(BOOT_SMI_TRANSLATION) || !bootstrap_tick() ||
        gt_bootstrap_native.last>=gt_device.peer.deadline) return false;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    return intel_display_test_device_write(off,value);
#else
    __asm__ volatile("mfence":::"memory");
    *(volatile uint32_t *)(GT_MEMORY_VA+off)=value;
    __asm__ volatile("mfence":::"memory");
    return true;
#endif
}

#ifdef SRVROS_INTEL_GT_SEED_DMA
#include "intel_gt_seed_dma.inc"
#endif

/* Only the seed trial switches the root. Neither path proves BAR retirement.
 * Serialize the two DRHDs through the same uncached virtual page. */
static bool gt_peer_begin(void)
{
    const struct intel_peer_dma_control_io io={&gt_device,gt_device_peer_guard,
        gt_device_peer_read,gt_device_peer_write,gt_device_now};
    if (!gt_inventory_sample(0) || !present_progress(52,"Mapping peer controller") ||
        !gt_device_peer_alias(true) ||
        !vmm_reserved_guard_pin_writer(&slot_widi.guard,gt_device.root,
            INTEL_DMA_AIR_PEER_UNIT,GT_MEMORY_VA,&gt_device)) return false;
    gt_device.pinned=true;
    if (!present_progress(53,"Draining peer DMA") ||
        gt_bootstrap_native.last>UINT64_MAX-BDW_BOOT_PHASE_US ||
        !intel_peer_dma_drain_disabled(&gt_device.peer,io,gt_bootstrap_native.last+BDW_BOOT_PHASE_US) ||
        gt_device.peer.state!=INTEL_PEER_DMA_MEMORY_DRAINED || gt_device.peer.writes!=1 ||
#ifdef SRVROS_INTEL_GT_SEED_DMA
        gt_device.peer.first<gt_device.begin || !seed_dma_start() || !gt_device_firmware()) return false;
#ifdef SRVROS_INTEL_GT_EARLY
    if (!present_progress(58,"Checking PCIe devices") || !downstream_transition(false)) return false;
#endif
    /* Preserve the unique peer register alias through both reset pulses.
     * The active controller cannot issue a store from this phase. */
    return true;
#else
        gt_device.peer.first<gt_bootstrap_native.post.end_us || !gt_device_queues() ||
        !vmm_reserved_guard_unpin_writer(&slot_widi.guard,gt_device.root,
            INTEL_DMA_AIR_PEER_UNIT,GT_MEMORY_VA,&gt_device)) return false;
    gt_device.pinned=false;
    return gt_device_peer_alias(false);
#endif
}

static bool gt_device_drain(void)
{
    if (gt_device.stage!=DEVICE_CLAIMED || !gt_device_identity() ||
        !gt_bootstrap_native.post_bound || gt_bootstrap_native.command_writes!=1 ||
        gt_bootstrap_native.pci_samples!=2 || !slot_submission_hold()) return false;
    gt_device.stage=DEVICE_SEALED;
    if (!gt_device_queues()) return false;
#ifdef SRVROS_INTEL_GT_SEED_DMA
    if (!gt_inventory_sample(1) || !gt_device_queues() ||
        !seed_dma_checkpoint(DEVICE_SEALED) || !gt_device_queues()) return false;
#else
    if (!gt_peer_begin()) return false;
#endif
    gt_device.stage=DEVICE_PEER_DRAINED;
    return gt_device_sealed();
}

static bool gt_device_memory_held(void)
{
    return gt_device.stage==DEVICE_PEER_DRAINED && gt_device.memory_pinned &&
#ifdef SRVROS_INTEL_GT_SEED_DMA
        seed_dma.control.state==INTEL_PEER_DMA_ACTIVE && seed_dma.control.writes==8 &&
        seed_dma.control.drained_root==seed_dma.physical && seed_dma_owned() &&
#endif
        !gt_device.memory_returned && !gt_device.mapped && !gt_device.pinned &&
        gt_device_sealed() && gt_device.peer.state==INTEL_PEER_DMA_MEMORY_DRAINED &&
        gt_device.peer.self==&gt_device.peer && gt_device.peer.writes==1 &&
        vmm_reserved_guard_writer_held(&slot_widi.guard,gt_device.root,
            memory_physical(0),GT_MEMORY_VA,&gt_device) &&
        vmm_reserved_guard_writer_held(&slot_widi.guard,gt_device.root,
            memory_physical(1),GT_MEMORY_VA+4096,&gt_device);
}

static bool gt_device_memory_pin(bool open)
{
    if (gt_device.stage!=DEVICE_PEER_DRAINED || gt_device.memory_pinned==open ||
        gt_device.memory_returned || gt_device.mapped || gt_device.pinned ||
        !gt_device_sealed() || !gt_memory.d.mapped[0] || !gt_memory.d.mapped[1]) return false;
    if (open) {
        if (!vmm_reserved_guard_pin_writer_pair(&slot_widi.guard,gt_device.root,
            memory_physical(0),GT_MEMORY_VA,memory_physical(1),GT_MEMORY_VA+4096,&gt_device))
            return false;
        gt_device.memory_pinned=true;
        return gt_device_memory_held();
    }
    if (!gt_device_memory_held() || !memory_records() ||
        !vmm_reserved_guard_unpin_writer(&slot_widi.guard,gt_device.root,
            memory_physical(0),GT_MEMORY_VA,&gt_device)) return false;
    gt_device.memory_pinned=false;
    gt_device.memory_returned=true;
    return true;
}

static bool gt_device_memory_done(void)
{
    if (gt_device.stage!=DEVICE_PEER_DRAINED || gt_device.mapped || gt_device.pinned ||
        !gt_device.memory_returned || gt_device.memory_pinned || gt_device.peer.last>gt_memory.vtd.p.begin || !bootstrap_memory_returned() ||
        !memory_progress(9,"Checking engine queues") || !gt_device_queues() ||
        !memory_progress(10,"Checking PCI peers") || !gt_inventory_sample(1+GT_EXTRA_INVENTORY)) return false;
#ifdef SRVROS_INTEL_GT_SEED_DMA
    if (!memory_progress(11,"Checking peer DMA") || !seed_dma_checkpoint(DEVICE_PEER_DRAINED)) return false;
#endif
    gt_device.stage=DEVICE_MEMORY_DONE;
    return true;
}

static bool gt_device_reopen(void)
{
    if (gt_device.stage!=DEVICE_MEMORY_DONE || gt_device.queues!=4 ||
        !boot_gpu_commands.complete[0] || !bootstrap_memory_returned() || !gt_seed_check(1) ||
        !gt_device_queues()) return false;
    gt_device.stage=DEVICE_REOPENING;
    return true;
}

static bool gt_device_return(void)
{
#ifdef SRVROS_AIR71_SCANOUT
    if (!native_return_note(8,"Checking device inventory")) return false;
#endif
    if (gt_device.stage!=DEVICE_REOPENING || !boot_gpu_commands.matched ||
        slot_queue_matches!=2 || gt_device.queues!=5 || !gt_device_queues() ||
        !gt_inventory_sample(2+GT_EXTRA_INVENTORY) || gt_retirement.firmware!=9+2*GT_EXTRA_INVENTORY || !gt_seed_check(2) ||
#ifdef SRVROS_INTEL_GT_SEED_DMA
#ifdef SRVROS_AIR71_SCANOUT
        !native_return_note(9,"DMA 0 00000us") ||
#endif
        !seed_dma_checkpoint(DEVICE_REOPENING) ||
#endif
        !gt_seed_release()) return false;
    gt_device.end=gt_bootstrap_native.last;
    scanout_interval_release(&boot_gpu_commands.interval);
    gt_device.stage=DEVICE_RETURNED;
    return gt_device_identity();
}

static void gt_device_report(void)
{
#ifdef SRVROS_INTEL_GT_SEED_DMA
#ifdef SRVROS_INTEL_GT_EARLY
    console_printf("intel-gt-fresh: pages=32 planned=%u checks=%u scrubbed=%u ggtt_stores=0 submitted=0\n",
        (uint64_t)fresh.planned,(uint64_t)fresh.checks,(uint64_t)fresh.scrubbed);
    console_printf("intel-gt-downstream: writes=%u verified=%u sweeps=%u held=%x restored=%u bar_retired=0\n",
        (uint64_t)downstream.writes,(uint64_t)downstream.verified,(uint64_t)downstream.sweeps,
        (uint64_t)downstream.held,(uint64_t)downstream.returned);
#endif
    console_printf("intel-gt-seed-reset: v=1 peer_checks=%u vc_m_checks=%u before=%u after=%u bar_retired=0 firmware_excluded=0\n",
        (uint64_t)seed_dma.reset_checks,(uint64_t)gt_retirement.me_checks,seed_dma.before,seed_dma.after);
    console_printf("intel-gt-seed-dma: v=1 pages=%u checks=%u writes=%u state=%u released=%u bar_retired=0 l3_writeback=0 submitted=0\n",
        (uint64_t)seed_dma.used,(uint64_t)seed_dma.checks,(uint64_t)seed_dma.control.writes,
        (uint64_t)seed_dma.control.state,(uint64_t)seed_dma.released);
#endif
    console_printf("intel-gt-seed: v=1 first=%u serial=%u descriptor=%x checks=%u returned=%u installed=0 submitted=0 authority=none\n",
        (uint64_t)BDW_SEED_FIRST,gt_seed.serial,gt_seed.descriptor,(uint64_t)gt_seed.checks,(uint64_t)gt_seed.released);
    console_printf("intel-gt-retirement: v=1 firmware_checks=%u smi_status=%x inventories=%u masters=%x render_mapped=%u render_samples=%u firmware_excluded=0 bar_retired=0 l3_writeback=0 authority=none\n",
        (uint64_t)gt_retirement.firmware,(uint64_t)gt_retirement.status,(uint64_t)gt_retirement.inventories,
        (uint64_t)gt_retirement.masters,(uint64_t)gt_page.render_mapped,(uint64_t)(boot_gpu_commands.complete[0]+boot_gpu_commands.complete[1]+boot_gpu_commands.complete[2]));
#ifdef SRVROS_INTEL_GT_SCANOUT
    console_printf("intel-gt-device: v=1 stage=%u root=%x epoch=%u serial=%u queues=%u checks=%u peer_writes=%u peer_end=%u graphics_begin=%u begin=%u end=%u render_stores=0 submitted=0\n",
#else
    console_printf("intel-gt-device: v=1 stage=%u root=%x epoch=%u serial=%u queues=%u checks=%u peer_writes=%u peer_end=%u graphics_begin=%u begin=%u end=%u ggtt_stores=0 submitted=0 authority=none\n",
#endif
        (uint64_t)gt_device.stage,gt_device.root,gt_device.epoch,gt_device.serial,
        (uint64_t)gt_device.queues,(uint64_t)gt_device.checks,(uint64_t)gt_device.peer.writes,
        gt_device.peer.last,gt_memory.vtd.p.begin,gt_device.begin,gt_device.end);
}
