/* Q35 only. Comparator 1 replays one delayed pulse from the masked old
 * comparator 0. The in-service test uses only genuine comparator 0 IRQs. */
enum { SERVICE, EARLY, LATE_ONLY, OLD_FIRST, NEW_FIRST, TAIL, MODES,
       AUX=17, AUX_CFG=0x120, AUX_CMP=0x128, AUX_ROUTE=AUX<<9 };
struct transit_row {
    uint64_t old,old_due,cancelled,state,relay,token,due,armed_at,overlap;
    uint64_t old_cmp,aux_cmp,new_cmp,clean_cmp;
    uint64_t first,second,calls,eois,discard,irq,ignored,clean,clean_due,clean_irq,work;
};
static volatile struct transit_row runs[2*MODES];
static volatile struct transit_row *volatile active;
static struct scheduler_wait_queue observations;
static volatile unsigned mode;

static unsigned vector_bits(void) {
    struct lapic_vector_state state;
    REQUIRE(lapic_vector_snapshot(VECTOR,&state));
    return state.bits;
}

static void hold_until(uint64_t target) {
    uint64_t now=timer_monotonic_us();
    if(now<target)REQUIRE(timer_delay_us(target-now));
}

static uint64_t test_arm(uint64_t due) {
    uint64_t token=arm(due);
    if(!token) {
        uint64_t now=timer_monotonic_us();
        print("refused mode status epoch due now");
        field(mode);field(status);field(epoch);field(due);field(now);
        finish("\nFAIL transit arm",2);
    }
    return token;
}

static void replace_timer(volatile struct transit_row *r,uint64_t due) {
    r->state=vector_bits();
    REQUIRE(r->state==(mode==SERVICE?1u:0u));
    REQUIRE(cancel(r->old) && quarantine && !cancel(r->old));
    r->cancelled=timer_monotonic_us();
    if(mode!=SERVICE && mode!=LATE_ONLY)REQUIRE(ioapic_mask_gsi(GSI,false));
    r->due=due;
    r->token=test_arm(due);
    r->armed_at=timer_monotonic_us();
    r->new_cmp=HPET(COMPARE);
    REQUIRE(r->token==r->old+1 && ambiguous==r->token && !cancel(r->old));
    REQUIRE(vector_bits()==r->state && r->armed_at<due);
}

static bool transit_irq(void *arg) {
    volatile struct transit_row *r=active;
    REQUIRE(r && vector_bits()==1 && r->calls==r->eois);
    if(r->clean) {
        r->calls++;
        return expired(arg);
    }
    REQUIRE(r->calls<2);
    uint64_t now=timer_monotonic_us();
    if(!r->calls)r->first=now;else r->second=now;
    if(!r->calls && mode==SERVICE) {
        /* Cancel between APIC acceptance and the ordinary expiry check.
         * Hold A in service until B is actually pending on the same vector. */
        replace_timer(r,now+2500);
        for(unsigned j=0;j<100000 && timer_monotonic_us()-now<6000;j++) {
            if(vector_bits()==3)break;
            __asm__ volatile("pause");
        }
        r->overlap=vector_bits();
        REQUIRE(r->overlap==3);
    }
    r->calls++;
    return expired(arg);
}

static void transit_eoi(void *arg) {
    (void)arg;
    volatile struct transit_row *r=active;
    REQUIRE(r && !(vector_bits()&1) && r->calls==r->eois+1);
    r->eois++;
    scheduler_wake_all(&observations);
}

static bool observed(void *goal) {
    return active->eois>=*(unsigned *)goal;
}
static void wait_eois(unsigned goal) {
    /* A wake only indicates progress. Recheck after each EOI without
     * extending the original timeout, including a wake on the first edge. */
    uint64_t cutoff=timer_ticks()+5;
    for(unsigned i=0;i<goal && !observed(&goal) && timer_ticks()<cutoff;i++) {
        enable();
        REQUIRE(scheduler_wait_timeout(&observations,observed,&goal,cutoff));
        disable();
    }
    REQUIRE(active->eois==goal && active->calls==goal && !observations.waiters);
}

/* The input of the delay model is an expired, masked HPET source.
 * Program its delayed output before cancellation. An independent host
 * trace checks the actual pin order including pulses merged in the LAPIC. */
static void relay(volatile struct transit_row *r) {
    /* With the old route masked, let the system tick run while A expires. */
    enable();
    hold_until(r->old_due+600);
    disable();
    REQUIRE(HPET(COUNTER)>=HPET(COMPARE) && !vector_bits());
    bool old_first=mode==EARLY || mode==OLD_FIRST;
    uint64_t start=timer_monotonic_us();
    bool separate=mode==EARLY || mode==TAIL;
    uint64_t early=separate?4500:3300,late=separate?10500:5500;
    uint64_t delay=old_first?early:late;
    r->relay=start+delay;
    uint64_t count=HPET(COUNTER),delta=(delay*1000000000ull+period_fs-1)/period_fs;
    REQUIRE(count<UINT64_MAX-delta);
    HPET(AUX_CMP)=count+delta;
    r->aux_cmp=HPET(AUX_CMP);
    REQUIRE(r->aux_cmp==count+delta);
    HPET(AUX_CFG)=AUX_ROUTE|ENABLE;
    REQUIRE((HPET(AUX_CFG)&0x7f0e)==(AUX_ROUTE|ENABLE));
    replace_timer(r,start+(old_first?late:early));
    REQUIRE(r->armed_at<r->relay);
    if(mode==OLD_FIRST || mode==NEW_FIRST || mode==LATE_ONLY) {
        hold_until(start+late+800);
        /* A comparator passing its target does not imply LAPIC arrival. */
        for(unsigned j=0;j<100000 && timer_monotonic_us()-start<8000;j++) {
            if(vector_bits()==2 && HPET(COUNTER)>=count+delta && HPET(COUNTER)>=HPET(COMPARE))break;
            __asm__ volatile("pause");
        }
        r->overlap=vector_bits();
        REQUIRE(r->overlap==2 && HPET(COUNTER)>=count+delta && HPET(COUNTER)>=HPET(COMPARE));
    }
}

static void transit(uint64_t caps) {
    uint32_t low,high;
    REQUIRE(((caps>>8)&31)>=1);
    uint64_t original=HPET(AUX_CFG),cmp=HPET(AUX_CMP);
    REQUIRE((original&(1ull<<(32+AUX))) && (original&32) && !(original&ENABLE));
    REQUIRE(ioapic_read_gsi(AUX,&low,&high) && (low&65536));
    REQUIRE(ioapic_prepare_gsi(AUX,VECTOR,false,false));
    HPET(AUX_CFG)=AUX_ROUTE;
    REQUIRE(ioapic_mask_gsi(AUX,false));
    tracking=true;
    for(unsigned i=0;i<2*MODES;i++) {
        if(i==MODES) {
            enable();
            REQUIRE(scheduler_spawn("transit-load",load,NULL));
            scheduler_yield();
            disable();
            REQUIRE(slices);
        }
        mode=i%MODES;
        volatile struct transit_row *r=&runs[i];
        active=r;
        uint64_t ignored=spurious;
        REQUIRE(!armed && !completed && !ambiguous && !discarded && !quarantine && !vector_bits());
        REQUIRE(ioapic_mask_gsi(GSI,mode!=SERVICE));
        r->old_due=timer_monotonic_us()+1800;
        r->old=test_arm(r->old_due);
        REQUIRE(r->old==3+3*i);
        r->old_cmp=HPET(COMPARE);
        if(mode!=SERVICE)relay(r);
        unsigned expected=mode==SERVICE || mode==EARLY || mode==TAIL?2:1;
        wait_eois(expected);
        r->discard=discarded;
        r->irq=slot.irq;
        r->ignored=spurious-ignored;
        REQUIRE(!armed && !completed && !queue.waiters && quarantine && ambiguous==r->token);
        REQUIRE(discarded==r->token && r->irq>=r->due && r->ignored==expected-1);
        REQUIRE(!arm(timer_monotonic_us()+3000) && status==BUSY);
        REQUIRE(!cancel(r->token) && !vector_bits());
        /* Reset only the controlled fixture after the expected pulses
         * and EOIs. This is not a general proof that a route is drained. */
        HPET(AUX_CFG)=AUX_ROUTE;
        REQUIRE(!(HPET(AUX_CFG)&ENABLE) && !(HPET(CONFIG)&ENABLE));
        REQUIRE(ioapic_mask_gsi(GSI,false));
        discarded=0;ambiguous=0;quarantine=false;
        r->clean_due=timer_monotonic_us()+4000;
        r->clean=test_arm(r->clean_due);
        REQUIRE(r->clean==r->token+1);
        r->clean_cmp=HPET(COMPARE);
        enable();
        uint64_t id=r->clean;
        REQUIRE(scheduler_wait_timeout(&queue,done,&id,timer_ticks()+5));
        disable();
        REQUIRE(completed==id && !armed && !discarded && !queue.waiters && !vector_bits());
        REQUIRE(r->eois==expected+1 && r->calls==r->eois && slot.irq>=r->clean_due);
        r->clean_irq=slot.irq;
        r->work=slices;
        completed=0;
        active=NULL;
    }
    tracking=false;
    REQUIRE(ioapic_mask_gsi(AUX,true));
    HPET(AUX_CMP)=cmp;
    HPET(AUX_CFG)=original;
    REQUIRE(HPET(AUX_CFG)==original && HPET(AUX_CMP)==cmp);
    print("aux");field(original);field(cmp);print("\n");
    REQUIRE(ioapic_restore_masked_gsi(AUX,low,high));
    uint32_t lo,hi;
    REQUIRE(ioapic_read_gsi(AUX,&lo,&hi) && lo==low && hi==high);
    enable();
}

static void report_transit(void) {
    for(unsigned i=0;i<2*MODES;i++) {
        struct transit_row r=runs[i];
        print("transit");field(i);field(r.old);field(r.old_due);field(r.cancelled);
        field(r.state);field(r.relay);field(r.token);field(r.due);field(r.armed_at);
        field(r.overlap);field(r.first);field(r.second);field(r.calls);field(r.eois);
        field(r.discard);field(r.irq);field(r.ignored);field(r.clean);
        field(r.clean_due);field(r.clean_irq);field(r.work);
        field(r.old_cmp);field(r.aux_cmp);field(r.new_cmp);field(r.clean_cmp);print("\n");
    }
}
