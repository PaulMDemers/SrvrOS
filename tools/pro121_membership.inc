/* Host only. CPU 3 participates in the pthread barriers even while
 * logically offline. Its translations and replies are then excluded. */
enum { ALL_CPUS=(1u<<CPUS)-1, OBSERVER=3, WAIT_LIMIT=3 };
static struct {
    unsigned online,targets,delayed,replies,refusals;
    uint64_t incarnation[CPUS],snapshot[CPUS];
    bool expired;
} members;
static bool change_observer(bool join) {
    const unsigned bit=1u<<OBSERVER;
    struct cpu_model *cpu=&team.cpu[OBSERVER];
    if(shoot_pending || parallel_active || reserved_mutations ||
       !!(members.online&bit)==join || members.incarnation[OBSERVER]==UINT64_MAX)return false;
    if(!join && (!team.shoots || cpu->ack.generation!=team.generation ||
                 cpu->ack.incarnation!=members.incarnation[OBSERVER]))return false;
    /* Local drain before departure and clean admission before rejoin. */
    if(!join)memset(cpu->tlb,0,sizeof(cpu->tlb));
    for(unsigned i=0;i<3;i++)if(cpu->tlb[i])return false;
    if(join)++members.incarnation[OBSERVER];
    members.online^=bit;
    return true;
}
static void verify_destroy_refused(void) {
    uint64_t current=read_cr3();
    assert(lifecycle && !retire_count && peer_inventory());
    for(unsigned i=1;i<=PEER_COUNT;i++) {
        vmm_destroy_address_space(space_root(i));
        assert(read_cr3()==current && !retire_count && peer_inventory());
        ++members.refusals;
    }
}
/* Destruction is an explicit retry once all participants have drained.
 * The void VMM API does not enqueue a refused operation. */
static void retire_peers(void) {
    assert(members.refusals==14 && peers.closing && !reserved_guard.owner && !retire_count && !peers.active &&
           !peers.pending && !shoot_pending && !parallel_active && !reserved_mutations &&
           members.online==ALL_CPUS && peer_inventory() && read_cr3()==root);
    for(unsigned i=PEER_COUNT;i;i--) {
        uint64_t addr=space_root(i);
        unsigned first=retire_count;
        assert(find_address_space_record(addr));
        vmm_destroy_address_space(addr);
        assert(!find_address_space_record(addr) && retire_count==first+PEER_PAGES);
        for(unsigned j=0;j<PEER_PAGES;j++)
            assert(retired[first+j]==(uint64_t)peer_tables[i-1][PEER_PAGES-1-j]);
    }
    assert(vmm_diagnostic_sole_kernel_root(root) && retire_count==8);
    peers.enabled=false;
    printf("Lifecycle PASS replies=%u destruction_refusals=%u retired_frames=%u\n",
           members.replies,members.refusals,retire_count);
}
