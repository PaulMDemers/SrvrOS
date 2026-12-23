/* Two-vCPU guest only. CPU0 owns root registration and frame release.
 * The active guest also serializes private leaf edits from both CPUs.
 * One outstanding request, with publication and completion ordered both ways. */
#include "../src/arch/x86_64/descriptor_tables.h"
extern void gdt_load(const struct descriptor_pointer *);
__attribute__((used,section(".limine_requests")))
static volatile struct limine_mp_request mp={.id=LIMINE_MP_REQUEST_ID};
static struct descriptor_pointer guest_gdt,guest_idt;
enum operation { SAMPLE, REVOKE, ENTER_ROOT, DROP_LEAF, LEAVE_ROOT, PARK
#ifdef SRVROS_PRO121_PAIR_IPI_VM
    ,PAIR_SYNC
#endif
};
#ifdef SRVROS_PRO121_PAIR_IPI_VM
enum pair_phase { PAIR_PRIME=1, PAIR_SPLIT, PAIR_HIDE, PAIR_RECHECK, PAIR_REFILL, PAIR_MERGE, PAIR_REUSE, PAIR_FINAL };
static void pair_service(uint64_t);
static void pair_returned(uint64_t);
static void pair_hot_probe(void);
#define PAIR_EXTRA_IPIS PAIR_FINAL
#else
#define PAIR_EXTRA_IPIS 0
#endif
#define PRIVATE_VA 0x40000000ull
static struct {
    uint64_t sent,ack,held,resume;
    uint64_t root,observed,generation,sequence;
    uint32_t expected;
    enum operation op;
    bool delay;
} channel;
static uint64_t acquire(uint64_t *p){return __atomic_load_n(p,__ATOMIC_ACQUIRE);}
static void publish(uint64_t *p,uint64_t n){__atomic_store_n(p,n,__ATOMIC_RELEASE);}
static bool reached(uint64_t *p,uint64_t n,unsigned budget){
    for(unsigned i=0;i<budget;i++){
        uint64_t v=acquire(p);
        if(v==n)return true;
        CHECK(v<n);
        __asm__ volatile("pause");
    }
    return false;
}
static void await_seq(uint64_t *p,uint64_t n){
    if(!reached(p,n,100000000))stop(17,"FAIL remote timeout, resources retained\n");
}
#ifdef SRVROS_PRO121_IPI_VM
#include "pro121_ipi_trial.inc"
#ifdef SRVROS_PRO121_ACTIVE_VM
#include "pro121_writer_trial.inc"
#include "pro121_active_trial.inc"
#endif
#endif
static void service(uint64_t seq){
    enum operation op=channel.op;
    if(channel.delay){
        publish(&channel.held,seq);
        await_seq(&channel.resume,seq);
    }
    CHECK(read_cr3()==((op==DROP_LEAF || op==LEAVE_ROOT)?channel.root:kernel_cr3));
    switch(op){
#ifdef SRVROS_PRO121_PAIR_IPI_VM
    case PAIR_SYNC:
        pair_service(seq);
        break;
#endif
    case SAMPLE:
        invlpg(SLOT);
        CHECK(*(volatile uint32_t *)SLOT==channel.expected);
        break;
    case REVOKE:
        invlpg(SLOT);
        CHECK(pro121_window_read(SLOT)==1);
        break;
    case ENTER_ROOT:
        if(!channel.sequence)CHECK(vmm_tlb_online());
        CHECK(vmm_tlb_enter(channel.root,channel.generation));
        CHECK(*(volatile uint64_t *)OTHER==73);
        CHECK(read_cr3()==channel.root && *(volatile uint64_t *)PRIVATE_VA==42);
        break;
    case DROP_LEAF:
        CHECK(!vmm_tlb_flush(channel.sequence-1) && vmm_tlb_flush(channel.sequence));
        CHECK(!vmm_tlb_flush(channel.sequence));
        CHECK(pro121_window_read(PRIVATE_VA)==1);
        break;
    case LEAVE_ROOT:
        CHECK(!vmm_tlb_flush(channel.sequence-1) && vmm_tlb_flush(channel.sequence));
        CHECK(!vmm_tlb_flush(channel.sequence) && pro121_window_read(OTHER)==1);
        write_cr3(kernel_cr3);
        CHECK(read_cr3()==kernel_cr3);
        break;
    case PARK:
        write_cr3(kernel_cr3);
        CHECK(pro121_window_read(SLOT)==1);
        break;
    }
    channel.observed=read_cr3();
}
static void secondary(struct limine_mp_info *info){
    __asm__ volatile("cli; cld":::"memory");
    uint64_t mode=alias_inventory_cr4()|0x600,wp=(cr0()&~12ull)|65538;
    __asm__ volatile("mov %0,%%cr4; mov %1,%%cr0"::"r"(mode),"r"(wp):"memory");
    gdt_load(&guest_gdt);
    __asm__ volatile("lidt %0"::"m"(guest_idt):"memory");
    uint32_t a,b,c,d;
    alias_inventory_cpuid(1,&a,&b,&c,&d);
    CHECK(info->lapic_id==1 && b>>24==1 && read_cr3()==kernel_cr3 &&
          !(mode&(1ull<<17)) && uc() && (alias_inventory_efer()&2048));
#ifdef SRVROS_PRO121_IPI_VM
    setup_apic(1);
#endif
    publish(&channel.ack,1);
    for(uint64_t seq=2;;seq++){
#ifdef SRVROS_PRO121_IPI_VM
#ifdef SRVROS_PRO121_ACTIVE_VM
        run_worker(seq);
#else
        pro121_ipi_wait();
#endif
        CHECK(deliveries==seq-1 && !(reserved_guard_flags()&512));
#else
        await_seq(&channel.sent,seq);
        service(seq);
#endif
        enum operation op=channel.op;
        if(op==LEAVE_ROOT)CHECK(vmm_tlb_depart(channel.root,channel.generation));
        if(op==PARK)CHECK(vmm_tlb_offline());
#ifdef SRVROS_PRO121_PAIR_IPI_VM
        if(op==PAIR_SYNC)pair_returned(seq);
#endif
        publish(&channel.ack,seq);
#ifdef SRVROS_PRO121_PAIR_IPI_VM
        if(op==PAIR_SYNC)pair_hot_probe();
#endif
        if(op==PARK){
#ifdef SRVROS_PRO121_IPI_VM
            /* The APIC leaf shares the branch. CPU0 may now detach it.
             * No further interrupts or MMIO are possible after this point. */
            await_seq(&detached,1);
            write_cr3(kernel_cr3);
            CHECK(pro121_window_read(SLOT)==1 && pro121_window_read(IPI_VA)==1);
            publish(&flushed,1);
#endif
            for(;;)__asm__ volatile("cli; hlt");
        }
    }
}
static void start_peer(void){
#ifdef SRVROS_PRO121_ACTIVE_VM
    active_profile();
#endif
    struct limine_mp_response *r=mp.response;
    CHECK(r && !r->flags && !r->revision && !r->bsp_lapic_id && r->cpu_count==2 && r->cpus);
    struct limine_mp_info *p=r->cpus[0],*q=r->cpus[1];
    CHECK(p && q && p->processor_id!=q->processor_id && !p->goto_address && !q->goto_address &&
          (p->lapic_id|q->lapic_id)==1 && p->lapic_id!=q->lapic_id);
    if(!p->lapic_id)p=q;
    __asm__ volatile("sgdt %0; sidt %1":"=m"(guest_gdt),"=m"(guest_idt));
#ifdef SRVROS_PRO121_IPI_VM
    setup_apic(0);
#endif
    channel.sent=1;
    __atomic_store_n(&p->goto_address,secondary,__ATOMIC_RELEASE);
    await_seq(&channel.ack,1);
    trace("PASS CPU1 joined kernel root\n");
}
static uint64_t issue(enum operation op,bool delay){
    uint64_t n=acquire(&channel.sent);
    CHECK(acquire(&channel.ack)==n && n<10000);
    channel.op=op;
    channel.delay=delay;
    publish(&channel.sent,++n);
    return n;
}
static uint64_t submit(enum operation op,bool delay){
    uint64_t n=issue(op,delay);
#ifdef SRVROS_PRO121_IPI_VM
#ifdef SRVROS_PRO121_ACTIVE_VM
    await_seq(&pro121_work_ready,n);
#endif
    if(op==DROP_LEAF){
        /* Suppress the initial kick. Resubmit the unchanged request and
         * ensure the delayed delivery cannot authorize early reuse. */
        struct vmm_invalidation retry;
        CHECK(!reached(&channel.held,n,1000000) && vmm_tlb_pending(&retry));
        CHECK(retry.sequence==channel.sequence && retry.waiting==2);
        CHECK(vmm_try_unmap_user_page(retry.root,retry.address,retry.frame)==VMM_RETIRE_BUSY);
        CHECK(pmm_frame_has_tag(retry.frame,PMM_FRAME_USER));
    }
    if(n==3){
        CHECK(op==REVOKE && delay && !reached(&channel.held,n,1000000));
        CHECK(acquire(&channel.ack)==n-1 && !vmm_reserved_guard_close(&guard,&inventory,&detail));
        trace("PASS published request stayed pending without IPI\n");
    }
    notify_peer();
#ifdef SRVROS_PRO121_ACTIVE_VM
    if(op==ENTER_ROOT)compete(0);
#endif
#endif
    if(delay)await_seq(&channel.held,n);
    else await_seq(&channel.ack,n);
    return n;
}
static void remote_sample(void){
    channel.expected=scratch[0];
    submit(SAMPLE,false);
}
static void remote_revoke(void){
    bool delay=!serial || serial==4098;
    uint64_t n=submit(REVOKE,delay);
    if(delay){
        CHECK(acquire(&channel.ack)==n-1 && !vmm_reserved_guard_close(&guard,&inventory,&detail));
        CHECK(!inspect(request(0)) && reserved_guard.io_borrower==&serial);
        publish(&channel.resume,n);
        await_seq(&channel.ack,n);
    }
}
/* The guest also requires worker and channel quiescence before teardown. */
static bool retire_root(uint64_t root){
#ifdef SRVROS_PRO121_ACTIVE_VM
    if(!writers_drained(root))return false;
#endif
    if(!root || root!=channel.root || acquire(&channel.ack)!=acquire(&channel.sent) ||
       channel.observed!=kernel_cr3 || read_cr3()!=kernel_cr3 || channel.op!=LEAVE_ROOT ||
       !find_address_space_record(root))return false;
#ifdef SRVROS_PRO121_ACTIVE_VM
    close_writers(root);
#endif
    vmm_destroy_address_space(root);
    channel.root=0;
    return !find_address_space_record(root) && pmm_frame_has_tag(root,PMM_FRAME_FREE);
}
extern volatile struct limine_executable_cmdline_request executable_cmdline_request;
static void peer_teardown(void){
    CHECK(executable_cmdline_request.response && executable_cmdline_request.response->cmdline);
    const char *args=executable_cmdline_request.response->cmdline;
    const char lost[]="lost-ack";
    bool inject=*args!=0;
#ifdef SRVROS_PRO121_IPI_VM
    const char missing[]="lost-ipi";
    bool drop=inject;
    for(unsigned j=0;drop && j<sizeof(missing);j++)drop=args[j]==missing[j];
    if(drop)inject=false;
#endif
#ifdef SRVROS_PRO121_ACTIVE_VM
    const char stalled[]="lost-writer";
    bool lose=inject;
    for(unsigned j=0;lose && j<sizeof(stalled);j++)lose=args[j]==stalled[j];
    if(lose)inject=false;
    const char drift[]="writer-drift";
    race.drift=inject;
    for(unsigned j=0;race.drift && j<sizeof(drift);j++)race.drift=args[j]==drift[j];
    if(race.drift)inject=false;
#endif
    if(inject){
        for(unsigned j=0;j<sizeof(lost);j++)CHECK(args[j]==lost[j]);
    }
    CHECK(acquire(&channel.ack)==1+2*4099+PAIR_EXTRA_IPIS);
    trace("PASS CPU1 4099 reads and 4099 invalidation faults, delayed guard close refused\n");
    uint64_t free=pmm_free_frames();
    for(unsigned i=0;i<2;i++){
        uint64_t root;
        struct vmm_invalidation request;
        uint64_t user=pmm_alloc_frame_tagged(PMM_FRAME_USER);
        uint64_t shared=pmm_alloc_frame_tagged(PMM_FRAME_GENERAL);
        CHECK(user && shared);
        *(uint64_t *)pmm_phys_to_virt(user)=42;
        *(uint64_t *)pmm_phys_to_virt(shared)=73;
        CHECK(vmm_create_address_space(&root));
        CHECK(vmm_map_page_in_space(root,PRIVATE_VA,user,VMM_PAGE_NO_EXECUTE));
        CHECK(vmm_map_page(OTHER,shared,RW));
        channel.generation=vmm_root_generation(root);
        CHECK(channel.generation);
        channel.root=root;
#ifdef SRVROS_PRO121_ACTIVE_VM
        open_writers(root,i+1,lose);
#endif
        submit(ENTER_ROOT,false);
#ifdef SRVROS_PRO121_ACTIVE_VM
        CHECK(writers_drained(root) && !begin_write(0,acquire(&race.state)&~(uint64_t)DRAINING));
        trace("PASS 64 competing maps, stale retry, protection, removal and writer drain\n");
        /* Require live CPU1 execution in this root before CPU0 unmaps. */
        await_seq(&pro121_work_ready,acquire(&channel.sent)+1);
#endif
        CHECK(channel.observed==root && !retire_root(root));
        CHECK(vmm_try_destroy_address_space(root)==VMM_RETIRE_BUSY);
        CHECK(!vmm_unmap_page_in_space(root,PRIVATE_VA,NULL) && !vmm_protect_page_in_space(root,PRIVATE_VA,RW));
        CHECK(!vmm_unmap_page(OTHER,NULL));
        CHECK(vmm_try_unmap_user_page(root,PRIVATE_VA,user)==VMM_RETIRE_BUSY);
        CHECK(vmm_tlb_pending(&request) && request.waiting==2 && request.root==root &&
              request.generation==channel.generation && request.frame==user);
        channel.sequence=request.sequence;
        CHECK(!vmm_map_page_in_space(root,PRIVATE_VA,frames[3],RW));
        CHECK(!vmm_map_page_in_space(root,PRIVATE_VA+4096,user,RW));
        uint64_t held=pmm_free_frames();
#ifdef SRVROS_PRO121_IPI_VM
        if(drop){
            /* Publish the invalidation after unmapping, but suppress its
             * doorbell. The previous acknowledgement must not release it. */
            uint64_t n=issue(DROP_LEAF,false);
            CHECK(!reached(&channel.ack,n,1000000) && acquire(&channel.ack)==n-1);
            CHECK(!retire_root(root) && channel.observed==root && find_address_space_record(root));
            CHECK(pmm_frame_has_tag(root,PMM_FRAME_PAGE_TABLE) && pmm_free_frames()==held);
            stop(18,"REFUSED missing invalidation IPI, root retained\n");
        }
#endif
        for(enum operation op=DROP_LEAF;op<=LEAVE_ROOT;op++){
            if(op==LEAVE_ROOT){
                CHECK(vmm_try_unmap_shared_page(OTHER,shared)==VMM_RETIRE_BUSY);
                CHECK(vmm_tlb_pending(&request) && request.waiting==2 &&
                      request.sequence>channel.sequence && request.root==kernel_cr3 &&
                      request.frame==shared && !vmm_map_page(OTHER,frames[3],RW));
                channel.sequence=request.sequence;
            }
            uint64_t n=submit(op,true);
            CHECK(vmm_tlb_pending(&request) && request.waiting==2 &&
                  !vmm_tlb_flush(channel.sequence) && vmm_try_destroy_address_space(root)==VMM_RETIRE_BUSY);
            CHECK(pmm_frame_has_tag(user,PMM_FRAME_USER) && pmm_frame_has_tag(shared,PMM_FRAME_GENERAL));
            CHECK(acquire(&channel.ack)==n-1 && !retire_root(root));
            CHECK(find_address_space_record(root) && pmm_frame_has_tag(root,PMM_FRAME_PAGE_TABLE) &&
                  pmm_free_frames()==held);
            if(inject && op==LEAVE_ROOT){
                /* Leave CPU1 waiting in the old root. Never free or resume. */
                CHECK(!reached(&channel.ack,n,1000000) && !retire_root(root));
                CHECK(channel.observed==root && find_address_space_record(root) &&
                      pmm_frame_has_tag(root,PMM_FRAME_PAGE_TABLE) && pmm_free_frames()==held);
                stop(18,"REFUSED missing departure ack, root retained\n");
            }
            publish(&channel.resume,n);
#ifdef SRVROS_PRO121_ACTIVE_VM
            if(op==LEAVE_ROOT){
                await_seq(&returned_seq,n);
                CHECK(channel.observed==kernel_cr3 && acquire(&channel.ack)==n-1 &&
                      !retire_root(root) && find_address_space_record(root) && pmm_free_frames()==held);
                CHECK(vmm_try_destroy_address_space(root)==VMM_RETIRE_BUSY);
                publish(&allow_ack,n);
            }
#endif
            await_seq(&channel.ack,n);
            CHECK(vmm_tlb_pending(&request) && !request.waiting && request.sequence==channel.sequence);
            if(op==DROP_LEAF){
                CHECK(channel.observed==root && !retire_root(root));
                CHECK(vmm_try_unmap_user_page(root,PRIVATE_VA,shared)==VMM_RETIRE_MISMATCH);
                CHECK(vmm_try_unmap_user_page(root,PRIVATE_VA,user)==VMM_RETIRED);
            }else CHECK(vmm_try_unmap_shared_page(OTHER,shared)==VMM_RETIRED);
            CHECK(!vmm_tlb_pending(&request) && !reserved_mutations);
        }
        pmm_free_frame(user);
        pmm_free_frame(shared);
        CHECK(retire_root(root) && !retire_root(root) && pmm_free_frames()==free);
    }
#ifdef SRVROS_PRO121_IPI_VM
    submit(PARK,false);
    CHECK(deliveries==8205+PAIR_EXTRA_IPIS && channel.observed==kernel_cr3);
#ifdef SRVROS_PRO121_ACTIVE_VM
    CHECK(recovery.interrupts==18 && !recovery.phase && !acquire(&recovery.cancel));
    CHECK(runs[0]==4103 && runs[1]==4102 && returned_seq==8205 && allow_ack==8205);
    trace("PASS 8205 channel IPIs plus 18 writer IPIs, EOI and interrupt returns verified\n");
    trace("PASS 4103/4102 CPU1 workloads, GPR and FX state, two post-return teardown refusals\n");
#elif defined(SRVROS_PRO121_PAIR_IPI_VM)
    trace("PASS 8213 IPIs, EOI and interrupt returns before acknowledgement\n");
#else
    trace("PASS 8205 IPIs, EOI and interrupt returns before acknowledgement\n");
#endif
#endif
    trace("PASS private and shared TLB invalidation, delayed reuse, duplicate and stale delivery refused\n");
    trace("PASS 2 remote roots, delayed invalidation and departure, teardown and frame recovery\n");
}

/* The parent entry is already absent. Flush paging-structure caches
 * on the peer before any of the detached table frames can be reused. */
static void flush_detached_branch(void){
    CHECK(!*top && !channel.root);
#ifdef SRVROS_PRO121_IPI_VM
    publish(&detached,1);
    await_seq(&flushed,1);
#else
    submit(PARK,false);
#endif
    CHECK(channel.observed==kernel_cr3);
    trace("PASS CPU1 flushed detached branch before reclamation\n");
}
