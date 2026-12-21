/* The kernel walk covers shared upper paths. Independently enumerate
 * every lower branch against PMM tags, VMM tables and process records. */
#include "pro121_process_vm.h"
static uint64_t bar,peer_root;
struct private_inventory {
    struct private_page pages[PRIVATE_PAGES];
    unsigned count,seen,tables;
};
static bool private_walk(struct private_inventory *v,const volatile uint64_t *table,
                         unsigned shift,uint64_t prefix){
    const struct address_space_record *record=&address_space_records[0];
    for(unsigned i=0;i<(shift==39?256u:512u);i++){
        uint64_t entry=table[i];
        if(!entry)continue;
        uint64_t va=prefix|((uint64_t)i<<shift),pa=entry&PAGE_MASK;
        if(!pa || pa-bar<0x800000)return false;
        if(shift>12){
            /* No large leaves, supervisor subtrees, cycles or foreign PTs. */
            if((entry&~32ull)!=(pa|7) || pa==peer_root || pa==kernel_cr3)return false;
            unsigned j=0;
            while(j<record->table_count && record->tables[j]!=pa)++j;
            if(j==record->table_count || (v->tables&(1u<<j)) ||
               !pmm_frame_has_tag(pa,PMM_FRAME_PAGE_TABLE))return false;
            v->tables|=1u<<j;
            if(!private_walk(v,pmm_phys_to_virt(pa),shift-9,va))return false;
        }else{
            unsigned j=0;
            while(j<v->count && v->pages[j].va!=va)++j;
            if(j==v->count || (v->seen&(1u<<j)) || pa!=v->pages[j].pa ||
               (entry&~(32ull|64ull))!=(pa|v->pages[j].flags|1) ||
               !pmm_frame_has_tag(pa,PMM_FRAME_USER))return false;
            for(unsigned k=0;k<j;k++)if(v->pages[k].pa==pa)return false;
            v->seen|=1u<<j;
        }
    }
    return true;
}
static bool twin(void) {
    if(!peer_root || address_space_count!=1 || address_space_occupancy!=1 ||
       address_spaces[0]!=peer_root || address_space_records[0].root!=peer_root ||
       address_space_records[0].table_count>3*PRIVATE_PAGES || !pmm_frame_has_tag(peer_root,PMM_FRAME_PAGE_TABLE))
        return false;
    const volatile uint64_t *p=pmm_phys_to_virt(peer_root);
    struct private_inventory v={0};
    if(!image_records(peer_root,v.pages,&v.count) || !private_walk(&v,p,39,0) ||
       v.seen!=(1u<<v.count)-1 || v.tables!=(1u<<address_space_records[0].table_count)-1)return false;
    for(unsigned i=256;i<512;i++) {
        uint64_t want=kernel_pml4[i];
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
