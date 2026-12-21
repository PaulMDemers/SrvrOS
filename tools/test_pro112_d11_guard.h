/* Host-only supervisor. Independent of the fault script and private STA.
 * Delays are requested microseconds, not measured wall time. A fault
 * permanently closes this attempt. Only a fresh fixture can start again. */
enum { CLK_CTL=0x1408, CLK_IOST=0x1500, CLK_RESET=0x1800, CLK_STATUS=0x1804 };
enum d11_stage {
    D11_IOST, D11_START, D11_RELEASED, D11_IDLE, D11_FORCE, D11_FORCED,
    D11_PRE_ASSERT, D11_ASSERT, D11_ASSERTED, D11_PRE_CLEAR, D11_CLEAR,
    D11_POST_CLEAR, D11_CLEARED, D11_RUN, D11_RUNNING, D11_DONE
};
enum d11_error {
    D11_OK, D11_ORDER, D11_DENIED, D11_VALUE, D11_BUSY, D11_STUCK, D11_TIME, D11_ABORT
};
struct d11_guard {
    enum d11_stage stage;
    enum d11_error error;
    bool second;
    unsigned busy, releases, delay;
};

static bool d11_stop(struct d11_guard *g,enum d11_error error) {
    if(!g->error)g->error=error;
    return false;
}

static bool d11_delay(struct d11_guard *g,uint64_t us) {
    if(g->error)return false;
    /* Allow one 500 x 10 us busy wait plus reset overhead. Bound the
     * whole sequence even when individual polls succeed just in time. */
    if(us>6000u-g->delay)return d11_stop(g,D11_TIME);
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
static void d11_guard_tests(void) {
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
