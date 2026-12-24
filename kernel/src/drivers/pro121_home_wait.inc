/* Passive, single scheduler CPU. Use the existing stamp and clock reads.
 * The timing policy never consults these observations. */
enum home_fault {
    HOME_NO_THREAD=1, HOME_OTHER_WRITER=2, HOME_NO_CLOCK=4,
    HOME_UNPAIRED_YIELD=8, HOME_UNPAIRED_CLOCK=16, HOME_CLOCK_ORDER=32,
    HOME_PENDING=64, HOME_NO_RECHECK=128
};
struct home_retry {
    uint64_t update,region,attempt,thread,return_thread;
    uint64_t hint_at,first,last,recheck,request,yields,max_gap,gap_end;
    uint64_t clocks,markers,siblings,last_sibling,fault,offending;
    struct scheduler_stats counters;
    bool pending;
};
struct home_charge {
    uint64_t update,charged,requested,probes,returning,loop,reentry,floor,unknown,missing;
    struct home_retry worst;
};
enum { HOME_KEEP_FAILED=4 };
static struct {
    struct home_retry retry,failed[HOME_KEEP_FAILED];
    struct home_charge current,peak;
    uint64_t late,regions,invalid,siblings,closed;
} home_wait;

static void home_wait_finish(void) {
    struct home_charge *c=&home_wait.current;
    if(!c->update)return;
    if(c->charged>LAUNCH_US)home_wait.late++;
    if(c->charged>home_wait.peak.charged)home_wait.peak=*c;
    c->update=0;
}

static void home_wait_begin(void) {
    home_wait_finish();
    home_wait.current=(struct home_charge){.update=home_scan.updates};
    home_wait.regions=home_scan.left;
}

/* launch_rect reads the clock once on hint return and after each yield.
 * Siblings can make both calls while the owner is away. Never pair them. */
void pro121_home_wait_event(uint64_t pid,bool yield,uint64_t at) {
    if(!home_scan.retries || home_scan.pid!=pid)return;
    struct home_retry *r=&home_wait.retry;
    uint64_t id=scheduler_current_thread_id();
    if(!id) { r->fault|=HOME_NO_THREAD;return; }
    if(id!=r->thread) {
        r->last_sibling=id;
        r->siblings++;
        home_wait.siblings++;
        return;
    }
    if(yield) {
        r->markers++;
        if(!r->first || r->pending)r->fault|=HOME_UNPAIRED_YIELD;
        r->pending=true;
        return;
    }
    r->clocks++;
    if(at==UINT64_MAX || at<r->hint_at || at<r->last) {
        r->fault|=HOME_CLOCK_ORDER;
        r->offending=at;
        return;
    }
    if(!r->first)r->first=at;
    else if(!r->pending) {
        r->fault|=HOME_UNPAIRED_CLOCK;
        r->offending=at;
    } else {
        r->yields++;
        if(at-r->last>r->max_gap) {
            r->max_gap=at-r->last;
            r->gap_end=at;
        }
    }
    r->last=at;
    r->pending=false;
}

static void home_wait_hint(uint64_t at,unsigned delay) {
    struct home_retry *r=&home_wait.retry;
    *r=(struct home_retry){.hint_at=at,.request=delay,.thread=scheduler_current_thread_id(),
        .update=home_scan.updates,.region=home_wait.regions-home_scan.left+1,.attempt=home_scan.retries};
    if(!r->thread)r->fault=HOME_NO_THREAD;
    scheduler_snapshot(&r->counters);
    home_wait.current.requested+=delay;
}

static uint64_t home_wait_excess(const struct home_retry *r) {
    if(!r->recheck)return 0;
    uint64_t gap=r->recheck-r->hint_at;
    return gap>r->request?gap-r->request:0;
}

/* Keep the first three failures, then the largest excess among the rest.
 * Preserve system-wide scheduler deltas even when attribution is unsafe. */
static void home_wait_end(uint64_t recheck) {
    struct home_charge *c=&home_wait.current;
    struct home_retry *r=&home_wait.retry;
    if(!r->request)return;
    r->recheck=recheck;
    r->return_thread=scheduler_current_thread_id();
    if(!recheck)r->fault|=HOME_NO_RECHECK;
    if(r->return_thread!=r->thread)r->fault|=HOME_OTHER_WRITER;
    if(r->pending)r->fault|=HOME_PENDING;
    if(!r->first)r->fault|=HOME_NO_CLOCK;
    if(recheck && r->last>recheck)r->fault|=HOME_CLOCK_ORDER;
    struct scheduler_stats now;
    scheduler_snapshot(&now);
    r->counters.switches=now.switches-r->counters.switches;
    r->counters.preemptions=now.preemptions-r->counters.preemptions;
    r->counters.sampled_ticks=now.sampled_ticks-r->counters.sampled_ticks;
    home_wait.closed++;
    if(r->fault) {
        uint64_t i=home_wait.invalid++;
        if(i<HOME_KEEP_FAILED)home_wait.failed[i]=*r;
        else if(home_wait_excess(r)>home_wait_excess(&home_wait.failed[HOME_KEEP_FAILED-1]))
            home_wait.failed[HOME_KEEP_FAILED-1]=*r;
        c->missing++;
        if(recheck)c->unknown+=recheck-r->hint_at;
    } else {
        c->returning+=r->first-r->hint_at;
        c->loop+=r->last-r->first;
        c->reentry+=recheck-r->last;
    }
    if(recheck && (!c->worst.request || home_wait_excess(r)>home_wait_excess(&c->worst)))
        c->worst=*r;
    r->request=0;
}

static void home_wait_probe(const struct upload_stamp *s) {
    home_wait.current.probes+=s->end-s->begin;
    if(home_scan.retries)home_wait_end(s->begin);
}

static void home_retry_dump(const char *kind,const struct home_retry *r) {
    console_printf("pro121-home-%s: update=%u region=%u attempt=%u requested_us=%u hint_us=%u first_us=%u last_us=%u recheck_us=%u yields=%u max_gap_us=%u gap_end_us=%u ticks=%u switches=%u preemptions=%u tid=%u return_tid=%u clocks=%u markers=%u siblings=%u last_sibling=%u fault=%u offending_us=%u\n",
        kind,r->update,r->region,r->attempt,r->request,r->hint_at,r->first,r->last,
        r->recheck,r->yields,r->max_gap,r->gap_end,r->counters.sampled_ticks,
        r->counters.switches,r->counters.preemptions,r->thread,r->return_thread,
        r->clocks,r->markers,r->siblings,r->last_sibling,r->fault,r->offending);
}

static void home_wait_report(void) {
    home_wait_end(0);
    home_wait_finish();
    const struct home_charge *c=&home_wait.peak;
    uint64_t kept=home_wait.invalid<HOME_KEEP_FAILED?home_wait.invalid:HOME_KEEP_FAILED;
    console_printf("pro121-home-events: version=2 closed=%u siblings=%u invalid=%u kept=%u omitted=%u\n",
        home_wait.closed,home_wait.siblings,home_wait.invalid,kept,home_wait.invalid-kept);
    for(uint64_t i=0;i<kept;i++)home_retry_dump("incomplete",&home_wait.failed[i]);
    console_printf("pro121-home-charge: late_updates=%u update=%u charged_us=%u requested_us=%u probe_us=%u return_us=%u loop_us=%u reentry_us=%u floor_us=%u unknown_us=%u missing=%u\n",
        home_wait.late,c->update,c->charged,c->requested,c->probes,c->returning,
        c->loop,c->reentry,c->floor,c->unknown,c->missing);
    if(c->worst.request)home_retry_dump("retry",&c->worst);
}
