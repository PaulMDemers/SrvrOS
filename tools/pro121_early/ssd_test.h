/* Failure cases run in separate processes like the handback suite. */
static void check_source_bounds(void) {
    storage.list=COMMAND_LIST;
    storage.fis=RECEIVED_FIS;
    for(unsigned i=0;i<2;i++) {
        enum ssd_access op=i?RECEIVE_WRITE:LIST_READ;
        uint64_t start=i?storage.fis:storage.list,size=i?256:1024;
        assert(ssd_extent(op,start,size) && ssd_extent(op,start+size-1,1));
        assert(!ssd_extent(op,start-1,2) && !ssd_extent(op,start+size-1,2) &&
               !ssd_extent(op,start,0) && !ssd_extent(op,start,UINT64_MAX) &&
               !ssd_extent(op,UINT64_MAX-1,4) && !ssd_extent(op,i?storage.list:storage.fis,1));
    }
    for(unsigned page=0;page<6144;page++) {
        uint64_t a=0x100000000ull+page*4096ull;
        assert(!ssd_extent(LIST_READ,a,1) && !ssd_extent(RECEIVE_WRITE,a+4095,1));
    }
    assert(!ssd_extent(DATA_TRANSFER,storage.fis,256) && !ssd_extent(IRQ_MESSAGE,storage.list,4));
}
static void check_source_fault(void) {
    enum result r=handback_once(HB_CLEAN);
    assert(!legacy_stores && prerequisites() && !boot.presented && !home.active && !storage.closed);
    if(storage_test.absent) {
        assert(r==DECLINED && storage.lost && !sim.writes && !boot.count &&
               display_access_allowed() && !home.runs);
        return;
    }
    assert(r==QUARANTINE && boot.count==4 && display_access_pinned(&boot.pair.token));
    for(unsigned i=0;i<4;i++)assert(pci_claim_state(boot.claims+i)==PCI_QUARANTINED);
    if(storage_test.fault==OLD_TRAFFIC || storage_test.fault==WRONG_RECEIPT) {
        assert(!home.runs && !boot.post.drain && !sim.writes && !storage.events);
        return;
    }
    assert(home.runs==3 && bound_runs() && pmm_free_frames()==4160 && storage.lost &&
           storage.received==storage_test.phase && storage.events==storage_test.phase+1);
    storage.generation=storage.stamp;
    assert(!ssd_held(&provider.post.lease) && !boot_image_held(&boot.pair));
}
static void source_trial(unsigned missing_hold,enum ssd_fault fault,unsigned phase) {
    pid_t child=fork();
    assert(child>=0);
    if(!child) {
        storage_test.absent=missing_hold;
        storage_test.fault=fault;
        storage_test.phase=phase;
        check_source_fault();
        _exit(0);
    }
    int status;
    assert(waitpid(child,&status,0)==child);
    if(!WIFEXITED(status) || WEXITSTATUS(status)) {
        fprintf(stderr,"SSD queue %u missing %u fault %u phase %u failed\n",
                enabled,missing_hold,fault,phase);
        abort();
    }
}
static void source_suite(void) {
    check_source_bounds();
    for(unsigned bit=1;bit<=SSD_NEEDS;bit<<=1)source_trial(bit,SOURCE_OK,0);
    source_trial(0,WRONG_RECEIPT,0);
    source_trial(0,OLD_TRAFFIC,0);
    for(unsigned phase=0;phase<CHECKOUT_PHASES;phase++) {
        source_trial(0,LOST_SOURCE,phase);
        source_trial(0,EXTRA_COMMAND,phase);
        source_trial(0,BAD_MESSAGE,phase);
    }
    printf("PASS SSD source BCS %s, 8 missing holds, 2 bad drains, 3 losses at %u checkout phases\n",
           enabled?"enabled-empty":"disabled",CHECKOUT_PHASES);
    fflush(stdout);
}
