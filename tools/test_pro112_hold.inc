/* Host-only experiment. A successful trace is an observation, not a
 * delivery receipt. Times are virtual microseconds. Keep the original
 * issue delay and add a separate hold after the first asserted read. */
enum { HOLD_US=10, POLL_US=10, RELEASE_LIMIT=5000 };
struct hold_fault {
    unsigned assertion_lag, release_lag, oversleep;
    struct propagation path;
    bool drop_assert, drop_clear, glitch;
    unsigned stale_high, stale_low, old_ticket, corrupt, invert;
    unsigned repeat_last_reset;
    bool repeat_after_low;
};
enum release_policy { REQUIRE_INDEPENDENT, TRACE_ONLY };
struct hold_result {
    uint8_t levels[2+RELEASE_LIMIT/POLL_US+2];
    unsigned clear_stores, run_stores;
    uint64_t decision;
    bool unconfirmed;
    bool reset_at_decision; /* hidden oracle for equality tests only */
    unsigned stores, reads, polls;
    uint64_t first_high, clear_issue, finish;
    bool delivered, level_held, running_in_reset;
    enum d11_error error;
};

static bool hold_read(struct d11_guard *g,struct hold_result *out,
                      const struct hold_fault *f,unsigned *value) {
    uint64_t ticket=d11_issue(g,g->now);
    unsigned n=++out->reads;
    if(!ticket || !d11_complete(g,ticket-(n==f->old_ticket),g->now))
        return d11_stop(g,D11_ORDER);
    if(n==f->invert)*value^=1;
    if(n==f->corrupt)*value=UINT32_MAX;
    if(*value>1)return d11_stop(g,D11_VALUE);
    assert(n<=sizeof out->levels);
    out->levels[n-1]=(uint8_t)*value;
    return true;
}

static bool hold_replay(bool second,struct hold_fault f,struct hold_result *out,
                        enum release_policy policy) {
    struct d11_guard g={.stage=second?D11_IOST:D11_START,.second=second};
    struct d11_sample ram=baseline_sample(1,1);
    if(second) {
        ram.ctl=5;
        ram.reset=0;
    }
    uint64_t arrival=0;
    for(unsigned i=second?0:1;i<LENGTH;i++) {
        if(!second && i==2)continue;
        struct request r=script[i];
        unsigned *cell=slot(&ram,r.offset);
        assert(cell);
        unsigned value=r.store?r.value:*cell;
        if(g.stage==D11_ASSERTED) {
            if(!f.drop_assert) {
                if(g.now<arrival && !d11_at(&g,arrival))goto stop;
                ram.reset=1;
                out->delivered=true;
            }
            value=f.stale_high?1:ram.reset;
            if(!hold_read(&g,out,&f,&value) || !d11_check(&g,CLK_RESET,4,false,value,false))
                goto stop;
            out->first_high=g.now;
            /* Hidden history is recorded only for the test oracle. */
            unsigned initial=ram.reset;
            if(!d11_delay(&g,HOLD_US/2))goto stop;
            if(f.glitch)ram.reset=0;
            if(!d11_advance(&g,1))goto stop;
            out->level_held=initial && ram.reset;
            if(f.glitch)ram.reset=initial;
            if(!d11_delay(&g,HOLD_US-HOLD_US/2-1) || !d11_advance(&g,f.oversleep))goto stop;
            value=f.stale_high>=2?1:ram.reset;
            if(!hold_read(&g,out,&f,&value) || value!=1)goto stop;
            continue;
        }
        if(g.stage==D11_CLEARED) {
            /* Do not hand a transient high to the ordinary guard's
             * reissue path. Poll without another store, then confirm low. */
            unsigned lows=0;
            for(;;) {
                uint64_t elapsed=g.now-out->clear_issue;
                if(!f.drop_clear && elapsed>=f.release_lag)
                    ram.reset=wrapper_reset_at(&f.path,elapsed-f.release_lag);
                out->polls++;
                value=out->polls<=f.stale_low?0:ram.reset;
                /* Replay the previous RESETCTRL observation specifically.
                 * The intervening RESETSTATUS read is a different address. */
                if(f.repeat_last_reset && out->polls>f.stale_low && (!f.repeat_after_low || lows)) {
                    assert(out->reads>=2);
                    value=out->levels[out->reads-1];
                    f.repeat_last_reset--;
                }
                if(!hold_read(&g,out,&f,&value))goto stop;
                if(value && lows)goto stop;
                if(!value && ++lows==2)break;
                if(elapsed>=RELEASE_LIMIT && !lows) {
                    d11_stop(&g,D11_STUCK);
                    goto stop;
                }
                if(!d11_delay(&g,POLL_US))goto stop;
            }
            if(!d11_check(&g,CLK_RESET,4,false,value,false))goto stop;
            continue;
        }
        if(g.stage==D11_RUN) {
            if(!d11_advance(&g,f.path.decision_gap_us))goto stop;
            /* Hidden truth is only for assertions about the outcome. */
            uint64_t elapsed=g.now-out->clear_issue;
            out->reset_at_decision=f.drop_clear || elapsed<f.release_lag ||
                core_reset_at(&f.path,elapsed-f.release_lag);
        }
        if(g.stage==D11_RUN && policy!=TRACE_ONLY) {
            /* No independent completion source exists in this fixture.
             * Stop before issuing even a local ticket for IOCTL=5. */
            out->decision=g.now;
            out->unconfirmed=true;
            d11_stop(&g,D11_DENIED);
            goto stop;
        }
        /* Reserve time for the two low observations and final settle. */
        unsigned reserve=g.stage==D11_CLEAR?POLL_US+RUN_WAIT:RUN_WAIT;
        if(r.store && g.now>D11_LIMIT_US-reserve) {
            d11_stop(&g,D11_EXPIRED);
            goto stop;
        }
        uint64_t ticket=d11_issue(&g,g.now);
        if(!ticket || !d11_check(&g,r.offset,4,r.store,value,false) ||
           !d11_complete(&g,ticket,g.now))goto stop;
        if(!r.store)continue;
        out->stores++;
        if(r.offset==CLK_RESET && value==1) {
            arrival=g.now+f.assertion_lag;
            if(!d11_delay(&g,ASSERT_WAIT))goto stop;
        } else if(r.offset==CLK_RESET) {
            out->clear_stores++;
            out->clear_issue=g.now;
        } else {
            *cell=value;
            if(value==5) {
                out->run_stores++;
                out->running_in_reset=out->reset_at_decision;
            }
        }
    }
    if(!d11_delay(&g,RUN_WAIT))goto stop;
    assert(g.stage==D11_DONE && !g.pending && !g.releases && out->stores==4);
    out->finish=g.now;
    return true;
stop:
    d11_stop(&g,D11_VALUE);
    out->error=g.error;
    assert(!d11_issue(&g,g.now) && !g.pending);
    return false;
}

static struct hold_result hold_case(bool phase,struct hold_fault f,bool accepted,unsigned stores) {
    struct hold_result r={0};
    bool matched=hold_replay(phase,f,&r,TRACE_ONLY);
    assert(matched==accepted && r.stores==stores && r.polls<=RELEASE_LIMIT/POLL_US+2);
    if(matched) {
        assert(r.error==D11_OK && r.first_high>=ASSERT_WAIT);
        assert(r.clear_issue>=r.first_high+HOLD_US && r.finish<=D11_LIMIT_US);
        assert(r.finish>=r.clear_issue+POLL_US+RUN_WAIT);
    } else assert(r.error!=D11_OK && !r.finish);
    return r;
}

static void hold_tests(void) {
    unsigned cases=0;
    for(unsigned phase=0;phase<2;phase++) {
        for(unsigned lag=0;lag<=D11_LIMIT_US+1;lag++) {
            unsigned first=lag<ASSERT_WAIT?ASSERT_WAIT:lag;
            unsigned minimum=first+HOLD_US+POLL_US+RUN_WAIT;
            bool fits=minimum<=D11_LIMIT_US;
            struct hold_result r=hold_case(phase,(struct hold_fault){.assertion_lag=lag},
                                           fits,fits?4:2);
            if(fits) {
                assert(r.first_high==first && r.finish==minimum && r.level_held);
                assert(r.delivered && r.clear_issue-lag>=HOLD_US && !r.running_in_reset);
            } else assert(r.error==D11_EXPIRED);

            fits=lag<=RELEASE_LIMIT;
            r=hold_case(phase,(struct hold_fault){.release_lag=lag},fits,fits?4:3);
            if(fits) {
                unsigned waits=(lag+POLL_US-1)/POLL_US;
                assert(r.polls==waits+2 && !r.running_in_reset);
                assert(r.finish==r.clear_issue+(waits+1)*POLL_US+RUN_WAIT);
            } else assert(r.error==D11_STUCK);
            cases+=2;
        }

        /* Full release latency plus a slow assertion consumes the same
         * phase budget. Check both sides of the inclusive boundary. */
        struct hold_fault edge={.assertion_lag=D11_LIMIT_US-RELEASE_LIMIT-HOLD_US-POLL_US-RUN_WAIT,
                                .release_lag=RELEASE_LIMIT};
        assert(hold_case(phase,edge,true,4).finish==D11_LIMIT_US);
        edge.oversleep=1;
        assert(hold_case(phase,edge,false,3).error==D11_EXPIRED);
        hold_case(phase,(struct hold_fault){.oversleep=D11_LIMIT_US},false,2);
        for(unsigned read=1;read<=4;read++) {
            unsigned stores=read<=2?2:3;
            hold_case(phase,(struct hold_fault){.old_ticket=read},false,stores);
            hold_case(phase,(struct hold_fault){.corrupt=read},false,stores);
        }
        /* A low on either assertion read fails. A stale high on the
         * first release poll costs one interval. A rebound fails. */
        hold_case(phase,(struct hold_fault){.invert=1},false,2);
        hold_case(phase,(struct hold_fault){.invert=2},false,2);
        assert(hold_case(phase,(struct hold_fault){.invert=3},true,4).polls==3);
        hold_case(phase,(struct hold_fault){.invert=4},false,3);
        struct hold_fault lost={.drop_assert=true};
        struct hold_result r=hold_case(phase,lost,!phase,phase?2:4);
        assert(!r.delivered);
        if(!phase)assert(r.level_held);
        lost.stale_high=1;
        hold_case(phase,lost,!phase,phase?2:4);
        lost.stale_high=2;
        r=hold_case(phase,lost,true,4);
        assert(!r.delivered && r.level_held==!phase);
        r=hold_case(phase,(struct hold_fault){.glitch=true},true,4);
        assert(!r.level_held);

        struct hold_fault stuck={.drop_clear=true};
        assert(hold_case(phase,stuck,false,3).error==D11_STUCK);
        stuck.stale_low=1;
        hold_case(phase,stuck,false,3);
        stuck.stale_low=2;
        assert(hold_case(phase,stuck,true,4).running_in_reset);
        /* A slow release can also be hidden by two false lows. */
        assert(hold_case(phase,(struct hold_fault){.release_lag=POLL_US+1,.stale_low=2},
                         true,4).running_in_reset);
    }
    printf("PASS %u hold timing cases, deadline boundaries and single release store\n",cases);
    puts("PASS counterexamples: lost assertion, inter-sample glitch and repeated stale levels");
}

/* Distinguish immediate same-address repetition from an arbitrary old
 * value or an alias. Count only synthetic cases, never hardware rates. */
static void last_reset_tests(void) {
    unsigned cases=0;
    for(unsigned phase=0;phase<2;phase++) {
        for(unsigned repeats=1;repeats<=RELEASE_LIMIT/POLL_US+1;repeats++) {
            struct hold_fault f={.repeat_last_reset=repeats,.drop_clear=true};
            struct hold_result stuck=hold_case(phase,f,false,3);
            assert(stuck.error==D11_STUCK && stuck.levels[1]==1);
            for(unsigned i=2;i<stuck.reads;i++)assert(stuck.levels[i]==1);
            f.drop_clear=false;
            bool fits=repeats<=RELEASE_LIMIT/POLL_US;
            struct hold_result clear=hold_case(phase,f,fits,fits?4:3);
            if(fits)assert(!clear.running_in_reset && clear.polls==repeats+2);
            else assert(clear.error==D11_STUCK);
            cases+=2;
        }
        /* One false low followed by a repeat is enough. A real low
         * followed by reset reassertion can also be hidden by one repeat. */
        struct hold_fault old={.drop_clear=true,.stale_low=1,.repeat_last_reset=1};
        assert(hold_case(phase,old,true,4).running_in_reset);
        struct hold_fault bounce={.path={.reassert_us=1},.repeat_after_low=true};
        hold_case(phase,bounce,false,3);
        /* Inject a repeat only after the first truthful low. */
        bounce.repeat_last_reset=1;
        assert(hold_case(phase,bounce,true,4).running_in_reset);
    }
    printf("PASS %u last-value release cases and false-low/rebound counterexamples\n",cases);
}
