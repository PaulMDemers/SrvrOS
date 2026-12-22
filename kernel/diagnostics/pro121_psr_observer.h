#ifndef PRO121_PSR_OBSERVER_H
#define PRO121_PSR_OBSERVER_H
#if !defined(PRO121_IRQ) || defined(PRO121_PSR_SOURCE_VM)
#error Read-only IRQ observer required
#endif
#include "pro121_psr_port.h"
#include "pro121_aux.h"

enum { PSR_OBSERVATIONS=112 };
struct psr_trace {
    unsigned count;
    struct { unsigned offset; uint32_t value; } row[PSR_OBSERVATIONS];
};

struct psr_observer {
    const struct pro121_reader *reader;
    const struct pro121_efi_expected *boot;
    bool (*safe)(void);
    struct psr_trace *trace;
};

static bool observer_bound(void *ctx,uint64_t ticket) {
    const struct psr_observer *o=ctx;
    const struct pro121_reader *r=o->reader;
    const struct pro121_efi_expected *x=o->boot;
    uint32_t cpu,smi;
    return !r->synthetic && !x->synthetic && x->nonce==ticket && o->safe() &&
           r->cpu(&cpu,&smi) && cpu==x->cpu && smi==x->smi &&
           r->config(4)==0x00900007 && (r->config(0x34)&255)==0x90 &&
           r->config(0x3c)==0x100 && r->config(0x90)==0xd005;
}
static bool observer_load(void *ctx,unsigned off,uint32_t *v) {
    const struct psr_observer *o=ctx;
    struct psr_trace *t=o->trace;
    if (!t || t->count>=PSR_OBSERVATIONS || !o->reader->words(off,1,v)) return false;
    t->row[t->count].offset=off;
    t->row[t->count++].value=*v;
    return true;
}

/* Require the complete prior observation, including both sides of each
 * reader sample. Never manufacture a quiet baseline from the last read. */
static bool psr_baseline(const struct pro121_aux *a,uint64_t observed,
                         unsigned maps,unsigned unmaps,bool complete) {
    static const uint32_t quiet[PRO121_IRQ_WORDS]={
        PSR_INHERITED,0,0,0xbbf88000,0,0,0,0x04000000,0
    };
    if (pro121_reader_blockers(a,observed,maps,unmaps,complete,false) ||
        a->irq_count!=PRO121_IRQ_SETS) return false;
    uint64_t last=observed;
    for (unsigned i=0;i<PRO121_IRQ_SETS;i++) {
        const struct pro121_irq_sample *s=&a->irq[i];
        if (s->begin<=last || s->end<=s->begin || s->command!=0x00900007 ||
            s->pin!=0x100 || s->msi!=0xd005) return false;
        for (unsigned j=0;j<PRO121_IRQ_WORDS;j++)
            if (s->raw[j]!=quiet[j]) return false;
        last=s->end;
        if (!(i&1)) {
            if (last>=a->begin[i/2]) return false;
            last=a->end[i/2];
        }
    }
    return true;
}

static bool psr_observe(struct psr_observer *o) {
    struct psr_port p={.self=&p,.ctx=o,.ticket=o->boot->nonce,
                       .bound=observer_bound,.load=observer_load};
    struct psr_source s={.identity=&s,.ticket=p.ticket,.io=port_io(&p)};
    uint32_t mask;
    if (!o->trace) return false;
    o->trace->count=0;
    return !s.io.set_masked && psr_snapshot(&s,&mask) && mask==PSR_INHERITED &&
           !s.revoked && psr_snapshot(&s,&mask) && mask==PSR_INHERITED && !s.revoked &&
           o->trace->count==PSR_OBSERVATIONS;
}
#endif
