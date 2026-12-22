/* Timing counterexamples for the published BCM4360 reset sequence.
 * Units are virtual microseconds. Reads are ordered behind earlier stores,
 * with zero other latency. This is a lower-bound scenario, not a bus model.
 * No assumption about the minimum D11 pulse duration. */
enum { ASSERT_WAIT=10, RUN_WAIT=1 };
struct timing_result {
    uint64_t issued, delivered, sampled, released, finished;
    unsigned stores;
};

static enum d11_error timed_reset(bool second,unsigned delivery_lag,
                                  unsigned pre_wait,unsigned post_wait,
                                  struct timing_result *out) {
    struct d11_guard g={.stage=second?D11_IOST:D11_START,.second=second};
    struct d11_sample ram=baseline_sample(1,1);
    if(second) {
        ram.ctl=5;
        ram.reset=0;
    }
    bool queued=false;
    for(unsigned i=second?0:1;i<LENGTH;i++) {
        if(!second && i==2)continue;
        struct request r=script[i];
        /* Inject elapsed service time at two separate idle polls. */
        if(g.stage==D11_PRE_ASSERT && !d11_advance(&g,pre_wait))return g.error;
        if(g.stage==D11_PRE_CLEAR && !d11_advance(&g,post_wait))return g.error;
        uint64_t ticket=d11_issue(&g,g.now);
        assert(ticket);
        if(queued) {
            assert(!r.store && r.offset==CLK_RESET);
            if(g.now<out->delivered && !d11_at(&g,out->delivered))return g.error;
            out->sampled=g.now;
            ram.reset=1;
            queued=false;
        }
        unsigned *cell=slot(&ram,r.offset);
        assert(cell);
        unsigned value=r.store?r.value:*cell;
        assert(d11_check(&g,r.offset,4,r.store,value,false));
        assert(d11_complete(&g,ticket,g.now));
        if(!r.store)continue;
        out->stores++;
        if(r.offset==CLK_RESET && value==1) {
            out->issued=g.now;
            out->delivered=g.now+delivery_lag;
            queued=true;
            if(!d11_delay(&g,ASSERT_WAIT))return g.error;
        } else {
            if(r.offset==CLK_RESET)out->released=g.now;
            *cell=value;
        }
    }
    assert(g.stage==D11_DONE && !queued && ram.reset==0 && ram.ctl==5);
    if(!d11_delay(&g,RUN_WAIT))return g.error;
    out->finished=g.now;
    return D11_OK;
}

static void reset_timing_tests(void) {
    unsigned cases=0;
    for(unsigned phase=0;phase<2;phase++) {
        for(unsigned lag=0;lag<=D11_LIMIT_US+1;lag++) {
            struct timing_result t={0};
            enum d11_error e=timed_reset(phase,lag,0,0,&t);
            if(lag>D11_LIMIT_US-RUN_WAIT) {
                assert(e==D11_EXPIRED && t.stores==(lag>D11_LIMIT_US?2u:4u));
            } else {
                uint64_t sample=lag>ASSERT_WAIT?lag:ASSERT_WAIT;
                assert(e==D11_OK && t.stores==4 && !t.issued && t.delivered==lag);
                assert(t.sampled==sample && t.released==sample && t.finished==sample+RUN_WAIT);
                assert(t.released-t.delivered==(lag<ASSERT_WAIT?ASSERT_WAIT-lag:0));
            }
            cases++;
        }
        struct timing_result t={0};
        assert(timed_reset(phase,0,5000,989,&t)==D11_OK && t.finished==D11_LIMIT_US);
        t=(struct timing_result){0};
        assert(timed_reset(phase,0,5000,1001,&t)==D11_EXPIRED && t.stores==2);
    }
    printf("PASS %u delayed deliveries across both phases, including zero post-delivery dwell\n",cases);
}
