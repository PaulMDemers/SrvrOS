/* Host-only fixed registry. Root 0 owns inspection. Peers 1 and 2 each
 * have a private four-level tree and the same ordinary virtual addresses. */
enum { PEER_COUNT=2, PEER_PAGES=4, PEER_VA=0xa000, PEER_TEMP=0xb000 };
static _Alignas(4096) uint64_t peer_tables[PEER_COUNT][PEER_PAGES][512];
static struct {
    bool enabled,closing;
    unsigned active,rounds,visits;
    uint64_t pending,epoch,serial;
} peers;
static uint64_t space_root(unsigned id) {
    assert(id<=PEER_COUNT);
    return id?(uint64_t)peer_tables[id-1]:root;
}
static uint64_t peer_page(unsigned id) {return RAM_FIRST+0x100000ull*id;}
static bool peer_inventory(void) {
    if(!peers.enabled || peers.epoch!=window.epoch || address_space_count!=PEER_COUNT ||
       address_space_occupancy!=3 || peers.active>PEER_COUNT)return false;
    for(unsigned i=0;i<PEER_COUNT;i++) {
        uint64_t (*tree)[512]=peer_tables[i];
        const struct address_space_record *r=&address_space_records[i];
        if(address_spaces[i]!=(uint64_t)tree || r->root!=(uint64_t)tree ||
           r->table_count!=PEER_PAGES-1)return false;
        for(unsigned level=0;level<PEER_PAGES-1;level++) {
            uint64_t next=(uint64_t)tree[level+1];
            if(r->tables[level]!=next || tree[level][0]!=(next|3))return false;
            for(unsigned j=1;j<512;j++)if(tree[level][j])return false;
        }
        for(unsigned j=0;j<512;j++) {
            uint64_t entry=tree[3][j];
            if(j==pt_index(PEER_VA)) {
                if(entry!=(peer_page(i+1)|VMM_PAGE_NO_EXECUTE|1))return false;
            } else if(j==pt_index(PEER_TEMP) && peers.active==i+1 && entry) {
                if((entry&~VMM_PAGE_WRITABLE)!=((peer_page(i+1)+4096)|VMM_PAGE_NO_EXECUTE|1))return false;
            } else if(entry)return false;
        }
    }
    return true;
}
static bool inspection_inventory_root(uint64_t expected,struct vmm_range_observation *d,
                                      unsigned phase,uint64_t checked) {
    if(!peers.enabled)return diagnostic_sole_root(expected,d,phase,checked);
    /* Keep the full peer registry visible during the final guard census. */
    bool census=lifecycle && reserved_guard.state==VMM_GUARD_CHECKING &&
        inspection_identity() && !parallel_active && !shoot_pending && !window.busy &&
        !window.changing && !window.translation && window.completed==4096 &&
        reserved_guard.io_borrower==(peers.closing?NULL:&window);
    return diagnostic_current_root(expected,d,phase,checked) && expected==root &&
        !peers.active && !peers.pending && (inspection_mode() || census) && peer_inventory();
}
static void register_peers(void) {
    assert(!address_space_count && !address_space_occupancy);
    for(unsigned i=0;i<PEER_COUNT;i++) {
        uint64_t (*tree)[512]=peer_tables[i];
        assert(register_address_space((uint64_t)tree));
        for(unsigned j=0;j<PEER_PAGES-1;j++) {
            tree[j][0]=(uint64_t)tree[j+1]|3;
            assert(track_page_table((uint64_t)tree,(uint64_t)tree[j+1]));
        }
        tree[3][pt_index(PEER_VA)]=peer_page(i+1)|VMM_PAGE_NO_EXECUTE|1;
    }
    peers.enabled=true;
    peers.epoch=window.epoch;
    assert(peer_inventory() && !vmm_diagnostic_sole_kernel_root(root));
}
static bool inspection_root_permits(enum reserved_mutation kind,uint64_t target) {
    if(!peers.enabled)return (!target || target==reserved_guard.root) && read_cr3()==reserved_guard.root;
    if(!window.attached || peers.active>PEER_COUNT || read_cr3()!=space_root(peers.active))return false;
    if(kind==RESERVED_SWITCH)return target && target==peers.pending &&
        target==space_root((peers.active+1)%(PEER_COUNT+1));
    /* A zero address-space parameter defaults to the kernel in the
     * in-space mapper. Require explicit peer identity when away. */
    return !peers.pending && (target==read_cr3() || (!target && !peers.active));
}
static bool peer_permits(enum reserved_mutation kind,uint64_t addr,uint64_t physical,uint64_t flags) {
    if(!inspection_mode() || reserved_mutations!=1 || window.busy || window.changing ||
       window.translation || tables[3][pt_index(WINDOW_VA)] || !unique_path() ||
       !peer_inventory() || peers.serial!=window.serial)return false;
    if(kind==RESERVED_SWITCH)return peers.pending &&
        (!peers.active || !peer_tables[peers.active-1][3][pt_index(PEER_TEMP)]);
    if(!peers.active || addr!=PEER_TEMP || (flags&~(VMM_PAGE_NO_EXECUTE|VMM_PAGE_WRITABLE)))return false;
    if(kind==RESERVED_REMOVE)return true;
    return (flags&VMM_PAGE_NO_EXECUTE) && (kind==RESERVED_PROTECT ||
        (kind==RESERVED_MAP && physical==peer_page(peers.active)+4096));
}
