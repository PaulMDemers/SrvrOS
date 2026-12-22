#ifndef PRO121_PSR_SOURCE_H
#define PRO121_PSR_SOURCE_H
/* Host-only, serialized protocol. No MMIO adapter. The provider must
 * exclude other configuration writers and interrupt consumers throughout
 * the operation. Source identity is read-only, even on failure. */
#include <stdint.h>
#include <stdbool.h>

enum psr_reg { PSR_MASK, PSR_IDENTITY, PSR_MISC_PENDING, PSR_OTHER_PENDING,
               PSR_STATUS, PSR_RESIDENCY };
enum { PSR_INHERITED=0x03030307u, PSR_OPEN=PSR_INHERITED & ~7u };
struct psr_io {
    void *ctx;
    /* Includes stable downstream configuration and generation. */
    bool (*held)(void *,uint64_t);
    /* A successful mask read drains all prior mask requests. */
    bool (*read)(void *,enum psr_reg,uint32_t *);
    /* Check ownership and exact prior mask before toggling only bits 0..2.
     * A failed request may still have reached the simulated register. */
    bool (*set_masked)(void *,uint64_t,bool);
};
enum psr_phase { PSR_IDLE, PSR_ARMING, PSR_ACTIVE, PSR_RECOVER };
struct psr_source {
    struct psr_io io;
    const struct psr_source *identity;
    uint64_t ticket;
    enum psr_phase phase;
    uint32_t seen,misc,other;
    bool revoked,busy;
};

static inline bool psr_held(const struct psr_source *s) {
    return s->identity==s && s->ticket && s->io.held(s->io.ctx,s->ticket);
}

static inline bool psr_read(struct psr_source *s,enum psr_reg reg,uint32_t *v) {
    if(!psr_held(s) || !s->io.read(s->io.ctx,reg,v) || *v==UINT32_MAX)return false;
    if(reg==PSR_IDENTITY)s->seen|=*v;
    if(reg==PSR_MISC_PENDING)s->misc|=*v;
    if(reg==PSR_OTHER_PENDING)s->other|=*v;
    return psr_held(s);
}

/* Pending bits invalidate the session, but do not prevent safe remasking.
 * Inspect the source twice so a pulse during counter reads is retained. */
static inline bool psr_snapshot(struct psr_source *s,uint32_t *mask) {
    uint32_t v,status,perf;
    if(!psr_read(s,PSR_MASK,mask) ||
       !psr_read(s,PSR_IDENTITY,&v) || !psr_read(s,PSR_MISC_PENDING,&v) ||
       !psr_read(s,PSR_OTHER_PENDING,&v) || !psr_read(s,PSR_STATUS,&status) ||
       !psr_read(s,PSR_RESIDENCY,&perf) ||
       !psr_read(s,PSR_MASK,&v) || v!=*mask || !psr_read(s,PSR_IDENTITY,&v))
        return false;
    if(s->seen || s->misc || s->other || status!=0x04000000u || perf)s->revoked=true;
    return true;
}

/* Refusal before a request leaves no mask change. After any possible
 * request the caller retains ownership until psr_stop verifies handback. */
static inline bool psr_start(struct psr_source *s,struct psr_io io,uint64_t ticket) {
    if(!s || s->busy || s->phase!=PSR_IDLE || !ticket || !io.held || !io.read ||
       !io.set_masked)return false;
    *s=(struct psr_source){.io=io,.identity=s,.ticket=ticket,.busy=true,.phase=PSR_ARMING};
    uint32_t mask;
    if(!psr_snapshot(s,&mask) || s->revoked || mask!=PSR_INHERITED) {
        s->revoked=true;
        s->phase=PSR_IDLE;
    } else if(!io.set_masked(io.ctx,ticket,false) || !psr_snapshot(s,&mask) ||
              mask!=PSR_OPEN || s->revoked) {
        s->revoked=true;
        s->phase=PSR_RECOVER;
    } else s->phase=PSR_ACTIVE;
    s->busy=false;
    return s->phase==PSR_ACTIVE;
}

static inline bool psr_poll(struct psr_source *s) {
    if(!s || s->identity!=s || s->busy || s->phase!=PSR_ACTIVE)return false;
    s->busy=true;
    uint32_t mask;
    if(!psr_snapshot(s,&mask) || mask!=PSR_OPEN || s->revoked) {
        s->revoked=true;
        s->phase=PSR_RECOVER;
    }
    s->busy=false;
    return !s->revoked;
}

/* Success means the inherited mask was verified. Revocation is sticky
 * across retries, including a lost reply after a successful restore. */
static inline bool psr_stop(struct psr_source *s) {
    if(!s || s->identity!=s || s->busy ||
       (s->phase!=PSR_ACTIVE && s->phase!=PSR_RECOVER))return false;
    s->busy=true;
    uint32_t mask;
    bool ok=psr_snapshot(s,&mask);
    if(ok && mask==PSR_OPEN) {
        ok=s->io.set_masked(s->io.ctx,s->ticket,true) &&
           psr_snapshot(s,&mask) && mask==PSR_INHERITED;
    } else {
        if(s->phase==PSR_ACTIVE)s->revoked=true;
        ok=ok && mask==PSR_INHERITED;
    }
    if(!ok)s->revoked=true;
    s->phase=ok?PSR_IDLE:PSR_RECOVER;
    s->busy=false;
    return ok;
}
#endif
