#include <assert.h>
#include <stdio.h>
#include "pro121_irq_lease.h"

static void restored(struct irq_model *d,struct irq_lease *l) {
    struct irq_model base=inherited_irq();
    assert(!d->owner && l->state==IRQ_FREE && irq_matches(d,base.config));
    assert(!irq_check(l) && !irq_restore(l,0));
}

static void exercise(bool routed) {
    struct irq_model d=inherited_irq();
    struct irq_lease l={0},rival={0};
    unsigned steps=routed?4:1;
    assert(!irq_acquire(&l,&d,routed,0));
    d.exclusive=true;
    if(routed)assert(!irq_acquire(&l,&d,true,0));
    d.handler=routed;
    for(unsigned i=0;i<32;i++) {
        uint32_t bit=1u<<i;
        d.source_pending=bit;
        assert(!irq_acquire(&l,&d,routed,0) && d.source_pending==bit);
        d.source_pending=0;
        d.misc_pending=bit;
        assert(!irq_acquire(&l,&d,routed,0) && d.misc_pending==bit);
        d.misc_pending=0;
        d.other_pending=bit;
        assert(!irq_acquire(&l,&d,routed,0) && d.other_pending==bit);
        d.other_pending=0;
        restored(&d,&l);
    }
    for(unsigned i=1;i<=steps;i++) {
        assert(!irq_acquire(&l,&d,routed,i) && l.revoked && l.writes==2*i);
        restored(&d,&l);
        assert(irq_acquire(&l,&d,routed,0) && irq_check(&l));
        assert(!irq_acquire(&rival,&d,routed,0));
        assert(!irq_restore(&l,i) && d.owner && l.revoked && !irq_check(&l));
        assert(!irq_acquire(&rival,&d,routed,0));
        assert(irq_restore(&l,0) && l.writes==2*steps);
        restored(&d,&l);
    }
    uint64_t stale=l.ticket;
    for(unsigned event=1;event<=PSR_EVENTS;event++) {
        assert(irq_acquire(&l,&d,routed,0));
        assert(!irq_deliver(&l,stale) && irq_check(&l));
        irq_raise(&d,event);
        irq_raise(&d,event);
        assert(!irq_deliver(&l,stale));
        if(event&1)assert(irq_deliver(&l,l.ticket)==routed);
        assert(!irq_check(&l) && l.observed==event);
        assert(irq_restore(&l,0) && l.revoked && d.source_pending==event);
        assert(d.misc_pending==(routed?MISC_PSR:0));
        restored(&d,&l);
        assert(!irq_acquire(&l,&d,routed,0));
        /* Independent fixture, not an acknowledgement by the owner. */
        stale=l.ticket;
        d=inherited_irq();
        d.generation=stale;
        d.exclusive=true;
        d.handler=routed;
    }
    /* Delayed service, repeated rollback interruption and late events.
     * Keep evidence even after the source is masked again. */
    assert(irq_acquire(&l,&d,routed,0));
    irq_raise(&d,1);
    assert(!irq_check(&l) && l.observed==1);
    for(unsigned i=0;i<steps;i++) {
        assert(!irq_restore(&l,1) && d.owner && l.state==IRQ_STOPPING);
        assert(!irq_deliver(&l,l.ticket) && !irq_check(&l));
        d.other_pending|=1u<<i;
        assert(!irq_acquire(&rival,&d,routed,0));
    }
    assert(irq_restore(&l,0) && l.revoked && d.source_pending==1);
    assert(d.other_pending==(1u<<steps)-1);
    restored(&d,&l);
    d=inherited_irq();
    d.exclusive=true;
    d.handler=routed;
    if(routed) {
        assert(irq_acquire(&l,&d,true,0));
        d.handler=false;
        assert(!irq_check(&l) && irq_restore(&l,0) && l.revoked);
        restored(&d,&l);
        d.handler=true;
    }
    for(unsigned i=0;i<IRQ_WORDS;i++) {
        assert(irq_acquire(&l,&d,routed,0));
        uint32_t changed=d.config[i]^=1u<<12;
        unsigned writes=l.writes;
        assert(!irq_check(&l) && !irq_restore(&l,0));
        assert(d.config[i]==changed && l.writes==writes && d.owner);
        d.config[i]^=1u<<12; /* simulated peer returns the exact register */
        assert(irq_restore(&l,0) && l.revoked);
        restored(&d,&l);
    }
    assert(irq_acquire(&l,&d,routed,0));
    d.exclusive=false;
    assert(!irq_check(&l) && !irq_restore(&l,0) && d.owner);
    d.exclusive=true;
    d.generation++;
    assert(!irq_restore(&l,0) && d.owner);
}

int main(void) {
    struct irq_model exhausted=inherited_irq();
    struct irq_lease lease={0};
    exhausted.exclusive=true;
    exhausted.generation=UINT64_MAX;
    assert(!irq_acquire(&lease,&exhausted,false,0));
    restored(&exhausted,&lease);
    exercise(false);
    exercise(true);
    puts("PASS source-only and routed leases, 192 pending refusals, 10 rollback cuts, stale callbacks and ownership loss");
}
