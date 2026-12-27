/* Only the synchronous broker callback may borrow the running wake
 * transaction. The outer boot thread keeps its stack until deskd exits. */
static struct {
    struct hsw_wake_result *r;
    const struct hsw_wake_io *io;
    void (*service)(void *);
    void *arg;
    unsigned checkpoints,submitted;
    bool uncertain,returned,compared,retired;
} live112;
extern bool pro112_live_copy(uint64_t,uint64_t,unsigned,const void *,const uint32_t *);
extern bool pro112_live_finish(uint64_t,uint64_t,const void *,unsigned);
bool live112_pending(void) { return live112.r && live112.io && !live112.uncertain; }
void live112_checkpoint(void (*fn)(void *),void *arg) {
    live112.service=fn;
    live112.arg=fn ? arg : NULL;
}
#ifdef SRVROS_PRO112_INTERACTIVE
/* Freeze only the gap between two completed submissions. Preserve the
 * preceding frame's age and all latch/retirement deadlines. No synthetic
 * frame or checkpoint is counted for a wake. */
static uint64_t parked112_at;
bool live112_sleep_begin(void) {
    if (parked112_at || !live112_pending() || !live112_pinned() || live112.service ||
        live112.returned || !live112.submitted || !live112.r->verified_frame ||
        !fp112_state(live112.r,live112.io,live112.submitted)) return false;
    parked112_at=live112.io->now();
    return parked112_at!=0;
}
bool live112_sleep_end(void) {
    uint64_t start=parked112_at;
    parked112_at=0;
    if (!start || !live112_pending() || !live112_pinned() || live112.service ||
        live112.returned || live112.r->verified_frame>start) return false;
    uint64_t now=live112.io->now();
    if (now<start) return false;
    live112.r->verified_frame+=now-start;
    return fp112_state(live112.r,live112.io,live112.submitted);
}
#endif
static bool live112_boundary(unsigned n) {
    if (!live112_pending() || !live112_pinned() || !live112.service ||
        fp112.arms!=n || fp112.latches!=n || live112.returned) return false;
    live112.service(live112.arg);
    live112.checkpoints++;
    return live112_pinned() && fp112_state(live112.r,live112.io,n);
}
bool live112_frame(unsigned n,const void *pair,const uint32_t *dirty) {
#ifdef SRVROS_PRO112_POINTER
    uint64_t entry=timer_monotonic_us();
#endif
    if (n>=FP112_N-1 || n!=live112.submitted || !live112_boundary(n) ||
        live112.r->last-hsw_progress_origin(live112.r)>=HSW_HELD_US-1200000) return false;
#ifdef SRVROS_PRO112_APPS
    pipeline112[n].checked=timer_monotonic_us();
#endif
    if (!pro112_live_copy(rh112.base,rh112.ticket,n,pair,dirty)) return false;
#ifdef SRVROS_PRO112_APPS
    pipeline112[n].copied=timer_monotonic_us();
#endif
    if (!live112_boundary(n)) return false;
#ifdef SRVROS_PRO112_APPS
    pipeline112[n].guarded=timer_monotonic_us();
#endif
    /* Never yield from the final coverage check through latch confirmation. */
    if (!fp112_one(live112.r,live112.io,n)) {
        live112.uncertain=true;
        return false;
    }
#ifdef SRVROS_PRO112_INTERACTIVE
    /* Only a guarded, accepted plane change renews the progress budget. */
    if (live112.r->last-hsw_progress_origin(live112.r)<HSW_HELD_US-1200000)
        live112.r->verified_frame=live112.r->last;
#endif
#ifdef SRVROS_PRO112_POINTER
    ptr112_record(3,timer_monotonic_us(),entry,ptr112_arm,n,PTR112_SERVICE);
#endif
    live112.submitted++;
    return true;
}
bool live112_end(const void *pair,unsigned n,bool failed) {
    if (!live112_pending() || !live112_pinned() || live112.returned ||
        n!=live112.submitted || fp112.arms!=n || fp112.latches!=n) return false;
    /* Also reached through process teardown or a clean frame refusal.
     * Close the sequence at its actual length, including an empty lease. */
    fp112.total=n ? n+1 : 0;
    if (n && !fp112_one(live112.r,live112.io,n)) {
        live112.uncertain=true;
        return false;
    }
    live112.returned=true;
    live112.compared=!failed && pro112_live_finish(rh112.base,rh112.ticket,pair,n);
    return true;
}
static bool live112_session(struct hsw_wake_result *r,const struct hsw_wake_io *io) {
    if (live112.r || !fp112_state(r,io,0)) return false;
    live112.r=r;
    live112.io=io;
    bool clean=live112_client();
    live112.r=NULL;
    live112.io=NULL;
    if (!clean || live112.service || live112.arg || live112.uncertain ||
        !vmm_diagnostic_sole_kernel_root(wake_owner112->cr3)) return false;
    if (!live112.returned && !fp112.arms) fp112.total=0; /* No begin. */
    if (fp112.arms!=fp112.total || !fp112_coverage(r,io,fp112.total)) return false;
    live112.retired=true;
    return true;
}
