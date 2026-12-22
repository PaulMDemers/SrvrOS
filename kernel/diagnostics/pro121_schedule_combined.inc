/* Synthetic Q35 only. IRQ14 is masked at the PIC. Vector 46 reuses the
 * ordinary kernel interrupt entry and trap-return path for a local IPI. */
#include "../src/arch/x86_64/descriptor_tables.h"
__attribute__((used,section(".limine_requests")))
static volatile struct limine_mp_request combined_mp={.id=LIMINE_MP_REQUEST_ID};
static struct descriptor_pointer shared_idt;
extern bool window_bind_loan(uint64_t,uint64_t,uint64_t);
extern bool window_release_loan(uint64_t,uint64_t,uint64_t);
extern bool window_cancel_loan(uint64_t,uint64_t,uint64_t);
extern bool window_loan_cancelled(void);
enum command { CHECK_GUARD, COMPETE, OVERLAP, ATTACH, INVALIDATE, DEPART, PARK };
static struct {
    uint64_t ready,sent,handled,returned,start,arrived,quiescent,detached,parked;
    uint64_t generation,sequence,scratch,frame,worker_id;
    uint64_t cancel,unwound;
    unsigned ticks,ipis,allocations,resumed,replaced;
    enum command op;
    bool won;
} job;
static uint64_t load_seq(uint64_t *slot) {
    return __atomic_load_n(slot,__ATOMIC_ACQUIRE);
}
static void post_seq(uint64_t *slot,uint64_t value) {
    __atomic_store_n(slot,value,__ATOMIC_RELEASE);
}
static void wait_seq(uint64_t *slot,uint64_t value) {
    for(unsigned i=0;i<100000000;i++) {
        if(load_seq(slot)==value)return;
        __asm__ volatile("pause");
    }
    stop(17,"FAIL combined CPU rendezvous, resources retained\n");
}
static void preempt_loan(void) {
    unsigned ticks=job.ticks;
    uint64_t id=scheduler_current_thread_id(),before=scheduler_preemptions();
    CHECK(id==job.worker_id && read_cr3()==peer_root && !(ticks&1));
    arm();
    for(unsigned wake=0;job.ticks!=ticks+2;wake++) {
        CHECK(wake<8);
        __asm__ volatile("sti; hlt; cli":::"memory");
    }
    CHECK(scheduler_preemptions()==before+1 && scheduler_current_thread_id()==id &&
          read_cr3()==peer_root && vmm_root_pinned(peer_root,job.generation));
}
/* Stop the secondary writer after allocating one private table. Neither
 * the PMM lock nor the publication lock may be held across this pause. */
extern uint64_t __real_pmm_alloc_frames_above_tagged(uint64_t,uint64_t,enum pmm_frame_tag);
uint64_t __wrap_pmm_alloc_frames_above_tagged(uint64_t count,uint64_t low,enum pmm_frame_tag tag) {
    if(guest_cpu() && job.op==OVERLAP && tag==PMM_FRAME_PAGE_TABLE) {
        CHECK(count==1 && tag==PMM_FRAME_PAGE_TABLE && low==VMM_PAGE_TABLE_MIN_PHYSICAL);
        if(++job.allocations==2)preempt_loan();
        uint64_t frame=__real_pmm_alloc_frames_above_tagged(count,low,tag);
        CHECK(frame);
        return frame;
    }
    return __real_pmm_alloc_frames_above_tagged(count,low,tag);
}
static void await_icr(void) {
    for(unsigned i=0;i<1000000;i++) {
        if(!(apic[0x300/4]&(1u<<12)))return;
        __asm__ volatile("pause");
    }
    stop(17,"FAIL combined ICR timeout\n");
}
static uint64_t kick(enum command op) {
    uint64_t n=load_seq(&job.sent)+1;
    wait_seq(&job.ready,n);
    CHECK(!guest_cpu() && apic[0x20/4]==0 && load_seq(&job.returned)==n-1);
    job.op=op;
    post_seq(&job.sent,n);
    await_icr();
    __asm__ volatile("mfence":::"memory");
    apic[0x310/4]=1u<<24;
    apic[0x300/4]=(1u<<14)|46;
    await_icr();
    return n;
}
static void command(enum command op) {
    uint64_t n=kick(op);
    wait_seq(&job.returned,n);
}
void combined_local_irq(uint64_t vector) {
    CHECK(guest_cpu()==1 && apic[0x20/4]==1u<<24 && !(reserved_guard_flags()&512) &&
          scheduler_current_thread_id()==job.worker_id);
    if(vector==32) {
        CHECK(job.ticks<22 && (apic[0x110/4]&1));
        if(++job.ticks&1)arm();
        else apic[0x320/4]=1u<<16;
        return;
    }
    uint64_t n=load_seq(&job.sent);
    CHECK(vector==46 && (apic[0x110/4]&(1u<<14)) && n==load_seq(&job.handled)+1 && n==load_seq(&job.ready));
    if(job.op==INVALIDATE) {
        CHECK(read_cr3()==(job.unwound ? kernel_cr3 : peer_root) && !vmm_tlb_flush(job.sequence-1));
        CHECK(vmm_tlb_flush(job.sequence) && !vmm_tlb_flush(job.sequence));
    }
    ++job.ipis;
    post_seq(&job.handled,n);
}
static void secondary_worker(void *unused) {
    (void)unused;
    CHECK(guest_cpu()==1 && scheduler_current_thread_id()==job.worker_id);
    if(!job.replaced) {
        arm();
        for(unsigned i=0;i<2;i++)__asm__ volatile("sti; hlt; cli":::"memory");
        CHECK(job.ticks==2 && scheduler_preemptions()==1 && window_switches()==3);
    }
    CHECK(!window_loan_cancelled());
    for(uint64_t n=load_seq(&job.returned)+1;;n++) {
        post_seq(&job.ready,n);
        /* HLT can resume without a command. Test the sequence with IF
         * clear and let STI's interrupt shadow cover the next HLT. */
        for(unsigned wake=0;load_seq(&job.handled)!=n;wake++) {
            CHECK(wake<8 && load_seq(&job.handled)==n-1);
            __asm__ volatile("sti; hlt; cli":::"memory");
            CHECK(scheduler_current_thread_id()==job.worker_id);
            if(load_seq(&job.handled)!=n)trace("CPU1 wake without command, still waiting\n");
        }
        CHECK(load_seq(&job.sent)==n);
        switch(job.op) {
        case CHECK_GUARD:
            CHECK(read_cr3()==kernel_cr3 && !vmm_tlb_online());
            CHECK(!vmm_map_page_in_space(kernel_cr3,SLOT,frames[3],RW));
            break;
        case COMPETE:
            post_seq(&job.arrived,n);
            wait_seq(&job.start,n);
            job.won=vmm_map_page_in_space(job.scratch,0x200000,job.frame,RW);
            break;
        case OVERLAP:
            job.allocations=0;
            if(!vmm_map_page_in_space(job.scratch,0x200000,frames[3],RW)){
                CHECK(job.allocations==3 && window_loan_cancelled() && job.cancel==n);
                CHECK(!find_address_space_record(job.scratch)->pins && reserved_mutations==1);
                job.unwound=n;
                scheduler_exit_current();
                CHECK(false);
            }
            CHECK(!window_loan_cancelled() && job.allocations==3);
            job.resumed++;
            break;
        case ATTACH:
            CHECK(vmm_tlb_online() && vmm_tlb_enter(peer_root,job.generation));
            CHECK(window_bind_loan(job.worker_id,peer_root,job.generation));
            CHECK(read_cr3()==peer_root);
            /* Populate actual translations for every remaining user page. */
            struct private_page pages[PRIVATE_LIMIT];
            unsigned count;
            CHECK(image_records(peer_root,pages,&count) && count);
            for(unsigned i=0;i<count;i++)
                CHECK(*(volatile uint64_t *)pages[i].va==*(volatile uint64_t *)pmm_phys_to_virt(pages[i].pa));
            break;
        case INVALIDATE:
            CHECK(read_cr3()==(job.unwound ? kernel_cr3 : peer_root));
            break;
        case DEPART:
            write_cr3(kernel_cr3);
            if(!job.unwound)CHECK(window_release_loan(job.worker_id,peer_root,job.generation));
            CHECK(vmm_tlb_depart(peer_root,job.generation) && vmm_tlb_offline());
            job.unwound=0;
            break;
        case PARK:
            CHECK(read_cr3()==kernel_cr3 && job.ticks==22 && job.ipis==n);
            post_seq(&job.returned,n);
            return;
        }
        post_seq(&job.returned,n);
    }
}
static void combined_secondary(struct limine_mp_info *cpu) {
    __asm__ volatile("cli; cld":::"memory");
    uint64_t mode=alias_inventory_cr4()|0x600,wp=(cr0()&~12ull)|65538;
    __asm__ volatile("mov %0,%%cr4; mov %1,%%cr0"::"r"(mode),"r"(wp):"memory");
    CHECK(guest_cpu()==1 && cpu->lapic_id==1 && read_cr3()==kernel_cr3 && !(mode&(1ull<<17)));
    gdt_init();
    __asm__ volatile("lidt %0"::"m"(shared_idt):"memory");
    CHECK(apic[0x20/4]==1u<<24);
    apic[0x320/4]=apic[0x350/4]=apic[0x360/4]=1u<<16;
    apic[0x80/4]=0;
    apic[0xf0/4]=0x1ff;
    scheduler_init();
    CHECK(scheduler_current_thread_id()==((1ull<<63)|1));
    job.worker_id=window_spawn(secondary_worker,kernel_cr3);
    CHECK(job.worker_id==((1ull<<63)|2));
    scheduler_yield();
    CHECK(job.ticks==2 && scheduler_preemptions()==1 && window_switches()==2);
    for(;;){
        scheduler_yield();
        CHECK(read_cr3()==kernel_cr3 && !(reserved_guard_flags()&512));
        if(job.op==PARK)break;
        CHECK(job.op==OVERLAP && job.ticks==scheduler_preemptions()*2);
        uint64_t n=load_seq(&job.handled);
        if(job.unwound){
            uint64_t old=job.worker_id;
            CHECK(job.unwound==n && job.cancel==n && !window_pinned(peer_root));
            CHECK(!vmm_tlb_depart(peer_root,job.generation) && window_reap(old));
            job.worker_id=window_spawn(secondary_worker,kernel_cr3);
            CHECK(job.worker_id>old && !window_reap(old));
            job.replaced++;
            post_seq(&job.returned,n);
            continue;
        }
        CHECK(window_stale_resume(peer_root) && !window_reap(job.worker_id));
        post_seq(&job.arrived,n);
        wait_seq(&job.start,n);
        CHECK(!window_cancel_loan(job.worker_id-1,peer_root,job.generation));
        CHECK(!window_cancel_loan(job.worker_id,peer_root,job.generation-1));
        if(job.cancel==n) {
            CHECK(window_cancel_loan(job.worker_id,peer_root,job.generation));
            CHECK(!window_cancel_loan(job.worker_id,peer_root,job.generation));
        }
    }
    CHECK(window_switches()==32 && scheduler_preemptions()==11 && window_reap(job.worker_id));
    /* No more interrupts or APIC references. Even a permanently parked
     * CPU must flush the detached branch before its tables are freed. */
    CHECK(!(reserved_guard_flags()&512) && read_cr3()==kernel_cr3);
    post_seq(&job.quiescent,1);
    wait_seq(&job.detached,1);
    CHECK(!*top);
    write_cr3(kernel_cr3);
    invlpg(TIMER_VA);
    post_seq(&job.parked,1);
    for(;;)__asm__ volatile("cli; hlt");
}
static uint64_t combined_baseline;
static void combined_start(void) {
    struct limine_mp_response *r=combined_mp.response;
    CHECK(r && !r->flags && !r->revision && r->cpu_count==2 && !r->bsp_lapic_id && r->cpus);
    struct limine_mp_info *p=r->cpus[0],*q=r->cpus[1];
    CHECK(p && q && p->processor_id!=q->processor_id && !p->goto_address && !q->goto_address &&
          (p->lapic_id|q->lapic_id)==1 && p->lapic_id!=q->lapic_id);
    if(!p->lapic_id)p=q;
    combined_baseline=pmm_free_frames();
    uint64_t switches=window_switches(),ticks=timer_irq_ticks,preempts=scheduler_preemptions();
    __asm__ volatile("sidt %0":"=m"(shared_idt));
    __atomic_store_n(&p->goto_address,combined_secondary,__ATOMIC_RELEASE);
    wait_seq(&job.ready,1);
    CHECK(window_owner() && window_switches()==switches && timer_irq_ticks==ticks &&
          scheduler_preemptions()==preempts && job.ticks==2);
    trace("PASS CPU1 local quantum, independent queues, CPU0 tick and identity preserved\n");
}
static void combined_finish(void) {
    command(PARK);
    wait_seq(&job.quiescent,1);
    CHECK(job.ipis==2*(1+16+4+10+2)+1 && job.resumed==6 && job.replaced==4);
    trace("PASS 10 borrowed-root preemptions, 6 commits, 4 cancellations and replacement flushes\n");
    trace("PASS 10 process removals overlapped private table construction, 67 CPU1 IPIs\n");
    CHECK(!online_cpus && !private_cpus && !pending.sequence && !reserved_mutations &&
          pmm_free_frames()==combined_baseline && window_owner());
    trace("PASS CPU1 switched back, worker stack released, frame baseline restored\n");
}
static void combined_detached(void) {
    CHECK(!*top && !online_cpus && !load_seq(&job.parked));
    post_seq(&job.detached,1);
    wait_seq(&job.parked,1);
    trace("PASS CPU1 flushed detached APIC branch before table reuse\n");
}
static void combined_race(void) {
    uint64_t baseline=pmm_free_frames();
    for(unsigned i=0;i<16;i++) {
        CHECK(vmm_create_address_space(&job.scratch));
        job.frame=pmm_alloc_frame_tagged(PMM_FRAME_GENERAL);
        CHECK(job.frame);
        uint64_t n=kick(COMPETE);
        wait_seq(&job.arrived,n);
        post_seq(&job.start,n);
        bool won=vmm_map_page_in_space(job.scratch,0x200000,frames[3],RW);
        wait_seq(&job.returned,n);
        uint64_t old;
        CHECK(won!=job.won && vmm_unmap_page_in_space(job.scratch,0x200000,&old));
        CHECK(old==(won?frames[3]:job.frame) && vmm_try_destroy_address_space(job.scratch)==VMM_RETIRED);
        pmm_free_frame(job.frame);
        CHECK(pmm_free_frames()==baseline);
    }
    trace("PASS 16 competing claims during pending process teardown\n");
}
static void remote_steps(unsigned count) {
    job.generation=vmm_root_generation(peer_root);
    CHECK(job.generation && !reserved_guard.owner && !window_pinned(peer_root));
    if(count==1) {
        /* Exercise ordinary unbinding independently of forced worker exit. */
        command(ATTACH);
        CHECK(find_address_space_record(peer_root)->pins==1);
        command(DEPART);
        CHECK(!find_address_space_record(peer_root)->pins && !online_cpus);
    }
    command(ATTACH);
    for(unsigned i=0;i<count;i++) {
        uint64_t free=pmm_free_frames();
        struct vmm_invalidation req;
        CHECK(vmm_create_address_space(&job.scratch));
        uint64_t n=kick(OVERLAP),old;
        wait_seq(&job.arrived,n);
        struct address_space_record *building=find_address_space_record(job.scratch);
        CHECK(building && building->pins==1 && !building->table_count && reserved_mutations==1);
        CHECK(vmm_try_destroy_address_space(job.scratch)==VMM_RETIRE_BUSY &&
              !vmm_virt_to_phys_in_space(job.scratch,0x200000,&old));
        CHECK(!image_step() && vmm_tlb_pending(&req) && req.waiting==2 &&
              req.root==peer_root && req.generation==job.generation && req.sequence>job.sequence);
        CHECK(!image_step() && reserved_mutations==2 && pmm_free_frames()+2==free &&
              pmm_frame_has_tag(req.frame,PMM_FRAME_USER));
        bool cancel=i+1==count;
        uint64_t worker_before=job.worker_id;
        CHECK(find_address_space_record(peer_root)->pins==1);
        if(cancel)job.cancel=n;
        post_seq(&job.start,n);
        wait_seq(&job.returned,n);
        CHECK(!building->pins && reserved_mutations==1);
        if(cancel) {
            CHECK(job.worker_id>worker_before && job.unwound==n && !building->table_count);
            CHECK(!vmm_virt_to_phys_in_space(job.scratch,0x200000,&old));
            CHECK(!find_address_space_record(peer_root)->pins && pmm_free_frames()+1==free);
        } else {
            CHECK(job.worker_id==worker_before && building->table_count==3);
            CHECK(vmm_unmap_page_in_space(job.scratch,0x200000,&old) && old==frames[3]);
        }
        CHECK(vmm_try_destroy_address_space(job.scratch)==VMM_RETIRED && pmm_free_frames()==free);
        CHECK(vmm_tlb_pending(&req) && req.waiting==2 && pmm_frame_has_tag(req.frame,PMM_FRAME_USER));
        CHECK(vmm_try_destroy_address_space(peer_root)==VMM_RETIRE_BUSY);
        job.sequence=req.sequence;
        command(INVALIDATE);
        CHECK(vmm_tlb_pending(&req) && !req.waiting && pmm_free_frames()==free);
        CHECK(image_step() && !vmm_tlb_pending(&req) && pmm_free_frames()==free+1 && twin());
    }
    command(DEPART);
    CHECK(!find_address_space_record(peer_root)->remote && !online_cpus);
}
