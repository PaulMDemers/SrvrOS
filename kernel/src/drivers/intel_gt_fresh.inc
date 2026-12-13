/* Private CPU backing for the high RCS reservation. No global PTE writer
 * or engine port is provided here. A peer root cannot fence SMM or BARs. */
#include <srvros/intel_bdw_ggtt.h>
_Static_assert(AIR_RENDER_FRAMES==BDW_RENDER_PAGES && AIR_HANDOFF_FRAMES==51,
    "EFI and the peer exclusion must cover the complete RCS image");
static struct {
    struct bdw_render_config config;
    uint64_t serial, epoch, descriptor;
    struct intel_bdw_ggtt_page entries[24];
    unsigned checks, planned;
    bool scrubbed;
} fresh;

static bool fresh_hold(uint64_t pa,volatile uint64_t *ram)
{
    const struct intel_peer_dma_control *c=&seed_dma.control;
    if (!ram || ((uintptr_t)ram&4095) || !seed_dma_owned() || !gt_device_identity() ||
        !boot_gpu_commands.complete[2] || downstream.held!=AIR_DOWNSTREAM ||
        gt_device.gpu->engine_epoch!=gt_device.epoch+1 ||
        c->state!=INTEL_PEER_DMA_ACTIVE || c->root!=seed_dma.physical ||
        c->drained_root!=c->root || c->drained_irta!=seed_dma.irta ||
        pa!=seed_dma.ram+AIR_BOOT_FRAMES*4096 || ram!=pmm_phys_to_virt(pa) ||
        !seed_dma_snapshot(c->root,true)) return false;
#ifndef SRVROS_INTEL_DISPLAY_HOST_TEST
    struct vmm_alias_observation a;
    const struct vmm_alias_span span={(uintptr_t)ram,pa,BDW_RENDER_PAGES};
    unsigned m,p,e,checks;
    if (!vmm_diagnostic_kernel_alias(gt_device.root,(uintptr_t)ram,pa,BDW_RENDER_PAGES,39,&a,NULL) ||
        !a.writable || a.user || a.pages!=BDW_RENDER_PAGES ||
        !x86_cache_range(&gt_bootstrap_native.cache,pa,BDW_RENDER_PAGES,a.pat_index,
            &m,&p,&e,&checks) || m!=6 || p!=6 || e!=6 ||
        !vmm_diagnostic_unique_reserved_alias(gt_device.root,&span,39,slot_widi.ram.ranges,
            slot_widi.ram.count)) return false;
#endif
    return bootstrap_smi_check(BOOT_SMI_TRANSLATION) && bootstrap_tick();
}

static void fresh_sync(volatile uint64_t *ram,unsigned phase)
{
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    intel_display_test_fresh(phase,ram);
#else
    (void)phase;
    __asm__ volatile("mfence":::"memory");
    for (unsigned i=0;i<BDW_RENDER_BYTES/8;i+=8)
        __asm__ volatile("clflush (%0)"::"r"(ram+i):"memory");
    __asm__ volatile("mfence":::"memory");
#endif
}

static uint64_t fresh_initial(unsigned i)
{
    return i%512 ? 0 : AIR_BOOT_MARKER^air_boot.ram^(AIR_BOOT_FRAMES+i/512);
}

static bool fresh_pristine(const volatile uint64_t *ram)
{
    for (unsigned i=0;i<BDW_RENDER_BYTES/8;i++)
        if (ram[i]!=fresh_initial(i)) return false;
    return true;
}

/* Preserve both leaf pages at 2..3, the leaf and directories at 26..30
 * and the result at 31 in the private address space only. */
static bool fresh_plan(unsigned phase)
{
    const struct scanout_transfer_manifest m={
        .mmio=result.mmio_base,.aperture=window_result.aperture_base,
        .aperture_bytes=window_result.aperture_bytes,.fence_end=window_result.endpoint.fence_end,
        .first=fresh.config.first,.pages=BDW_RENDER_PAGES,.original=boot_gpu_commands.pte[phase]};
    if (!boot_gpu_commands.complete[phase] || backing.ggtt_bytes!=0x800000 ||
        fresh.planned!=(fresh.checks?24u:0u)) return false;
    unsigned count=0;
    for (unsigned i=0;i<m.pages;i++) {
        if (m.original[i]!=0x8c001001ull || m.original[i]!=boot_gpu_commands.pte[2][i]) return false;
        if (i==2 || i==3 || i>=26) continue;
        struct intel_bdw_ggtt_page page;
        if (count>=24 || !intel_bdw_ggtt_plan_gpu_entry(&m,backing.ggtt_bytes/8,m.first+i,
                fresh.config.physical+i*4096,&page)) return false;
        struct intel_bdw_ggtt_page *saved=&fresh.entries[count++];
        if (!fresh.checks) *saved=page;
        if (saved->index!=page.index || saved->original!=page.original ||
            saved->replacement!=page.replacement || saved->physical!=page.physical ||
            saved->gpu_address!=page.gpu_address || saved->mmio_offset!=page.mmio_offset) return false;
    }
    fresh.planned=count;
    return count==24;
}

static bool fresh_checkpoint(unsigned stage)
{
    const uint64_t pa=seed_dma.ram+AIR_BOOT_FRAMES*4096;
    volatile uint64_t *ram=pmm_phys_to_virt(pa);
    const uint64_t marker=bdw_seed_marker(gt_device.epoch+1,gt_device.serial);
    static const unsigned stages[]={DEVICE_SEALED,DEVICE_PEER_DRAINED,DEVICE_MEMORY_DONE,DEVICE_REOPENING};
    if (fresh.scrubbed || fresh.checks>=4 || stage!=stages[fresh.checks] ||
        (stage>=DEVICE_MEMORY_DONE && !boot_gpu_commands.complete[0]) ||
        !fresh_hold(pa,ram)) return false;
    if (!fresh.checks) {
        fresh_sync(ram,0);
        if (!fresh_pristine(ram)) return false;
        fresh.serial=gt_device.serial;
        fresh.epoch=gt_device.epoch;
        fresh.config=(struct bdw_render_config){.physical=pa,.marker=marker,
            .first=BDW_RENDER_FIRST,.context_id=3};
        if (!intel_bdw_render_build(&fresh.config,ram,&fresh.descriptor)) return false;
    }
    fresh_sync(ram,1+fresh.checks);
    if (fresh.serial!=gt_device.serial || fresh.epoch!=gt_device.epoch ||
        fresh.config.physical!=pa || fresh.config.marker!=marker ||
        fresh.config.context_id!=3 || fresh.config.first!=BDW_RENDER_FIRST ||
        !intel_bdw_render_verify(&fresh.config,ram,fresh.descriptor)) return false;
    if (!fresh_plan(stage==DEVICE_REOPENING?1:stage==DEVICE_MEMORY_DONE?0:2)) return false;
    if (stage==DEVICE_REOPENING) {
        if (!boot_gpu_commands.matched || !fresh_hold(pa,ram)) return false;
        for (unsigned i=0;i<BDW_RENDER_BYTES/8;i++) ram[i]=fresh_initial(i);
        fresh_sync(ram,5);
        if (!fresh_pristine(ram)) return false;
        fresh.scrubbed=true;
    }
    if (!fresh_hold(pa,ram)) return false;
    ++fresh.checks;
    return true;
}
