/* Private host harness only. Initial observations from cd0b12ba3e20b20c:
 * IOCTL 0, IOST 1008, reset control 1 and status 0. Every subsequent
 * response is scripted, including readbacks. No store is ever applied.
 * Stop at the selected MAC control request, well before PHY or DMA. */
enum { CLK_CTL=0x1408, CLK_IOST=0x1500, CLK_RESET=0x1800, CLK_STATUS=0x1804 };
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
static unsigned clock_runs,clock_stops;

static void expect_clock(struct clock_script *s,unsigned off,bool write,unsigned value) {
    assert(s->length<sizeof s->events/sizeof *s->events);
    s->events[s->length++]=(struct clock_event){off,value,1,write,false};
}

static void expect_idle(struct clock_script *s,unsigned group,unsigned selected,unsigned busy) {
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

static bool clock_request(unsigned phase,unsigned off,unsigned n,bool write) {
    struct clock_script *s=&scripts[phase];
    assert(!missing && cfg[1]==baseline[1] && cfg[0x80/4]==CC+4096 && cfg[0x70/4]==WRAP+4096);
    assert(n==4 && s->index<=s->length);
    if(s->index==s->length) {
        assert(phase==target_phase && write && off==0x120 && offered==CONTROL);
        boundary_stop=true;
        timeout(BAD_REG,off);
    }
    struct clock_event *e=&s->events[s->index];
    assert(e->off==off && e->store==write && e->repeat);
    if(write)assert(offered==e->value);
    if(phase==target_phase && injection==INTERRUPT && s->index==cut_point)
        timeout(POLL_TIMEOUT,off);
    s->calls++;
    s->stores+=write;
    s->polls+=off==CLK_STATUS;
    if(phase==target_phase && injection==DELAY_STOP && off==CLK_STATUS)stall=true;
    if(!--e->repeat)s->index++;
    /* Resume the existing MAC and pattern fixture only after the
     * complete first script, never after a fault in the first reset. */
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
    if(fault==INTERRUPT)assert(!boundary_stop && s->index==cut && s->calls==cut);
    else if(fault==DELAY_STOP)assert(!boundary_stop && stall && s->polls==1 && s->index==2+2*phase);
    else {
        assert(boundary_stop && s->index==s->length && s->stores==3+tries);
        assert(s->polls==2+2*tries+(busy==501?500:busy));
        assert(s->calls==s->length+(busy==501?500:busy?busy-1:0));
    }
    clock_runs++;
    clock_stops+=boundary_stop;
    assert(report.allocated && report.allocated<=sizeof pool);
    for(unsigned i=0;i<sizeof pool;i++)assert(!pool[i]);
    for(unsigned i=0;i<sizeof regs;i++)assert(!regs[i]);
    for(unsigned i=0;i<sizeof ram;i++)assert(!ram[i]);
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
