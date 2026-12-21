/* VM-only. Each CPU builds through the normal mapping path in its own
 * registered, never-loaded root. Publish only an entire prepared branch.
 * CPU0 alone changes the root registry and frees detached tables. */
#define BRANCH_VA ((1ull<<39)+0x40201000ull)
static struct {
    uint64_t root[2],lock,free,tags,base,arrivals,pause_ticket;
    unsigned fail[2],calls[2];
    bool armed,ok[2];
} batch;

extern uint64_t __real_pmm_alloc_frames_above_tagged(uint64_t,uint64_t,enum pmm_frame_tag);
uint64_t __wrap_pmm_alloc_frames_above_tagged(uint64_t n,uint64_t low,enum pmm_frame_tag tag){
    if(!batch.armed)return __real_pmm_alloc_frames_above_tagged(n,low,tag);
    unsigned cpu=read_cr3()!=kernel_cr3;
    CHECK(n==1 && low==VMM_PAGE_TABLE_MIN_PHYSICAL && tag==PMM_FRAME_PAGE_TABLE &&
          (!cpu || read_cr3()==race.root));
    unsigned attempt=++batch.calls[cpu];
    CHECK(attempt<=3);
    if(attempt==1){
        /* Both CPUs must reach the hook inside map_page_in_space before
         * either can allocate or receive an injected failure. */
        CHECK(__atomic_add_fetch(&batch.arrivals,1,__ATOMIC_ACQ_REL)<=2);
        await_seq(&batch.arrivals,2);
    }
    if(attempt==batch.fail[cpu]){
        if(cpu && attempt==3 && batch.pause_ticket)publication_pause(batch.pause_ticket,0);
        return 0;
    }
    /* The PMM's local IRQ exclusion cannot serialize two bitmap users. */
    for(unsigned i=0;i<100000000;i++){
        if(!__atomic_exchange_n(&batch.lock,1,__ATOMIC_ACQUIRE)){
            uint64_t frame=__real_pmm_alloc_frames_above_tagged(n,low,tag);
            publish(&batch.lock,0);
            CHECK(frame);
            return frame;
        }
        __asm__ volatile("pause");
    }
    stop(17,"FAIL allocation lock timeout\n");
}
static uint64_t *branch_slot(uint64_t root){
    return (uint64_t *)pmm_phys_to_virt(root)+pml4_index(BRANCH_VA);
}
static void start_batch(unsigned round,uint64_t ticket){
    struct address_space_record *target=find_address_space_record(race.root);
    CHECK(target && !*branch_slot(race.root) && !batch.armed && !acquire(&batch.lock));
    batch.arrivals=0;
    batch.pause_ticket=round==2?ticket:0;
    batch.base=target->table_count;
    batch.free=pmm_free_frames();
    batch.tags=pmm_tagged_frames(PMM_FRAME_PAGE_TABLE);
    for(unsigned i=0;i<2;i++){
        CHECK(vmm_create_address_space(&batch.root[i]) && !*branch_slot(batch.root[i]));
        batch.calls[i]=0;
        /* Both fail, then CPU0 alone, then CPU1 alone, at every depth. */
        batch.fail[i]=(round<3 || round/3==i+1)?1+round%3:0;
    }
    batch.armed=true;
}
static void check_candidates(void){
    CHECK(!acquire(&batch.lock) && acquire(&batch.arrivals)==2 && !reserved_mutations);
    batch.armed=false;
    uint64_t count=2;
    for(unsigned i=0;i<2;i++){
        struct address_space_record *r=find_address_space_record(batch.root[i]);
        CHECK(r && batch.ok[i]==!batch.fail[i] && batch.calls[i]==(batch.fail[i]?batch.fail[i]:3));
        CHECK(r->table_count==(batch.fail[i]?batch.fail[i]-1:3));
        count+=r->table_count;
        for(unsigned j=0;j<r->table_count;j++){
            CHECK(pmm_frame_has_tag(r->tables[j],PMM_FRAME_PAGE_TABLE));
            for(unsigned k=0;k<=i;k++){
                struct address_space_record *other=find_address_space_record(batch.root[k]);
                for(unsigned l=0;l<(k==i?j:other->table_count);l++)CHECK(other->tables[l]!=r->tables[j]);
            }
        }
    }
    CHECK(pmm_free_frames()+count==batch.free && !*branch_slot(race.root));
}
static void observe_partial_failure(uint64_t ticket){
    await_seq(&pro121_work_ready,ticket);
    notify_peer();
    await_seq(&recovery.suspended,ticket);
    struct address_space_record *r=find_address_space_record(batch.root[1]);
    CHECK(r && r->table_count==2 && acquire(&race.state)==(ticket|2));
    CHECK(!acquire(&batch.lock) && __atomic_load_n(&reserved_mutations,__ATOMIC_ACQUIRE)==1);
    CHECK((*branch_slot(r->root)&PAGE_MASK)==r->tables[0]);
    uint64_t *pdpt=pmm_phys_to_virt(r->tables[0]),*pd=pmm_phys_to_virt(r->tables[1]);
    CHECK((pdpt[pdpt_index(BRANCH_VA)]&PAGE_MASK)==r->tables[1] && !pd[pd_index(BRANCH_VA)]);
    CHECK(!*branch_slot(race.root) && !begin_write(0,ticket) && !retire_root(race.root));
    publish(&recovery.resume,ticket);
}
static void observe_publication(uint64_t ticket,unsigned stage,bool visible){
    uint64_t token=ticket+stage,pa;
    await_seq(&pro121_work_ready,token);
    notify_peer();
    await_seq(&recovery.suspended,token);
    CHECK(acquire(&race.state)==(ticket|2) && !begin_write(0,ticket) && !retire_root(race.root));
    bool mapped=vmm_virt_to_phys_in_space(race.root,BRANCH_VA,&pa);
    CHECK(visible?(mapped && pa==race.extra):(!mapped && !*branch_slot(race.root)));
    CHECK(find_address_space_record(race.root)->table_count==batch.base+(stage==0?2:3));
    publish(&recovery.resume,token);
}
static void install_branch(unsigned cpu,unsigned round,uint64_t ticket){
    struct address_space_record *src=find_address_space_record(batch.root[cpu]);
    struct address_space_record *dst=find_address_space_record(race.root);
    CHECK(src && dst && src->table_count==3 && dst->table_count==batch.base);
    uint64_t *source=branch_slot(batch.root[cpu]),entry=*source;
    CHECK((entry&PAGE_MASK)==src->tables[0]);
    /* Reserve destination tracking first. A failed third reservation
     * leaves the inactive staging root as sole owner of all frames. */
    for(unsigned i=0;i<3;i++){
        if(i==2 && round>=10){
            publication_pause(ticket,0);
            if(round==10){
                while(dst->table_count>batch.base)dst->tables[--dst->table_count]=0;
                CHECK(*source==entry && !*branch_slot(race.root));
                return;
            }
        }
        CHECK(track_page_table(race.root,src->tables[i]));
    }
    if(round==11)publication_pause(ticket,1);
    *source=0;
    src->table_count=0;
    uint64_t absent=0;
    CHECK(__atomic_compare_exchange_n(branch_slot(race.root),&absent,entry,false,
                                      __ATOMIC_RELEASE,__ATOMIC_RELAXED));
    if(round==11)publication_pause(ticket,2);
}
static void allocation_trial(unsigned cpu,uint64_t ticket,uint64_t *step){
    for(unsigned round=0;round<ALLOC_ROUNDS;round++,ticket+=REVISION){
        if(!cpu)start_batch(round,ticket);
        rendezvous(cpu,step);
        if(cpu && round==2)CHECK(begin_write(1,ticket));
        batch.ok[cpu]=vmm_map_page_in_space(batch.root[cpu],BRANCH_VA,
            cpu?race.extra:frames[3],VMM_PAGE_NO_EXECUTE);
        if(!cpu && round==2)observe_partial_failure(ticket);
        rendezvous(cpu,step);
        if(!cpu)check_candidates();
        rendezvous(cpu,step);
        /* In round 2 CPU1 already owns the lease across the allocator IPI.
         * In the final two rounds it must also win publication. */
        bool eligible=round<3?!cpu:round>=10?cpu:batch.ok[cpu];
        bool won=round==2?cpu:(eligible && begin_write(cpu,ticket));
        rendezvous(cpu,step);
        unsigned owner=won?cpu:cpu^1;
        CHECK(acquire(&race.state)==(ticket|(owner+1)));
        if(won && batch.ok[cpu])install_branch(cpu,round,ticket);
        if(!cpu && round>=10){
            observe_publication(ticket,0,false);
            if(round==11){
                observe_publication(ticket,1,false);
                observe_publication(ticket,2,true);
            }
        }
        rendezvous(cpu,step);
        bool visible=round>=3 && round!=10;
        struct address_space_record *dst=find_address_space_record(race.root);
        CHECK(dst->table_count==batch.base+(visible?3:0));
        if(!cpu){
            /* Destroy both temporary roots before testing the winning leaf. */
            for(unsigned i=0;i<2;i++){
                vmm_destroy_address_space(batch.root[i]);
                CHECK(!find_address_space_record(batch.root[i]));
            }
            CHECK(pmm_free_frames()+(visible?3:0)==batch.free);
        }
        rendezvous(cpu,step);
        if(cpu){
            invlpg(BRANCH_VA);
            if(visible){
                CHECK(*(volatile uint64_t *)BRANCH_VA==42+owner);
                CHECK(pro121_window_write(BRANCH_VA)==1);
            }else CHECK(pro121_window_read(BRANCH_VA)==1);
        }
        rendezvous(cpu,step);
        if(won && visible){
            uint64_t old=__atomic_exchange_n(branch_slot(race.root),0,__ATOMIC_ACQ_REL);
            CHECK((old&PAGE_MASK)==dst->tables[batch.base]);
        }
        rendezvous(cpu,step);
        if(cpu){
            write_cr3(race.root);
            CHECK(pro121_window_read(BRANCH_VA)==1 && *(volatile uint64_t *)PRIVATE_VA==42);
            publish(&pro121_work_ready,active_seq);
        }
        rendezvous(cpu,step);
        if(!cpu){
            while(dst->table_count>batch.base){
                uint64_t frame=dst->tables[--dst->table_count];
                dst->tables[dst->table_count]=0;
                CHECK(pmm_frame_has_tag(frame,PMM_FRAME_PAGE_TABLE));
                pmm_free_frame(frame);
            }
            CHECK(!*branch_slot(race.root) && pmm_free_frames()==batch.free &&
                  pmm_tagged_frames(PMM_FRAME_PAGE_TABLE)==batch.tags);
        }
        rendezvous(cpu,step);
        if(won)end_write(cpu,ticket);
        rendezvous(cpu,step);
    }
    if(!cpu)trace("PASS 12 allocation rounds, 12 injected failures, 5 allocation/publication IPIs, frame baseline restored\n");
}
