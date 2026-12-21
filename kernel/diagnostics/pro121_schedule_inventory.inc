/* A second root is covered by the kernel walk only when it has no lower
 * mappings and every upper path is shared. Never relax the public sole
 * root check. Only this VM's inventory uses the paired predicate. */
static uint64_t peer_root;
static bool twin(void) {
    if(!peer_root || address_space_count!=1 || address_space_occupancy!=1 ||
       address_spaces[0]!=peer_root || address_space_records[0].root!=peer_root ||
       address_space_records[0].table_count || !pmm_frame_has_tag(peer_root,PMM_FRAME_PAGE_TABLE))
        return false;
    const volatile uint64_t *p=pmm_phys_to_virt(peer_root);
    for(unsigned i=0;i<512;i++) {
        uint64_t want=i<256?0:kernel_pml4[i];
        if((p[i]^want)&~((want&1)?32ull:0))return false;
    }
    return true;
}
static bool window_inventory_root(uint64_t root,struct vmm_range_observation *d,unsigned phase,uint64_t n){
    if(!peer_root)return diagnostic_sole_root(root,d,phase,n);
    return diagnostic_current_root(root,d,phase,n) && twin();
}
#define diagnostic_sole_root window_inventory_root
#include "../src/memory/vmm_alias_inventory.inc"
#undef diagnostic_sole_root
