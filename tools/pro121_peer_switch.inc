/* The public void switch traps on refused foreign targets. Use its actual
 * admission gate for negative cases and the public switch for success. */
static bool switch_ready(uint64_t target) {
    if(!reserved_mutation_enter(RESERVED_SWITCH,target,0,0,0))return false;
    reserved_mutation_leave();
    return true;
}
static bool handoff(unsigned next) {
    if(next>PEER_COUNT || peers.pending || reserved_mutations)return false;
    peers.pending=space_root(next);
    bool ok=switch_ready(peers.pending);
    if(ok) {
        unsigned before=switches;
        vmm_switch_address_space(peers.pending);
        ok=read_cr3()==peers.pending && switches==before+1;
        if(ok)peers.active=next;
    }
    peers.pending=0;
    return ok && inspection_mode() && peer_inventory() && unique_path();
}
static bool peer_round(void) {
    if(!vacant_window() || window.busy || peers.pending)return false;
    uint64_t serial=window.serial;
    assert(!switch_ready(space_root(1)) && !handoff(2));
    peers.serial=serial;
    if(!handoff(1))return false;
    for(unsigned id=1;id<=PEER_COUNT;id++) {
        uint64_t current=space_root(id),other=space_root(id==1?2:1),pa=0;
        assert(vmm_current_address_space()==current && !owner_live());
        assert(!vmm_virt_to_phys_in_space(current,WINDOW_VA,&pa));
        assert(vmm_virt_to_phys_in_space(current,PEER_VA,&pa) && pa==peer_page(id));
        assert(!vmm_map_page_in_space(current,WINDOW_VA,ggtt,window_flags));
        assert(!vmm_map_page_in_space(current,PEER_TEMP,data,window_flags));
        assert(!vmm_map_page_in_space(other,PEER_TEMP,peer_page(id)+4096,window_flags));
        assert(!vmm_map_page_in_space(root,OTHER_VA,RAM_FIRST,0));
        assert(!vmm_map_page_in_space(0,OTHER_VA,RAM_FIRST,0));
        assert(!vmm_protect_page_in_space(current,PEER_VA,VMM_PAGE_WRITABLE));
        assert(!vmm_unmap_page_in_space(current,PEER_VA,&pa));
        assert(!switch_ready(other) && !switch_ready(root) && !switch_ready(current|1));
        uint64_t page=peer_page(id)+4096;
        assert(vmm_map_page_in_space(current,PEER_TEMP,page,VMM_PAGE_NO_EXECUTE|VMM_PAGE_WRITABLE));
        assert(!handoff(id==1?2:0));
        assert(vmm_protect_page_in_space(current,PEER_TEMP,VMM_PAGE_NO_EXECUTE));
        assert(vmm_unmap_page_in_space(current,PEER_TEMP,&pa) && pa==page);
        if(lifecycle && !peers.rounds)verify_destroy_refused();
        ++peers.visits;
        interrupt_at(id==1?FIRST_PEER:SECOND_PEER);
        if(id==1 && !peers.rounds) {
            if(inject("peer-count"))--address_space_count;
            if(inject("peer-bitmap"))address_space_set_occupied(63,true);
            if(inject("peer-record"))address_space_records[1].tables[2]=(uint64_t)tables[3];
            if(inject("peer-share"))peer_tables[1][2][0]=peer_tables[0][2][0];
            if(inject("peer-alias"))peer_tables[1][3][3]=ggtt|3;
            if(inject("peer-ring"))peer_tables[0][3][4]=ring_data|3;
            if(inject("peer-cr3"))test_cr3=other;
            if(inject("peer-epoch"))++peers.epoch;
            if(inject("peer-leaf"))tables[3][3]=ggtt|window_flags|1;
            if(inject("peer-stale"))--peers.serial;
        }
        if(id==2 && !peers.rounds) {
            if(inject("peer-return"))address_spaces[0]=other+4096;
            if(inject("peer-remap"))peer_tables[0][3][pt_index(PEER_VA)]^=4096;
            if(inject("peer-cache"))window.translation=ggtt|window_flags|1;
            if(inject("peer-irq"))test_rflags|=512;
        }
        if(!handoff(id==1?2:0))return false;
    }
    if(!peers.rounds && inject("peer-resume"))peer_tables[1][3][4]=aperture|3;
    ++peers.rounds;
    return serial==window.serial && vacant_window() && !vmm_diagnostic_sole_kernel_root(root);
}
static bool finish_peers(void) {
    if(!peers.enabled)return true;
    if(!vacant_window() || peers.pending || window.busy || peers.visits!=2*peers.rounds ||
       (!schedule.cancelled && (peers.rounds!=65+inbox.extra || peers.serial!=window.serial)))return false;
    if(lifecycle)return peer_inventory() && !retire_count;
    for(unsigned i=PEER_COUNT;i;i--)unregister_address_space(space_root(i));
    peers.enabled=false;
    return vmm_diagnostic_sole_kernel_root(root) && vacant_window();
}
