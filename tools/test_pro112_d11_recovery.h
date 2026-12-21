/* Offline policy for a single simulated device. This owner outlives the
 * STA fixture. It never issues a write, including a compensating reset.
 * A full reset is an external event, not an action provided by the model. */
enum recovery_state { NEED_RESET, NEED_SAMPLES, QUALIFIED, IN_SEQUENCE };
struct d11_owner {
    enum recovery_state state;
    uint64_t epoch, serial;
    unsigned samples;
    bool exposed;
};
struct d11_sample {
    uint64_t epoch, serial;
    unsigned ctl, iost, reset, status;
    bool fenced, drained, valid;
};

static void quarantine(struct d11_owner *o) {
    o->state=NEED_RESET;
    o->samples=0;
}

static bool full_reset_evidence(struct d11_owner *o,uint64_t epoch,bool confirmed) {
    if(!confirmed || epoch<=o->epoch || o->state!=NEED_RESET)return false;
    *o=(struct d11_owner){.state=NEED_SAMPLES,.epoch=epoch};
    return true;
}

/* Only accept fresh, complete observations following the containment
 * barrier. Serial numbers identify acquisitions, not delivery order. */
static bool recovery_sample(struct d11_owner *o,struct d11_sample s) {
    if(o->state!=NEED_SAMPLES && o->state!=QUALIFIED)return false;
    if(s.epoch<o->epoch)return false;
    if(s.epoch!=o->epoch || !s.fenced || !s.drained) {
        o->epoch=s.epoch;
        quarantine(o);
        return false;
    }
    if(s.serial<=o->serial)return false;
    o->serial=s.serial;
    if(!s.valid || s.ctl!=0 || s.iost!=0x1008 || s.reset!=1 || s.status!=0) {
        quarantine(o);
        return false;
    }
    if(o->samples<2)o->samples++;
    if(o->samples==2)o->state=QUALIFIED;
    return true;
}

static bool recovery_begin(struct d11_owner *o,bool fenced,bool drained) {
    if(o->state!=QUALIFIED)return false;
    if(!fenced || !drained) {
        quarantine(o);
        return false;
    }
    o->state=IN_SEQUENCE;
    o->samples=0;
    return true;
}

/* Once a store passed validation, either the old or the new state can
 * survive an interruption. Exposure persists across both D11 phases. */
static void recovery_fail(struct d11_owner *o,enum d11_error error,
                          bool fenced,bool drained,uint64_t barrier) {
    bool transient=error==D11_ABORT || error==D11_DENIED ||
                   error==D11_TIME || error==D11_EXPIRED;
    if(!transient || o->state!=IN_SEQUENCE || o->exposed || !fenced ||
       !drained || barrier<=o->serial) {
        quarantine(o);
        return;
    }
    o->serial=barrier;
    o->state=NEED_SAMPLES;
}

static struct d11_sample baseline_sample(uint64_t epoch,uint64_t serial) {
    return (struct d11_sample){epoch,serial,0,0x1008,1,0,true,true,true};
}

static void requalify(struct d11_owner *o) {
    assert(o->state==NEED_SAMPLES && !recovery_begin(o,true,true));
    struct d11_sample s=baseline_sample(o->epoch,o->serial+1);
    assert(recovery_sample(o,s) && !recovery_begin(o,true,true));
    assert(!recovery_sample(o,s) && o->samples==1);
    assert(!recovery_sample(o,baseline_sample(o->epoch-1,s.serial+1)));
    s.serial++;
    assert(recovery_sample(o,s) && o->state==QUALIFIED);
}

#ifndef PRO112_PRIVATE
static void recovery_tests(void) {
    struct d11_owner o={0};
    assert(!recovery_begin(&o,true,true));
    assert(full_reset_evidence(&o,1,true));
    requalify(&o);
    assert(recovery_begin(&o,true,true));
    recovery_fail(&o,D11_EXPIRED,true,true,7);
    assert(!recovery_sample(&o,baseline_sample(1,6)));
    requalify(&o);
    struct d11_owner ready=o;
    for(unsigned i=0;i<2;i++) {
        o=ready;
        assert(!recovery_begin(&o,i,!i) && o.state==NEED_RESET);
        o=ready;
        assert(recovery_begin(&o,true,true));
        recovery_fail(&o,D11_ABORT,i,!i,10);
        assert(o.state==NEED_RESET);
    }
    for(unsigned i=0;i<4;i++) {
        o=ready;
        assert(recovery_begin(&o,true,true));
        recovery_fail(&o,D11_ABORT,true,true,10);
        struct d11_sample s=baseline_sample(1,11);
        if(i==0)s.valid=false;
        if(i==1)s.fenced=false;
        if(i==2)s.drained=false;
        if(i==3)s.epoch++;
        assert(!recovery_sample(&o,s) && o.state==NEED_RESET);
    }
    /* A write may have been lost or taken effect. Even a return to
     * the original tuple cannot prove that no posted write remains. */
    for(unsigned c=0;c<3;c++)
    for(unsigned reset=0;reset<2;reset++) {
        o=ready;
        assert(recovery_begin(&o,true,true));
        o.exposed=true;
        recovery_fail(&o,D11_ABORT,true,true,10);
        struct d11_sample s=baseline_sample(1,11);
        s.ctl=c==0?0:c==1?7:5;
        s.reset=reset;
        assert(!recovery_sample(&o,s) && o.state==NEED_RESET);
        assert(!recovery_begin(&o,true,true));
    }
    const unsigned controls[]={0,5,7,0xffff};
    unsigned cases=0;
    for(unsigned n=0;n<3;n++)
    for(unsigned c=0;c<4;c++)
    for(unsigned flags=0;flags<8;flags++) {
        o=ready;
        assert(recovery_begin(&o,true,true));
        o.exposed=true;
        recovery_fail(&o,D11_EXPIRED,true,true,10);
        assert(o.state==NEED_RESET);
        assert(!recovery_sample(&o,baseline_sample(1,11)));
        assert(!full_reset_evidence(&o,2,false) && !full_reset_evidence(&o,1,true));
        assert(full_reset_evidence(&o,2,true));
        for(unsigned j=1;j<=n;j++)assert(recovery_sample(&o,baseline_sample(2,j)));
        struct d11_sample s=baseline_sample(2,n+1);
        s.ctl=controls[c];
        s.reset^=flags&1;
        s.status=(flags>>1)&1;
        s.iost^=flags>>2;
        bool match=!c && !flags;
        assert(recovery_sample(&o,s)==match);
        assert(recovery_begin(&o,true,true)==(match && n>=1));
        if(!match)assert(o.state==NEED_RESET);
        cases++;
    }
    puts("PASS D11 recovery: fence, drain, reset evidence and stale samples");
    printf("PASS D11 recovery: %u profile and sample position cases\n",cases);
}
#endif
