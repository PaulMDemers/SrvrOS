/* Bridge legacy host page-table doubles to checked CPU0 cleanup. */
enum vmm_retirement vmm_try_unmap_user_page(uint64_t root,uint64_t page,uint64_t expected) {
    uint64_t physical=0;
    if (!vmm_virt_to_phys_in_space(root,page,&physical) || physical!=expected)
        return VMM_RETIRE_MISMATCH;
    if (!vmm_unmap_page_in_space(root,page,&physical)) return VMM_RETIRE_BUSY;
    assert(physical==expected);
    return VMM_RETIRED;
}
enum vmm_retirement vmm_try_destroy_address_space(uint64_t root) {
#ifdef TEST_RETIRE_BUSY
    if (TEST_RETIRE_BUSY) return VMM_RETIRE_BUSY;
#endif
    vmm_destroy_address_space(root);
    return VMM_RETIRED;
}
