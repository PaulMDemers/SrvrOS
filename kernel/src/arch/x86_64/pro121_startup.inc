/* Included by the diagnostic scheduler only. CPU0, IF clear. Keep stable
 * thread identities private and emit only roles relative to the first blit. */
enum { START_ENTRY=1, START_RETURN, START_ACQUIRE, START_RELEASE, START_SELECT };
enum { START_CAP=64 };
struct startup_edge {
    uint64_t stamp, kind, actor, owner, depth, syscall;
};
static struct {
    struct startup_edge edges[START_CAP];
    uint64_t desktop, original, count, releases;
    uint64_t later_acquires, later_releases;
    bool returned, selected, closed, invalid;
} startup;

static uint64_t startup_role(uint64_t identity) {
    if(identity==startup.desktop)return 1;
    if(identity==startup.original)return 2;
    return 3;
}

static void startup_edge(unsigned kind,uint64_t index) {
    if(startup.closed || (!startup.count && kind!=START_ENTRY))return;
    /* Once the first four scopes are complete, retain counters and the
     * next desktop selection only. File reads can nest dozens of times. */
    if(startup.releases>=4 && startup.returned) {
        if(kind==START_ACQUIRE && io_depth==1)startup.later_acquires++;
        if(kind==START_RELEASE && !io_depth)startup.later_releases++;
        if(kind!=START_SELECT || thread_at(index)->identity!=startup.desktop)return;
    }
    uint64_t stamp=pro121_startup_stamp();
    if(!stamp) {
        startup.invalid=startup.closed=true;
        return;
    }
    struct thread *actor=thread_at(index);
    struct thread *owner=io_depth?thread_at(io_owner):NULL;
    if(kind==START_ENTRY) {
        startup.desktop=actor->identity;
        startup.original=owner?owner->identity:0;
    }
    if(!actor->identity || (owner && !owner->identity) ||
       (startup.count && stamp<=startup.edges[startup.count-1].stamp)) {
        startup.invalid=startup.closed=true;
        return;
    }
    uint64_t role=startup_role(actor->identity);
    if(kind==START_SELECT && role==3)return;
    startup.edges[startup.count++]=(struct startup_edge){
        stamp,kind,role,owner?startup_role(owner->identity):0,io_depth,
        owner?owner->io_syscall:0};
    if(kind==START_RETURN)startup.returned=true;
    if(kind==START_RELEASE && !io_depth)startup.releases++;
    if(kind==START_SELECT && role==1 && startup.releases)startup.selected=true;
    if(startup.returned && startup.selected && startup.releases>=4)startup.closed=true;
    if(startup.count==START_CAP && !startup.closed)startup.invalid=startup.closed=true;
}

void pro121_startup_blit(unsigned entering) {
    if(entering) {
        if(!startup.count)startup_edge(START_ENTRY,current_thread);
    } else if(startup.count && !startup.returned &&
              thread_at(current_thread)->identity==startup.desktop)
        startup_edge(START_RETURN,current_thread);
}

#ifdef SRVROS_PRO121_JITTER
#include "pro121_handoff.inc"
#include "pro121_order.inc"
#endif

#ifdef SRVROS_PRO121_DEFER
/* IDT entry, CPU0 with IRQs masked. One attempt, restricted to the
 * original console claimant. No user pointer or copy buffer survives a wait. */
static struct { uint64_t claimed,busy,admitted,invalid; } defer_blit;
unsigned pro121_defer_first(void) {
    if(!order.active || !order.claim || order.invalid || startup.count ||
       order.slot!=current_thread || thread_at(current_thread)->identity!=order.identity ||
       !initialized || !io_services_enabled || switching)return 0;
#ifdef PRO121_VM_INJECT
    PRO121_VM_INJECT();
#endif
    defer_blit.claimed++;
    defer_blit.busy=scheduler_io_busy();
    return defer_blit.busy;
}
void pro121_defer_admitted(void) {
    defer_blit.admitted=pro121_startup_stamp();
    struct thread *t=thread_at(current_thread);
    if(io_depth || t->io_gate_waiting || t->blocked_queue || t->io_user_safe ||
       t->identity!=order.identity || t->io_syscall!=SYS_GFX_BLIT_RECT)
        defer_blit.invalid++;
}
#endif

void pro121_startup_report(void) {
#ifdef SRVROS_PRO121_DEFER
    console_printf("pro121-defer: 1 %u %u %u %u\n",defer_blit.claimed,
        defer_blit.busy,defer_blit.admitted,defer_blit.invalid);
#endif
    startup.closed=true;
#ifdef SRVROS_PRO121_JITTER
    startup_handoff_report();
    order_report();
#endif
    console_printf("pro121-startup: 2 %u %u %u %u %u\n",startup.count,
        (uint64_t)startup.invalid,startup.releases,startup.later_acquires,startup.later_releases);
    for(uint64_t i=0;i<startup.count;i++) {
        const struct startup_edge *e=&startup.edges[i];
        console_printf("pro121-gate: %u %u %u %u %u %u %u\n",
            i,e->stamp,e->kind,e->actor,e->owner,e->depth,e->syscall);
    }
}
