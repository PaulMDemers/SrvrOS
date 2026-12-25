/* Host-only supervisor. Independent of the fault script and private STA.
 * Time is virtual and expressed in microseconds. A fault
 * permanently closes this attempt. Only a fresh fixture can start again. */
enum { CLK_CTL=0x1408, CLK_IOST=0x1500, CLK_RESET=0x1800, CLK_STATUS=0x1804 };
enum d11_stage {
    D11_IOST, D11_START, D11_RELEASED, D11_IDLE, D11_FORCE, D11_FORCED,
    D11_PRE_ASSERT, D11_ASSERT, D11_ASSERTED, D11_PRE_CLEAR, D11_CLEAR,
    D11_POST_CLEAR, D11_CLEARED, D11_RUN, D11_RUNNING, D11_DONE
};
enum d11_error {
    D11_OK, D11_ORDER, D11_DENIED, D11_VALUE, D11_BUSY, D11_STUCK, D11_TIME, D11_ABORT,
    D11_EXPIRED, D11_CLOCK
};
struct d11_guard {
    enum d11_stage stage;
    enum d11_error error;
    bool second;
    unsigned busy, releases, delay;
    uint64_t start, now, pending;
};

static bool d11_stop(struct d11_guard *g,enum d11_error error) {
    g->pending=0;
    if(!g->error)g->error=error;
    return false;
}

/* Inclusive per-sequence deadline. Subtract only after checking the
 * monotonic clock, so neither a wrap nor a backward sample buys time. */
enum { D11_LIMIT_US=6000 };
static bool d11_at(struct d11_guard *g,uint64_t now) {
    if(g->error)return false;
    if(now<g->now || now<g->start)return d11_stop(g,D11_CLOCK);
    g->now=now;
    if(now-g->start>D11_LIMIT_US)return d11_stop(g,D11_EXPIRED);
    return true;
}

static bool d11_advance(struct d11_guard *g,uint64_t delta) {
    if(delta>UINT64_MAX-g->now)return d11_stop(g,D11_CLOCK);
    return d11_at(g,g->now+delta);
}

/* Never recycle a ticket across guard resets. The host replay is serial. */
static uint64_t d11_issue(struct d11_guard *g,uint64_t now) {
    static uint64_t next;
    if(!d11_at(g,now))return 0;
    if(g->pending || g->stage==D11_DONE || next==UINT64_MAX) {
        d11_stop(g,D11_ORDER);
        return 0;
    }
    return g->pending=++next;
}

static bool d11_complete(struct d11_guard *g,uint64_t ticket,uint64_t now) {
    if(!d11_at(g,now) || !ticket || ticket!=g->pending)return false;
    g->pending=0;
    return true;
}

static bool d11_delay(struct d11_guard *g,uint64_t us) {
    if(g->error)return false;
    /* Allow one 500 x 10 us busy wait plus reset overhead. Bound the
     * whole sequence even when individual polls succeed just in time. */
    if(us>D11_LIMIT_US-g->delay)return d11_stop(g,D11_TIME);
    if(!d11_advance(g,us))return false;
    g->delay+=(unsigned)us;
    return true;
}

static bool d11_check(struct d11_guard *g,unsigned off,unsigned width,bool store,
                      unsigned value,bool denied) {
    static const struct { unsigned off,value; bool store; } steps[]={
        [D11_IOST]={CLK_IOST,0x1008,false},
        [D11_START]={CLK_CTL,0,false},
        [D11_RELEASED]={CLK_RESET,0,false},
        [D11_IDLE]={CLK_STATUS,0,false},
        [D11_FORCE]={CLK_CTL,7,true},
        [D11_FORCED]={CLK_CTL,7,false},
        [D11_PRE_ASSERT]={CLK_STATUS,0,false},
        [D11_ASSERT]={CLK_RESET,1,true},
        [D11_ASSERTED]={CLK_RESET,1,false},
        [D11_PRE_CLEAR]={CLK_STATUS,0,false},
        [D11_CLEAR]={CLK_RESET,0,true},
        [D11_POST_CLEAR]={CLK_STATUS,0,false},
        [D11_CLEARED]={CLK_RESET,0,false},
        [D11_RUN]={CLK_CTL,5,true},
        [D11_RUNNING]={CLK_CTL,5,false}
    };
    if(g->error)return false;
    if(g->stage>=D11_DONE || width!=4 || steps[g->stage].off!=off ||
       steps[g->stage].store!=store)return d11_stop(g,D11_ORDER);
    if(denied)return d11_stop(g,D11_DENIED);
    if(off==CLK_STATUS && value==1) {
        if(++g->busy>500)return d11_stop(g,D11_BUSY);
        return true;
    }
    if(g->stage==D11_CLEARED && value==1) {
        if(++g->releases>=9)return d11_stop(g,D11_STUCK);
        g->stage=D11_PRE_CLEAR;
        return true;
    }
    unsigned expected=g->stage==D11_START && g->second?5:steps[g->stage].value;
    if(value!=expected)return d11_stop(g,D11_VALUE);
    g->busy=0;
    if(g->stage==D11_START && !g->second)g->stage=D11_IDLE;
    else g->stage++;
    return true;
}

#ifndef PRO112_PRIVATE
static void d11_deadline_tests(void) {
    struct d11_guard g={.start=100,.now=100,.stage=D11_START};
    uint64_t first=d11_issue(&g,100);
    assert(first && d11_complete(&g,first,6099));
    uint64_t second=d11_issue(&g,6099);
    assert(second && !d11_complete(&g,first,6100) && g.pending==second);
    assert(d11_complete(&g,second,6100) && !d11_complete(&g,second,6100));
    assert(!d11_issue(&g,6101) && g.error==D11_EXPIRED);
    g=(struct d11_guard){.stage=D11_START};
    first=d11_issue(&g,0);
    assert(first && !d11_at(&g,6001) && g.error==D11_EXPIRED && !g.pending);
    assert(!d11_complete(&g,first,6002));
    g=(struct d11_guard){.stage=D11_START};
    second=d11_issue(&g,0);
    assert(second && !d11_complete(&g,first,1) && g.pending==second);
    assert(d11_complete(&g,second,2));
    assert(!d11_at(&g,1) && g.error==D11_CLOCK);
    g=(struct d11_guard){.start=UINT64_MAX-10,.now=UINT64_MAX-10};
    assert(d11_advance(&g,10) && !d11_advance(&g,1) && g.error==D11_CLOCK);
    g=(struct d11_guard){.stage=D11_START};
    assert(d11_issue(&g,0) && !d11_issue(&g,1) && g.error==D11_ORDER && !g.pending);
    puts("PASS D11 virtual clock: inclusive deadline, missing and stale responses, rollback and overflow");
}

static void d11_guard_tests(void) {
    d11_deadline_tests();
    struct d11_guard g={.stage=D11_START};
    assert(d11_delay(&g,6000) && !d11_delay(&g,1) && g.error==D11_TIME);
    assert(!d11_check(&g,CLK_CTL,4,false,0,false) && g.error==D11_TIME);
    g=(struct d11_guard){.stage=D11_START};
    assert(!d11_delay(&g,UINT64_MAX) && g.error==D11_TIME);
    g=(struct d11_guard){.stage=D11_START};
    assert(!d11_check(&g,CLK_CTL,2,false,0,false) && g.error==D11_ORDER);
    g=(struct d11_guard){.stage=D11_START};
    assert(d11_check(&g,CLK_CTL,4,false,0,false));
    for(unsigned i=0;i<500;i++)assert(d11_check(&g,CLK_STATUS,4,false,1,false));
    struct d11_guard late=g;
    assert(!d11_check(&late,CLK_STATUS,4,false,1,false) && late.error==D11_BUSY);
    assert(d11_check(&g,CLK_STATUS,4,false,0,false));
    assert(d11_check(&g,CLK_CTL,4,true,7,false));
    assert(d11_check(&g,CLK_CTL,4,false,7,false));
    assert(d11_check(&g,CLK_STATUS,4,false,0,false));
    assert(d11_check(&g,CLK_RESET,4,true,1,false));
    assert(d11_check(&g,CLK_RESET,4,false,1,false));
    for(unsigned i=1;i<=9;i++) {
        assert(d11_check(&g,CLK_STATUS,4,false,0,false));
        assert(d11_check(&g,CLK_RESET,4,true,0,false));
        assert(d11_check(&g,CLK_STATUS,4,false,0,false));
        if(i==9) {
            late=g;
            assert(!d11_check(&late,CLK_RESET,4,false,1,false) && late.error==D11_STUCK);
        }
        assert(d11_check(&g,CLK_RESET,4,false,i!=9,false));
    }
    assert(d11_check(&g,CLK_CTL,4,true,5,false));
    assert(d11_check(&g,CLK_CTL,4,false,5,false) && g.stage==D11_DONE);
    assert(!d11_check(&g,CLK_CTL,4,false,5,false) && g.error==D11_ORDER);
    puts("PASS D11 guard: synthetic deadlines, request order and retry limits");
}
#endif
