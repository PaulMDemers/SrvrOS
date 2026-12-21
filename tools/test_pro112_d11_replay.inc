/* Private host harness only. Initial observations from cd0b12ba3e20b20c:
 * IOCTL 0, IOST 1008, reset control 1 and status 0. Every subsequent
 * response is scripted, including readbacks. No store is ever applied.
 * Stop at the selected MAC control request, well before PHY or DMA. */
enum clock_fault { NORMAL_CLOCK, LOST_CLOCK, STUCK_RESET, POLL_BUSY,
                   POLL_DENIED, INTERRUPT, DELAY_STOP };
struct clock_event {
    unsigned off, value, repeat;
    bool store, deny;
};
struct clock_script {
    struct clock_event events[48];
    unsigned length, index, calls, stores, polls;
};
static struct clock_script scripts[2];
static unsigned target_phase,cut_point;
static enum clock_fault injection;
static bool boundary_stop;
static struct d11_guard guards[2];
static bool supervised;
static enum d11_error expected_error;
static unsigned guarded,contained;
enum mutation { UNCHANGED, CORRUPT, STALE, DENY, MISROUTE, REVERSE, LONG_WAIT, AFTER_STORE };
static enum mutation mutation;
static unsigned clock_runs,clock_stops;

static void expect_clock(struct clock_script *s,unsigned off,bool write,unsigned value) {
    assert(s->length<sizeof s->events/sizeof *s->events);
    s->events[s->length++]=(struct clock_event){off,value,1,write,false};
}

static void expect_idle(struct clock_script *s,unsigned group,unsigned selected,unsigned busy) {
    if(mutation==LONG_WAIT && s==&scripts[target_phase] && group<2) {
        selected=group;
        busy=301;
    }
    if(group==selected && busy) {
        assert(busy<=501);
        expect_clock(s,CLK_STATUS,false,1);
        struct clock_event *e=&s->events[s->length-1];
        e->repeat=busy;
        e->deny=injection==POLL_DENIED;
        if(busy==501)return;
    }
    expect_clock(s,CLK_STATUS,false,0);
}

static void clock_script(unsigned phase,unsigned iost,unsigned tries,unsigned group,unsigned busy) {
    struct clock_script *s=&scripts[phase];
    bool lost=phase==target_phase && injection==LOST_CLOCK;
    bool stuck=phase==target_phase && injection==STUCK_RESET;
    unsigned mask=phase && (iost&1)?0x2000:0;
    unsigned k=0;
    assert(tries>=1 && tries<=9);
    if(phase)expect_clock(s,CLK_IOST,false,iost);
    /* The first successful sequence leaves a synthetic readback of 5. */
    expect_clock(s,CLK_CTL,false,phase?5:0);
    if(phase)expect_clock(s,CLK_RESET,false,0);
    expect_idle(s,k++,group,busy);
    expect_clock(s,CLK_CTL,true,mask|7);
    expect_clock(s,CLK_CTL,false,lost?0:mask|7);
    expect_idle(s,k++,group,busy);
    expect_clock(s,CLK_RESET,true,1);
    expect_clock(s,CLK_RESET,false,1);
    for(unsigned i=1;i<=tries;i++) {
        expect_idle(s,k++,group,busy);
        expect_clock(s,CLK_RESET,true,0);
        expect_idle(s,k++,group,busy);
        expect_clock(s,CLK_RESET,false,stuck || i<tries);
    }
    expect_clock(s,CLK_CTL,true,mask|5);
    expect_clock(s,CLK_CTL,false,lost?0:mask|5);
}

/* A response can arrive late even when the STA asked for no delay.
 * Ignore obsolete tickets before handing a value to the sequence guard.
 * The watchdog also advances when a response never arrives. */
enum timing_mode { IMMEDIATE, FINAL_AT, LATE_READ, NO_REPLY, SLOW_POLL, OVERSLEEP, READY_AT };
static enum timing_mode timing;
static unsigned time_arg;
static uint64_t old_ticket;
static unsigned discarded;

static void clock_response(struct d11_guard *g,struct clock_script *s,
                           struct clock_event *e,unsigned phase,unsigned off) {
    uint64_t ticket=d11_issue(g,g->now);
    assert(ticket);
    if(old_ticket) {
        assert(!d11_complete(g,old_ticket,g->now) && g->pending==ticket && !g->error);
        discarded++;
    }
    old_ticket=ticket;
    unsigned latency=0;
    /* In a two-sequence boundary trial, exhaust the first budget
     * exactly. The second must get a fresh deadline on the same clock. */
    if(timing==FINAL_AT && g->stage==D11_RUNNING) {
        unsigned due=phase==target_phase?time_arg:D11_LIMIT_US;
        assert(g->now-g->start<due);
        latency=due-(unsigned)(g->now-g->start);
    }
    if(phase==target_phase) {
        if(timing==SLOW_POLL && off==CLK_STATUS)latency=time_arg;
        if(timing==OVERSLEEP)delay_overrun=time_arg;
        if(s->index==cut_point && (timing==LATE_READ || timing==NO_REPLY)) {
            assert(!e->store);
            if(timing==NO_REPLY) {
                assert(!d11_advance(g,D11_LIMIT_US+1));
                timeout(POLL_TIMEOUT,off);
            }
            latency=time_arg;
        }
    }
    bool scheduled=phase==target_phase && timing==READY_AT && g->stage==D11_IDLE;
    if(scheduled)latency=2;
    if(!d11_complete(g,ticket,g->now+latency))timeout(POLL_TIMEOUT,off);
    if(scheduled) {
        /* Readiness is scheduled in virtual time, independent of poll count. */
        e->value=g->now-g->start<time_arg;
        if(e->value)e->repeat++;
    }
}

/* Keep authorization outside reset_fixture(). Each independent successful
 * case ends its simulated device lifetime. Failed cases must demonstrate
 * recovery before their automatic two-phase retry can begin. */
static struct d11_owner replay_owner;
static unsigned reset_count,refresh_count,uncertain_count;
static bool retry_due;

static void recovery_retry(unsigned phase,const struct clock_script *s,
                           enum d11_error error) {
    bool uncertain=mutation==AFTER_STORE;
    bool drained=timing!=NO_REPLY;
    assert(replay_owner.exposed==(phase || s->stores || uncertain));
    assert(replay_owner.state==IN_SEQUENCE && !recovery_begin(&replay_owner,true,true));
    uint64_t epoch=replay_owner.epoch,barrier=replay_owner.serial+1;
    recovery_fail(&replay_owner,error,true,drained,barrier);
    assert(!recovery_begin(&replay_owner,true,true));
    assert(!recovery_sample(&replay_owner,baseline_sample(epoch,barrier)));
    if(replay_owner.state==NEED_RESET) {
        /* Neither a good-looking profile nor an unconfirmed reset suffices. */
        assert(!recovery_sample(&replay_owner,baseline_sample(epoch,barrier+1)));
        assert(!full_reset_evidence(&replay_owner,epoch,true));
        assert(!full_reset_evidence(&replay_owner,epoch+1,false));
        assert(!recovery_begin(&replay_owner,true,true));
        assert(full_reset_evidence(&replay_owner,epoch+1,true));
        reset_count++;
        uncertain_count+=uncertain;
    } else {
        assert(!phase && !s->stores && !uncertain && drained);
        assert(error==D11_ABORT || error==D11_EXPIRED || error==D11_DENIED);
        refresh_count++;
    }
    requalify(&replay_owner);
    retry_due=true;
}

static bool clock_request(unsigned phase,unsigned off,unsigned n,bool write) {
    struct clock_script *s=&scripts[phase];
    assert(!missing && cfg[1]==baseline[1] && cfg[0x80/4]==CC+4096 && cfg[0x70/4]==WRAP+4096);
    struct d11_guard *g=&guards[phase];
    if(supervised && s->index==0) {
        if(phase)g->start=g->now=guards[0].now;
        active_guard=g;
    }
    assert(s->index<=s->length);
    if(s->index==s->length) {
        assert(!supervised || (g->stage==D11_DONE && !g->error));
        assert(n==4 && phase==target_phase && write && off==0x120 && offered==CONTROL);
        boundary_stop=true;
        timeout(BAD_REG,off);
    }
    struct clock_event *e=&s->events[s->index];
    if(phase==target_phase && injection==INTERRUPT && s->index==cut_point) {
        if(supervised)d11_stop(g,D11_ABORT);
        timeout(POLL_TIMEOUT,off);
    }
    if(supervised) {
        clock_response(g,s,e,phase,off);
        unsigned value=write?offered:e->value;
        bool denied=e->deny;
        if(phase==target_phase && s->index==cut_point) {
            switch(mutation) {
            case CORRUPT:value^=0x80000000u;break;
            case STALE:
                assert(!write);
                if(off==CLK_IOST)value=0x1009;
                else if(off==CLK_CTL)value=value==7?5:7;
                else if(off==CLK_RESET)value^=1;
                else assert(false);
                break;
            case DENY:denied=true;break;
            case MISROUTE:off^=4;break;
            case REVERSE:write=!write;break;
            default:break;
            }
        }
        if(!d11_check(g,off,n,write,value,denied))
            timeout(g->error==D11_BUSY || g->error==D11_STUCK?POLL_TIMEOUT:BAD_REG,off);
    }
    if(supervised && write) {
        assert(replay_owner.state==IN_SEQUENCE);
        replay_owner.exposed=true;
        /* Simulate loss of control immediately after approval. Do not
         * deliver a readback or change the register fixture. */
        if(phase==target_phase && mutation==AFTER_STORE && s->index==cut_point) {
            d11_stop(g,D11_ABORT);
            timeout(POLL_TIMEOUT,off);
        }
    }
    assert(n==4 && e->off==off && e->store==write && e->repeat);
    if(write)assert(offered==e->value);
    s->calls++;
    s->stores+=write;
    s->polls+=off==CLK_STATUS;
    if(phase==target_phase && injection==DELAY_STOP && off==CLK_STATUS)stall=true;
    if(!--e->repeat)s->index++;
    /* Resume the existing MAC and pattern fixture only after the
     * complete first script, never after a fault in the first reset. */
    if(supervised && s->index==s->length) {
        assert(g->stage==D11_DONE && !g->error);
        active_guard=NULL;
    }
    if(!phase && target_phase && s->index==s->length)cursor=83;
    if(write || e->deny)return false;
    memcpy(regs+off,&e->value,4);
    return true;
}

static void clock_case(unsigned phase,enum clock_fault fault,unsigned tries,
                       unsigned group,unsigned busy,unsigned cut,unsigned iost) {
    reset_fixture();
    synthetic_shadow(FULL_OK,false,0x0634,true);
    pi_model=ctl_model=tracing=true;
    pi_word=0x3801;
    ctl_input[0]=0x12340000;
    pmu_input=UINT32_MAX;
    struct pattern_trial t={.words={1,2},.original={1,2},.control=CONTROL};
    struct reset_trial r={.limit=20};
    pattern=&t;
    reset_test=&r;
    target_phase=phase;
    injection=fault;
    cut_point=cut;
    boundary_stop=false;
    memset(scripts,0,sizeof scripts);
    if(phase)clock_script(0,0,1,0,0);
    clock_script(phase,iost,tries,group,busy);
    guards[0]=(struct d11_guard){.stage=D11_START};
    guards[1]=(struct d11_guard){.stage=D11_IOST,.second=true};
    delay_overrun=0;
    if(supervised) {
        if(retry_due) {
            assert(replay_owner.state==QUALIFIED && !expected_error && phase==1);
            retry_due=false;
        } else {
            /* Independent case with a new simulated device lifetime. */
            assert(replay_owner.state==NEED_RESET);
            assert(full_reset_evidence(&replay_owner,replay_owner.epoch+1,true));
            requalify(&replay_owner);
        }
        assert(recovery_begin(&replay_owner,true,true));
    }
    clock_replay=true;
    assert(!run(0x200));
    clock_replay=false;
    pattern=NULL;
    reset_test=NULL;
    struct clock_script *s=&scripts[phase];
    assert(report.timed_out && !report.attached && !report.queried);
    assert(!report.writes && !ops.master && !report.packets && !report.pending);
    assert(!report.ring_count && !report.map_count && !report.active && !report.staged);
    assert(!report.ring_frees && !report.unmaps);
    assert(!memcmp(cfg,baseline,sizeof cfg) && !memcmp(t.words,t.original,sizeof t.words));
    assert(shadow_reads==WORDS && cc_writes==1 && ctl_matches==1 && !pcie_writes);
    assert(cursor==(phase?PATTERN_START:38) && r.index==phase);
    if(phase)assert(scripts[0].index==scripts[0].length && scripts[0].stores==4);
    if(supervised) {
        struct d11_guard *g=&guards[phase];
        if(phase)assert(guards[0].stage==D11_DONE && !guards[0].error);
        assert(g->error==expected_error && !g->pending);
        if(timing==FINAL_AT) {
            assert(g->now-g->start==time_arg);
            if(phase)assert(g->start==D11_LIMIT_US);
        }
        if(timing==READY_AT && !expected_error)assert(s->polls==4+(time_arg+9)/12);
        if(expected_error==D11_EXPIRED) {
            assert(g->now-g->start>D11_LIMIT_US && g->delay<D11_LIMIT_US);
            if(timing==LATE_READ || timing==NO_REPLY)assert(s->index==cut && s->calls==cut);
            if(timing==FINAL_AT)assert(g->stage==D11_RUNNING);
            assert(!d11_complete(g,old_ticket,g->now));
        }
        guarded++;
        if(expected_error) {
            assert(!boundary_stop && active_guard==g && s->index<s->length);
            if(mutation!=LONG_WAIT && (mutation || fault==INTERRUPT))
                assert(s->index==cut && s->calls==cut);
            if(g->error==D11_BUSY)assert(g->busy==501 && s->polls==500+group);
            if(g->error==D11_STUCK)assert(g->releases==9 && s->stores==11);
            if(g->error==D11_TIME)assert(g->delay<=6000 && g->delay>5990);
            if(fault==POLL_DENIED)assert(s->polls==group);
            if(fault==LOST_CLOCK)assert(s->stores==1 && g->stage==D11_FORCED);
            if(fault==DELAY_STOP)assert(stall && s->polls==1);
            /* A late success, delay or subsequent MAC request cannot reopen
             * the failed fixture or overwrite its first failure. */
            assert(!d11_check(g,CLK_STATUS,4,false,0,false));
            assert(!d11_delay(g,1) && !d11_check(g,0x120,4,true,CONTROL,false));
            assert(g->error==expected_error && !g->pending);
            active_guard=NULL;
            contained++;
        } else assert(!active_guard && boundary_stop && g->stage==D11_DONE);
    } else if(fault==INTERRUPT)assert(!boundary_stop && s->index==cut && s->calls==cut);
    else if(fault==DELAY_STOP)assert(!boundary_stop && stall && s->polls==1 && s->index==2+2*phase);
    else {
        assert(boundary_stop && s->index==s->length && s->stores==3+tries);
        assert(s->polls==2+2*tries+(busy==501?500:busy));
        assert(s->calls==s->length+(busy==501?500:busy?busy-1:0));
    }
    if(!supervised) {
        clock_runs++;
        clock_stops+=boundary_stop;
    }
    assert(report.allocated && report.allocated<=sizeof pool);
    for(unsigned i=0;i<sizeof pool;i++)assert(!pool[i]);
    for(unsigned i=0;i<sizeof regs;i++)assert(!regs[i]);
    for(unsigned i=0;i<sizeof ram;i++)assert(!ram[i]);
    if(supervised) {
        if(expected_error)recovery_retry(phase,s,guards[phase].error);
        else quarantine(&replay_owner);
    }
}

static void clock_cases(void) {
    const unsigned busy_counts[]={1,498,499,500,501};
    for(unsigned p=0;p<2;p++) {
        for(unsigned tries=1;tries<=9;tries++)
            clock_case(p,NORMAL_CLOCK,tries,0,0,0,0x1008);
        clock_case(p,LOST_CLOCK,1,0,0,0,0x1008);
        clock_case(1,NORMAL_CLOCK,1,0,0,0,0x1008);
        clock_case(p,STUCK_RESET,9,0,0,0,0x1008);
        clock_case(1,NORMAL_CLOCK,1,0,0,0,0x1008);
        for(unsigned group=0;group<4;group++) {
            for(unsigned j=0;j<sizeof busy_counts/sizeof *busy_counts;j++)
                clock_case(p,POLL_BUSY,1,group,busy_counts[j],0,0x1008);
            clock_case(p,POLL_DENIED,1,group,501,0,0x1008);
        }
        for(unsigned cut=0;cut<13+2*p;cut++) {
            clock_case(p,INTERRUPT,1,0,0,cut,0x1008);
            clock_case(1,NORMAL_CLOCK,1,0,0,0,0x1008);
        }
        clock_case(p,DELAY_STOP,1,0,1,0,0x1008);
        clock_case(p,NORMAL_CLOCK,1,0,0,0,0x1008);
    }
    for(unsigned bit=0;bit<32;bit++)
        clock_case(1,NORMAL_CLOCK,1,0,0,0,0x1008^(UINT32_C(1)<<bit));
    clock_case(1,NORMAL_CLOCK,1,0,0,0,0x1008);
    printf("PASS D11 clocks: %u runs, %u MAC boundaries, %u interruptions with clean retries\n",
           clock_runs,clock_stops,clock_runs-clock_stops);
}

static void supervised_case(unsigned phase,enum clock_fault fault,unsigned tries,
                            unsigned group,unsigned busy,unsigned cut,
                            enum mutation change,enum d11_error error) {
    mutation=change;
    expected_error=error;
    clock_case(phase,fault,tries,group,busy,cut,0x1008);
    if(error) {
        mutation=UNCHANGED;
        expected_error=D11_OK;
        clock_case(1,NORMAL_CLOCK,1,0,0,0,0x1008);
    }
}

static void guard_cases(void) {
    supervised=true;
    for(unsigned p=0;p<2;p++) {
        supervised_case(p,NORMAL_CLOCK,9,0,0,0,UNCHANGED,D11_OK);
        supervised_case(p,STUCK_RESET,9,0,0,0,UNCHANGED,D11_STUCK);
        supervised_case(p,LOST_CLOCK,1,0,0,0,UNCHANGED,D11_VALUE);
        supervised_case(p,DELAY_STOP,1,0,1,0,UNCHANGED,D11_ABORT);
        supervised_case(p,POLL_BUSY,1,0,0,0,LONG_WAIT,D11_TIME);
        for(unsigned group=0;group<4;group++) {
            supervised_case(p,POLL_BUSY,1,group,500,0,UNCHANGED,D11_OK);
            supervised_case(p,POLL_BUSY,1,group,501,0,UNCHANGED,D11_BUSY);
            supervised_case(p,POLL_DENIED,1,group,501,0,UNCHANGED,D11_DENIED);
        }
        for(unsigned i=0;i<13+2*p;i++) {
            supervised_case(p,INTERRUPT,1,0,0,i,UNCHANGED,D11_ABORT);
            supervised_case(p,NORMAL_CLOCK,1,0,0,i,CORRUPT,D11_VALUE);
            supervised_case(p,NORMAL_CLOCK,1,0,0,i,MISROUTE,D11_ORDER);
            supervised_case(p,NORMAL_CLOCK,1,0,0,i,REVERSE,D11_ORDER);
            /* The preceding retry rebuilt both nominal scripts. A one
             * during reset release is covered by the bounded retry cases. */
            struct clock_event event=scripts[p].events[i];
            if(!event.store) {
                supervised_case(p,NORMAL_CLOCK,1,0,0,i,DENY,D11_DENIED);
                if(event.off!=CLK_STATUS && i!=10+2*p)
                    supervised_case(p,NORMAL_CLOCK,1,0,0,i,STALE,D11_VALUE);
            }
        }
    }
    supervised=false;
    printf("PASS D11 guarded: %u runs, %u faults contained with fresh retries\n",guarded,contained);
}

static void timed_case(unsigned phase,enum timing_mode mode,unsigned arg,unsigned cut,
                       enum d11_error error) {
    timing=mode;
    time_arg=arg;
    expected_error=error;
    clock_case(phase,NORMAL_CLOCK,1,0,mode==SLOW_POLL?500:0,cut,0x1008);
    timing=IMMEDIATE;
    if(error) {
        expected_error=D11_OK;
        clock_case(1,NORMAL_CLOCK,1,0,0,0,0x1008);
    }
}

static void elapsed_cases(void) {
    unsigned runs=guarded,faults=contained,stale=discarded;
    supervised=true;
    mutation=UNCHANGED;
    for(unsigned p=0;p<2;p++) {
        timed_case(p,FINAL_AT,5999,0,D11_OK);
        timed_case(p,FINAL_AT,6000,0,D11_OK);
        timed_case(p,FINAL_AT,6001,0,D11_EXPIRED);
        timed_case(p,SLOW_POLL,1,0,D11_OK);
        timed_case(p,SLOW_POLL,2,0,D11_EXPIRED);
        timed_case(p,OVERSLEEP,6000,0,D11_EXPIRED);
        for(unsigned ready=1;ready<=15;ready++)
            timed_case(p,READY_AT,ready,0,D11_OK);
        timed_case(p,READY_AT,5900,0,D11_OK);
        timed_case(p,READY_AT,6001,0,D11_EXPIRED);
        for(unsigned i=0;i<13+2*p;i++) {
            if(scripts[p].events[i].store)continue;
            timed_case(p,LATE_READ,6001,i,D11_EXPIRED);
            timed_case(p,NO_REPLY,0,i,D11_EXPIRED);
        }
    }
    supervised=false;
    printf("PASS D11 elapsed: %u runs, %u expirations with retries, %u stale tickets dropped\n",
           guarded-runs,contained-faults,discarded-stale);
}

static void recovery_cases(void) {
    supervised=true;
    for(unsigned phase=0;phase<2;phase++) {
        const unsigned stores[]={2,5,8,11};
        for(unsigned i=0;i<4;i++)
            supervised_case(phase,NORMAL_CLOCK,1,0,0,stores[i]+2*phase,AFTER_STORE,D11_ABORT);
    }
    supervised=false;
    assert(!retry_due && uncertain_count==8 && refresh_count && reset_count+refresh_count==contained);
    printf("PASS D11 recovery: %u full reset decisions including %u ambiguous stores, %u requalifications\n",
           reset_count,uncertain_count,refresh_count);
}
