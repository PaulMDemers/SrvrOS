/* Passive Pro Home accounting. All times come from existing probes and
 * SYS_MONOTONIC_US results. No output, allocation or timer reads in a blit.
 * launch_rect reads the clock once on hint return and after each yield.
 * Treat a broken sequence as unknown rather than attributing it to a yield. */
struct home_retry {
    uint64_t hint_at,first,last,recheck,request,yields,max_gap,gap_end;
    uint64_t region,attempt;
    struct scheduler_stats counters;
    bool pending,bad;
};
struct home_charge {
    uint64_t update,charged,requested,probes,returning,loop,reentry,floor,unknown,missing;
    struct home_retry worst;
};
static struct {
    struct home_retry retry;
    struct home_charge current,peak;
    uint64_t late,regions;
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

/* The dispatcher passes only the desktop owner's calls while a retry is
 * outstanding. A yield marker has no timestamp of its own. */
void pro121_home_wait_event(uint64_t pid,bool yield,uint64_t at) {
    if(!home_scan.retries || home_scan.pid!=pid)return;
    struct home_retry *r=&home_wait.retry;
    if(yield) {
        if(!r->first || r->pending)r->bad=true;
        r->pending=true;
        return;
    }
    if(at==UINT64_MAX || at<r->hint_at || at<r->last || (r->first && !r->pending)) {
        r->bad=true;
        return;
    }
    if(!r->first)r->first=at;
    else {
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
    *r=(struct home_retry){.hint_at=at,.request=delay,
        .region=home_wait.regions-home_scan.left+1,.attempt=home_scan.retries};
    scheduler_snapshot(&r->counters);
    home_wait.current.requested+=delay;
}

static uint64_t home_wait_excess(const struct home_retry *r) {
    uint64_t gap=r->recheck-r->hint_at;
    return gap>r->request?gap-r->request:0;
}

static void home_wait_probe(const struct upload_stamp *s) {
    struct home_charge *c=&home_wait.current;
    c->probes+=s->end-s->begin;
    if(!home_scan.retries)return;
    struct home_retry *r=&home_wait.retry;
    r->recheck=s->begin;
    if(r->bad || r->pending || !r->first || r->last>s->begin) {
        c->missing++;
        c->unknown+=s->begin-r->hint_at;
        return;
    }
    c->returning+=r->first-r->hint_at;
    c->loop+=r->last-r->first;
    c->reentry+=s->begin-r->last;
    /* Select by excess over the hint, not the longest intentional wait.
     * Counters are system-wide during this interval, not causal evidence. */
    if(!c->worst.request || home_wait_excess(r)>home_wait_excess(&c->worst)) {
        struct scheduler_stats now;
        scheduler_snapshot(&now);
        c->worst=*r;
        c->worst.counters.switches=now.switches-r->counters.switches;
        c->worst.counters.preemptions=now.preemptions-r->counters.preemptions;
        c->worst.counters.sampled_ticks=now.sampled_ticks-r->counters.sampled_ticks;
    }
}

static void home_wait_report(void) {
    home_wait_finish();
    const struct home_charge *c=&home_wait.peak;
    const struct home_retry *r=&c->worst;
    console_printf("pro121-home-charge: late_updates=%u update=%u charged_us=%u requested_us=%u probe_us=%u return_us=%u loop_us=%u reentry_us=%u floor_us=%u unknown_us=%u missing=%u\n",
        home_wait.late,c->update,c->charged,c->requested,c->probes,c->returning,
        c->loop,c->reentry,c->floor,c->unknown,c->missing);
    if(r->request)console_printf("pro121-home-retry: update=%u region=%u attempt=%u requested_us=%u hint_us=%u first_us=%u last_us=%u recheck_us=%u yields=%u max_gap_us=%u gap_end_us=%u ticks=%u switches=%u preemptions=%u\n",
        c->update,r->region,r->attempt,r->request,r->hint_at,r->first,r->last,
        r->recheck,r->yields,r->max_gap,r->gap_end,r->counters.sampled_ticks,
        r->counters.switches,r->counters.preemptions);
}
