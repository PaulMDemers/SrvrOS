/* CPU1's writer runs inside the unacknowledged ENTER_ROOT operation.
 * Additional IPIs suspend its interrupt frame on the worker stack. */
static struct {
    uint64_t phase,suspended,resume,cancel,interrupts;
} recovery;

static bool writer_interrupt(void){
    if(!recovery.phase)return false;
    CHECK(channel.op==ENTER_ROOT && read_cr3()==race.root &&
          acquire(&channel.ack)+1==active_seq && deliveries==active_seq-1 &&
          acquire(&pro121_work_ready)==recovery.phase);
    apic[0xb0/4]=0;
    CHECK(!(apic[(0x100+16*(IPI_VECTOR/32))/4]&(1u<<(IPI_VECTOR%32))));
    ++recovery.interrupts;
    scheduler_context_switch(&contexts[selected],&dispatcher);
    CHECK(acquire(&recovery.resume)==recovery.phase && read_cr3()==race.root);
    return true;
}
static bool live_writer(uint64_t ticket,uint64_t flags){
    uint64_t entry,size;
    return acquire(&race.state)==(ticket|2) && read_cr3()==race.root &&
        vmm_entry_for_address(race.root,RACE_VA,&entry,&size) && size==4096 &&
        (entry&~96ull)==(race.extra|flags|VMM_PAGE_PRESENT);
}
static bool request_cancel(uint64_t ticket){
    uint64_t empty=0;
    return acquire(&race.state)==(ticket|2) &&
        __atomic_compare_exchange_n(&recovery.cancel,&empty,ticket,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}
static bool undo_cancelled(uint64_t ticket){
    uint64_t removed;
    if(acquire(&recovery.cancel)!=ticket || !live_writer(ticket,VMM_PAGE_NO_EXECUTE))return false;
    CHECK(vmm_unmap_page_in_space(race.root,RACE_VA,&removed) && removed==race.extra);
    return true;
}
static void interrupt_writer(uint64_t ticket,unsigned stage,uint64_t cancellation){
    recovery.phase=ticket+stage;
    uint64_t fault,after;
    __asm__ volatile("mov %%cr2,%0":"=r"(fault));
    CHECK(pro121_active_work(recovery.phase) && !(reserved_guard_flags()&512));
    __asm__ volatile("mov %%cr2,%0":"=r"(after));
    CHECK(fault==after && pro121_saved_r10==0x70a && !memcmp(pro121_fx_before,pro121_fx_after,416));
    CHECK(acquire(&recovery.cancel)==cancellation && acquire(&race.state)==(ticket|2) &&
          acquire(&recovery.resume)==recovery.phase && stacks[selected][0]==0x121000+selected);
    recovery.phase=0;
}
static void suspend_writer(uint64_t ticket,unsigned stage){
    interrupt_writer(ticket,stage,stage?ticket:0);
}
static void publication_pause(uint64_t ticket,unsigned stage){
    interrupt_writer(ticket,stage,0);
}
static void resume_writer(unsigned id){
    uint64_t token=recovery.phase,pa;
    CHECK(selected==id && contexts[id].rsp>(uintptr_t)stacks[id] &&
          contexts[id].rsp<(uintptr_t)&stacks[id][4096]);
    CHECK(!begin_write(1,token&~7ull) && !retire_root(race.root));
    publish(&recovery.suspended,token);
    await_seq(&recovery.resume,token);
    if(race.drift && (token&7)==2){
        /* Negative boot only. Substitute another guest-owned frame after
         * CPU0's checks, before the interrupted writer can run again. */
        CHECK(vmm_unmap_page_in_space(race.root,RACE_VA,&pa) && pa==race.extra);
        CHECK(vmm_map_page_in_space(race.root,RACE_VA,frames[3],VMM_PAGE_NO_EXECUTE));
    }
    scheduler_context_switch(&dispatcher,&contexts[id]);
}
static void recover_writer(unsigned cpu,uint64_t ticket,uint64_t *step){
    uint64_t root=race.root,pa;
    if(cpu){
        CHECK(begin_write(1,ticket) && !acquire(&recovery.cancel));
        /* A stale cancellation cannot stop the admitted writer. */
        suspend_writer(ticket,0);
        CHECK(!vmm_virt_to_phys_in_space(root,RACE_VA,&pa));
        CHECK(vmm_map_page_in_space(root,RACE_VA,race.extra,RW));
        CHECK(*(volatile uint64_t *)RACE_VA==43);
        suspend_writer(ticket,1);
        CHECK(live_writer(ticket,RW));
        CHECK(vmm_protect_page_in_space(root,RACE_VA,VMM_PAGE_NO_EXECUTE));
        CHECK(pro121_window_write(RACE_VA)==1);
        suspend_writer(ticket,2);
        if(!undo_cancelled(ticket)){
            CHECK(race.drift && acquire(&race.state)==(ticket|2) && !retire_root(root));
            CHECK(vmm_virt_to_phys_in_space(root,RACE_VA,&pa) && pa==frames[3] &&
                  *(volatile uint64_t *)RACE_VA==42);
            stop(18,"REFUSED recovery drift, replacement and root retained\n");
        }
        CHECK(!race.drift && pro121_window_read(RACE_VA)==1);
        suspend_writer(ticket,3);
        CHECK(!vmm_virt_to_phys_in_space(root,RACE_VA,&pa) && !undo_cancelled(ticket));
        publish(&pro121_work_ready,active_seq);
        end_write(1,ticket);
    }else{
        uint64_t free=pmm_free_frames();
        for(unsigned stage=0;stage<=3;stage++){
            uint64_t token=ticket+stage;
            await_seq(&pro121_work_ready,token);
            notify_peer();
            await_seq(&recovery.suspended,token);
            CHECK(!begin_write(0,ticket) && !retire_root(root) && acquire(&race.state)==(ticket|2));
            CHECK(acquire(&channel.ack)+1==acquire(&channel.sent) && pmm_free_frames()==free);
            CHECK(!request_cancel(ticket-REVISION));
            if(stage==1)CHECK(request_cancel(ticket));
            if(stage)CHECK(!request_cancel(ticket));
            bool present=vmm_virt_to_phys_in_space(root,RACE_VA,&pa);
            if(stage==0 || stage==3)CHECK(!present);
            else CHECK(present && pa==race.extra);
            publish(&recovery.resume,token);
        }
    }
    rendezvous(cpu,step);
    if(!cpu){
        CHECK(!begin_write(0,ticket) && begin_write(0,ticket+REVISION));
        CHECK(vmm_map_page_in_space(root,RACE_VA,frames[3],RW));
    }
    rendezvous(cpu,step);
    if(cpu){
        invlpg(RACE_VA);
        CHECK(!undo_cancelled(ticket) && *(volatile uint64_t *)RACE_VA==42);
    }
    rendezvous(cpu,step);
    if(!cpu){
        CHECK(vmm_unmap_page_in_space(root,RACE_VA,&pa) && pa==frames[3]);
        end_write(0,ticket+REVISION);
        publish(&recovery.cancel,0);
        trace("PASS four writer preemptions, cancellation, rollback and replacement retry\n");
    }
    rendezvous(cpu,step);
    if(cpu){
        invlpg(RACE_VA);
        CHECK(pro121_window_read(RACE_VA)==1);
    }
    rendezvous(cpu,step);
}
