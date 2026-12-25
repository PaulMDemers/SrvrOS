/* Private hosted comparison. The pinned STA accesses ordinary arrays only.
 * Keep read responses fixed across policies, including the existing two-word
 * object model. Do not apply wrapper, clock, reset or queue stores. */
enum stage_policy { BLOCK_ALL, CHIP_ONLY, GPIO_ONLY, THROUGH_PMU, THROUGH_PATTERN };
enum { PATTERN_STEPS=38, STAGE_END=PATTERN_START+PATTERN_STEPS };
struct stage_run {
    enum stage_policy policy;
    unsigned cut,completed,accepted,gpio,pmu,object;
    bool stopped;
};
static struct stage_run *stage;

/* Validate the precise ChipCommon register, width, bank and value. A change
 * to a learned trace alone cannot widen the scratch store list. */
static bool chip_store(unsigned bank,unsigned off,unsigned width,uint32_t v) {
    if(bank!=CC || width!=4)return false;
    switch(off) {
    case 0x58: case 0x5c:return !v;
    case 0x600:return v==(pmu_input|0x200);
    case 0x66c:return !v || v==0x80000000;
    case 0x620:return v==6;
    case 0x628:return v==0x00200001;
    case 0x660:return v==6 || v==14;
    case 0x664:return v==0x09048562;
    default:return false;
    }
}

static bool staged_request(uintptr_t p,unsigned n,bool write) {
    struct stage_run *s=stage;
    unsigned i=cursor+pattern->step,off=p-(uintptr_t)regs;
    assert(i==s->completed && i<=s->cut && !s->stopped);
    assert(cfg[1]==baseline[1] && !bus->master && !result->active && !result->map_count);
    if(i==s->cut) {
        if(i==STAGE_END)assert(!write && off==0x15c && n==4);
        s->stopped=true;
        timeout(POLL_TIMEOUT,i);
    }
    /* The original trace and pattern checker validate selectors, order,
     * direction, values and width before any scratch access. */
    bool supplied=trace_request(p,n,write);
    assert(cursor+pattern->step==i+1);
    s->completed++;
    if(!write)return supplied;
    assert(!supplied);
    if(i<PATTERN_START) {
        if(!chip_store(cfg[0x80/4],off,n,offered))return false;
        if(off==0x58 || off==0x5c) {
            if(s->policy<GPIO_ONLY)return false;
            s->gpio++;
        } else {
            if(s->policy<THROUGH_PMU)return false;
            s->pmu++;
        }
    } else {
        if(s->policy<THROUGH_PATTERN)return false;
        assert((off==0x160 && n==4 && offered==0x10000) ||
               ((off==0x164 || off==0x166) && n==2) ||
               (off==0x18c && n==4 && !offered));
        s->object++;
    }
    s->accepted++;
    return true;
}
