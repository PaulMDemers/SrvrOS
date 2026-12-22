/* Host-only posted-write model. The mask is the only mutable control.
 * Reads of the mask drain a queued request. No identity clear exists. */
#include <assert.h>
#include <stdio.h>
#include "../kernel/diagnostics/pro121_psr_source.h"

enum fault { NONE, FAIL, DROP, FLOATING, PULSE, LOSE_OWNER, REENTER };
struct model {
    uint32_t reg[6],posted,latched;
    uint64_t generation;
    unsigned calls,cut,writes,drains;
    enum fault fault;
    struct psr_source source;
};

static struct model fresh(void) {
    return (struct model){.reg={[PSR_MASK]=PSR_INHERITED,[PSR_STATUS]=0x04000000},
                          .generation=73};
}
static bool held(void *ctx,uint64_t ticket) {
    return ticket==((struct model *)ctx)->generation;
}
static struct psr_io adapter(struct model *m);

static enum fault inject(struct model *m) {
    if(++m->calls!=m->cut)return NONE;
    if(m->fault==LOSE_OWNER)++m->generation;
    if(m->fault==PULSE) {
        uint32_t events=7u & ~m->reg[PSR_MASK];
        m->reg[PSR_IDENTITY]|=events;
        m->latched|=events;
    }
    if(m->fault==REENTER) {
        assert(!psr_start(&m->source,adapter(m),73));
        assert(!psr_poll(&m->source) && !psr_stop(&m->source));
    }
    return m->fault;
}
static bool read_reg(void *ctx,enum psr_reg reg,uint32_t *value) {
    struct model *m=ctx;
    assert(reg<=PSR_RESIDENCY);
    enum fault f=inject(m);
    if(f==FAIL)return false;
    if(reg==PSR_MASK && m->posted) {
        m->reg[PSR_MASK]=m->posted;
        m->posted=0;
        ++m->drains;
    }
    *value=f==FLOATING?UINT32_MAX:m->reg[reg];
    return true;
}
static bool set_masked(void *ctx,uint64_t ticket,bool masked) {
    struct model *m=ctx;
    enum fault f=inject(m);
    if(!held(m,ticket))return false;
    assert(!m->posted && m->reg[PSR_MASK]==(masked?PSR_OPEN:PSR_INHERITED));
    if(f!=DROP)m->posted=m->reg[PSR_MASK]^7;
    ++m->writes;
    return f!=FAIL; /* lost reply after enqueue */
}
static struct psr_io adapter(struct model *m) {
    return (struct psr_io){m,held,read_reg,set_masked};
}
static bool start(struct model *m) {
    return psr_start(&m->source,adapter(m),73);
}
static void restored(struct model *m) {
    assert(m->source.phase==PSR_IDLE && !m->posted && m->reg[PSR_MASK]==PSR_INHERITED);
    assert(m->reg[PSR_IDENTITY]==m->latched && m->source.seen==m->latched);
    assert(!psr_poll(&m->source) && !psr_stop(&m->source));
}
static unsigned round_trip(enum fault fault,unsigned cut) {
    struct model m=fresh();
    m.fault=fault;
    m.cut=cut;
    bool live=start(&m);
    bool ok=live && psr_poll(&m.source);
    if(m.source.phase!=PSR_IDLE)ok=psr_stop(&m.source) && ok;
    assert(m.calls>=cut);
    if(fault==LOSE_OWNER) {
        unsigned writes=m.writes;
        assert(!ok && m.source.revoked && !psr_stop(&m.source) && m.writes==writes);
        return m.calls;
    }
    if(m.source.phase!=PSR_IDLE) {
        assert(m.source.revoked && !psr_poll(&m.source) && !start(&m));
        assert(psr_stop(&m.source));
    }
    restored(&m);
    if(fault==PULSE) {
        /* Request 9 takes effect on read 10. Request 34 takes effect
         * on read 35. Injection precedes completion of each read. */
        assert(m.latched==(cut>10 && cut<=35?7u:0u));
        assert(m.source.revoked==(m.latched!=0));
    } else if(fault==NONE || fault==REENTER) {
        assert(ok && !m.source.revoked && m.drains==2 && m.writes==2);
    } else {
        assert(!ok && m.source.revoked);
    }
    return m.calls;
}

static void preflight(void) {
    for(unsigned r=0;r<6;r++)for(unsigned bit=0;bit<32;bit++) {
        struct model m=fresh();
        uint32_t changed=m.reg[r]^=1u<<bit;
        assert(!start(&m) && m.source.revoked && !m.writes && m.reg[r]==changed);
        assert(m.source.phase==PSR_IDLE);
    }
    struct model m=fresh();
    assert(!psr_start(&m.source,adapter(&m),0) && !m.calls);
}
static void history(void) {
    for(unsigned bits=1;bits<=7;bits++) {
        struct model m=fresh();
        assert(start(&m));
        assert(m.reg[PSR_MASK]==PSR_OPEN && m.writes==1 && m.drains==1);
        m.reg[PSR_IDENTITY]=bits;
        assert(!psr_poll(&m.source) && m.source.seen==bits);
        /* External consumer erases the identity. The monitor must
         * preserve the original evidence and stay revoked. */
        m.reg[PSR_IDENTITY]=0;
        assert(!psr_poll(&m.source) && psr_stop(&m.source));
        assert(m.source.revoked && m.source.seen==bits && !m.reg[PSR_IDENTITY]);
        assert(m.reg[PSR_MASK]==PSR_INHERITED && m.writes==2 && m.drains==2);
    }
}

static void recovery(void) {
    struct model m=fresh();
    assert(start(&m));
    struct psr_source copy=m.source;
    assert(!psr_stop(&copy) && !psr_poll(&copy));
    m.reg[PSR_MASK]^=1u<<18;
    assert(!psr_poll(&m.source) && !psr_stop(&m.source) && m.writes==1);
    assert(m.reg[PSR_MASK]==(PSR_OPEN^(1u<<18)));
    m.reg[PSR_MASK]=PSR_OPEN;
    m.reg[PSR_IDENTITY]=m.latched=1;
    m.reg[PSR_MISC_PENDING]=1u<<19;
    m.reg[PSR_OTHER_PENDING]=4;
    m.fault=FAIL;
    m.cut=m.calls+9; /* restore request accepted, reply missing */
    assert(!psr_stop(&m.source) && m.posted==PSR_INHERITED);
    m.reg[PSR_IDENTITY]=m.latched=7;
    for(unsigned i=0;i<3;i++) {
        m.cut=m.calls+1;
        assert(!psr_stop(&m.source) && !start(&m) && m.writes==2);
    }
    assert(psr_stop(&m.source) && m.source.revoked && m.writes==2);
    assert(m.source.misc==(1u<<19) && m.source.other==4);
    assert(m.reg[PSR_MISC_PENDING]==(1u<<19) && m.reg[PSR_OTHER_PENDING]==4);
    restored(&m);
    assert(!start(&m) && m.writes==2 && m.reg[PSR_IDENTITY]==7);
}

int main(void) {
    preflight();
    history();
    recovery();
    unsigned total=round_trip(NONE,0);
    assert(total==42);
    for(unsigned i=1;i<=total;i++) {
        round_trip(FAIL,i);
        round_trip(LOSE_OWNER,i);
        round_trip(REENTER,i);
        round_trip(PULSE,i);
        round_trip(i==9 || i==34?DROP:FLOATING,i);
    }
    printf("PASS source-only PSR: 192 baseline deviations, %u operation faults, retry and pending retention, native=0\n",5*total);
}
