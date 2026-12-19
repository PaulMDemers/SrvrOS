/* The boot views precede HDA startup. The Pro desktop observer runs
 * concurrently with HDA, which occupies the first four pages at CAPTURE_VA.
 * Use a separate window and still refuse any already mapped destination. */
static uint64_t capture_page_va(const struct adapter *a,unsigned i) {
#ifdef SRVROS_PRO121_UPLOAD
    if(a->desktop_upload)return CAPTURE_VA+0x10000ull+4096*i;
#else
    (void)a;
#endif
    return CAPTURE_VA+4096*i;
}
static bool map_page(void *opaque,unsigned i,uint64_t physical) {
    struct adapter *a=opaque;uint64_t old;
    if(!intel_boot_check(INTEL_BOOT_OBSERVER,a->gpu) || i>=INTEL_CAPTURE_PAGES || a->owned[i] || vmm_current_address_space()!=a->cr3 ||
       vmm_virt_to_phys_in_space(a->cr3,capture_page_va(a,i),&old)) return false;
    if(!vmm_map_page_in_space(a->cr3,capture_page_va(a,i),physical,
                             VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE)) return false;
    a->physical[i]=physical;a->owned[i]=true;return true;
}
static bool unmap_page(void *opaque,unsigned i) {
    struct adapter *a=opaque;uint64_t physical;
    if(i>=INTEL_CAPTURE_PAGES || !a->owned[i] ||
       !vmm_virt_to_phys_in_space(a->cr3,capture_page_va(a,i),&physical) || physical!=a->physical[i]) return false;
    if(!vmm_unmap_page_in_space(a->cr3,capture_page_va(a,i),&physical) || physical!=a->physical[i]) return false;
    a->owned[i]=false;return true;
}
