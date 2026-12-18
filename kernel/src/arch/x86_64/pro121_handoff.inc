/* Startup only, CPU0 with IF clear. Never call eligibility helpers here:
 * io_thread_allowed can itself register an excluded continuation. */
enum { HANDOFF_CAP=64 };
struct handoff_row {
    uint64_t stamp, cost, actor, syscall, depth, eligible;
    uint64_t pending, ready, ahead, desktop_ready, registered, target;
};
static struct {
    struct handoff_row rows[HANDOFF_CAP];
    uint64_t count, dropped, invalid;
} handoffs;

/* Row zero is the snapshot immediately after the first outer wake.
 * Later rows are actual calls, including those with no pending request. */
static struct handoff_row *startup_handoff(bool call) {
    if(!startup.releases || startup.selected || startup.closed)return NULL;
    if(!call && startup.releases!=1)return NULL;
    if(handoffs.count==HANDOFF_CAP) { handoffs.dropped++;return NULL; }
    uint64_t begin=pro121_startup_stamp();
    struct thread *actor=thread_at(current_thread);
    struct handoff_row *r=&handoffs.rows[handoffs.count++];
    r->stamp=begin;
    r->actor=startup_role(actor->identity);
    r->syscall=actor->io_syscall;
    r->depth=io_depth;
    r->eligible=call && initialized && io_services_enabled && !switching &&
        !io_depth && actor->state==THREAD_RUNNING && actor->io_user_safe;
    bool found=false;
    for(uint64_t n=1;n<=thread_capacity;n++) {
        const struct thread *t=thread_at((io_gate_cursor+n)%thread_capacity);
        if(t->identity==startup.desktop) {
            found=true;
            r->desktop_ready=t->state==THREAD_READY;
            r->registered=t->io_gate_waiting;
        } else if(t->io_gate_waiting) {
            r->pending++;
            if(t->state==THREAD_READY) {
                r->ready++;
                if(!found)r->ahead++;
            }
        }
    }
    uint64_t end=pro121_startup_stamp();
    if(!begin || end<=begin || !found || r->pending+r->registered!=io_gate_pending ||
       call!=(handoffs.count>1))handoffs.invalid++;
    r->cost=end-begin;
    return r;
}

static void startup_handoff_report(void) {
    console_printf("pro121-handoffs: 1 %u %u %u\n",handoffs.count,handoffs.dropped,handoffs.invalid);
    for(uint64_t i=0;i<handoffs.count;i++) {
        const struct handoff_row *r=&handoffs.rows[i];
        console_printf("pro121-turn: %u %u %u %u %u %u %u %u %u %u %u %u %u\n",
            i,r->stamp,r->cost,r->actor,r->syscall,r->depth,r->eligible,
            r->pending,r->ready,r->ahead,r->desktop_ready,r->registered,r->target);
    }
}
