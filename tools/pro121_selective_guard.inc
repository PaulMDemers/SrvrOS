/* Additional policy inside the real host VMM mutation gate. One CPU and
 * preallocated hierarchy only. Synthetic RAM extent is disjoint from the
 * table frames, graphics BARs, stolen memory and every protected span. */
enum { RAM_FIRST=0x40000000, RAM_END=0x50000000, OTHER_VA=0x5000 };
static bool ordinary_page(uint64_t pa) {
    return !(pa&4095) && pa>=RAM_FIRST && pa<RAM_END &&
        !(pa>=root && pa-root<sizeof(tables));
}
/* Separate 2 MiB regions under one directory. Pin the complete path,
 * not just the low nine bits used to index a leaf table. */
static const uint64_t regions[INSPECTION_LEAVES]={0,0x200000,0x3fe00000};
static uint64_t *leaf_for(uint64_t addr) {
    for(unsigned i=0;i<INSPECTION_LEAVES;i++)
        if(addr>=regions[i] && addr-regions[i]<0x200000)
            return &tables[3+i][pt_index(addr)];
    return NULL;
}
static void install_siblings(void) {
    for(unsigned i=1;i<INSPECTION_LEAVES;i++) {
        unsigned index=pd_index(regions[i]);
        assert(!tables[2][index] && regions[i]==((uint64_t)index<<21));
        tables[2][index]=(uint64_t)tables[3+i]|3;
    }
}
static bool unique_path(void) {
    for(unsigned level=0;level<2;level++) {
        if(tables[level][0]!=((uint64_t)tables[level+1]|3))return false;
        for(unsigned i=1;i<512;i++)
            if(tables[level][i]&VMM_PAGE_PRESENT)return false;
    }
    unsigned present=0;
    for(unsigned i=0;i<512;i++)present+=!!(tables[2][i]&VMM_PAGE_PRESENT);
    if(present!=INSPECTION_LEAVES)return false;
    for(unsigned i=0;i<INSPECTION_LEAVES;i++) {
        if(tables[2][pd_index(regions[i])]!=((uint64_t)tables[3+i]|3))return false;
        for(unsigned j=0;j<512;j++) {
            uint64_t entry=tables[3+i][j];
            if(!i && j==pt_index(WINDOW_VA))continue;
            if((entry&VMM_PAGE_PRESENT) && !ordinary_page(entry&PAGE_MASK))return false;
        }
    }
    return true;
}
static bool inspection_identity(void) {
    return reserved_guard_identity(&state.guard) && reserved_guard.epoch==window.epoch &&
        root==(uint64_t)tables && root==reserved_guard.root && kernel_cr3==root &&
        !(reserved_guard_flags()&512) && (vmm_test_guard_cr0()&(1u<<16)) &&
        alias_inventory_cr4()==reserved_guard.cr4 && alias_inventory_efer()==reserved_guard.efer;
}
static bool inspection_mode(void) {
    return inspection_identity() && reserved_guard.state==VMM_GUARD_ACTIVE &&
        reserved_guard.io_borrower==&window;
}
#include "pro121_peer_roots.inc"
static bool inspection_context(void) {
    return inspection_mode() && read_cr3()==root && !peers.active &&
        (peers.enabled ? peer_inventory() : !address_space_count && !address_space_occupancy);
}
static bool inspection_permits(enum reserved_mutation kind,uint64_t addr,uint64_t physical,uint64_t flags) {
    if(shoot_pending)return false;
    if(parallel_active)return parallel_permits(kind,addr,physical,flags);
    if(!window.attached)return true;
    if(peers.enabled && (kind==RESERVED_SWITCH || peers.active))
        return peer_permits(kind,addr,physical,flags);
    uint64_t *leaf=leaf_for(addr);
    if(!inspection_context() || reserved_mutations!=1 || window.changing ||
       (kind!=RESERVED_MAP && kind!=RESERVED_PROTECT && kind!=RESERVED_REMOVE) ||
       (addr&4095) || !leaf || addr==WINDOW_VA ||
       (flags&~(VMM_PAGE_NO_EXECUTE|VMM_PAGE_WRITABLE|VMM_PAGE_PRESENT)) ||
       !unique_path())return false;
    /* protect and remove have no physical argument. Validate the current
     * leaf too, including for ensure-existing mappings. */
    uint64_t entry=*leaf;
    if((entry&VMM_PAGE_PRESENT) && !ordinary_page(entry&PAGE_MASK))return false;
    return kind==RESERVED_MAP ? ordinary_page(physical) : (entry&VMM_PAGE_PRESENT)!=0;
}
static bool attach_inspection(void) {
    if(window.attached || window.epoch || reserved_guard.io_borrower || reserved_guard.writer ||
       reserved_mutations || !reserved_guard_identity(&state.guard) ||
       reserved_guard.state!=VMM_GUARD_ACTIVE || reserved_guard.io_pages<2)return false;
    /* Pin against close before the first census. No public single-page
     * unpin operation applies to this dual-aperture guard. */
    window.attached=true;
    window.epoch=state.guard.epoch;
    reserved_guard.io_borrower=&window;
    return inspection_context() && unique_path() && !tables[3][pt_index(WINDOW_VA)];
}
static void ordinary_cycle(uint64_t addr,uint64_t page) {
    uint64_t observed=0,prior=tables[3][pt_index(WINDOW_VA)];
    assert(vmm_map_page_in_space(root,addr,page,VMM_PAGE_NO_EXECUTE|VMM_PAGE_WRITABLE));
    assert(vmm_ensure_page_in_space(root,addr,page,VMM_PAGE_NO_EXECUTE|VMM_PAGE_WRITABLE));
    assert(vmm_virt_to_phys_in_space(root,addr,&observed) && observed==page);
    assert(vmm_protect_page_in_space(root,addr,VMM_PAGE_NO_EXECUTE));
    assert(*leaf_for(addr)==(page|VMM_PAGE_PRESENT|VMM_PAGE_NO_EXECUTE));
    assert(vmm_unmap_page_in_space(root,addr,&observed) && observed==page);
    assert(!vmm_virt_to_phys_in_space(root,addr,&observed));
    assert(tables[3][pt_index(WINDOW_VA)]==prior && !reserved_mutations);
    ++window.cycles;
}
