/* Startup only, IF clear. The first tick of a fresh two-tick quantum
 * cannot preempt. Never coalesce across a timeout or runnable peer. */
_Static_assert(SCHEDULER_PREEMPT_QUANTUM_TICKS==2,"unexpected quantum");
struct air71_pair_state air71_pair;
static uint64_t pair_samples,pair_preemptions,pair_owner,pair_timeouts;

bool air71_pair_begin(uint64_t now) {
    if (!initialized || io_services_enabled || io_depth || switching || s3_parked ||
        current_thread!=0 || thread_at(0)->state!=THREAD_RUNNING ||
        preempt_tick_accumulator || air71_pair.target!=now+2 || air71_pair.start ||
        now==0 || now>UINT64_MAX-5 || thread_capacity>4096) return false;
    struct thread *worker=NULL;
    for (uint64_t i=1;i<thread_capacity;i++) {
        struct thread *t=thread_at(i);
        if (i!=idle_thread && (t->state==THREAD_READY || t->state==THREAD_RUNNING)) return false;
        if (t->state!=THREAD_BLOCKED || !t->blocked_deadline_ticks) continue;
        if (t->blocked_deadline_ticks<=now+1) return false;
        if (t->usb_wait && t->blocked_deadline_ticks==now+2) {
            if (worker) return false;
            worker=t;
        }
    }
    if (!worker || !worker->identity) return false;
    pair_owner=worker->identity;
    pair_timeouts=worker->timeout_wakes;
    pair_samples=sampled_ticks;
    pair_preemptions=preemption_count;
    air71_pair.start=now;
    return true;
}

/* Account for the omitted quantum step, never invent a profiler sample,
 * EOI or context switch. Normal IRQ exit runs the expiry scan and yield. */
bool air71_pair_credit(uint64_t tick) {
    if (!air71_pair.start || air71_pair.credit || tick!=air71_pair.start+1 ||
        current_thread || preempt_tick_accumulator || switching || s3_parked ||
        sampled_ticks!=pair_samples || preemption_count!=pair_preemptions) return false;
    preempt_tick_accumulator++;
    air71_pair.credit=1;
    return true;
}

void air71_pair_return(uint64_t now) {
    struct thread *worker=thread_at(current_thread);
    air71_pair.wake=now;
    air71_pair.samples=sampled_ticks-pair_samples;
    air71_pair.preemptions=preemption_count-pair_preemptions;
    air71_pair.expired=worker->identity==pair_owner && worker->timeout_wakes==pair_timeouts+1 &&
        !preempt_tick_accumulator;
}
