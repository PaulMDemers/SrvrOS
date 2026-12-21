/* Host-only RP03 state model. All inputs are copies or synthetic witnesses.
 * Ticks express event order and budgets, not hardware timing guidance.
 * No PCI backend, driver entry point or DMA capability exists here. */
enum { RP_RESET=0x40, RP_UP=0x7011, RP_DOWN=0x1011, RP_TRAIN=0x1811,
       RP_LIMIT=16, RP_FENCED=0x402, RP_MASKED=0x400 };
enum rp_result { RP_BLOCKED, RP_COLD_REQUIRED, RP_REQUALIFIED };
struct rp_config {
    uint32_t identity, revision, subsystem, pm, msi, express, link;
    uint32_t windows[5], bars[4];
    uint16_t command;
};
static const struct rp_config rp_baseline={
    0x43a014e4,0x02800003,0x0134106b,0x4108,0x806805,0x20010,0x10110143,
    {0x18001000,0x18101000,0,0,0},{0xa0600004,0,0xa0400004,0},RP_FENCED
};
struct rp_trial {
    struct d11_owner owner;
    struct rp_config before, returned;
    struct d11_sample samples[2];
    uint32_t port, buses, aperture;
    uint16_t bridge, down_status, link[RP_LIMIT], device_status;
    uint32_t ue,ce;
    unsigned held_ticks, link_loss_at;
    bool exclusive, containment, drained, pending, new_error, reset_confirmed;
    bool cold, power_off, fresh_boot, stuck_reset;
    uint64_t epoch;
    unsigned barrier, lose_at, corrupt_at, pulses, polls, access, writes;
};

static bool rp_identity(const struct rp_config *c) {
    return c->identity==rp_baseline.identity && c->revision==rp_baseline.revision &&
        c->subsystem==rp_baseline.subsystem && c->pm==rp_baseline.pm &&
        c->msi==rp_baseline.msi && c->express==rp_baseline.express &&
        c->link==rp_baseline.link && !memcmp(c->windows,rp_baseline.windows,sizeof c->windows);
}
static bool rp_fenced(const struct rp_config *c) {
    return rp_identity(c) && c->command==RP_FENCED &&
        !memcmp(c->bars,rp_baseline.bars,sizeof c->bars);
}
static bool rp_check(struct rp_trial *r) {
    if(++r->barrier==r->lose_at)r->containment=false;
    return r->barrier!=r->link_loss_at && r->port==0x8c148086 &&
        r->buses==0x20200 && r->aperture==0xa060a040 &&
        r->exclusive && r->containment && r->drained && !r->pending && !r->new_error;
}
static bool rp_pulse(struct rp_trial *r) {
    uint16_t original=r->bridge;
    r->bridge|=RP_RESET;
    r->pulses++;
    bool held=rp_check(r) && r->held_ticks>=2 && r->held_ticks<=4 && r->down_status==RP_DOWN;
    /* Even a failed pulse attempts to retire the simulated reset bit.
     * Never retry or proceed to the endpoint on ambiguous release. */
    if(!r->stuck_reset)r->bridge=original;
    return held && r->bridge==original && rp_check(r);
}
static bool rp_link(struct rp_trial *r) {
    unsigned stable=0;
    while(r->polls<RP_LIMIT) {
        if(!rp_check(r))return false;
        unsigned status=r->link[r->polls++];
        if(status==RP_UP) {
            if(++stable==2)return true;
        } else if(status==RP_DOWN || status==RP_TRAIN)stable=0;
        else return false;
    }
    return false;
}
static bool rp_clean(const struct rp_trial *r) {
    /* Only auxiliary power may be set. No W1C to manufacture a pass. */
    return !(r->device_status&~0x10u) && !r->ue && !r->ce;
}
static bool rp_restore(struct rp_trial *r) {
    struct rp_config *c=&r->returned;
    if(!rp_check(r))return false;
    r->access++;
    if(!rp_identity(c) || !rp_clean(r) || (c->command!=0 && c->command!=RP_MASKED))
        return false;
    /* Accept only an intact or unassigned BAR pair. Never replay the
     * original BME, status, MSI, PM, selector or vendor registers. */
    for(unsigned i=0;i<4;i+=2)
        if(c->bars[i+1] || (c->bars[i]!=4 && c->bars[i]!=rp_baseline.bars[i]))return false;
    if(!rp_check(r))return false;
    c->command=RP_MASKED;
    if(++r->writes==r->corrupt_at || !rp_check(r) || c->command!=RP_MASKED)return false;
    for(unsigned i=0;i<4;i+=2) {
        if(c->bars[i]==rp_baseline.bars[i])continue;
        if(!rp_check(r) || c->command!=RP_MASKED)return false;
        c->bars[i]=rp_baseline.bars[i];
        if(++r->writes==r->corrupt_at)c->bars[i]^=0x1000;
        if(!rp_check(r) || c->bars[i]!=rp_baseline.bars[i] || c->bars[i+1])return false;
    }
    if(!rp_check(r) || !rp_identity(c))return false;
    c->command=RP_FENCED;
    if(++r->writes==r->corrupt_at)c->command=RP_MASKED;
    return rp_check(r) && rp_fenced(c);
}
static enum rp_result rp_recover(struct rp_trial *r) {
    if(r->owner.state!=NEED_RESET || r->pulses || r->barrier)return RP_BLOCKED;
    bool ok=rp_check(r) && !(r->bridge&RP_RESET);
    if(r->cold) {
        /* Fresh firmware configuration is inspected after a separate
         * fence, never reconstructed from the preceding boot. */
        ok=ok && r->power_off && r->fresh_boot;
    } else {
        ok=ok && rp_fenced(&r->before) && rp_pulse(r);
    }
    if(!ok || !rp_link(r) || !rp_check(r) ||
       !full_reset_evidence(&r->owner,r->epoch,r->reset_confirmed))goto failed;
    if(r->cold) {
        if(!rp_fenced(&r->returned) || !rp_clean(r))goto failed;
    } else if(!rp_restore(r))goto failed;
    for(unsigned i=0;i<2;i++)
        if(!rp_check(r) || !rp_fenced(&r->returned) ||
           !recovery_sample(&r->owner,r->samples[i]))goto failed;
    if(rp_check(r) && r->owner.state==QUALIFIED)return RP_REQUALIFIED;
failed:
    quarantine(&r->owner);
    return r->cold?RP_BLOCKED:RP_COLD_REQUIRED;
}

/* Positive controls assume witnesses that no saved native session has. */
static struct rp_trial rp_fixture(bool cold) {
    struct rp_trial r={
        .owner={.state=NEED_RESET,.epoch=7,.exposed=true},
        .before=rp_baseline,.returned=rp_baseline,
        .samples={baseline_sample(8,1),baseline_sample(8,2)},
        .port=0x8c148086,.buses=0x20200,.aperture=0xa060a040,
        .bridge=2,.device_status=0x10,.link={RP_DOWN,RP_TRAIN,RP_UP,RP_UP},
        .exclusive=true,.containment=true,.drained=true,.reset_confirmed=true,
        .cold=cold,.power_off=cold,.fresh_boot=cold,.down_status=RP_DOWN,.held_ticks=2,.epoch=8
    };
    if(!cold) {
        r.returned.command=0;
        r.returned.bars[0]=r.returned.bars[2]=4;
    }
    return r;
}
static unsigned rp_refusals;
static void rp_reject(struct rp_trial r) {
    assert(rp_recover(&r)==(r.cold?RP_BLOCKED:RP_COLD_REQUIRED));
    assert(r.owner.state==NEED_RESET && !recovery_begin(&r.owner,true,true));
    assert(r.pulses<=1 && r.polls<=RP_LIMIT && r.access<=1 && r.writes<=4);
    assert(!r.cold || (!r.pulses && !r.writes));
    if(r.writes)assert(!(r.returned.command&4));
    if(r.pulses && !r.stuck_reset)assert(r.bridge==2);
    unsigned writes=r.writes,pulses=r.pulses;
    assert(rp_recover(&r)==RP_BLOCKED && r.writes==writes && r.pulses==pulses);
    rp_refusals++;
}
static void rp_tests(void) {
    struct rp_trial t=rp_fixture(false);
    /* Archived fence and clear Transactions Pending alone. */
    t.containment=t.drained=t.reset_confirmed=false;
    assert(rp_recover(&t)==RP_COLD_REQUIRED && !t.pulses && !t.writes && !t.access);
    /* Carry an interrupted, partly restored image into a distinct cold
     * start. No new epoch from a warm restart or the same reset receipt. */
    t=rp_fixture(false);
    t.corrupt_at=3;
    assert(rp_recover(&t)==RP_COLD_REQUIRED && t.owner.epoch==8);
    assert(t.returned.command==RP_MASKED && !rp_fenced(&t.returned));
    struct rp_trial fresh=rp_fixture(true);
    fresh.owner=t.owner;
    rp_reject(fresh);
    fresh.epoch=9;
    fresh.samples[0]=baseline_sample(9,1);
    fresh.samples[1]=baseline_sample(9,2);
    fresh.power_off=false;
    rp_reject(fresh);
    fresh.power_off=true;
    assert(rp_recover(&fresh)==RP_REQUALIFIED && !fresh.writes && !fresh.pulses);
    for(unsigned cold=0;cold<=1;cold++) {
        struct rp_trial start=rp_fixture(cold);
        t=start;
        assert(rp_recover(&t)==RP_REQUALIFIED && t.owner.state==QUALIFIED);
        assert(t.pulses==!cold && t.bridge==2 && t.polls==4 && t.writes==(cold?0:4));
        assert(rp_fenced(&t.returned) && t.owner.epoch==8);
        unsigned checkpoints=t.barrier;
        for(unsigned i=1;i<=checkpoints;i++) {
            t=start;t.lose_at=i;rp_reject(t);
            t=start;t.link_loss_at=i;rp_reject(t);
        }
        t=start;t.port^=1;rp_reject(t);
        t=start;t.buses^=0x10000;rp_reject(t);
        t=start;t.aperture^=0x100000;rp_reject(t);
        t=start;t.exclusive=false;rp_reject(t);
        t=start;t.drained=false;rp_reject(t);
        t=start;t.pending=true;rp_reject(t);
        t=start;t.new_error=true;rp_reject(t);
        t=start;t.bridge|=RP_RESET;rp_reject(t);
        t=start;t.reset_confirmed=false;
        assert(rp_recover(&t)==(cold?RP_BLOCKED:RP_COLD_REQUIRED) && t.polls==4 &&
               !t.access && !t.writes && t.owner.state==NEED_RESET);
        t=start;t.epoch=7;rp_reject(t);
        t=start;t.samples[1].serial=1;rp_reject(t);
        t=start;t.samples[1].epoch=7;rp_reject(t);
        t=start;t.samples[0].reset=0;rp_reject(t);
        t=start;t.samples[1].ctl=5;rp_reject(t);
        t=start;t.samples[1].drained=false;rp_reject(t);
        t=start;t.returned.command=6;rp_reject(t);
        t=start;t.device_status=0x12;rp_reject(t);
        t=start;t.ue=0x8000;rp_reject(t);
        t=start;t.ce=0x2000;rp_reject(t);
        t=start;t.device_status=0x30;rp_reject(t);
        t=start;t.returned.identity=UINT32_MAX;rp_reject(t);
        t=start;t.returned.revision++;rp_reject(t);
        t=start;t.returned.subsystem=0x0112106b;rp_reject(t);
        t=start;t.returned.pm|=3;rp_reject(t);
        t=start;t.returned.msi|=0x10000;rp_reject(t);
        t=start;t.returned.express^=1;rp_reject(t);
        t=start;t.returned.link^=0x10000;rp_reject(t);
        for(unsigned i=0;i<5;i++) {
            t=start;t.returned.windows[i]^=0x1000;rp_reject(t);
        }
        for(unsigned i=0;i<4;i++) {
            t=start;t.returned.bars[i]^=0x1000;rp_reject(t);
        }
        for(unsigned i=0;i<16;i++) {
            t=start;t.link[2]^=1u<<i;
            if(t.link[2]!=RP_DOWN)rp_reject(t);
        }
        t=start;
        for(unsigned i=0;i<RP_LIMIT;i++)t.link[i]=i%2?RP_UP:RP_TRAIN;
        assert(rp_recover(&t)==(cold?RP_BLOCKED:RP_COLD_REQUIRED) &&
               t.polls==RP_LIMIT && !t.access && !t.writes);
        t=start;
        for(unsigned i=0;i<RP_LIMIT-2;i++)t.link[i]=RP_TRAIN;
        t.link[RP_LIMIT-2]=t.link[RP_LIMIT-1]=RP_UP;
        assert(rp_recover(&t)==RP_REQUALIFIED && t.polls==RP_LIMIT);
        if(cold) {
            t=start;t.power_off=false;rp_reject(t);
            t=start;t.fresh_boot=false;rp_reject(t);
            t=start;t.returned.command=0;rp_reject(t);
        } else {
            t=start;t.before.command=6;rp_reject(t);
            t=start;t.down_status=RP_UP;rp_reject(t);
            t=start;t.held_ticks=1;rp_reject(t);
            t=start;t.held_ticks=5;rp_reject(t);
            t=start;t.stuck_reset=true;rp_reject(t);
            for(unsigned i=1;i<=4;i++) {
                t=start;t.corrupt_at=i;rp_reject(t);
            }
            for(unsigned mask=0;mask<4;mask++) {
                t=start;t.held_ticks=4;
                if(mask&1)t.returned.bars[0]=rp_baseline.bars[0];
                if(mask&2)t.returned.bars[2]=rp_baseline.bars[2];
                assert(rp_recover(&t)==RP_REQUALIFIED && rp_fenced(&t.returned));
                assert(t.writes==4-(mask&1)-(mask>>1));
            }
        }
    }
    printf("PASS RP03 model: %u quarantines with retry blocked, link deadlines, BARs and cold starts\n",
           rp_refusals);
}
