/* One finite pass over independent synthetic images. The HPET vector has
 * no image identity. A wake with a previously pending vector is ambiguous
 * even after the new deadline and can never authorize presentation. */
struct frame {
    uint64_t image,reason,epoch,stop,pending,release,accepted,ignored,work,rejected;
};
static struct frame frames[SAMPLES];

static bool resolved(void *arg) {
    return done(arg) || discarded==*(uint64_t *)arg;
}

static void stream(void) {
    uint64_t image=1000;
    for(unsigned i=0;i<SAMPLES;i++) {
        unsigned n=i%(SAMPLES/2);
        if(i==SAMPLES/2) {
            enable();
            REQUIRE(scheduler_spawn("stream-load",load,NULL));
            scheduler_yield();
            disable();
            REQUIRE(slices);
        }
        REQUIRE(!ambiguous && !discarded && !queue.waiters && !completed && !armed && !(HPET(CONFIG)&ENABLE));
        struct frame *f=&frames[i];
        f->image=++image;
        f->pending=pending();
        bool isolate=n==21 || n==31;
        if(isolate) {
            /* The old edge is in the LAPIC. Exclude the new one at the
             * IOAPIC so the interrupt's provenance is unambiguous. */
            REQUIRE(f->pending && ioapic_mask_gsi(GSI,true));
        }
        fault=n==0?ENTRY:n==10?PROGRAM:n==20?ENABLED:0;
        uint64_t delay=fault || n==30?1500:early_delay(i);
        uint64_t start=timer_monotonic_us();
        uint64_t id=arm(start+delay);
        fault=0;
        f->reason=status;
        f->epoch=epoch;
        if(n==30) {
            REQUIRE(id);
            await_edge();
            REQUIRE(cancel(id));
            id=0;
        }
        f->stop=timer_monotonic_us();
        if(n==0)REQUIRE(status==PAST);
        if(n==10 || n==20)REQUIRE(status==MISSED);
        if(!id) {
            REQUIRE(!isolate && !armed && !completed && !queue.waiters && !(HPET(CONFIG)&ENABLE));
            REQUIRE(n==30 || status==PAST || status==SHORT || status==MISSED || status==PM_LATE);
            samples[i]=(struct receipt){.requested=start,.due=start+delay,
                .before=timer_ticks(),.after=timer_ticks()};
            if(n==20 || n==30) {
                REQUIRE(pending());
                /* Keep IF clear through the following replacement arm. */
                f->ignored=spurious;
                f->work=slices;
                continue;
            }
            enable();
            scheduler_yield();
            disable();
        } else {
            REQUIRE(id==epoch && !cancel(id-1));
            slot.requested=start;
            if(f->pending)ambiguous=id;
            if(isolate) {
                uint64_t target=slot.due+(n==21?50:1200);
                uint64_t now=timer_monotonic_us();
                if(now<target)REQUIRE(timer_delay_us(target-now));
                REQUIRE(pending() && !completed);
                f->release=timer_monotonic_us();
            }
            enable();
            REQUIRE(scheduler_wait_timeout(&queue,resolved,&id,timer_ticks()+4));
            disable();
            slot.resume=timer_monotonic_us();
            slot.after=timer_ticks();
            REQUIRE(!armed && !queue.waiters && slot.generation==id);
            REQUIRE(f->pending ? discarded==id && !completed : completed==id && !discarded);
            f->rejected=discarded;
            REQUIRE(slot.due<=slot.irq && slot.irq<=slot.ready && slot.ready<=slot.resume);
            if(isolate)REQUIRE(slot.irq>=f->release && !pending() && ioapic_mask_gsi(GSI,false));
            samples[i]=slot;
            completed=0;
            discarded=0;
            ambiguous=0;
            enable();
            revalidate(i,start,f->image,&results[i]);
            disable();
            /* Keep the hypothetical phase for comparison even when
             * the waiter received a discard. No upload is performed. */
            if(!f->rejected && !results[i].flags)f->accepted=f->image;
        }
        f->ignored=spurious;
        f->work=slices;
    }
    REQUIRE(!ambiguous && !discarded && !pending() && !completed && !armed && !queue.waiters);
    enable();
}

static void print_frame(unsigned i) {
    const struct frame *f=&frames[i];
    field(f->image);field(f->reason);field(f->epoch);field(f->stop);field(f->pending);
    field(f->release);field(f->accepted);field(f->ignored);field(f->work);field(f->rejected);
}
