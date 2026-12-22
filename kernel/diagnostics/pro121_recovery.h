/* IF stays clear from the first arm through replacement. Read the actual
 * local APIC pending bit before allowing either interrupt to run. */
static bool pending(void) {
    return APIC(0x200+16*(VECTOR/32)) & (1u<<(VECTOR%32));
}
struct recovery_row {
    uint64_t start,stop,issued,reason,pending,id,due,irq,stale;
};
static struct recovery_row cases[CANCEL_PENDING+1];

static void recovery(void) {
    static const enum arm_status expected[]={OK,PAST,PM_LATE,MISSED,MISSED,MISSED,DISABLED,OK,OK};
    for(unsigned i=ENTRY;i<=CANCEL_PENDING;i++) {
        struct recovery_row *r=&cases[i];
        uint64_t before=epoch,edges=spurious;
        REQUIRE(!pending() && !armed && !completed && !queue.waiters);
        fault=i;
        r->start=timer_monotonic_us();
        uint64_t old=arm(r->start+1500);
        fault=0;
        r->reason=status;
        r->issued=epoch;
        if(status!=expected[i] || epoch!=before+(i!=ENTRY)) {
            uint64_t elapsed=timer_monotonic_us()-r->start;
            print("fault case expected actual elapsed before epoch");field(i);
            field(expected[i]);field(status);field(elapsed);field(before);field(epoch);
            finish("\nFAIL injection",2);
        }
        if(i>=CANCEL_EARLY) {
            REQUIRE(old && old==epoch && !cancel(old-1));
            if(i==CANCEL_PENDING)await_edge();
            REQUIRE(cancel(old));
        } else REQUIRE(!old);
        r->stop=timer_monotonic_us();
        r->pending=pending();
        if(r->pending!=(i==ENABLED || i==CANCEL_PENDING)) {
            print("edge");field(i);field(r->pending);field(r->stop-r->start);print("\n");
        }
        REQUIRE(r->pending==(i==ENABLED || i==CANCEL_PENDING));
        REQUIRE(!armed && !completed && !(HPET(CONFIG)&ENABLE) && !cancel(epoch));
        r->due=timer_monotonic_us()+4000;
        r->id=arm(r->due);
        REQUIRE(r->id && r->id==r->issued+1 && !cancel(r->issued));
        enable();
        REQUIRE(scheduler_wait_timeout(&queue,done,&r->id,timer_ticks()+4));
        disable();
        r->irq=slot.irq;
        r->stale=spurious-edges;
        REQUIRE(completed==r->id && slot.generation==r->id && r->irq>=r->due);
        REQUIRE(!pending() && r->stale==r->pending && !armed && !(HPET(CONFIG)&ENABLE));
        REQUIRE(!queue.waiters && !cancel(r->id) && !arm(r->irq+1000) && status==BUSY);
        completed=0;
    }
}

static void report_recovery(void) {
    for(unsigned i=ENTRY;i<=CANCEL_PENDING;i++) {
        const struct recovery_row *r=&cases[i];
        print("recover");field(i);field(r->start);field(r->stop);field(r->issued);
        field(r->reason);field(r->pending);field(r->id);field(r->due);
        field(r->irq);field(r->stale);print("\n");
    }
}
