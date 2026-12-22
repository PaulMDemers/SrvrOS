/* Two CPUs, one private root at a time. Keep registry changes and frame release
 * on CPU0. Both CPUs mutate an existing PT through the real VMM functions.
 * Low bits encode writer identity, draining and the CPU1 root reference.
 * A lease names the generation AND revision, never just a recycled CR3. */
#define RACE_VA (PRIVATE_VA+4096)
enum { OWNER_MASK=3, DRAINING=4, REMOTE_REF=8, REVISION=16, ROUNDS=64, ALLOC_ROUNDS=12 };
static struct {
    uint64_t state,root,extra,epoch,stale,phase[2],wins[2],held,release;
    bool lose_writer,drift;
} race;
static bool retire_root(uint64_t root);

static bool guest_writer_owns(uint64_t root,uint64_t va){
    unsigned cpu=read_cr3()==kernel_cr3 ? 0 : 1;
    return root==race.root && va==RACE_VA && (acquire(&race.state)&OWNER_MASK)==cpu+1;
}
static bool transition(uint64_t from,uint64_t to){
    return __atomic_compare_exchange_n(&race.state,&from,to,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}
static bool begin_write(unsigned cpu,uint64_t ticket){
    return (ticket&15)==REMOTE_REF && transition(ticket,ticket|(cpu+1));
}
static void end_write(unsigned cpu,uint64_t ticket){
    uint64_t owned=ticket|(cpu+1);
    if(!transition(owned,ticket+REVISION))
        CHECK(transition(owned|DRAINING,(ticket+REVISION)|DRAINING));
}
static void open_writers(uint64_t root,unsigned generation,bool lose){
    CHECK(!acquire(&race.state) && root && generation && generation<=2);
    race.root=root;
    race.epoch=(uint64_t)generation<<32;
    race.extra=pmm_alloc_frame_tagged(PMM_FRAME_GENERAL);
    CHECK(race.extra && race.extra!=frames[3]);
    *(uint64_t *)pmm_phys_to_virt(race.extra)=43;
    race.lose_writer=lose;
    race.phase[0]=race.phase[1]=0;
    race.wins[0]=race.wins[1]=0;
    publish(&race.state,race.epoch|REMOTE_REF);
    if(generation==2)CHECK(race.stale && !begin_write(0,race.stale));
    race.stale=race.epoch|REMOTE_REF;
}
/* Allow the peer to reach the next barrier before this CPU sees its
 * publication. It cannot complete that barrier without us. */
static void rendezvous(unsigned cpu,uint64_t *step){
    publish(&race.phase[cpu],++*step);
    for(unsigned i=0;i<100000000;i++){
        uint64_t other=acquire(&race.phase[cpu^1]);
        if(other>=*step){CHECK(other<=*step+1);return;}
        __asm__ volatile("pause");
    }
    stop(17,"FAIL writer rendezvous timeout\n");
}
static void recover_writer(unsigned,uint64_t,uint64_t *);
static void allocation_trial(unsigned,uint64_t,uint64_t *);
static void compete(unsigned cpu){
    uint64_t step=0,root=race.root,pa=cpu?race.extra:frames[3];
    CHECK(root==channel.root && read_cr3()==(cpu?root:kernel_cr3));
    for(unsigned i=0;i<ROUNDS;i++){
        uint64_t ticket=acquire(&race.state),old;
        CHECK(ticket==(race.epoch|REMOTE_REF)+3*i*REVISION);
        rendezvous(cpu,&step);
        /* Force both ownership orders once. The rest race freely. */
        if(i<2 && cpu!=i)await_seq(&race.state,ticket|(i+1));
        bool won=begin_write(cpu,ticket);
        rendezvous(cpu,&step);
        unsigned winner=won?cpu:cpu^1;
        CHECK(acquire(&race.state)==(ticket|(winner+1)));
        if(won){
            ++race.wins[cpu];
            CHECK(vmm_map_page_in_space(root,RACE_VA,pa,RW));
        }
        rendezvous(cpu,&step);
        if(cpu){
            invlpg(RACE_VA);
            CHECK(*(volatile uint64_t *)RACE_VA==42+winner);
        }
        rendezvous(cpu,&step);
        if(won)end_write(cpu,ticket);
        rendezvous(cpu,&step);
        if(!won){
            CHECK(!begin_write(cpu,ticket) && begin_write(cpu,ticket+REVISION));
            CHECK(!vmm_map_page_in_space(root,RACE_VA,pa,RW));
            CHECK(vmm_virt_to_phys_in_space(root,RACE_VA,&old) &&
                  old==(winner?race.extra:frames[3]));
            CHECK(vmm_protect_page_in_space(root,RACE_VA,VMM_PAGE_NO_EXECUTE));
            end_write(cpu,ticket+REVISION);
        }
        rendezvous(cpu,&step);
        if(cpu){
            invlpg(RACE_VA);
            CHECK(pro121_window_write(RACE_VA)==1 && *(volatile uint64_t *)RACE_VA==42+winner);
        }
        rendezvous(cpu,&step);
        if(won){
            CHECK(begin_write(cpu,ticket+2*REVISION));
            CHECK(vmm_unmap_page_in_space(root,RACE_VA,&old) && old==pa);
            end_write(cpu,ticket+2*REVISION);
        }
        rendezvous(cpu,&step);
        if(cpu){
            invlpg(RACE_VA);
            CHECK(pro121_window_read(RACE_VA)==1);
        }
        rendezvous(cpu,&step);
    }
    uint64_t ticket=(race.epoch|REMOTE_REF)+3*ROUNDS*REVISION;
    recover_writer(cpu,ticket,&step);
    ticket+=2*REVISION;
    allocation_trial(cpu,ticket,&step);
    ticket+=ALLOC_ROUNDS*REVISION;
    if(cpu){
        CHECK(begin_write(1,ticket));
        /* Keep a live mapping under the final lease while retirement starts.
         * Existing work may only undo its mapping once admission closes. */
        CHECK(vmm_map_page_in_space(root,RACE_VA,pa,RW));
        CHECK(*(volatile uint64_t *)RACE_VA==43);
        publish(&race.held,race.epoch);
        await_seq(&race.release,race.epoch);
        uint64_t removed;
        CHECK(acquire(&race.state)==(ticket|2|DRAINING));
        CHECK(vmm_unmap_page_in_space(root,RACE_VA,&removed) && removed==pa);
        CHECK(pro121_window_read(RACE_VA)==1);
        end_write(1,ticket);
        CHECK(!begin_write(1,ticket+REVISION));
    }else{
        await_seq(&race.held,race.epoch);
        CHECK(race.wins[0] && race.wins[1] && race.wins[0]+race.wins[1]==ROUNDS);
        uint64_t free=pmm_free_frames(),live;
        CHECK(vmm_virt_to_phys_in_space(root,RACE_VA,&live) && live==race.extra);
        CHECK(transition(ticket|2,ticket|2|DRAINING));
        CHECK(!begin_write(0,ticket) && !retire_root(root));
        CHECK(find_address_space_record(root) && pmm_frame_has_tag(root,PMM_FRAME_PAGE_TABLE));
        if(race.lose_writer){
            CHECK(!reached(&channel.ack,acquire(&channel.sent),1000000));
            CHECK(acquire(&race.state)==(ticket|2|DRAINING) && !retire_root(root) &&
                  pmm_free_frames()==free && pmm_frame_has_tag(race.extra,PMM_FRAME_GENERAL));
            CHECK(vmm_virt_to_phys_in_space(root,RACE_VA,&live) && live==race.extra);
            stop(18,"REFUSED stalled writer, root retained\n");
        }
        publish(&race.release,race.epoch);
    }
    rendezvous(cpu,&step);
    CHECK(acquire(&race.state)==((ticket+REVISION)|DRAINING));
}
static uint64_t drained_state(void){
    return (race.epoch|REMOTE_REF|DRAINING)+(3*ROUNDS+3+ALLOC_ROUNDS)*REVISION;
}
static bool writers_drained(uint64_t root){
    return root && root==race.root && acquire(&race.state)==drained_state();
}
static void close_writers(uint64_t root){
    uint64_t old;
    CHECK(writers_drained(root) && !vmm_virt_to_phys_in_space(root,RACE_VA,&old));
    CHECK(transition(drained_state(),0));
    CHECK(!begin_write(0,race.stale));
    pmm_free_frame(race.extra);
    race.root=0;
}
