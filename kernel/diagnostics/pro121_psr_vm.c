/* Private RAM only. Decode register offsets without device access. */
#if !defined(PRO121_PSR_SOURCE_VM) || !defined(PRO121_IRQ)
#error VM IRQ fixture required
#endif
#include <stddef.h>
#include "pro121_readers.h"
#include "pro121_psr_port.h"
#include "pro121_psr_reservation.h"

struct bank {
    struct psr_reservation slot;
    struct psr_source *owner;
    struct psr_port port;
    uint32_t mask,identity,misc,other,status,perf;
    uint32_t misc_mask,enable,master;
    uint32_t posted,pulse;
    unsigned requests,drains;
    uint64_t epoch;
    bool lose_reply;
};

static bool owns(void *ctx,uint64_t ticket) {
    const struct bank *b=ctx;
    return b->epoch==1 && psr_inside(&b->slot,ticket) && b->misc_mask==0xbbf88000 &&
           !b->enable && !b->master;
}

static bool ticket_valid(void *ctx,uint64_t ticket) {
    struct bank *b=ctx;
    return b->epoch==1 && psr_inside(&b->slot,ticket);
}

static bool sample(void *ctx,unsigned reg,uint32_t *value) {
    struct bank *b=ctx;
    switch (reg) {
    case 0x64834:
        if (b->posted) {
            /* Event just before the restore reaches the simulated device. */
            b->identity|=b->pulse & ~b->mask;
            b->mask=b->posted;
            b->posted=0;
            ++b->drains;
        }
        *value=b->mask;
        break;
    case 0x64838: *value=b->identity; break;
    case 0x44468: *value=b->misc; break;
    case 0x44460: *value=b->other; break;
    case 0x6f840: *value=b->status; break;
    case 0x6f844: *value=b->perf; break;
    case 0x44464: *value=b->misc_mask; break;
    case 0x4446c: *value=b->enable; break;
    case 0x44200: *value=b->master; break;
    default: return false;
    }
    return true;
}

static bool request(void *ctx,uint64_t ticket,bool masked) {
    struct bank *b=ctx;
    ++b->requests;
    if (!owns(b,ticket) || b->posted || b->mask!=(masked ? PSR_OPEN : PSR_INHERITED))
        return false;
    b->posted=masked ? PSR_INHERITED : PSR_OPEN;
    return !b->lose_reply;
}

static bool begin(struct bank *b,struct psr_source *s) {
    uint64_t ticket=psr_reserve(&b->slot);
    if (!ticket) return false;
    if (s->busy || s->phase!=PSR_IDLE || b->epoch!=1) {
        psr_leave(&b->slot,ticket,true);
        return false;
    }
    b->owner=s;
    b->port=(struct psr_port){&b->port,b,ticket,ticket_valid,sample,request};
    bool ok=psr_start(s,port_io(&b->port),ticket);
    bool done=s->phase==PSR_IDLE;
    if (done) b->owner=NULL;
    return psr_leave(&b->slot,ticket,done) && ok;
}

/* A delayed operation presents the ticket captured at dispatch. Check
 * it before reading any mutable owner or source fields. */
static bool step(struct bank *b,struct psr_source *s,uint64_t ticket,bool stop) {
    if (!psr_enter(&b->slot,ticket)) return false;
    bool ok=b->owner==s && s->ticket==ticket && s->identity==s &&
            (stop ? psr_stop(s) : psr_poll(s));
    bool done=stop && ok && s->phase==PSR_IDLE && !b->posted &&
              b->mask==PSR_INHERITED && owns(b,ticket);
    if (done) b->owner=NULL;
    return psr_leave(&b->slot,ticket,done) && (stop ? done : ok);
}

static bool restored(struct bank *b,struct psr_source *s) {
    return !b->owner && b->epoch==1 && b->mask==PSR_INHERITED && !b->posted &&
           b->requests==2 && b->drains==2 && s->phase==PSR_IDLE;
}

static const struct bank baseline={
    .mask=PSR_INHERITED,.misc_mask=0xbbf88000,.status=0x04000000,.epoch=1
};

static bool event_case(unsigned stage,unsigned bits) {
    struct bank b=baseline;
    struct psr_source s={0};
    if (stage==0) {
        b.identity=bits;
        return !begin(&b,&s) && !b.requests && s.phase==PSR_IDLE && s.revoked &&
               b.identity==bits && s.seen==bits;
    }
    if (!begin(&b,&s) || b.mask!=PSR_OPEN || !step(&b,&s,s.ticket,false)) return false;
    if (stage==1) {
        b.identity=bits;
        if (step(&b,&s,s.ticket,false) || s.phase!=PSR_RECOVER) return false;
    } else b.pulse=bits;
    return step(&b,&s,s.ticket,true) && restored(&b,&s) && s.revoked &&
           s.seen==bits && b.identity==bits;
}

static bool fault_case(unsigned fault) {
    struct bank b=baseline;
    struct psr_source s={0};
    b.lose_reply=fault==0;
    if (begin(&b,&s)!=(fault!=0)) return false;
    switch (fault) {
    case 0: break; /* Unmask queued but reply lost. */
    case 1:
        b.lose_reply=true;
        if (step(&b,&s,s.ticket,true) || b.posted!=PSR_INHERITED) return false;
        break;
    case 2: b.status^=1u<<16; break;
    case 3: b.perf=1; break;
    case 4: b.misc=1u<<19; b.other=8; break;
    case 5:
        ++b.epoch;
        if (step(&b,&s,s.ticket,false) || step(&b,&s,s.ticket,true) || b.requests!=1 ||
            s.phase!=PSR_RECOVER || b.mask!=PSR_OPEN) return false;
        return s.revoked; /* Quarantine this instance, never reclaim a stale ticket. */
    default: return false;
    }
    if (fault>=2 && step(&b,&s,s.ticket,false)) return false;
    b.lose_reply=false;
    return s.phase==PSR_RECOVER && !begin(&b,&s) && step(&b,&s,s.ticket,true) &&
           s.revoked && restored(&b,&s) && (fault!=4 ||
           (b.misc==(1u<<19) && s.misc==b.misc && b.other==8 && s.other==b.other));
}

static bool adapter_fault(unsigned fault) {
    struct bank b=baseline;
    struct psr_source s={0};
    if (!begin(&b,&s)) return false;
    struct psr_port copy=b.port;
    uint32_t value;
    if (!psr_enter(&b.slot,s.ticket) || !port_held(&b.port,s.ticket) ||
        port_held(&copy,1) || port_request(&copy,1,true) ||
        port_request(&b.port,2,true) || port_read(&b.port,(enum psr_reg)99,&value))
        return false;
    if (!psr_leave(&b.slot,s.ticket,false)) return false;
    switch (fault) {
    case 0: b.misc_mask^=1; break;
    case 1: b.enable=1; break;
    case 2: b.master=1; break;
    case 3: b.mask^=8; break;
    case 4: b.mask=UINT32_MAX; break;
    default: return false;
    }
    if (step(&b,&s,s.ticket,false) || step(&b,&s,s.ticket,true) || !s.revoked || b.requests!=1 ||
        s.phase!=PSR_RECOVER || b.posted) return false;
    /* Only the fixture can restore the external condition. */
    b.misc_mask=baseline.misc_mask;
    b.enable=b.master=0;
    b.mask=PSR_OPEN;
    return step(&b,&s,s.ticket,true) && restored(&b,&s) && s.revoked;
}

static bool competing(bool lost_reply) {
    struct bank b=baseline;
    struct psr_source s={0},other={0};
    b.lose_reply=lost_reply;
    if (begin(&b,&s)==lost_reply) return false;
    uint64_t old=s.ticket;
    b.lose_reply=false;
    if (begin(&b,&other) || begin(&b,&s) || step(&b,&other,old,true)) return false;
    /* Even an externally restored baseline must not admit a rival. */
    uint32_t mask;
    if (!sample(&b,0x64834,&mask) || mask!=PSR_OPEN) return false;
    b.mask=PSR_INHERITED;
    if (begin(&b,&other) || !step(&b,&s,old,true) || !s.revoked || b.requests!=1)
        return false;
    /* Recycle both addresses and try a stale callback against the new owner. */
    if (!begin(&b,&s) || s.ticket<=old || step(&b,&s,old,true) ||
        step(&b,&s,old,false) || b.requests!=2 || b.mask!=PSR_OPEN) return false;
    return step(&b,&s,s.ticket,true) && !b.owner && b.requests==3 &&
           !b.posted && b.mask==PSR_INHERITED;
}

bool pro121_psr_vm(const struct pro121_aux *aux,void (*trace)(const char *)) {
    if (aux->irq_count!=PRO121_IRQ_SETS) return false;
    for (unsigned i=0;i<PRO121_IRQ_SETS;i++) {
        const uint32_t *r=aux->irq[i].raw;
        struct bank b={.mask=r[0],.identity=r[1],.misc_mask=r[3],.misc=r[4],
                       .enable=r[5],.master=r[6],.status=r[7],.perf=r[8],.epoch=1};
        struct psr_source s={0};
        if (!b.identity || !b.misc || begin(&b,&s) || b.requests || !s.revoked ||
            b.identity!=r[1] || b.misc!=r[4] || b.mask!=r[0]) return false;
    }
    trace("PSR inherited refused=4 writes=0\n");
    struct bank b=baseline;
    struct psr_source s={0};
    if (!begin(&b,&s) || b.mask!=PSR_OPEN || !step(&b,&s,s.ticket,false) ||
        !step(&b,&s,s.ticket,true) || !restored(&b,&s) || s.revoked) return false;
    for (unsigned stage=0;stage<3;stage++)
        for (unsigned bits=1;bits<=7;bits++)
            if (!event_case(stage,bits)) return false;
    for (unsigned fault=0;fault<6;fault++)
        if (!fault_case(fault)) return false;
    for (unsigned fault=0;fault<5;fault++)
        if (!adapter_fault(fault)) return false;
    if (!competing(false) || !competing(true)) return false;
    trace("PSR reservation active=1 recovery=1 stale=blocked hardware=0\n");
    trace("PSR port refusal and retry=5 hardware=0\n");
    trace("PSR RAM clean=1 events=21 faults=6 grants=0\n");
    return true;
}
