/* Four host participants, one fixed synthetic CR3. Only the coordinator
 * walks the entire tree. Freeze paths and permissions before releasing
 * writers, then check the tree again after both VMM calls have left. */
enum { CPUS=4, WRITERS=2, PARALLEL_ROUNDS=32, WRITE_VA=0x18000 };
enum parallel_command { WRITE_LEAVES, CACHE_LEAVES, INVALIDATE, STOP_CPUS };
struct shoot_ticket {
    uint64_t epoch,root,serial,generation,addr;
    unsigned cpu;
    uint64_t incarnation;
};
struct cpu_model {
    uint64_t tlb[3];
    struct shoot_ticket ack;
    unsigned callbacks;
    bool wrote;
};
static struct {
    pthread_t thread[CPUS];
    pthread_barrier_t phase,overlap;
    struct cpu_model cpu[CPUS];
    enum parallel_command command;
    enum reserved_mutation kind;
    uint64_t epoch,serial,generation,addr;
    unsigned winner,round,overlaps,collisions,shoots;
    bool same;
} team;
#include "pro121_membership.inc"
static void rendezvous(pthread_barrier_t *barrier) {
    int rc=pthread_barrier_wait(barrier);
    assert(!rc || rc==PTHREAD_BARRIER_SERIAL_THREAD);
}
static uint64_t write_va(unsigned id) {
    return WRITE_VA+(!team.same && id==2?4096:0);
}
static uint64_t write_pa(unsigned id) {
    return RAM_FIRST+0x800000ull+4096*(team.round*4+id);
}
static unsigned cache_index(uint64_t addr) {
    assert(addr==WINDOW_VA || addr==WRITE_VA || addr==WRITE_VA+4096);
    return addr==WINDOW_VA?2:(addr-WRITE_VA)/4096;
}
static bool parallel_permits(enum reserved_mutation kind,uint64_t addr,uint64_t pa,uint64_t flags) {
    unsigned id=cpu_index;
    if(!id || id>WRITERS || team.command!=WRITE_LEAVES || kind!=team.kind ||
       team.epoch!=window.epoch || team.serial!=window.serial || addr!=write_va(id) ||
       !window.attached || reserved_guard.io_borrower!=&window || window.changing)return false;
    if(kind==RESERVED_MAP) {
        if(pa!=write_pa(id) || flags!=(VMM_PAGE_NO_EXECUTE|VMM_PAGE_WRITABLE))return false;
        if(team.same) {
            unsigned empty=0;
            return __atomic_compare_exchange_n(&team.winner,&empty,id,false,
                                                __ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST);
        }
        return true;
    }
    if(team.same && team.winner!=id)return false;
    return (kind==RESERVED_PROTECT && flags==VMM_PAGE_NO_EXECUTE) || kind==RESERVED_REMOVE;
}
static void parallel_invlpg(uint64_t addr) {
    assert(parallel_active && addr==write_va(cpu_index));
    if(!team.same) {
        /* Both stores have occurred and neither call has returned. */
        rendezvous(&team.overlap);
        assert(__atomic_load_n(&reserved_mutations,__ATOMIC_SEQ_CST)>=WRITERS);
        rendezvous(&team.overlap);
    }
    team.cpu[cpu_index].tlb[cache_index(addr)]=0;
    team.cpu[cpu_index].callbacks++;
}
static void writer(unsigned id) {
    uint64_t addr=write_va(id),old=0;
    struct cpu_model *cpu=&team.cpu[id];
    if(team.kind==RESERVED_MAP) {
        cpu->wrote=vmm_map_page_in_space(root,addr,write_pa(id),VMM_PAGE_WRITABLE|VMM_PAGE_NO_EXECUTE);
    } else if(team.kind==RESERVED_PROTECT) {
        cpu->wrote=vmm_protect_page_in_space(root,addr,VMM_PAGE_NO_EXECUTE);
    } else {
        cpu->wrote=vmm_unmap_page_in_space(root,addr,&old);
        assert(old==(cpu->wrote?write_pa(id):0));
    }
}
static bool acknowledged(void);
static void cpu_step(unsigned id) {
    struct cpu_model *cpu=&team.cpu[id];
    if(team.command!=INVALIDATE && !(members.online&(1u<<id)))return;
    if(team.command==WRITE_LEAVES) {
        if(id && id<=WRITERS)writer(id);
        else {
            assert(!vmm_map_page_in_space(root,WINDOW_VA,RAM_FIRST,0));
            assert(!vmm_map_page_in_space(root,OTHER_VA,ggtt,window_flags));
            assert(!vmm_unmap_page_in_space(root,WINDOW_VA,NULL));
        }
    } else if(team.command==CACHE_LEAVES) {
        /* Conservative shadow translations, never dereferenced. */
        cpu->tlb[0]=*leaf_for(WRITE_VA);
        cpu->tlb[1]=*leaf_for(WRITE_VA+4096);
        cpu->tlb[2]=*leaf_for(WINDOW_VA);
    } else {
        assert(team.command==INVALIDATE && shoot_pending);
        struct shoot_ticket ack={team.epoch,root,team.serial,team.generation,team.addr,id,
                                 members.incarnation[id]};
        if(id!=members.delayed && (members.targets&(1u<<id))) {
            cpu->tlb[cache_index(team.addr)]=0;
            cpu->ack=ack;
        }
        /* Logical ticks avoid wall-clock dependence on host scheduling.
         * The final reply is delivered even after expiry to test replay. */
        unsigned delay=lifecycle && team.generation==5?WAIT_LIMIT:1;
        if(lifecycle && team.generation==5 && !strcmp(window.fault,"life-late"))++delay;
        for(unsigned tick=1;tick<=delay;tick++) {
            rendezvous(&team.phase);
            if(!id) {
                struct vmm_unmapped_detail why;
                assert(!acknowledged() && !owner_live());
                assert(!vmm_map_page_in_space(root,OTHER_VA,RAM_FIRST,0));
                assert(!vmm_reserved_guard_close(&state.guard,&result,&why));
                if(members.delayed==OBSERVER && (team.addr==WINDOW_VA || team.kind!=RESERVED_MAP))
                    assert(team.cpu[OBSERVER].tlb[cache_index(team.addr)]);
                if(lifecycle) {
                    assert(!change_observer(!(members.online&(1u<<OBSERVER))));
                    if(team.generation==5)verify_destroy_refused();
                    if(tick>WAIT_LIMIT) {
                        members.expired=true;
                        assert(inject("life-late"));
                    }
                }
            }
            rendezvous(&team.phase);
        }
        if(id==members.delayed && !(team.addr==WINDOW_VA && inject("smp-missing"))) {
            cpu->tlb[cache_index(team.addr)]=0;
            cpu->ack=ack;
        }
    }
}
static void *cpu_worker(void *arg) {
    cpu_index=(unsigned)(uintptr_t)arg;
    for(;;) {
        rendezvous(&team.phase);
        if(team.command==STOP_CPUS)return NULL;
        cpu_step(cpu_index);
        rendezvous(&team.phase);
    }
}
static void run_cpus(enum parallel_command cmd) {
    team.command=cmd;
    rendezvous(&team.phase);
    cpu_step(0);
    rendezvous(&team.phase);
}
static bool acknowledged(void) {
    if(members.expired || members.targets!=members.online || !shoot_pending || !inspection_context() || team.epoch!=window.epoch ||
       team.serial!=window.serial || !team.generation)return false;
    for(unsigned i=0;i<CPUS;i++) {
        if(members.snapshot[i]!=members.incarnation[i])return false;
        if(!(members.targets&(1u<<i)))continue;
        struct shoot_ticket a=team.cpu[i].ack;
        if(a.incarnation!=members.snapshot[i])return false;
        if(a.cpu!=i || a.generation!=team.generation || a.epoch!=window.epoch ||
           a.root!=root || a.serial!=window.serial || a.addr!=team.addr ||
           team.cpu[i].tlb[cache_index(team.addr)])return false;
    }
    return true;
}
static bool shoot(uint64_t addr) {
    assert(!parallel_active && !shoot_pending && team.generation!=UINT64_MAX);
    if(lifecycle && team.generation==2)assert(change_observer(false));
    members.targets=members.online;
    members.delayed=members.online==ALL_CPUS?OBSERVER:2;
    memcpy(members.snapshot,members.incarnation,sizeof(members.snapshot));
    team.addr=addr;
    ++team.generation;
    shoot_pending=true;
    assert(!vmm_map_page_in_space(root,addr,RAM_FIRST,VMM_PAGE_NO_EXECUTE));
    assert(!owner_live());
    uint64_t stale=team.cpu[3].tlb[cache_index(addr)];
    struct shoot_ticket previous=team.cpu[3].ack;
    run_cpus(INVALIDATE);
    struct shoot_ticket *a=&team.cpu[3].ack;
    if(lifecycle && team.generation==5) {
        assert(members.incarnation[OBSERVER]==2 && a->generation==team.generation);
        if(members.expired)assert(!acknowledged() && !team.cpu[OBSERVER].tlb[cache_index(addr)]);
        if(inject("life-recycled"))--a->incarnation;
        if(inject("life-shrink"))members.online&=~(1u<<OBSERVER);
        if(inject("life-rejoin"))++members.incarnation[OBSERVER];
        if(inject("life-previous"))*a=previous;
    }
    if(addr==WINDOW_VA) {
        assert(stale);
        if(inject("smp-replay"))*a=previous;
        if(inject("smp-duplicate"))*a=team.cpu[2].ack;
        if(inject("smp-root"))a->root+=4096;
        if(inject("smp-epoch"))--a->epoch;
        if(inject("smp-serial"))--a->serial;
        if(inject("smp-page"))a->addr=WRITE_VA;
        if(inject("smp-generation"))--a->generation;
        if(inject("smp-stale"))team.cpu[3].tlb[2]=stale;
    }
    if(addr==WRITE_VA && team.kind==RESERVED_PROTECT && inject("smp-downgrade")) {
        assert(stale&VMM_PAGE_WRITABLE);
        team.cpu[3].tlb[0]=stale;
    }
    if(!acknowledged())return false;
    members.replies+=(unsigned)__builtin_popcount(members.targets);
    shoot_pending=false;
    ++team.shoots;
    if(lifecycle && team.generation==4) {
        assert(!(members.online&(1u<<OBSERVER)));
        team.cpu[OBSERVER].tlb[2]=window.translation;
        assert(!change_observer(true)); /* stale local state bars rejoin */
        team.cpu[OBSERVER].tlb[2]=0;
        assert(change_observer(true));
    }
    return true;
}
static bool parallel_batch(enum reserved_mutation kind) {
    assert(exact_leaf(team.serial,17) && !shoot_pending && !reserved_mutations);
    team.kind=kind;
    unsigned before=team.cpu[1].callbacks+team.cpu[2].callbacks;
    for(unsigned id=1;id<=WRITERS;id++) {
        uint64_t addr=write_va(id),entry=*leaf_for(addr);
        assert(ordinary_page(write_pa(id)) && addr!=WINDOW_VA);
        if(kind==RESERVED_MAP)assert(!entry);
        else assert((entry&PAGE_MASK)==write_pa(team.same?team.winner:id));
    }
    parallel_active=true;
    run_cpus(WRITE_LEAVES);
    parallel_active=false;
    assert(!reserved_mutations && team.cpu[1].callbacks+team.cpu[2].callbacks-before==(team.same?1:2));
    if(team.same) {
        assert(team.winner==1 || team.winner==2);
        if(kind==RESERVED_MAP)++team.collisions;
    } else ++team.overlaps;
    for(unsigned id=1;id<=WRITERS;id++) {
        bool winner=!team.same || team.winner==id;
        assert(team.cpu[id].wrote==winner);
        if(!winner)continue;
        uint64_t addr=write_va(id);
        uint64_t expected=write_pa(id)|VMM_PAGE_PRESENT|VMM_PAGE_NO_EXECUTE;
        if(kind==RESERVED_MAP)expected|=VMM_PAGE_WRITABLE;
        if(kind==RESERVED_REMOVE)expected=0;
        assert(*leaf_for(addr)==expected);
        if(!shoot(addr))return false;
    }
    assert(exact_leaf(team.serial,17));
    run_cpus(CACHE_LEAVES);
    return true;
}
static bool parallel_trial(void) {
    members.online=ALL_CPUS;
    for(unsigned i=0;i<CPUS;i++)members.incarnation[i]=1;
    if(lifecycle)verify_destroy_refused();
    team.epoch=window.epoch;
    team.serial=window.serial;
    assert(!pthread_barrier_init(&team.phase,NULL,CPUS));
    assert(!pthread_barrier_init(&team.overlap,NULL,WRITERS));
    for(unsigned i=1;i<CPUS;i++)
        assert(!pthread_create(&team.thread[i],NULL,cpu_worker,(void *)(uintptr_t)i));
    for(team.round=0;team.round<PARALLEL_ROUNDS;team.round++) {
        for(unsigned shared=0;shared<=1;shared++) {
            team.same=shared;
            team.winner=0;
            if(!parallel_batch(RESERVED_MAP) || !parallel_batch(RESERVED_PROTECT) ||
               !parallel_batch(RESERVED_REMOVE))return false;
        }
    }
    assert(team.overlaps==3*PARALLEL_ROUNDS && team.collisions==PARALLEL_ROUNDS);
    return true;
}
static void stop_cpus(void) {
    team.command=STOP_CPUS;
    rendezvous(&team.phase);
    for(unsigned i=1;i<CPUS;i++)assert(!pthread_join(team.thread[i],NULL));
    assert(!pthread_barrier_destroy(&team.phase) && !pthread_barrier_destroy(&team.overlap));
    if(!shoot_pending) {
        assert(team.shoots==9*PARALLEL_ROUNDS+1);
        assert(members.replies==CPUS*team.shoots-(lifecycle?2u:0u));
        printf("Parallel PASS overlaps=%u collisions=%u shootdowns=%u acknowledgements=%u\n",
               team.overlaps,team.collisions,team.shoots,members.replies);
    } else {
        assert(window.injected && !acknowledged() && !owner_live());
        assert(!vmm_map_page_in_space(root,team.addr,RAM_FIRST,0));
    }
}
