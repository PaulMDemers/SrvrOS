/* Standalone Q35 guest only. CPU0 owns page tables and the allocator.
 * CPU1 touches only the requested guest translations and response fields.
 * The channel sequence is never reused, including across the GGTT passes. */
#ifndef SRVROS_PRO121_PAIR_IPI_VM
#error Pair peer requires the two-CPU diagnostic
#endif
struct pair_ticket {
    uint64_t root,epoch,sequence;
    enum pair_phase phase;
};
static struct {
    struct pair_ticket request,reply;
    uint64_t returned,allow_ack,prime,hot,changed,sampled[2],expired;
    uint64_t completed;
    enum pair_phase finished;
    unsigned inject;
    bool built;
} peer;
static bool hot_armed; /* CPU1 only. */
static void pair_profile(const char *arg,bool partial) {
    if(!*arg || partial)return;
    CHECK(!arg[1] && *arg>='3' && *arg<='6');
    peer.inject=*arg-'0';
}

/* Limine can leave this PDPT slot empty with the MP request. Only
 * construct a fixture over a whole, unused, alias-free GiB in this VM.
 * Never repair a malformed or partial mapping. CPU1 is parked in the
 * channel and reloads CR3 before its first access and after removal. */
#define PAIR_GIB (1ull<<30)
static void pair_vacant(void) {
    CHECK(!*pair_parent());
    for(uint64_t p=PAIR_HIGH;p<PAIR_HIGH+PAIR_GIB;p+=2*PAIR_STRIDE) {
        const struct vmm_physical_span q[2]={{p,4096},{p+PAIR_STRIDE,4096}};
        CHECK(pmm_frames_have_tag(p,4096,PMM_FRAME_FREE) &&
              pmm_frames_have_tag(p+PAIR_STRIDE,4096,PMM_FRAME_FREE));
        CHECK(vmm_diagnostic_kernel_physical_unmapped(kernel_cr3,q,2,bits,ram,count,&inventory,&detail));
    }
}
static void pair_prepare_high(void) {
    pair_context();
    CHECK(peer.expired && peer.expired<pair_vm.epoch);
    if(*pair_parent())return;
    uint32_t a,b,c,d;
    alias_inventory_cpuid(0x80000001,&a,&b,&c,&d);
    CHECK((d&(1u<<26)) && !(direct(PAIR_HIGH)&(PAIR_GIB-1)) && !(reserved_guard.cr4&(1ull<<17)));
    const struct limine_memmap_response *m=memmap_request.response;
    unsigned usable=0;
    for(unsigned i=0;i<m->entry_count;i++) {
        const struct limine_memmap_entry *e=m->entries[i];
        if(e->base>=PAIR_HIGH+PAIR_GIB || (e->base<=PAIR_HIGH && e->length<=PAIR_HIGH-e->base))continue;
        CHECK(e->type==LIMINE_MEMMAP_USABLE && e->base==PAIR_HIGH && e->length>=PAIR_GIB);
        ++usable;
    }
    CHECK(usable==1 && alias_inventory_ram(ram,count,PAIR_HIGH,PAIR_GIB));
    pair_vacant();
    uint64_t empty=0;
    CHECK(__atomic_compare_exchange_n(pair_parent(),&empty,PAIR_HIGH|PAGE_LARGE|3,
                                      false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST));
    write_cr3(kernel_cr3);
    peer.built=true;
    trace("PASS vacant high GiB verified and guest leaf installed\n");
}
static void pair_final_state(void) {
    CHECK(!reserved_guard.owner && read_cr3()==kernel_cr3);
    if(peer.built) {
        CHECK(!*pair_parent());
        for(unsigned i=0;i<PAIR_RUNS;i++)pair_fault(direct(run_start(i)));
    } else CHECK(*pair_parent()==pair_vm.original);
}

/* Warm one page per buffer just before CPU0 removes the entry. No
 * reuse is possible here. Eviction before the interrupt is legal. */
static void pair_hot_probe(void) {
    if(!hot_armed)return;
    hot_armed=false;
    for(unsigned i=0;i<2;i++) {
        await_seq(&peer.prime,i+1);
        uint64_t p=run_start(i*3),va=direct(p);
        CHECK(*(volatile uint64_t *)va==(0x121bda0000000000ull^p));
        publish(&peer.hot,i+1);
        await_seq(&peer.changed,i+1);
        int faulted=pro121_window_read(va);
        CHECK(faulted==0 || faulted==1);
        publish(&peer.sampled[i],faulted?2:1);
    }
}
static void pair_prime_probe(unsigned i) {
    CHECK(i<2 && peer.finished==PAIR_SPLIT && acquire(&peer.prime)==i);
    publish(&peer.prime,i+1);
    await_seq(&peer.hot,i+1);
}
static void pair_sample_probe(unsigned i) {
    CHECK(i<2 && acquire(&peer.changed)==i);
    publish(&peer.changed,i+1);
    for(unsigned j=0;j<100000000;j++) {
        uint64_t sample=acquire(&peer.sampled[i]);
        if(!sample) {__asm__ volatile("pause");continue;}
        CHECK(sample<=2);
        trace(i?"OBSERVED CPU1 B ":"OBSERVED CPU1 A ");
        trace(sample==1?"stale read before shootdown\n":"early eviction before shootdown\n");
        return;
    }
    stop(17,"FAIL hot probe timeout, pair retained\n");
}

/* After the verified merge, reuse exactly the old table and data frames
 * as ordinary guest RAM. Check the new identity at both ends of each page. */
static void reused_pages(bool fill) {
    for(unsigned i=0;i<=PAIR_RUNS;i++) {
        uint64_t base=i==PAIR_RUNS?pair_vm.pool:run_start(i)-4096;
        unsigned n=i==PAIR_RUNS?PAIR_TABLES:run_length(i)+2;
        for(unsigned j=0;j<n;j++) {
            uint64_t p=base+j*4096ull;
            volatile uint64_t *v=pmm_phys_to_virt(p);
            uint64_t marker=0x5a72c3ed00000000ull^p;
            if(fill) {v[0]=marker;v[511]=~marker;}
            else CHECK(v[0]==marker && v[511]==~marker);
        }
    }
}
static void pair_service(uint64_t seq) {
    struct pair_ticket r=peer.request;
    CHECK(seq==r.sequence && r.root==kernel_cr3 && r.epoch==pair_vm.epoch &&
          r.phase==peer.finished+1 && r.phase<=PAIR_FINAL &&
          read_cr3()==r.root && !(alias_inventory_cr4()&(1ull<<17)) && (cr0()&65536));
    if(r.phase==PAIR_FINAL) {
        write_cr3(r.root);
        pair_final_state();
    } else if(r.phase==PAIR_REUSE) {
        CHECK(pair_vm.restored && !reserved_guard.owner);
        reused_pages(false);
    } else {
        CHECK(reserved_guard_identity(&guard) && guard.epoch==r.epoch &&
              reserved_guard.io_borrower==&serial && reserved_guard.state==VMM_GUARD_ACTIVE);
        if(r.phase==PAIR_PRIME || r.phase==PAIR_SPLIT || r.phase==PAIR_MERGE)write_cr3(r.root);
        CHECK(read_cr3()==r.root && *pair_parent()==
            ((r.phase==PAIR_PRIME || r.phase==PAIR_MERGE)?pair_vm.original:(pair_vm.pool|0x23)));
        unsigned checked=0;
        for(unsigned i=0;i<PAIR_RUNS;i++)for(unsigned j=0;j<run_length(i);j++) {
            uint64_t p=run_start(i)+4096ull*j,va=direct(p);
            if(r.phase==PAIR_HIDE || r.phase==PAIR_REFILL)invlpg(va);
            if(r.phase==PAIR_HIDE || r.phase==PAIR_RECHECK)pair_fault(va);
            else CHECK(*(volatile uint64_t *)va==(0x121bda0000000000ull^p));
            ++checked;
        }
        CHECK(checked==PAIR_PAGES);
        pair_contents(false,true);
        if(r.phase==PAIR_SPLIT)hot_armed=true;
    }
    peer.reply=r;
    if(r.phase==PAIR_MERGE && peer.inject==5)peer.reply.epoch=peer.expired;
}

/* Called by CPU1 only after the xAPIC EOI and IRET. Delay the final
 * acknowledgement separately from the initial interrupt-handler delay. */
static void pair_returned(uint64_t seq) {
    CHECK(peer.reply.sequence==seq && deliveries==seq-1 && read_cr3()==kernel_cr3);
    publish(&peer.returned,seq);
    await_seq(&peer.allow_ack,seq);
}

static bool pair_release_ready(void) {
    return peer.finished==PAIR_MERGE && peer.completed==acquire(&channel.sent) &&
        acquire(&channel.ack)==peer.completed && peer.request.epoch==pair_vm.epoch &&
        peer.request.root==kernel_cr3 && peer.request.phase==PAIR_MERGE;
}
static bool pair_accept(struct pair_ticket reply) {
    struct pair_ticket req=peer.request;
    if(req.phase!=peer.finished+1 || req.sequence<=peer.completed ||
       reply.sequence!=req.sequence || reply.root!=req.root || reply.epoch!=req.epoch ||
       reply.phase!=req.phase || req.root!=kernel_cr3 || req.epoch!=pair_vm.epoch ||
       acquire(&channel.sent)!=req.sequence || acquire(&channel.ack)!=req.sequence ||
       acquire(&peer.returned)!=req.sequence || channel.observed!=kernel_cr3 ||
       channel.op!=PAIR_SYNC || deliveries!=req.sequence-1)return false;
    peer.completed=req.sequence;
    peer.finished=req.phase;
    return true;
}
static void pair_blocked(void) {
    uint64_t n=peer.request.sequence;
    CHECK(acquire(&channel.ack)==n-1 && !pair_accept(peer.request) && !pair_release_ready());
    if(peer.request.phase==PAIR_FINAL) {
        CHECK(pmm_free_frames()==pair_vm.free && !reserved_guard.owner);
        return;
    }
    if(peer.request.phase==PAIR_REUSE) {
        CHECK(pmm_frames_have_tag(pair_vm.pool,PAIR_TABLES,PMM_FRAME_GENERAL));
        for(unsigned i=0;i<PAIR_RUNS;i++)
            CHECK(pmm_frames_have_tag(run_start(i)-4096,run_length(i)+2,PMM_FRAME_GENERAL));
        CHECK(pmm_free_frames()+PAIR_TABLES+PAIR_PAGES+2*PAIR_RUNS==pair_vm.free);
        return;
    }
    pair_hold();
    CHECK(!vmm_reserved_guard_close(&guard,&inventory,&detail));
    CHECK(!vmm_map_page_in_space(kernel_cr3,OTHER,run_start(3),RW));
    CHECK(!vmm_map_page_in_space(kernel_cr3,OTHER,pair_vm.pool,RW));
}
static void pair_sync(enum pair_phase phase) {
    uint64_t n=acquire(&channel.sent)+1;
    CHECK(phase==peer.finished+1 && n>peer.completed);
    peer.request=(struct pair_ticket){kernel_cr3,pair_vm.epoch,n,phase};
    CHECK(issue(PAIR_SYNC,true)==n);
    if(phase==PAIR_HIDE && peer.inject==3) {
        CHECK(!reached(&channel.held,n,1000000));
        pair_blocked();
        stop(18,"REFUSED missing pair IPI, pair and tables retained\n");
    }
    notify_peer();
    await_seq(&channel.held,n);
    pair_blocked();
    publish(&channel.resume,n);
    await_seq(&peer.returned,n);
    pair_blocked();
    if((phase==PAIR_MERGE && peer.inject==4) || (phase==PAIR_HIDE && peer.inject==6)) {
        CHECK(!reached(&channel.ack,n,1000000));
        pair_blocked();
        if(phase==PAIR_HIDE) {
            CHECK(!completed && serial==3 && !pair_scanning && pair_aliases(0));
            stop(18,"REFUSED missing removal acknowledgement, pair and tables retained\n");
        }
        stop(18,"REFUSED missing merge acknowledgement, pair and tables retained\n");
    }
    publish(&peer.allow_ack,n);
    await_seq(&channel.ack,n);
    struct pair_ticket reply=peer.reply,bad=reply;
    --bad.sequence;
    CHECK(!pair_accept(bad));
    bad=reply;bad.root^=4096;
    CHECK(!pair_accept(bad));
    bad=reply;bad.phase=phase==PAIR_PRIME?PAIR_SPLIT:PAIR_PRIME;
    CHECK(!pair_accept(bad));
    bad=peer.request;bad.epoch++;
    CHECK(!pair_accept(bad));
    if(!pair_accept(reply)) {
        CHECK(phase==PAIR_MERGE && peer.inject==5 && reply.epoch==peer.expired);
        pair_hold();
        CHECK(!pair_release_ready() && !vmm_reserved_guard_close(&guard,&inventory,&detail));
        stop(18,"REFUSED stale merge generation, pair and tables retained\n");
    }
    CHECK(!pair_accept(reply));
    if(phase==PAIR_HIDE)trace("PASS CPU1 8320 invalidations, absent reads and writes\n");
    if(phase==PAIR_RECHECK)trace("PASS CPU1 8320 fault pairs repeated after both GGTT sweeps\n");
    if(phase==PAIR_MERGE)trace("PASS 6 pair barriers, pre-flush and post-IRET delays, stale and duplicate replies refused\n");
}

static void pair_reuse(void) {
    CHECK(pair_release_ready() && pair_vm.restored && !reserved_guard.owner);
    for(unsigned i=0;i<=PAIR_RUNS;i++) {
        uint64_t base=i==PAIR_RUNS?pair_vm.pool:run_start(i)-4096;
        unsigned n=i==PAIR_RUNS?PAIR_TABLES:run_length(i)+2;
        CHECK(pmm_alloc_frames_above_tagged(n,base,PMM_FRAME_GENERAL)==base);
    }
    reused_pages(true);
    pair_sync(PAIR_REUSE);
    CHECK(peer.finished==PAIR_REUSE && peer.completed==acquire(&channel.ack));
    reused_pages(false);
    for(unsigned i=0;i<PAIR_RUNS;i++)pmm_free_frame_range(run_start(i)-4096,run_length(i)+2);
    pmm_free_frame_range(pair_vm.pool,PAIR_TABLES);
    CHECK(pmm_free_frames()==pair_vm.free);
    trace("PASS CPU1 verified reuse of 8320 private, 12 neighbor and 19 table frames\n");
    if(peer.built) {
        uint64_t old=pair_vm.original;
        CHECK(pair_parent()==pair_vm.parent && __atomic_compare_exchange_n(pair_vm.parent,&old,0,
                                                false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST));
        write_cr3(kernel_cr3);
    }
    pair_final_state();
    pair_sync(PAIR_FINAL);
    if(peer.built)pair_vacant();
    trace("PASS both CPUs restored initial high mapping state\n");
}
