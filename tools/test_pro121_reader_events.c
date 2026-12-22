/* Host-only counterexamples for the Pro display ownership model.
 * No MMIO, handler installation, register writes or native admission.
 * Model only eDP PSR bits, with an otherwise quiet interrupt tree.
 * See the machine record for source references and scope. */
#include <assert.h>
#include <stdio.h>
#include "pro121_simulated_readers.h"

enum { PRE_ENTRY=1, POST_EXIT=2, PSR_ERROR=4, MASK=7, PERF_MASK=0xffffff };
struct monitor {
    struct simulated_readers readers;
    unsigned imr,iir,perf,baseline;
    bool misc_unmasked,misc_enabled,master,delivered,revoked;
};

/* Model the persistent, unmasked source bits independently from delivery.
 * A completed sleep is a separate input from a pre-entry notification. */
static void signal_psr(struct monitor *m,unsigned events) {
    m->iir |= events & MASK & ~m->imr;
}
static void sleep_cycle(struct monitor *m,unsigned counted_ms) {
    signal_psr(m,PRE_ENTRY);
    ++m->readers.entries;
    m->perf=(m->perf+counted_ms)&PERF_MASK;
    signal_psr(m,POST_EXIT);
}
static void service(struct monitor *m) {
    if(m->iir && m->misc_unmasked && m->misc_enabled && m->master) {
        m->delivered=true;
        m->revoked=true; /* retain evidence before simulated acknowledgement */
        m->iir=0;
    }
}

/* Hypothetical extra veto only. True means no detected change. */
static bool quiet(struct monitor *m) {
    if(!m->revoked && (m->iir || m->perf!=m->baseline || !reader_pair(&m->readers)))
        m->revoked=true;
    return !m->revoked;
}

static void routing(void) {
    unsigned deliveries=0;
    for(unsigned imr=0;imr<=MASK;imr++)for(unsigned event=1;event<=MASK;event++)
        for(unsigned route=0;route<8;route++) {
            struct monitor m={.imr=imr,.misc_unmasked=route&1,.misc_enabled=route&2,.master=route&4};
            assert(quiet(&m));
            signal_psr(&m,event);
            bool latched=(event&~imr)!=0;
            assert(m.iir==(event&~imr));
            struct monitor delayed=m;
            service(&m);
            assert(m.delivered==(latched && route==7));
            deliveries+=m.delivered;
            assert(quiet(&m)==!latched);
            /* The paired sample alone sees none of these event pulses. */
            assert(reader_pair(&delayed.readers));
            assert(quiet(&delayed)==!latched);
            delayed.iir=0;
            assert(quiet(&delayed)==!latched);
        }
    assert(deliveries==37);
    printf("PASS 448 source and routing combinations, %u modeled deliveries\n",deliveries);
}

static void history(void) {
    for(unsigned n=1;n<=32;n++) {
        struct monitor m={.imr=MASK};
        assert(quiet(&m));
        for(unsigned i=0;i<n;i++)sleep_cycle(&m,0);
        assert(!m.iir && quiet(&m)==(n%16==0));
        if(n%16)assert(m.readers.blockers==(1u<<5));
    }
    struct monitor m={0};
    for(unsigned i=0;i<16;i++)sleep_cycle(&m,0);
    assert(m.iir==(PRE_ENTRY|POST_EXIT)); /* occurrence, not multiplicity */
    assert(reader_pair(&m.readers) && !quiet(&m));
    m=(struct monitor){.imr=MASK,.perf=PERF_MASK,.baseline=PERF_MASK};
    for(unsigned i=0;i<16;i++)sleep_cycle(&m,1);
    assert(m.perf==15 && !quiet(&m));
    /* No assertion that sixteen entries can occur in one flip interval.
     * These are algebraic counterexamples without a rate or clock bound. */
    m=(struct monitor){.imr=MASK};
    for(unsigned i=0;i<16;i++)sleep_cycle(&m,1u<<20);
    assert(!m.perf && quiet(&m));
    puts("PASS entry count, wrap, coalescing and residency counter limits");
}

static bool attempt_copy(struct monitor *m,unsigned *stores,bool interrupt_in_gap) {
    if(!quiet(m))return false;
    if(interrupt_in_gap)signal_psr(m,PRE_ENTRY);
    ++*stores;
    return quiet(m);
}

static void gaps(void) {
    struct monitor m={.misc_unmasked=true,.misc_enabled=true,.master=true};
    assert(quiet(&m));
    signal_psr(&m,PRE_ENTRY);
    /* An independent consumer clears the history before our next check. */
    struct monitor cleared=m;
    cleared.iir=0;
    assert(quiet(&cleared));
    /* Even an ideal interrupt cannot interlock an already admitted store. */
    unsigned stores=0;
    assert(!m.delivered && !attempt_copy(&m,&stores,false) && !stores);
    m=(struct monitor){.misc_unmasked=true,.misc_enabled=true,.master=true};
    assert(!attempt_copy(&m,&stores,true) && stores==1 && !m.delivered);
    service(&m);
    assert(m.delivered && !attempt_copy(&m,&stores,false) && stores==1);
    /* Restoring a mask between endpoints does not replay a lost event. */
    m=(struct monitor){.misc_unmasked=true,.misc_enabled=true,.master=true};
    assert(quiet(&m));
    m.imr=PRE_ENTRY;
    signal_psr(&m,PRE_ENTRY);
    m.imr=0;
    service(&m);
    assert(!m.delivered && quiet(&m));
    /* No PSR signal is assumed for these unrelated changes. An independent
     * observer witnesses the change while the interval endpoints agree. */
    const enum reader_change gaps[]={VGA_ACTIVE,FBC_ACTIVE,FBC_SEGMENT,AIR_ROUTE,PANEL_CHANGED};
    for(unsigned i=0;i<sizeof(gaps)/sizeof(*gaps);i++) {
        m=(struct monitor){.misc_unmasked=true,.misc_enabled=true,.master=true};
        assert(quiet(&m));
        m.readers.next=gaps[i];
        struct simulated_readers witness=m.readers;
        assert(!reader_pair(&witness));
        m.readers.next=READER_NORMAL;
        service(&m);
        assert(!m.delivered && quiet(&m));
    }
    puts("PASS acknowledgement, delivery delay and five uncovered reader changes, grants=0");
}

int main(void) {
    routing();
    history();
    gaps();
}
