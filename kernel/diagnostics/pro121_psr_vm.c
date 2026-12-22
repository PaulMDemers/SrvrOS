/* Private RAM only. No register addresses or interrupt handler. */
#if !defined(PRO121_PSR_SOURCE_VM) || !defined(PRO121_IRQ)
#error VM IRQ fixture required
#endif
#include "pro121_readers.h"
#include "pro121_psr_source.h"

struct bank {
    uint32_t mask,identity,misc,other,status,perf;
    uint32_t misc_mask,enable,master;
    uint32_t posted,pulse;
    unsigned requests,drains;
    uint64_t generation;
    bool lose_reply;
};

static bool owns(void *ctx,uint64_t ticket) {
    const struct bank *b=ctx;
    return b->generation==ticket && b->misc_mask==0xbbf88000 &&
           !b->enable && !b->master;
}

static bool sample(void *ctx,enum psr_reg reg,uint32_t *value) {
    struct bank *b=ctx;
    switch (reg) {
    case PSR_MASK:
        if (b->posted) {
            /* Event just before the restore reaches the simulated device. */
            b->identity|=b->pulse & ~b->mask;
            b->mask=b->posted;
            b->posted=0;
            ++b->drains;
        }
        *value=b->mask;
        break;
    case PSR_IDENTITY: *value=b->identity; break;
    case PSR_MISC_PENDING: *value=b->misc; break;
    case PSR_OTHER_PENDING: *value=b->other; break;
    case PSR_STATUS: *value=b->status; break;
    case PSR_RESIDENCY: *value=b->perf; break;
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
    return psr_start(s,(struct psr_io){b,owns,sample,request},1);
}

static bool restored(struct bank *b,struct psr_source *s) {
    return owns(b,1) && b->mask==PSR_INHERITED && !b->posted &&
           b->requests==2 && b->drains==2 && s->phase==PSR_IDLE;
}

static const struct bank baseline={
    .mask=PSR_INHERITED,.misc_mask=0xbbf88000,.status=0x04000000,.generation=1
};

static bool event_case(unsigned stage,unsigned bits) {
    struct bank b=baseline;
    struct psr_source s={0};
    if (stage==0) {
        b.identity=bits;
        return !begin(&b,&s) && !b.requests && s.phase==PSR_IDLE && s.revoked &&
               b.identity==bits && s.seen==bits;
    }
    if (!begin(&b,&s) || b.mask!=PSR_OPEN || !psr_poll(&s)) return false;
    if (stage==1) {
        b.identity=bits;
        if (psr_poll(&s) || s.phase!=PSR_RECOVER) return false;
    } else b.pulse=bits;
    return psr_stop(&s) && restored(&b,&s) && s.revoked &&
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
        if (psr_stop(&s) || b.posted!=PSR_INHERITED) return false;
        break;
    case 2: b.status^=1u<<16; break;
    case 3: b.perf=1; break;
    case 4: b.misc=1u<<19; b.other=8; break;
    case 5:
        ++b.generation;
        if (psr_poll(&s) || psr_stop(&s) || b.requests!=1 ||
            s.phase!=PSR_RECOVER || b.mask!=PSR_OPEN) return false;
        return s.revoked; /* Quarantine this instance, never reclaim a stale ticket. */
    default: return false;
    }
    if (fault>=2 && psr_poll(&s)) return false;
    b.lose_reply=false;
    return s.phase==PSR_RECOVER && !begin(&b,&s) && psr_stop(&s) &&
           s.revoked && restored(&b,&s) && (fault!=4 ||
           (b.misc==(1u<<19) && s.misc==b.misc && b.other==8 && s.other==b.other));
}

bool pro121_psr_vm(const struct pro121_aux *aux,void (*trace)(const char *)) {
    if (aux->irq_count!=PRO121_IRQ_SETS) return false;
    for (unsigned i=0;i<PRO121_IRQ_SETS;i++) {
        const uint32_t *r=aux->irq[i].raw;
        struct bank b={.mask=r[0],.identity=r[1],.misc_mask=r[3],.misc=r[4],
                       .enable=r[5],.master=r[6],.status=r[7],.perf=r[8],.generation=1};
        struct psr_source s={0};
        if (!b.identity || !b.misc || begin(&b,&s) || b.requests || !s.revoked ||
            b.identity!=r[1] || b.misc!=r[4] || b.mask!=r[0]) return false;
    }
    trace("PSR inherited refused=4 writes=0\n");
    struct bank b=baseline;
    struct psr_source s={0};
    if (!begin(&b,&s) || b.mask!=PSR_OPEN || !psr_poll(&s) ||
        !psr_stop(&s) || !restored(&b,&s) || s.revoked) return false;
    for (unsigned stage=0;stage<3;stage++)
        for (unsigned bits=1;bits<=7;bits++)
            if (!event_case(stage,bits)) return false;
    for (unsigned fault=0;fault<6;fault++)
        if (!fault_case(fault)) return false;
    trace("PSR RAM clean=1 events=21 faults=6 grants=0\n");
    return true;
}
