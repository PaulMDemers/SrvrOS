#ifndef PRO121_IRQ_LEASE_H
#define PRO121_IRQ_LEASE_H
/* RAM only. No device accessors. The caller supplies exclusion over the
 * modeled tree and, for routed delivery, a private handler and PCI path.
 * Configuration and pending evidence are intentionally separate. */
#include <stdbool.h>
#include <stdint.h>

enum { PSR_EVENTS=7, MISC_PSR=1u<<19, IRQ_MASTER=1u<<31 };
enum irq_word { MISC_ENABLE, MISC_MASK, MASTER_ENABLE, SOURCE_MASK, IRQ_WORDS };
enum irq_state { IRQ_FREE, IRQ_STARTING, IRQ_LIVE, IRQ_STOPPING };
struct irq_model {
    uint32_t config[IRQ_WORDS];
    uint32_t source_pending,misc_pending,other_pending,perf,entries;
    uint64_t generation,owner;
    bool exclusive,handler;
};
struct irq_lease {
    struct irq_model *device;
    uint64_t ticket;
    uint32_t before[IRQ_WORDS],expected[IRQ_WORDS];
    unsigned first,depth,writes;
    unsigned observed;
    enum irq_state state;
    bool routed,revoked,delivered;
};

static inline struct irq_model inherited_irq(void) {
    /* Pro d3fe91b16454e27c. Exclusivity and delivery are separate inputs. */
    return (struct irq_model){.config={0,0xbbf88000,0,0x03030307}};
}

static inline bool irq_matches(const struct irq_model *d,const uint32_t *expected) {
    for(unsigned i=0;i<IRQ_WORDS;i++)
        if(d->config[i]!=expected[i])return false;
    return true;
}

static inline void irq_raise(struct irq_model *d,unsigned events) {
    d->source_pending|=events & PSR_EVENTS & ~d->config[SOURCE_MASK];
    if(d->source_pending && !(d->config[MISC_MASK]&MISC_PSR))
        d->misc_pending|=MISC_PSR;
}

static inline bool irq_bound(const struct irq_lease *l) {
    const struct irq_model *d=l->device;
    return d && d->exclusive && l->ticket && d->owner==l->ticket &&
           d->generation==l->ticket && irq_matches(d,l->expected);
}

static inline bool irq_pending(const struct irq_model *d) {
    return d->source_pending || d->misc_pending || d->other_pending || d->perf || d->entries;
}

static inline bool irq_sample(struct irq_lease *l) {
    struct irq_model *d=l->device;
    if(!irq_bound(l) || (l->routed && !d->handler))l->revoked=true;
    if(d) {
        l->observed|=d->source_pending;
        if(irq_pending(d))l->revoked=true;
    }
    return !l->revoked;
}

static inline bool irq_check(struct irq_lease *l) {
    return l->state==IRQ_LIVE && irq_sample(l);
}

/* A delayed callback from an old lease has no authority over a new one.
 * Record the loss before simulated route shutdown. Never clear identity. */
static inline bool irq_deliver(struct irq_lease *l,uint64_t ticket) {
    struct irq_model *d=l->device;
    if(l->state!=IRQ_LIVE || ticket!=l->ticket || !l->routed || !irq_bound(l) ||
       !d->handler || !(d->config[MASTER_ENABLE]&IRQ_MASTER) ||
       !(d->config[MISC_ENABLE]&d->misc_pending&MISC_PSR))return false;
    l->observed|=d->source_pending;
    l->delivered=l->revoked=true;
    return true;
}

/* Reverse only verified owned configuration. An uncertain write retains
 * the token until readback and exclusion can be proved on a later retry.
 * A successful unwind says nothing about the safety of the framebuffer. */
static inline bool irq_restore(struct irq_lease *l,unsigned fail_after) {
    if(l->state==IRQ_FREE)return false;
    l->state=IRQ_STOPPING;
    struct irq_model *d=l->device;
    unsigned steps=0;
    for(;;) {
        irq_sample(l);
        if(!irq_bound(l))return false;
        if(!l->depth)break;
        unsigned i=l->first+--l->depth;
        d->config[i]=l->expected[i]=l->before[i];
        ++l->writes;
        if(++steps==fail_after) {
            l->revoked=true;
            return false;
        }
    }
    if(!irq_matches(d,l->before))return false;
    d->owner=0;
    l->state=IRQ_FREE;
    return true;
}

static inline bool irq_acquire(struct irq_lease *l,struct irq_model *d,
                               bool routed,unsigned fail_after) {
    struct irq_model baseline=inherited_irq();
    if(l->state!=IRQ_FREE || !d->exclusive || d->owner || d->generation==UINT64_MAX ||
       (routed && !d->handler) || irq_pending(d) || !irq_matches(d,baseline.config))return false;
    *l=(struct irq_lease){.device=d,.ticket=++d->generation,.state=IRQ_STARTING,
                          .routed=routed,.first=routed?MISC_ENABLE:SOURCE_MASK};
    d->owner=l->ticket;
    for(unsigned i=0;i<IRQ_WORDS;i++)l->before[i]=l->expected[i]=d->config[i];
    const uint32_t armed[IRQ_WORDS]={
        l->before[MISC_ENABLE]|MISC_PSR, l->before[MISC_MASK]&~MISC_PSR,
        l->before[MASTER_ENABLE]|IRQ_MASTER, l->before[SOURCE_MASK]&~PSR_EVENTS
    };
    /* Source is always last to open and first to close. */
    for(unsigned i=l->first;i<IRQ_WORDS;i++) {
        if(!irq_sample(l))goto abort;
        d->config[i]=l->expected[i]=armed[i];
        ++l->depth;
        if(++l->writes==fail_after || !irq_sample(l))goto abort;
    }
    l->state=IRQ_LIVE;
    return true;
abort:
    l->revoked=true;
    irq_restore(l,0);
    return false;
}
#endif
