/* Linux host only. The owner and adapter are the unchanged freestanding
 * objects. After request 30 both simulated BARs are inaccessible. A
 * separate cursor can consume exact callbacks without calling the adapter.
 * At each stop pass the actual request to the unmodified adapter, which
 * must refuse it. No selector here changes the owner's PCI copy. */
#ifndef PRO112_PRIVATE
#error Requires the private STA host test
#endif
extern bool __real_pro112_stop_attach(const struct sta_bus *,struct sta_result *);
extern unsigned __real_osl_pci_read_config(void *,unsigned,unsigned);
extern void __real_osl_pci_write_config(void *,unsigned,unsigned,unsigned);
extern void __real_osl_writel(uint32_t,volatile uint32_t *);
extern uint32_t __real_osl_readl(volatile uint32_t *);
extern void *__real_osl_malloc(void *,unsigned);
extern void __real_osl_mfree(void *,void *,unsigned);

enum operation { STORE, SELECT, SUBSYSTEM, LOAD };
struct post_request {
    enum operation op;
    uintptr_t offset;
    unsigned width,value;
};
enum { CC_BASE=0x18000000, CC_WRAP=0x18100000, D11_BASE=0x18001000, D11_WRAP=0x18101000 };
struct post_step {
    struct post_request request;
    unsigned primary,wrapper;
};
static const struct post_step following[]={
    {{STORE,0x28,4,0},CC_BASE,CC_WRAP},
    {{SELECT,0x80,4,D11_BASE},CC_BASE,CC_WRAP},
    {{SELECT,0x70,4,D11_WRAP},D11_BASE,CC_WRAP},
    {{SUBSYSTEM,0x2c,4,0x0134106b},D11_BASE,D11_WRAP},
    {{SELECT,0x80,4,CC_BASE},D11_BASE,D11_WRAP},
    {{SELECT,0x70,4,CC_WRAP},CC_BASE,D11_WRAP},
    {{STORE,0x58,4,0},CC_BASE,CC_WRAP},
    {{STORE,0x5c,4,0},CC_BASE,CC_WRAP},
    {{SELECT,0x80,4,D11_BASE},CC_BASE,CC_WRAP},
    {{SELECT,0x70,4,D11_WRAP},D11_BASE,CC_WRAP},
    {{SELECT,0x80,4,CC_BASE},D11_BASE,D11_WRAP},
    {{SELECT,0x70,4,CC_WRAP},CC_BASE,D11_WRAP},
    {{LOAD,0x600,4,0},CC_BASE,CC_WRAP},
    {{STORE,0x600,4,0x01770381},CC_BASE,CC_WRAP},
    {{SELECT,0x80,4,D11_BASE},CC_BASE,CC_WRAP},
    {{SELECT,0x70,4,D11_WRAP},D11_BASE,CC_WRAP},
    {{SELECT,0x80,4,CC_BASE},D11_BASE,D11_WRAP},
    {{SELECT,0x70,4,CC_WRAP},CC_BASE,D11_WRAP},
    {{SELECT,0x80,4,D11_BASE},CC_BASE,CC_WRAP},
    {{SELECT,0x70,4,D11_WRAP},D11_BASE,CC_WRAP},
    {{SELECT,0x80,4,CC_BASE},D11_BASE,D11_WRAP},
    {{SELECT,0x70,4,CC_WRAP},CC_BASE,D11_WRAP},
    {{SELECT,0x80,4,D11_BASE},CC_BASE,CC_WRAP},
    {{SELECT,0x70,4,D11_WRAP},D11_BASE,CC_WRAP},
    /* Requests 49 and 50 select D11 a second time. */
    {{SELECT,0x80,4,D11_BASE},D11_BASE,D11_WRAP},
    {{SELECT,0x70,4,D11_WRAP},D11_BASE,D11_WRAP},
    {{SELECT,0x80,4,CC_BASE},D11_BASE,D11_WRAP},
    {{SELECT,0x70,4,CC_WRAP},CC_BASE,D11_WRAP},
    {{LOAD,0x608,4,0},CC_BASE,CC_WRAP},
    /* Status with bit 8 clear. */
    {{SELECT,0x80,4,D11_BASE},CC_BASE,CC_WRAP},
    {{SELECT,0x70,4,D11_WRAP},D11_BASE,CC_WRAP},
    {{SELECT,0x80,4,CC_BASE},D11_BASE,D11_WRAP},
    {{SELECT,0x70,4,CC_WRAP},CC_BASE,D11_WRAP},
    {{SELECT,0x80,4,CC_BASE},CC_BASE,CC_WRAP},
    {{SELECT,0x70,4,CC_WRAP},CC_BASE,CC_WRAP},
    {{LOAD,0x1e0,4,0},CC_BASE,CC_WRAP}
};
static const struct post_step crystal={{STORE,0x66c,4,0x80000000},CC_BASE,CC_WRAP};
/* The synthetic clock sweep stops before either request. Only the
 * complete measured profile can reach the suppressed writes below. */
static const struct post_step pll_address={{LOAD,0x3660,4,0},CC_BASE,CC_WRAP};
static const struct post_step ht_available[]={
    {{SELECT,0x80,4,D11_BASE},CC_BASE,CC_WRAP},
    {{SELECT,0x70,4,D11_WRAP},D11_BASE,CC_WRAP},
    {{SELECT,0x80,4,CC_BASE},D11_BASE,D11_WRAP},
    {{SELECT,0x70,4,CC_WRAP},CC_BASE,D11_WRAP},
    {{STORE,0x620,4,6},CC_BASE,CC_WRAP}
};
/* The first store, +620 = 6, terminates ht_available. Keep both
 * identical PLL data requests tied to their positions and selectors. */
static const struct post_step resource_tail[]={
    {{STORE,0x628,4,0x200001},CC_BASE,CC_WRAP},
    {{STORE,0x660,4,6},CC_BASE,CC_WRAP},
    {{STORE,0x664,4,0x09048562},CC_BASE,CC_WRAP},
    {{STORE,0x660,4,14},CC_BASE,CC_WRAP},
    {{STORE,0x664,4,0x09048562},CC_BASE,CC_WRAP},
    {{LOAD,0x3600,4,0},CC_BASE,CC_WRAP},
    {{STORE,0x3600,4,0},CC_BASE,CC_WRAP}, /* value depends on first read */
    {{LOAD,0x3600,4,0},CC_BASE,CC_WRAP},
    {{LOAD,0x61c,4,0},CC_BASE,CC_WRAP}
};
enum { PMU_READ=12, PMU_WRITE=13, STATUS_READ=28, POST_STEPS=sizeof following/sizeof *following,
       CLOCK_READ=POST_STEPS-1, HT_STEPS=sizeof ht_available/sizeof *ht_available,
       RESOURCE_SEL=CLOCK_READ+HT_STEPS, FIXED_CTL=RESOURCE_SEL+6,
       PLL_UPDATE=FIXED_CTL+1, UPDATE_READ=PLL_UPDATE+1, MAX_MASK=UPDATE_READ+1,
       REG_BYTES=32768, RAM_BYTES=2097152 };
_Static_assert(MAX_MASK-RESOURCE_SEL==sizeof resource_tail/sizeof *resource_tail,"PMU tail length");
static uint32_t pmu_sample,status_reply,clock_reply,fixed_ctl,update_reply;
static bool replay_pmu,replay_status,replay_clock;

static const struct post_step *step_at(unsigned index) {
    if(index>STATUS_READ && (status_reply&0x100))
        return index==STATUS_READ+1?&crystal:NULL;
    if(index<POST_STEPS)return &following[index];
    if(!replay_status)return NULL;
    unsigned i=index-POST_STEPS;
    if(!(clock_reply&0x20000))return !i?&pll_address:NULL;
    if(i<HT_STEPS)return &ht_available[i];
    return replay_clock && index<=MAX_MASK?&resource_tail[i-HT_STEPS]:NULL;
}
static const struct sta_bus *host_bus;
static struct sta_result *host_result;
static unsigned selectors,config_reads,cut;
static bool guarded,released;
struct post_state {
    unsigned index,primary,wrapper,omitted,subsystem;
    unsigned resource,pll,fixed_reads;
    bool stopped,answered,status_answered,clock_answered;
};
static struct post_state model={.primary=CC_BASE,.wrapper=CC_WRAP};

/* OSL allocations have a 16-byte header and a monotonically advancing
 * pool cursor. The peak includes freed blocks and alignment gaps. */
static const unsigned sizes[]={2008,312,4096,768,4096,3179};
static const unsigned offsets[]={16,2048,2384,6496,7280,11392};
static unsigned attempts,live,fail_at;
static bool exhausted;

void *__wrap_osl_malloc(void *os,unsigned n) {
    unsigned i=attempts++;
    assert(i<6 && n==sizes[i] && guarded==(i>=4));
    if(guarded)assert(model.index==3 && !model.stopped);
    if(fail_at==i+1) {
        /* Compare an injected null with real allocator rejection of a
         * request the size of the entire already occupied pool. */
        if(exhausted)assert(!__real_osl_malloc(os,host_bus->capacity));
        return NULL;
    }
    unsigned old=host_result->allocated;
    void *p=__real_osl_malloc(os,n);
    assert(p==host_bus->pool+offsets[i] && host_result->allocated==old+n);
    assert(host_result->peak==offsets[i]+n);
    live|=1u<<i;
    return p;
}

void __wrap_osl_mfree(void *os,void *p,unsigned n) {
    unsigned i=0;
    while(i<6 && p!=host_bus->pool+offsets[i])i++;
    assert(i<6 && (live&(1u<<i)) && sizes[i]==n);
    assert(guarded?model.index==3:i==2);
    unsigned old=host_result->allocated;
    __real_osl_mfree(os,p,n);
    assert(host_result->allocated+n==old);
    live&=~(1u<<i);
}

static bool matches(const struct post_state *s,struct post_request actual) {
    const struct post_step *step=step_at(s->index);
    if(s->stopped || !step)return false;
    const struct post_request *expected=&step->request;
    if(s->index==RESOURCE_SEL+1 && s->resource!=6)return false;
    if(s->index==RESOURCE_SEL+3 && s->pll!=6)return false;
    if(s->index==RESOURCE_SEL+5 && s->pll!=14)return false;
    unsigned value=s->index==PLL_UPDATE?(fixed_ctl|0x400):expected->value;
    return step->primary==s->primary && step->wrapper==s->wrapper &&
        actual.op==expected->op && actual.width==expected->width &&
        actual.offset==expected->offset && actual.value==value;
}

/* Check every bit independently on copies, retaining the real callback. */
static void check_changes(struct post_request request) {
    for(unsigned i=0;i<64;i++) {
        struct post_request changed=request;
        changed.offset^=(uintptr_t)1<<i;
        assert(!matches(&model,changed));
    }
    for(unsigned i=0;i<32;i++) {
        struct post_state bad=model;
        bad.primary^=1u<<i;
        assert(!matches(&bad,request));
        bad=model;
        bad.wrapper^=1u<<i;
        assert(!matches(&bad,request));
        struct post_request changed=request;
        changed.value^=1u<<i;
        assert(!matches(&model,changed));
        changed=request;
        changed.width^=1u<<i;
        assert(!matches(&model,changed));
    }
    if(model.index==RESOURCE_SEL+1 || model.index==RESOURCE_SEL+3 || model.index==RESOURCE_SEL+5) {
        for(unsigned i=0;i<32;i++) {
            struct post_state wrong=model;
            if(model.index==RESOURCE_SEL+1)wrong.resource^=1u<<i;
            else wrong.pll^=1u<<i;
            assert(!matches(&wrong,request));
        }
    }
    for(unsigned op=STORE;op<=LOAD;op++) {
        struct post_request changed=request;
        changed.op=op;
        assert(matches(&model,changed)==(op==request.op));
    }
}

static bool consume(struct post_request actual) {
    assert(guarded && host_result->step==2 && !host_result->refused && !host_result->writes);
    assert(host_result->reads==330 && !host_result->map_count && !host_result->mastered);
    assert(!host_result->active && !host_result->attempted && !host_result->published);
    assert(model.index<=cut && matches(&model,actual));
    if(model.index==cut) {
        check_changes(actual);
        model.stopped=true;
        assert(!matches(&model,actual));
        return false;
    }
    if(actual.op==SELECT) {
        if(actual.offset==0x80)model.primary=actual.value;
        else model.wrapper=actual.value;
    } else if(actual.op==SUBSYSTEM) {
        assert(!model.subsystem);
        model.subsystem=actual.value;
    } else if(actual.op==LOAD) {
        assert(replay_pmu);
        if(model.clock_answered) {
            assert(replay_clock && model.index==(model.fixed_reads?UPDATE_READ:FIXED_CTL));
            model.fixed_reads++;
        } else if(model.index==PMU_READ) {
            assert(!model.answered);
            model.answered=true;
        } else if(model.index==STATUS_READ) {
            assert(model.answered && !model.status_answered);
            model.status_answered=true;
        } else {
            assert(replay_status && model.index==CLOCK_READ && model.status_answered);
            model.clock_answered=true;
        }
    } else {
        assert(actual.op==STORE);
        if(actual.offset==0x620)model.resource=actual.value;
        if(actual.offset==0x660)model.pll=actual.value;
        model.omitted++;
    }
    model.index++;
    return true;
}

bool __wrap_pro112_stop_attach(const struct sta_bus *ops,struct sta_result *out) {
    if(!ops || !out)return __real_pro112_stop_attach(ops,out);
    assert(!host_bus && !ops->master);
    host_bus=ops;
    host_result=out;
    bool interrupted=__real_pro112_stop_attach(ops,out);
    assert(interrupted && guarded && model.stopped==!fail_at && !out->writes && out->reads==330);
    assert(!out->attached && !out->queried && out->error==(unsigned)!!fail_at);
    assert(mprotect((void *)ops->regs,REG_BYTES+RAM_BYTES,PROT_READ|PROT_WRITE)==0);
    guarded=false;
    released=true;
    return interrupted;
}

void __wrap_osl_pci_write_config(void *os,unsigned off,unsigned n,unsigned value) {
    if(guarded) {
        if(consume((struct post_request){SELECT,off,n,value}))return;
        __real_osl_pci_write_config(os,off,n,value);
        abort();
    }
    assert(++selectors<=30);
    __real_osl_pci_write_config(os,off,n,value);
    if(selectors==30) {
        /* The adapter reads +80 directly on entry, then STA makes 23 calls. */
        assert(n==4 && off==0x70 && value==CC_WRAP && config_reads==23);
        assert(words[3]==(CC_BASE|5) && words[6]==(CC_WRAP|0xc5));
        assert(words[11]==(D11_BASE|5) && words[12]==(D11_WRAP|0xc5));
        uintptr_t base=(uintptr_t)host_bus->regs;
        assert(sysconf(_SC_PAGESIZE)==4096 && !(base&4095));
        assert((uintptr_t)host_bus->ram==base+REG_BYTES);
        assert((uintptr_t)host_bus->pool==base+REG_BYTES+RAM_BYTES);
        assert(mprotect((void *)base,REG_BYTES+RAM_BYTES,PROT_NONE)==0);
        guarded=true;
    }
}

unsigned __wrap_osl_pci_read_config(void *os,unsigned off,unsigned n) {
    if(!guarded) {
        assert(++config_reads<=23);
        return __real_osl_pci_read_config(os,off,n);
    }
    /* Fixed captured PCI field, never an offset supplied by the driver. */
    if(consume((struct post_request){SUBSYSTEM,off,n,ep[0x2c/4]}))return model.subsystem;
    (void)__real_osl_pci_read_config(os,off,n);
    abort();
}

void __wrap_osl_writel(uint32_t value,volatile uint32_t *p) {
    uintptr_t off=(uintptr_t)p-(uintptr_t)host_bus->regs;
    if(consume((struct post_request){STORE,off,4,value}))return;
    __real_osl_writel(value,p);
    abort();
}

uint32_t __wrap_osl_readl(volatile uint32_t *p) {
    if(!guarded)return __real_osl_readl(p);
    uintptr_t off=(uintptr_t)p-(uintptr_t)host_bus->regs;
    /* The fixed-page sample is a hypothesis for the banked view only. */
    if(consume((struct post_request){LOAD,off,4,0})) {
        if(model.fixed_reads)return model.fixed_reads==1?fixed_ctl:update_reply;
        if(model.clock_answered)return clock_reply;
        return model.status_answered?status_reply:pmu_sample;
    }
    (void)__real_osl_readl(p);
    abort();
}

static void after_echo_case(const struct limine_memmap_response *map) {
    const struct pro112_stop_receipt *r=shadow_case(map,chip_sample,erom_sample,
                                                   SHADOW_COUNT,product_sample,vendor_sample);
    const struct post_request *last=&step_at(cut)->request;
    bool pci=last->op==SUBSYSTEM || last->op==SELECT;
    assert(released && !guarded && model.index==cut && model.stopped==!fail_at);
    unsigned stores=cut<=RESOURCE_SEL?0:cut<=FIXED_CTL?cut-RESOURCE_SEL:6u+(cut>PLL_UPDATE);
    assert(model.omitted==(unsigned)(cut>0)+(cut>6)+(cut>7)+(cut>PMU_WRITE)+stores);
    assert(model.resource==(cut>RESOURCE_SEL?6u:0u));
    assert(model.pll==(cut>RESOURCE_SEL+4?14u:cut>RESOURCE_SEL+2?6u:0u));
    assert(model.fixed_reads==(unsigned)(cut>FIXED_CTL)+(cut>UPDATE_READ));
    assert(model.answered==(cut>PMU_READ));
    assert(model.status_answered==(cut>STATUS_READ));
    assert(model.clock_answered==(cut>CLOCK_READ));
    assert(model.subsystem==(cut>3?0x0134106bu:0u));
    assert(r && r->entered && r->interrupted && r->scrubbed && !r->unexpected && !r->timed_out);
    assert(r->exit_unmapped==(fault!=EXIT_ALIAS) && r->exit_stable==(fault==WARM || fault==EXIT_ALIAS));
    /* Only the unmodified control is an expected stop for the real owner. */
    assert(r->expected_stop==(!cut && fault==WARM));
    if(fail_at) {
        assert(cut==3 && attempts==fail_at && !live && !r->allocated);
        assert(r->peak==(fail_at==5?7264u:11376u));
        assert(r->refused==(exhausted?4u:7u) && r->detail==(exhausted?host_bus->capacity:2u));
    } else {
        assert(r->refused==(pci?1u:2u) && r->detail==last->offset);
        assert(attempts==(cut<3?4u:6u) && live==(cut<3?0x0bu:0x23u));
        assert(r->allocated==(cut<3?3088u:5499u) && r->peak==(cut<3?7264u:14571u));
    }
    assert(r->requests==30u+(last->op==SELECT) && r->cfg_reads==24u+(!fail_at && last->op==SUBSYSTEM));
    assert(r->core_steps==26 && r->completed_reads==330 && r->callbacks==383u+(!fail_at && pci));
    assert(r->simulated_window==CC_BASE && r->simulated_wrapper==CC_WRAP && r->pci_header==0x20010);
    assert(!r->timers && r->denied_write_width==(cut?0u:4u));
    assert(writes==1 && ep[32]==D11_BASE && ep[28]==D11_WRAP && ep[0xac/4]==0x20010);
    if(!cut)check_chip_write(r);
    check_shadow_receipt(r,SHADOW_COUNT);
    check_footer(r);
    check_shadow_retries(map,chip_sample,erom_sample);
}

static void check_exits(const struct limine_memmap_response *map,unsigned variations) {
    for(unsigned variation=0;variation<variations;variation++) {
        pid_t pid=fork();
        assert(pid>=0);
        if(!pid) {
            fault=!variation?WARM:variation==11?EXIT_HEADER:EXIT_MASTER+variation-1;
            after_echo_case(map);
            _exit(0);
        }
        int status;
        assert(waitpid(pid,&status,0)==pid);
        if(!WIFEXITED(status) || WEXITSTATUS(status)) {
            fprintf(stderr,"after echo cut %u status %08x clock %08x exit change %u failed\n",
                    cut,status_reply,clock_reply,variation);
            abort();
        }
    }
}

static uint32_t input_pattern(unsigned i) {
    static const uint32_t patterns[]={0,UINT32_MAX,0xaaaaaaaa,0x55555555};
    assert(i<68);
    return i<4?patterns[i]:((1u<<((i-4)/2))^(i&1?UINT32_MAX:0));
}

static void status_cases(const struct limine_memmap_response *map) {
    unsigned crystal_stops=0;
    for(unsigned i=0;i<68;i++) {
        status_reply=input_pattern(i);
        bool measure=status_reply&0x100;
        unsigned last=measure?STATUS_READ+1:CLOCK_READ;
        /* Cover every intermediate stop and exit fault on the two
         * minimal inputs. All other patterns stop at BAR 337. */
        bool full=status_reply==0 || status_reply==0x100;
        for(cut=full?STATUS_READ+1:last;cut<=last;cut++)check_exits(map,full?12:1);
        crystal_stops+=measure;
    }
    assert(crystal_stops==34);
    puts("PASS 68 synthetic +608 inputs, 34 +66c stores and 34 +1e0 reads refused");
}

static void clock_cases(const struct limine_memmap_response *map) {
    assert(status_reply==0x2e);
    for(cut=STATUS_READ+1;cut<=CLOCK_READ;cut++)check_exits(map,12);
    printf("PASS RP03=%x %s +608=%08x, selectors 53-58, +1e0 unanswered\n",
           rp[18],empty_mac?"empty":"synthetic",status_reply);
    unsigned resources=0;
    for(unsigned i=0;i<68;i++) {
        clock_reply=input_pattern(i);
        bool ht=clock_reply&0x20000;
        unsigned last=CLOCK_READ+(ht?HT_STEPS:1);
        bool full=clock_reply==0 || clock_reply==0x20000;
        for(cut=full?CLOCK_READ+1:last;cut<=last;cut++)check_exits(map,full?12:1);
        resources+=ht;
    }
    assert(resources==34);
    puts("PASS 68 synthetic +1e0 inputs, 34 +620 stores and 34 +3660 reads refused");
}

static void resource_cases(const struct limine_memmap_response *map) {
    assert(replay_clock && clock_reply==0x01030000 && status_reply==0x2e);
    fixed_ctl=pmu_sample;
    update_reply=fixed_ctl|0x400;
    /* Stop after each suppressed store, then at the two control reads,
     * the update store and the next unanswered resource mask read. */
    for(cut=RESOURCE_SEL+1;cut<=MAX_MASK;cut++)check_exits(map,12);
    for(unsigned i=0;i<68;i++) {
        fixed_ctl=input_pattern(i);
        cut=PLL_UPDATE;
        check_exits(map,1);
        fixed_ctl=pmu_sample;
        update_reply=input_pattern(i);
        cut=MAX_MASK;
        check_exits(map,1);
    }
    printf("PASS %s resource 6 timer, PLL 6/14, 68 control and 68 readback inputs, +61c refused\n",
           empty_mac?"empty":"synthetic");
}

static void after_echo_cases(const struct limine_memmap_response *map) {
    if(replay_clock) {
        /* The synthetic sweep already covers stops through the clock load.
         * Refuse each subsequent selector and the resource store in turn. */
        for(cut=CLOCK_READ+1;cut<=CLOCK_READ+HT_STEPS;cut++)check_exits(map,12);
        printf("PASS RP03=%x %s +1e0=%08x, selectors 59-62, +620 store of 6 refused\n",
               rp[18],empty_mac?"empty":"synthetic",clock_reply);
        resource_cases(map);
        return;
    }
    if(replay_status) {
        clock_cases(map);
        return;
    }
    unsigned steps=replay_pmu?STATUS_READ+1:PMU_READ+1;
    unsigned end=steps+(replay_pmu?0:4);
    for(unsigned i=replay_pmu?PMU_WRITE:0;i<end;i++) {
        cut=i<steps?i:3;
        fail_at=i<steps?0:5+(i-steps)/2;
        exhausted=fail_at && (i-steps)%2;
        check_exits(map,12);
        if(fail_at)
            printf("PASS allocation %u %s, all freed, 11 exit changes\n",fail_at,exhausted?"pool refusal":"null");
        else printf("PASS stop %u op=%u +%lx, 11 exit changes, both BARs inaccessible\n",
                    cut,following[cut].request.op,(unsigned long)following[cut].request.offset);
    }
    if(replay_pmu) {
        status_cases(map);
        printf("PASS RP03=%x %s +600=%08x, echo refused then suppressed, +608 stop and synthetic branches\n",
               rp[18],empty_mac?"empty":"synthetic",pmu_sample);
    } else
        printf("PASS RP03=%x %s selectors 31-38, PCI +2c=%08x, +28/+58/+5c suppressed, +600 unanswered\n",
               rp[18],empty_mac?"empty":"synthetic",ep[0x2c/4]);
}
