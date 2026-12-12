/* Only in the separate Air dual-drain image. The original source holds
 * requester command 3 and five reset-ready controls. These controls do
 * not acknowledge on-chip writeback. Neither DRHD drains peer BARs. */
#include <srvros/intel_peer_dma_control.h>
#include <srvros/scanout_space.h>
static struct {
    struct intel_peer_dma_control peer;
    uint64_t gate, begin, end;
    unsigned checks;
    bool mapped, retired, released;
} dual;

static bool dual_held(void)
{
    return scanout_boot_gate_held(&dual,dual.gate) && vtd_parent() &&
        vtd_now(&vtd_native) && vtd_parent_identity();
}

static bool dual_engines(void)
{
    struct intel_source_engines *r = &source_engines_native.result;
    if (!dual_held() || r->acks != 5 || r->counts[1] != 6) return false;
    for (unsigned e=0; e<6; ++e) {
        uint32_t value;
        if (!source_engines_load(&nonzero_native,e,&value) ||
            value != r->words[1][e] || (e<5 ? (value & 0xffff) != 3 : value != 0))
            return false;
    }
    if (!dual_held()) return false;
    ++dual.checks;
    return true;
}

static bool dual_resource(void)
{
    struct x86_cache_snapshot cache;
    unsigned mtrr, pat, effective;
    if (!dma_resource_at(INTEL_DMA_AIR_PEER_UNIT) || !dma_table_current()) return false;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    if (!intel_display_test_vtd_cache(&cache)) return false;
#else
    if (!intel_cache_probe_context(&cache)) return false;
#endif
    return x86_cache_equal(&cache,&source_audit_native.cache_context[1]) &&
        x86_cache_page(&cache,INTEL_DMA_AIR_PEER_UNIT,2,&mtrr,&pat,&effective) && !effective;
}

static bool dual_alias(void)
{
    struct vmm_alias_observation a;
    uint64_t pa;
    if (!dual.mapped || dual.retired || vtd_native.mapped ||
        !vmm_virt_to_phys_in_space(vtd_native.root,VTD_NATIVE_VA,&pa) ||
        pa != INTEL_DMA_AIR_PEER_UNIT) return false;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    if (!intel_display_test_vtd_alias(vtd_native.root,VTD_NATIVE_VA,pa,&a)) return false;
#else
    if (!vmm_diagnostic_kernel_alias(vtd_native.root,VTD_NATIVE_VA,pa,1,
        source_audit_native.cache_context[1].cpu.physical_bits,&a,NULL)) return false;
#endif
    return a.pages==1 && a.leaves==1 && a.pat_index==2 && a.writable==1 &&
        !a.user && a.no_execute==1 && a.leaf_sizes==1;
}

static bool dual_guard(void *ctx,const struct intel_peer_dma_control *o,bool stopped)
{
    return ctx==&dual && o==&dual.peer && o->self==o && !stopped &&
        o->state==INTEL_PEER_DMA_TRANSITION && o->writes<=1 &&
        dual_alias() && dual_held();
}

static uint64_t dual_now(void *ctx)
{
    return ctx==&dual ? vtd_now(&vtd_native) : 0;
}

static bool dual_read(void *ctx,uint32_t off,uint32_t *value)
{
    switch (off) {
    case 0: case 8: case 12: case 16: case 20: case 28: case 32: case 36:
    case 44: case 52: case 0x64: case 0xb8: case 0xbc: case 0x10c: break;
    default: return false;
    }
    if (!value || !dual_guard(ctx,&dual.peer,false)) return false;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    return intel_display_test_dual_read(off,value);
#else
    __asm__ volatile("mfence":::"memory");
    *value=*(volatile const uint32_t *)(VTD_NATIVE_VA+off);
    __asm__ volatile("mfence":::"memory");
    return true;
#endif
}

static bool dual_write(void *ctx,uint32_t off,uint32_t value)
{
    if (off!=0x10c || value!=INTEL_VTD_DRAIN_REQUEST || dual.peer.writes!=1 ||
        dual.peer.stage!=INTEL_PEER_DMA_DRAIN || !dual_engines() ||
        !dual_resource() || !dual_guard(ctx,&dual.peer,false)) return false;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    return intel_display_test_dual_write(off,value);
#else
    __asm__ volatile("mfence":::"memory");
    *(volatile uint32_t *)(VTD_NATIVE_VA+off)=value;
    __asm__ volatile("mfence":::"memory");
    return true;
#endif
}

/* Retire the peer alias before mapping the graphics unit at the same VA.
 * Any uncertain return goes to vtd_fail, retaining the original graph. */
static bool dual_peer_run(void)
{
    uint64_t pa, root=vtd_native.root, origin=source_engines_native.result.origin;
    if (dual.begin || origin>UINT64_MAX-INTEL_DIAGNOSTIC_PREPARE_US ||
        !dual_resource() || !dual_engines() ||
        vmm_virt_to_phys_in_space(root,VTD_NATIVE_VA,&pa)) return false;
    dual.begin=vtd_now(&vtd_native);
    if (!dual.begin || !dual_held()) return false;
    bool installed=vmm_map_page_in_space(root,VTD_NATIVE_VA,INTEL_DMA_AIR_PEER_UNIT,
        VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_WRITABLE);
    dual.mapped=vmm_virt_to_phys_in_space(root,VTD_NATIVE_VA,&pa);
    const struct intel_peer_dma_control_io io={&dual,dual_guard,dual_read,dual_write,dual_now};
    if (!installed || !dual_alias() ||
        !intel_peer_dma_drain_disabled(&dual.peer,io,origin+INTEL_DIAGNOSTIC_PREPARE_US) ||
        dual.peer.state!=INTEL_PEER_DMA_MEMORY_DRAINED || dual.peer.first<dual.begin ||
        !dual_engines() || !dual_resource() || !dual_alias() || !dual_held() ||
        !vmm_unmap_page_in_space(root,VTD_NATIVE_VA,&pa) || pa!=INTEL_DMA_AIR_PEER_UNIT ||
        vmm_virt_to_phys_in_space(root,VTD_NATIVE_VA,&pa)) return false;
    dual.mapped=false;
    dual.retired=true;
    dual.end=vtd_now(&vtd_native);
    return dual.end>=dual.peer.last && dual.end>dual.begin && dual_held();
}

/* Called at both PCI stores. On return the engines have been released,
 * so validate the completed record without touching their registers. */
static bool dual_pci_ready(bool restoring)
{
    const struct intel_peer_dma_control *o=&dual.peer;
    if (!scanout_boot_gate_held(&dual,dual.gate) || dual.released || dual.mapped) return false;
    if (!restoring) return !dual.begin && !dual.retired && !o->self && !o->writes;
    return dual.retired && dual.checks==5 && o->self==o && o->io.ctx==&dual &&
        o->io.guard==dual_guard && o->io.read==dual_read && o->io.write==dual_write &&
        o->io.now==dual_now && o->writes==1 && o->stage==INTEL_PEER_DMA_DRAIN &&
        o->state==INTEL_PEER_DMA_MEMORY_DRAINED &&
        o->deadline==source_engines_native.result.origin+INTEL_DIAGNOSTIC_PREPARE_US &&
        dual.begin && source_audit_native.end<=dual.begin && dual.begin<=o->first &&
        o->first<o->last && o->last<=dual.end && dual.end<=vtd_native.begin &&
        dual.end<=o->deadline;
}
