#ifndef PRO121_PSR_PORT_H
#define PRO121_PSR_PORT_H
#include "pro121_psr_source.h"

/* Serialized early-boot adapter. The native build has no write interface.
 * A matching observer ticket permits reads only. It cannot prove exclusion
 * of firmware or other interrupt consumers. */
struct psr_port {
    const struct psr_port *self;
    void *ctx;
    uint64_t ticket;
    bool (*bound)(void *,uint64_t);
    bool (*load)(void *,unsigned,uint32_t *);
#ifdef PRO121_PSR_SOURCE_VM
    bool (*ram_mask)(void *,uint64_t,bool);
#endif
};

static inline bool port_bound(struct psr_port *p,uint64_t ticket) {
    return p && p->self==p && ticket && ticket==p->ticket && p->bound && p->load &&
           p->bound(p->ctx,ticket);
}

static inline bool port_held(void *ctx,uint64_t ticket) {
    struct psr_port *p=ctx;
    uint32_t mask,enable,master;
    return port_bound(p,ticket) &&
           p->load(p->ctx,0x44464,&mask) && mask==0xbbf88000 &&
           p->load(p->ctx,0x4446c,&enable) && !enable &&
           p->load(p->ctx,0x44200,&master) && !master && port_bound(p,ticket);
}

static inline bool port_read(void *ctx,enum psr_reg reg,uint32_t *value) {
    struct psr_port *p=ctx;
    /* OTHER_PENDING is the live DE misc ISR here, distinct from the IIR. */
    static const unsigned offsets[]={
        [PSR_MASK]=0x64834,[PSR_IDENTITY]=0x64838,[PSR_MISC_PENDING]=0x44468,
        [PSR_OTHER_PENDING]=0x44460,[PSR_STATUS]=0x6f840,[PSR_RESIDENCY]=0x6f844
    };
    return p && value && (unsigned)reg<sizeof(offsets)/sizeof(*offsets) &&
           port_bound(p,p->ticket) && p->load(p->ctx,offsets[reg],value) &&
           port_bound(p,p->ticket);
}

#ifdef PRO121_PSR_SOURCE_VM
static inline bool port_request(void *ctx,uint64_t ticket,bool masked) {
    struct psr_port *p=ctx;
    uint32_t old;
    return port_held(p,ticket) && p->ram_mask && port_read(p,PSR_MASK,&old) &&
           old==(masked ? PSR_OPEN : PSR_INHERITED) && port_held(p,ticket) &&
           p->ram_mask(p->ctx,ticket,masked);
}
#endif

static inline struct psr_io port_io(struct psr_port *p) {
    return (struct psr_io){.ctx=p,.held=port_held,.read=port_read,
#ifdef PRO121_PSR_SOURCE_VM
        .set_masked=port_request,
#endif
    };
}
#endif
