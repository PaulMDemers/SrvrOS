/* Private to the single-page boot image. Keep the original BAR2 leaf
 * immutable across reset. Sample only with the original PCI command 7. */
#include <srvros/intel_bdw_boot_window.h>
#include <srvros/intel_ggtt_invalidate.h>
#define GT_PAGE_VA (GT_RANGE_VA + 24*4096ull)
/* The render window and its DRAM page are two paths to the same PTEs.
 * Keep a single read-only UC leaf for the former and deny the latter. */
#define GT_RENDER_VA (GT_PAGE_VA + 3*4096ull)
#define GT_RENDER_BAR 0xc0880000ull
#define GT_RENDER_TABLE 0x8b880000ull
static const uint64_t gt_page_pa[] = {0xb4001000,0xc0820000,0xc0101000};
static struct {
    struct bdw_boot_bind bind;
    struct bdw_boot_window window;
    uint64_t epoch, root, guard_epoch, words[2];
    unsigned mapped, retired, samples, checks;
    bool pinned, paired, returned, render_mapped;
} gt_page;

static bool gt_page_alias(unsigned i, bool open)
{
#ifdef SRVROS_INTEL_GT_SCANOUT
    /* Scanout only observes the original BAR2 witness. */
    if (i) return false;
#endif
    if (i>=3 || !wake_irq_off() || !context_wp() || !bootstrap_tick() ||
        vmm_current_address_space()!=gt_page.root || gt_page.root!=gt_bootstrap_native.root ||
        !!(gt_page.mapped & (1u<<i)) == open || (gt_page.retired & (1u<<i))) return false;
    uint64_t va=GT_PAGE_VA+i*4096, pa=gt_page_pa[i];
    unsigned mtrr,pat,effective;
    if (!x86_cache_page(&gt_bootstrap_native.cache,pa,2,&mtrr,&pat,&effective) || effective) return false;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    if (!intel_display_test_page_alias(i,va,pa,open)) return false;
#else
    uint64_t actual;
    if (open) {
        if (!(i ? backing_range_reserved(pa,4096) : backing_device_memory(pa,4096,true)) ||
            vmm_virt_to_phys_in_space(gt_page.root,va,&actual) ||
            !vmm_map_page_in_space(gt_page.root,va,pa,VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|
                (i ? VMM_PAGE_WRITABLE : 0))) return false;
        struct vmm_alias_observation a;
        if (!vmm_diagnostic_kernel_alias(gt_page.root,va,pa,1,gt_bootstrap_native.cache.cpu.physical_bits,&a,NULL) ||
            a.pages!=1 || a.leaves!=1 || a.user || a.no_execute!=1 || a.writable!=(i!=0) ||
            a.leaf_sizes!=1 || a.pat_index!=2) return false;
    } else if (!vmm_virt_to_phys_in_space(gt_page.root,va,&actual) || actual!=pa ||
        !vmm_unmap_page_in_space(gt_page.root,va,&actual) || actual!=pa ||
        vmm_virt_to_phys_in_space(gt_page.root,va,&actual)) return false;
#endif
    gt_page.mapped ^= 1u<<i;
    if (!open) gt_page.retired |= 1u<<i;
    return true;
}

static bool gt_render_alias(bool open)
{
    uint64_t root=gt_page.root;
    unsigned m,p,e;
    if (open==gt_page.render_mapped || !wake_irq_off() || !context_wp() ||
        !bootstrap_tick() || root!=vmm_current_address_space() ||
        root!=gt_bootstrap_native.root || !pmm_frame_has_tag(GT_RENDER_TABLE,PMM_FRAME_RESERVED) ||
        !x86_cache_page(&gt_bootstrap_native.cache,GT_RENDER_BAR,2,&m,&p,&e) || e) return false;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    if (!intel_display_test_render_alias(open)) return false;
#else
    uint64_t pa;
    if (open) {
        if (!backing_range_reserved(GT_RENDER_BAR,4096) ||
            vmm_virt_to_phys_in_space(root,GT_RENDER_VA,&pa) ||
            !vmm_map_page_in_space(root,GT_RENDER_VA,GT_RENDER_BAR,
                VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE)) return false;
    } else if (!slot_widi.closed || !vmm_virt_to_phys_in_space(root,GT_RENDER_VA,&pa) ||
        pa!=GT_RENDER_BAR || !vmm_unmap_page_in_space(root,GT_RENDER_VA,&pa) ||
        pa!=GT_RENDER_BAR || vmm_virt_to_phys_in_space(root,GT_RENDER_VA,&pa)) return false;
#endif
    gt_page.render_mapped=open;
    return true;
}

static bool gt_render_held(void)
{
    return gt_page.render_mapped && gt_page.pinned && gt_page.guard_epoch==slot_widi.guard.epoch &&
        gt_page.root==gt_bootstrap_native.root && pmm_frame_has_tag(GT_RENDER_TABLE,PMM_FRAME_RESERVED) &&
        vmm_reserved_guard_excludes_io_page(&slot_widi.guard,gt_page.root,GT_RENDER_TABLE) &&
        vmm_reserved_guard_readonly_alias_held(&slot_widi.guard,gt_page.root,GT_RENDER_BAR,GT_RENDER_VA);
}

static bool gt_page_view_held(void)
{
    return gt_render_held() && (gt_page.mapped&1) && gt_page.guard_epoch==slot_widi.guard.epoch &&
        slot_widi.driver_aperture==gt_page_pa[0] && slot_widi.driver_table==0x8b820000 &&
        gt_page.root==gt_bootstrap_native.root &&
        vmm_reserved_guard_readonly_alias_held(&slot_widi.guard,gt_page.root,gt_page_pa[0],GT_PAGE_VA);
}

static bool gt_page_view_open(void)
{
    if (gt_page.root || result.mmio_base!=0xc0000000 || slot_widi.driver_aperture!=gt_page_pa[0] ||
        slot_widi.driver_table!=0x8b820000 || !slot_widi.guard.epoch) return false;
    gt_page.root=gt_bootstrap_native.root;
    gt_page.guard_epoch=slot_widi.guard.epoch;
    const struct vmm_alias_span leaves[]={{GT_PAGE_VA,gt_page_pa[0],1},{GT_RENDER_VA,GT_RENDER_BAR,1}};
    if (backing.ggtt_bytes!=0x800000 || slot_widi.driver_table+0x60000!=GT_RENDER_TABLE ||
        !gt_page_alias(0,true) || !gt_render_alias(true) ||
        !vmm_reserved_guard_exclude_io_range(&slot_widi.guard,gt_page.root,GT_RENDER_TABLE,1) ||
        !vmm_reserved_guard_hold_readonly_registers(&slot_widi.guard,gt_page.root,leaves,2)) return false;
    gt_page.pinned=true;
    return gt_page_view_held();
}

static bool gt_page_witness(unsigned phase)
{
    if (phase>1 || gt_page.samples!=phase || !boot_driver_slot_held() ||
        gt_bootstrap_native.command_writes!=2*phase || !gt_page_view_held() ||
        !bootstrap_guard() || !bootstrap_tick() || (phase && !gt_page.returned)) return false;
    uint64_t words[2];
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    if (!intel_display_test_page_witness(phase,words)) return false;
#else
    const volatile uint64_t *view=(const volatile uint64_t *)GT_PAGE_VA;
    __asm__ volatile("mfence":::"memory");
    words[0]=view[0];
    words[1]=view[511];
    __asm__ volatile("mfence":::"memory");
#endif
    if (!gt_page_view_held() || !bootstrap_guard() || !bootstrap_tick() ||
        (words[0]==UINT64_MAX && words[1]==UINT64_MAX)) return false;
    for (unsigned i=0;i<2;++i) {
        if (phase && words[i]!=gt_page.words[i]) return false;
        gt_page.words[i]=words[i];
    }
    ++gt_page.samples;
    return true;
}

#ifdef SRVROS_INTEL_GT_SCANOUT
#define GT_PAGE_WRITER_MASK 0u
#else
#define GT_PAGE_WRITER_MASK 6u
#endif

static bool gt_page_view_close(void)
{
    if (!slot_widi.closed || gt_page.samples!=2 || !gt_page.returned ||
        gt_page.mapped!=1 || gt_page.retired!=GT_PAGE_WRITER_MASK || !gt_render_alias(false) || !gt_page_alias(0,false)) return false;
    gt_page.pinned=false;
    return !gt_page.mapped && gt_page.retired==(GT_PAGE_WRITER_MASK|1u);
}
