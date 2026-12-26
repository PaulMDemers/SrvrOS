#include <srvros/dma.h>
#include <srvros/device_watch.h>
#include "memory/pmm_dma.h"
#include "pci_claim_internal.h"

enum { DOMAIN_COUNT=32, BUFFER_COUNT=64 };
struct allocation {
    const struct dma_buffer *key;
    uint64_t generation;
    struct dma_mapping map;
    bool device_owned,shared;
    uint64_t assigned;
};

struct flight {
    struct allocation *buffer;
    uint64_t ticket,first,last;
};

struct recovery {
    uint64_t (*clock)(void);
    uint64_t last,deadline;
    unsigned remaining;
    bool polling;
};

struct domain {
    struct dma_domain *key;
    uint64_t generation, mask;
    struct pci_claim *claim;
    uint16_t requester;
    enum dma_state state,resume;
    unsigned pending;
    struct flight work[DMA_REQUEST_LIMIT];
    enum { NO_COMMAND, ALLOW_START, ALLOW_STOP } command;
    bool master,draining;
    struct device_watch *watch;
    bool closing_watch;
    struct dma_cutoff *cutoff;
    struct dma_cutoff_ops supervisor;
    const struct pci_device *device;
    uint64_t claim_epoch;
    uint32_t identity;
    bool tripped;
    struct recovery recovery;
    struct dma_provider io;
    struct allocation buffers[BUFFER_COUNT];
};

static struct domain domains[DOMAIN_COUNT];
static uint64_t serial;

/* CPU0 like the PMM. Mask interrupts for metadata and bounded doorbell
 * publication. Completion and sealing may run during provider callbacks. */
static uint64_t save_irqs(void) {
    uint64_t flags=0;
#ifndef SRVROS_DMA_HOST_TEST
    __asm__ volatile("pushfq;popq %0;cli":"=r"(flags)::"memory");
#endif
    return flags;
}
static void restore_irqs(uint64_t flags) {
#ifndef SRVROS_DMA_HOST_TEST
    if (flags & (1u<<9)) __asm__ volatile("sti":::"memory");
#else
    (void)flags;
#endif
}

static struct domain *lookup(const struct dma_domain *key) {
    if (!key || !key->generation) return 0;
    for (unsigned i=0; i<DOMAIN_COUNT; ++i)
        if (domains[i].key==key && domains[i].generation==key->generation) return &domains[i];
    return 0;
}

static bool bound(const struct domain *d) {
    /* CPU1 publishes revocation before touching the IOMMU. It never
     * needs this registry, even if CPU0 stopped in a provider callback. */
    if (d->watch) {
        enum watch_state state=device_watch_state(d->watch);
        if (d->closing_watch ? (state!=WATCH_CLOSING && state!=WATCH_DONE) : state!=WATCH_LIVE)
            return false;
    }
    return d->key->generation==d->generation && pci_claim_bound(d->claim,d->key);
}

static bool guard(const struct domain *d) {
    return bound(d) && d->io.guard(d->io.ctx,d->requester) && bound(d);
}

static bool quarantine(struct domain *d) {
    uint64_t flags=save_irqs();
    if (d->watch) device_watch_stop(d->watch);
    pci_claim_quarantine(d->claim);
    d->state=DMA_QUARANTINED;
    restore_irqs(flags);
    return false;
}

bool dma_domain_quarantine(struct dma_domain *key) {
    uint64_t flags=save_irqs();
    struct domain *d=lookup(key);
    if (d) quarantine(d);
    restore_irqs(flags);
    return d!=0;
}

enum dma_state dma_domain_state(const struct dma_domain *key) {
    uint64_t flags=save_irqs();
    struct domain *d=lookup(key);
    if (d && !bound(d)) quarantine(d);
    enum dma_state state=d ? d->state : DMA_CLOSED;
    restore_irqs(flags);
    return state;
}

bool dma_watch_bind(struct dma_domain *key,struct device_watch *watch) {
    uint64_t flags=save_irqs();
    struct domain *d=lookup(key);
    bool ok=false;
    if (!d || d->state!=DMA_SETUP || d->cutoff || d->watch || !bound(d) ||
        device_watch_state(watch)!=WATCH_LIVE || watch->target.requester!=d->requester ||
        watch->target.generation!=d->generation ||
        !pci_claim_matches_watch(d->claim,&watch->target)) goto done;
    for (unsigned i=0;i<DOMAIN_COUNT;i++) if (domains[i].watch==watch) goto done;
    d->watch=watch;
    ok=bound(d);
    if (!ok) quarantine(d);
done:
    restore_irqs(flags);
    return ok;
}

static bool close_watch(struct domain *d) {
    bool ok=false;
    if (d->watch && !d->closing_watch && d->state==DMA_DRAINED &&
        !d->pending && !d->master && pci_claim_irq_released(d->claim,d->key)) {
        if (bound(d) && device_watch_close(d->watch)) {
            d->closing_watch=true;
            ok=true;
        } else quarantine(d);
    }
    return ok;
}

bool dma_watch_close(struct dma_domain *key) {
    uint64_t flags=save_irqs();
    struct domain *d=lookup(key);
    bool ok=d && !d->recovery.clock && close_watch(d);
    restore_irqs(flags);
    return ok;
}

static bool watch_released(const struct domain *d) {
    return !d->watch || (d->closing_watch && device_watch_state(d->watch)==WATCH_DONE);
}

bool dma_cutoff_arm(struct dma_domain *key,struct dma_cutoff *stop,const struct pci_device *device,
                    const struct dma_cutoff_ops *ops) {
    if (!stop || !device || !ops || !ops->ctx || !ops->config_owned) return false;
    uint64_t flags=save_irqs();
    struct domain *d=lookup(key);
    bool ok=false,exact=false;
    if (!d || d->state!=DMA_SETUP || d->cutoff || !bound(d) || d->io.ctx==ops->ctx ||
        (d->watch ? ops->block!=0 : !ops->block) ||
        stop->generation || stop->attempted || stop->blocked || stop->fenced) goto done;
    for (unsigned i=0;i<DOMAIN_COUNT;i++) if (domains[i].cutoff==stop) goto done;
    for (unsigned i=0;i<pci_device_count();i++) if (device==pci_device_at(i)) exact=true;
    if (!exact || (device->header_type&0x7f) || device->device>=32 || device->function>=8 ||
        d->requester!=(device->bus<<8 | device->device<<3 | device->function)) goto done;
    d->device=device;
    d->identity=((uint32_t)device->device_id<<16)|device->vendor_id;
    d->claim_epoch=d->claim->generation;
    d->supervisor=*ops;
    d->cutoff=stop;
    d->tripped=false;
    stop->generation=d->generation;
    ok=true;
done:
    restore_irqs(flags);
    return ok;
}

static struct domain *cutoff_owner(struct dma_cutoff *stop) {
    if (!stop) return 0;
    for (unsigned i=0;i<DOMAIN_COUNT;i++) {
        struct domain *d=domains+i;
        if (d->key && d->cutoff==stop && d->generation==stop->generation) return d;
    }
    return 0;
}

bool dma_cutoff_trip(struct dma_cutoff *stop) {
    if (!stop) return false;
    uint64_t flags=save_irqs();
    bool ok=false;
    struct domain *d=cutoff_owner(stop);
    if (d && !d->tripped) {
        d->tripped=true;
        stop->attempted=true;
        quarantine(d);
        /* Cut translations first. Even an inaccessible endpoint cannot
         * prevent the remapper attempt. Never infer one lease from the other. */
        const struct dma_cutoff_ops *io=&d->supervisor;
        /* A watched domain reserves the queue for the AP, even if it
         * died between publishing the tail and reading completion. */
        stop->blocked=io->block && io->block(io->ctx,d->requester);
        stop->fenced=io->config_owned(io->ctx,d->requester) &&
            pci_claim_cutoff(d->claim,d->key,d->device,d->claim_epoch,d->requester,d->identity) &&
            io->config_owned(io->ctx,d->requester);
        ok=stop->blocked || stop->fenced;
    }
    restore_irqs(flags);
    return ok;
}

static struct domain *enter(struct dma_domain *key, enum dma_state *prior) {
    uint64_t flags=save_irqs();
    struct domain *d=lookup(key);
    if (d && !d->recovery.clock && d->state!=DMA_BUSY && d->state!=DMA_QUARANTINED) {
        *prior=d->resume=d->state;
        d->state=DMA_BUSY;
    } else d=0;
    restore_irqs(flags);
    if (d && !guard(d)) {
        quarantine(d);
        return 0;
    }
    return d;
}

static bool leave(struct domain *d, enum dma_state next, bool success) {
    if (!guard(d)) return quarantine(d);
    uint64_t flags=save_irqs();
    if (d->state==DMA_BUSY && bound(d))
        d->state=next==DMA_RUNNING && d->resume==DMA_SEALED ? DMA_SEALED : next;
    else success=quarantine(d);
    restore_irqs(flags);
    return success;
}

bool dma_domain_open(struct dma_domain *key, struct pci_claim *claim,
                     const struct dma_provider *io, unsigned bits) {
    if (!key || !claim || !io || !io->ctx || !io->guard || !io->attach || !io->start ||
        !io->map || !io->sync || !io->drain || !io->unmap || !io->detach ||
        bits<13 || bits>64) return false;
    uint64_t flags=save_irqs();
    struct domain *d=0;
    uint16_t id;
    for (unsigned i=0; i<DOMAIN_COUNT; ++i) {
        if (domains[i].key==key || domains[i].io.ctx==io->ctx) goto refuse;
        if (!d && !domains[i].key) d=&domains[i];
    }
    if (key->generation || !d || serial==UINT64_MAX || !pci_claim_requester(claim,&id) ||
        !pci_claim_attach(claim,key)) goto refuse;
    key->generation=++serial;
    d->generation=key->generation;
    d->key=key;
    d->mask=UINT64_MAX>>(64-bits);
    d->claim=claim;
    d->requester=id;
    d->resume=DMA_SETUP;
    d->state=DMA_BUSY;
    d->io=*io;
    restore_irqs(flags);
    if (!guard(d) || !d->io.attach(d->io.ctx,id)) return quarantine(d);
    return leave(d,DMA_SETUP,true);
refuse:
    restore_irqs(flags);
    return false;
}

static struct allocation *find_buffer(struct domain *d, const struct dma_buffer *key) {
    if (!key || !key->generation) return 0;
    for (unsigned i=0; i<BUFFER_COUNT; ++i) {
        struct allocation *b=&d->buffers[i];
        if (b->key==key && b->generation==key->generation) return b;
    }
    return 0;
}

static bool pinned(const struct allocation *b) {
    return pmm_frames_have_tag(b->map.physical,b->map.bytes/PMM_FRAME_SIZE,PMM_FRAME_DMA_PINNED);
}

bool dma_domain_seal(struct dma_domain *key) {
    uint64_t flags=save_irqs();
    struct domain *d=lookup(key);
    bool ok=false;
    if (d && !bound(d)) quarantine(d);
    if (d && d->state!=DMA_QUARANTINED) {
        enum dma_state *s=d->state==DMA_BUSY ? &d->resume : &d->state;
        if (*s==DMA_RUNNING) *s=DMA_SEALED;
        ok=*s==DMA_SEALED;
    }
    restore_irqs(flags);
    return ok;
}

bool dma_domain_pending(const struct dma_domain *key,unsigned *count) {
    uint64_t flags=save_irqs();
    struct domain *d=lookup(key);
    bool ok=count && d && bound(d) && d->state!=DMA_QUARANTINED;
    if (ok) *count=d->pending;
    restore_irqs(flags);
    return ok;
}

/* MSI code calls with IRQs masked, outside the PCI registry lock. Never
 * call the device guard from the interrupt retirement path. */
bool dma_msi_ready(const struct pci_claim *claim,enum dma_msi_step step) {
    for (unsigned i=0;i<DOMAIN_COUNT;i++) {
        struct domain *d=&domains[i];
        if (!d->key || d->claim!=claim) continue;
        if (!bound(d)) return false;
        if (step==DMA_MSI_SERVICE) return d->state!=DMA_QUARANTINED;
        if (step==DMA_MSI_RESERVE && d->watch) return false;
        if (step==DMA_MSI_ENABLE || step==DMA_MSI_RESERVE)
            return d->state==DMA_SETUP || d->state==DMA_RUNNING ||
                   (d->state==DMA_BUSY && d->command==ALLOW_START);
        return !d->master && !d->pending && (d->state==DMA_DRAINED ||
            (step==DMA_MSI_QUIESCE && d->state==DMA_BUSY && d->draining));
    }
    return false;
}

bool dma_submit(struct dma_domain *key,const struct dma_buffer *buffer,uint64_t offset,
                uint64_t bytes,enum dma_direction direction,dma_publish_fn publish,void *ctx) {
    enum dma_state prior;
    struct domain *d=enter(key,&prior);
    if (!d) return false;
    struct allocation *b=find_buffer(d,buffer);
    if (prior!=DMA_RUNNING || !publish || !b || !b->device_owned || !bytes ||
        (direction!=DMA_TO_DEVICE && direction!=DMA_FROM_DEVICE) ||
        !(b->map.direction&direction)) return leave(d,prior,false);
    uint64_t limit=b->shared ? b->assigned : b->map.bytes;
    if (offset>=limit || bytes>limit-offset) return leave(d,prior,false);
    if (!pinned(b)) return quarantine(d);
    uint64_t first=b->map.iova+offset,last=first+(bytes-1);
    uint64_t flags=save_irqs();
    struct flight *slot=0;
    if (d->state!=DMA_BUSY || !bound(d)) goto uncertain;
    if (d->resume!=DMA_RUNNING || serial==UINT64_MAX) goto refuse;
    for (unsigned i=0;i<DMA_REQUEST_LIMIT;i++) {
        struct flight *w=&d->work[i];
        if (!w->buffer) { if (!slot) slot=w; continue; }
        if (first<=w->last && w->first<=last) goto refuse;
    }
    if (!slot) goto refuse;
    const struct dma_request request={++serial,first,bytes,direction};
    *slot=(struct flight){b,request.ticket,first,last};
    d->pending++;
    if (!publish(ctx,&request)) goto uncertain;
    restore_irqs(flags);
    if (!pinned(b) || b->generation!=buffer->generation) return quarantine(d);
    return leave(d,prior,true);
refuse:
    restore_irqs(flags);
    return leave(d,prior,false);
uncertain:
    quarantine(d);
    restore_irqs(flags);
    return false;
}

/* May be entered by an MSI while the drain callback is on the stack.
 * Never recurse into provider callbacks or make a mapping CPU-owned here. */
bool dma_complete(struct dma_domain *key,uint64_t ticket) {
    uint64_t flags=save_irqs();
    struct domain *d=lookup(key);
    bool ok=false;
    if (!d || d->state==DMA_QUARANTINED) goto done;
    if (ticket && d->pending && bound(d)) {
        for (unsigned i=0;i<DMA_REQUEST_LIMIT;i++) {
            struct flight *w=&d->work[i];
            if (w->ticket!=ticket) continue;
            struct allocation *b=w->buffer;
            if (!b || !b->device_owned || !pinned(b) || b->key->generation!=b->generation) break;
            *w=(struct flight){0};
            d->pending--;
            ok=true;
            break;
        }
    }
    if (!ok) quarantine(d);
done:
    restore_irqs(flags);
    return ok;
}

static bool allocate(struct dma_domain *key, struct dma_buffer *buffer, uint64_t iova,
                     uint64_t bytes, enum dma_direction direction, bool shared) {
    enum dma_state prior;
    struct domain *d=enter(key,&prior);
    if (!d) return false;
    struct allocation *b=0;
    if (prior!=DMA_SETUP || d->watch || (shared && !d->io.share) || !buffer || buffer->generation || !iova || !bytes ||
        (iova|bytes) % PMM_FRAME_SIZE || bytes/PMM_FRAME_SIZE>4096 ||
        iova>d->mask || bytes-1>d->mask-iova || direction<DMA_TO_DEVICE ||
        direction>DMA_BIDIRECTIONAL ||
        (iova<0xfef00000ull && iova+bytes-1>=0xfee00000ull)) goto refuse;
    for (unsigned i=0; i<BUFFER_COUNT; ++i) {
        struct allocation *a=&d->buffers[i];
        if (!a->key) { if (!b) b=a; continue; }
        if (iova<=a->map.iova+a->map.bytes-1 && a->map.iova<=iova+bytes-1) goto refuse;
    }
    if (!b) goto refuse;
    uint64_t flags=save_irqs();
    for (unsigned i=0; i<DOMAIN_COUNT; ++i)
        for (unsigned j=0; domains[i].key && j<BUFFER_COUNT; ++j)
            if (domains[i].buffers[j].key==buffer) {
                restore_irqs(flags);
                goto refuse;
            }
    if (serial==UINT64_MAX || !bound(d)) {
        restore_irqs(flags);
        goto refuse;
    }
    b->key=buffer;
    buffer->generation=b->generation=++serial;
    restore_irqs(flags);
    uint64_t pa=pmm_alloc_frames_tagged(bytes/PMM_FRAME_SIZE,PMM_FRAME_DMA_PINNED);
    if (!pa) {
        *b=(struct allocation){0};
        buffer->generation=0;
        goto refuse;
    }
    b->map=(struct dma_mapping){pa,iova,bytes,direction};
    uint8_t *cpu=pmm_phys_to_virt(pa);
    if (!cpu || !pinned(b)) return quarantine(d);
    for (uint64_t i=0; i<bytes; ++i) cpu[i]=0;
    if (!guard(d) || !d->io.map(d->io.ctx,&b->map) || !pinned(b)) return quarantine(d);
    if (shared) {
        if (!guard(d) || !d->io.share(d->io.ctx,&b->map) || !pinned(b)) return quarantine(d);
        b->shared=b->device_owned=true;
    }
    return leave(d,prior,true);
refuse:
    return leave(d,prior,false);
}

void *dma_cpu_address(struct dma_domain *key, const struct dma_buffer *buffer) {
    enum dma_state prior;
    struct domain *d=enter(key,&prior);
    if (!d) return 0;
    struct allocation *b=find_buffer(d,buffer);
    if (b && !pinned(b)) { quarantine(d); return 0; }
    void *cpu=b && !b->device_owned ? pmm_phys_to_virt(b->map.physical) : 0;
    return leave(d,prior,true) ? cpu : 0;
}

static bool sync_buffer(struct dma_domain *key, const struct dma_buffer *buffer, bool to_device) {
    enum dma_state prior;
    struct domain *d=enter(key,&prior);
    if (!d) return false;
    struct allocation *b=find_buffer(d,buffer);
    if (!b || b->shared || b->device_owned==to_device ||
        (to_device && (prior==DMA_DRAINED || prior==DMA_SEALED)))
        return leave(d,prior,false);
    for (unsigned i=0;i<DMA_REQUEST_LIMIT;i++)
        if (d->work[i].buffer==b) return leave(d,prior,false);
    if (!pinned(b) || !d->io.sync(d->io.ctx,&b->map,to_device) || !pinned(b)) return quarantine(d);
    b->device_owned=to_device;
    return leave(d,prior,true);
}

bool dma_sync_for_device(struct dma_domain *key, const struct dma_buffer *buffer) {
    return sync_buffer(key,buffer,true);
}

bool dma_sync_for_cpu(struct dma_domain *key, const struct dma_buffer *buffer) {
    return sync_buffer(key,buffer,false);
}

bool dma_provider_master(struct dma_domain *key,const struct pci_device *device,bool enable) {
    uint64_t flags=save_irqs();
    struct domain *d=lookup(key);
    if ((flags&(1u<<9)) || !d || d->state!=DMA_BUSY || d->command!=(enable ? ALLOW_START : ALLOW_STOP) ||
        d->master==enable) {
        restore_irqs(flags);
        return false;
    }
    d->command=NO_COMMAND;
    bool ok=guard(d) && pci_claim_master(d->claim,key,device,enable);
    if (ok) d->master=enable;
    if (!ok || !guard(d)) ok=quarantine(d);
    restore_irqs(flags);
    return ok;
}

static bool run_transition(struct domain *d,enum dma_state prior,bool start) {
    if (start ? prior!=DMA_SETUP : (prior!=DMA_RUNNING && prior!=DMA_SEALED && prior!=DMA_SETUP))
        return leave(d,prior,false);
    bool mapped=false;
    for (unsigned i=0; i<BUFFER_COUNT; ++i) {
        struct allocation *b=&d->buffers[i];
        if (!b->key) continue;
        if (!pinned(b) || b->key->generation!=b->generation) return quarantine(d);
        if (start && !b->device_owned) return leave(d,prior,false);
        mapped=true;
    }
    if (start && !mapped) return leave(d,prior,false);
    uint64_t flags=save_irqs();
    if (!(flags&(1u<<9))) d->command=start ? ALLOW_START : ALLOW_STOP;
    restore_irqs(flags);
    d->draining=!start;
    bool ok=start ? d->io.start(d->io.ctx) : d->io.drain(d->io.ctx);
    d->draining=false;
    d->command=NO_COMMAND;
    if (!ok || (!start && (d->master || d->pending)) || d->state!=DMA_BUSY) return quarantine(d);
    return leave(d,start ? DMA_RUNNING : DMA_DRAINED,true);
}

static bool transition(struct dma_domain *key, bool start) {
    enum dma_state prior;
    struct domain *d=enter(key,&prior);
    if (!d) return false;
    return run_transition(d,prior,start);
}

bool dma_domain_start(struct dma_domain *key) { return transition(key,true); }
bool dma_domain_drain(struct dma_domain *key) { return transition(key,false); }

/* CPU0 owns the deadline and the PCI fallback. Only the original
 * supervisor handle can advance recovery, even if the client disappears.
 * A pending AP stop never entitles this CPU to replay its VT-d job. */
static bool within_budget(struct domain *d) {
    uint64_t now=d->recovery.clock();
    if (!now || now<d->recovery.last || now>=d->recovery.deadline) return false;
    d->recovery.last=now;
    return !d->tripped && d->state!=DMA_QUARANTINED && bound(d);
}

static enum dma_recovery_result retain_domain(struct domain *d) {
    quarantine(d);
    dma_cutoff_trip(d->cutoff);
    return DMA_RECOVERY_RETAINED;
}

enum dma_recovery_result dma_recovery_begin(struct dma_cutoff *stop,uint64_t (*clock)(void),
                                            uint64_t deadline,unsigned polls) {
    uint64_t flags=save_irqs();
    struct domain *d=cutoff_owner(stop);
    enum dma_recovery_result result=DMA_RECOVERY_INVALID;
    if (!d || !clock || !deadline || !polls || d->recovery.clock || d->tripped) goto done;
    enum dma_state state=d->state==DMA_BUSY ? d->resume : d->state;
    if (state!=DMA_RUNNING && state!=DMA_SEALED && state!=DMA_QUARANTINED) goto done;
    d->recovery=(struct recovery){.clock=clock,.deadline=deadline,.remaining=polls,.polling=true};
    result=dma_domain_seal(d->key) && within_budget(d) ? DMA_RECOVERY_WAIT : retain_domain(d);
    d->recovery.polling=false;
done:
    restore_irqs(flags);
    return result;
}

enum dma_recovery_result dma_recovery_poll(struct dma_cutoff *stop,bool ready) {
    uint64_t flags=save_irqs();
    struct domain *d=cutoff_owner(stop);
    enum dma_recovery_result result=DMA_RECOVERY_INVALID;
    if (!d || !d->recovery.clock || d->recovery.polling) goto done;
    if (d->tripped) { result=DMA_RECOVERY_RETAINED; goto done; }
    d->recovery.polling=true;
    if (!within_budget(d)) goto failed;
    if (d->state==DMA_BUSY) goto wait;
    if (d->state==DMA_SEALED) {
        if (!ready) goto wait;
        /* Same provider transition as dma_domain_drain, without opening
         * the gate to competing driver operations between polls. */
        d->resume=DMA_SEALED;
        d->state=DMA_BUSY;
        if (!guard(d) || !within_budget(d) || !run_transition(d,DMA_SEALED,false) ||
            !within_budget(d)) goto failed;
    }
    if (d->state!=DMA_DRAINED || d->pending || d->master) goto failed;
    if (!pci_claim_irq_released(d->claim,d->key)) goto wait;
    if (d->watch && !d->closing_watch && !close_watch(d)) goto failed;
    if (!watch_released(d)) {
        if (!bound(d)) goto failed;
        goto wait;
    }
    if (!within_budget(d)) goto failed;
    d->recovery=(struct recovery){0};
    result=DMA_RECOVERY_DRAINED;
    goto out;
wait:
    if (--d->recovery.remaining) {
        result=DMA_RECOVERY_WAIT;
        goto out;
    }
failed:
    result=retain_domain(d);
out:
    d->recovery.polling=false;
done:
    restore_irqs(flags);
    return result;
}

static bool unmap(struct dma_domain *key, struct dma_buffer *buffer, bool shared) {
    enum dma_state prior;
    struct domain *d=enter(key,&prior);
    if (!d) return false;
    struct allocation *b=find_buffer(d,buffer);
    if (!watch_released(d) || !b || b->shared!=shared || b->device_owned!=shared || prior!=DMA_DRAINED ||
        !pci_claim_irq_released(d->claim,key))
        return leave(d,prior,false);
    if (shared && (!pinned(b) || !d->io.sync(d->io.ctx,&b->map,false) || !guard(d)))
        return quarantine(d);
    if (!pinned(b) || !d->io.unmap(d->io.ctx,&b->map) || !guard(d)) return quarantine(d);
    uint64_t flags=save_irqs();
    bool ok=bound(d) && d->state==DMA_BUSY && pci_claim_irq_released(d->claim,key) &&
        pmm_dma_retire(b->map.physical,b->map.bytes/PMM_FRAME_SIZE);
    if (ok) {
        *b=(struct allocation){0};
        buffer->generation=0;
        d->state=prior;
    } else quarantine(d);
    restore_irqs(flags);
    return ok;
}

bool dma_domain_close(struct dma_domain *key) {
    enum dma_state prior;
    struct domain *d=enter(key,&prior);
    if (!d) return false;
    if (!watch_released(d) || prior!=DMA_DRAINED || !pci_claim_irq_released(d->claim,key)) return leave(d,prior,false);
    for (unsigned i=0; i<BUFFER_COUNT; ++i)
        if (d->buffers[i].key) return leave(d,prior,false);
    if (!d->io.detach(d->io.ctx) || !guard(d)) return quarantine(d);
    uint64_t flags=save_irqs();
    bool ok=d->state==DMA_BUSY && bound(d) && pci_claim_detach(d->claim,key);
    if (ok) {
        key->generation=0;
        d->watch=0;
        d->closing_watch=false;
        d->cutoff=0;
        d->supervisor=(struct dma_cutoff_ops){0};
        d->device=0;
        d->key=0;
        d->io.ctx=0;
        d->state=DMA_CLOSED;
    } else quarantine(d);
    restore_irqs(flags);
    return ok;
}

bool dma_alloc_buffer(struct dma_domain *key, struct dma_buffer *buffer,uint64_t iova,
                      uint64_t bytes,enum dma_direction direction) {
    return allocate(key,buffer,iova,bytes,direction,false);
}

bool dma_unmap_buffer(struct dma_domain *key,struct dma_buffer *buffer) {
    return unmap(key,buffer,false);
}

bool dma_pool_open(struct dma_domain *key,struct dma_pool *pool,uint64_t iova,uint64_t bytes,
                   enum dma_direction direction) {
    return pool && allocate(key,&pool->backing,iova,bytes,direction,true);
}

bool dma_pool_matches(struct dma_domain *key,const struct dma_pool *pool,const struct pci_device *device,
                      enum dma_direction direction,enum dma_state expected) {
    if (!pool || !device || (expected!=DMA_SETUP && expected!=DMA_RUNNING)) return false;
    enum dma_state prior;
    struct domain *d=enter(key,&prior);
    if (!d) return false;
    struct allocation *b=find_buffer(d,&pool->backing);
    bool found=false;
    for (unsigned i=0;i<pci_device_count();i++)
        if (device==pci_device_at(i)) found=true;
    if (b && !pinned(b)) return quarantine(d);
    return leave(d,prior,prior==expected && b && b->shared && b->map.direction==direction &&
                 found && device->device<32 && device->function<8 &&
                 d->requester==((device->bus<<8)|(device->device<<3)|device->function));
}

bool dma_pool_take(struct dma_domain *key,struct dma_pool *pool,uint64_t pages,struct dma_span *span) {
    if (!span) return false;
    *span=(struct dma_span){0};
    if (!pool || !pages) return false;
    enum dma_state prior;
    struct domain *d=enter(key,&prior);
    if (!d) return false;
    struct allocation *b=find_buffer(d,&pool->backing);
    if (!b || !b->shared || (prior!=DMA_SETUP && prior!=DMA_RUNNING) ||
        pages>(b->map.bytes-b->assigned)/PMM_FRAME_SIZE) return leave(d,prior,false);
    if (!pinned(b)) return quarantine(d);
    struct dma_span s={b->map.iova+b->assigned,pages*PMM_FRAME_SIZE,
                       pmm_phys_to_virt(b->map.physical+b->assigned)};
    if (!s.cpu) return quarantine(d);
    b->assigned+=s.bytes;
    if (!leave(d,prior,true)) return false;
    *span=s;
    return true;
}

void *dma_pool_address(struct dma_domain *key,const struct dma_pool *pool,uint64_t iova,uint64_t bytes) {
    if (!pool || !bytes) return 0;
    enum dma_state prior;
    struct domain *d=enter(key,&prior);
    if (!d) return 0;
    struct allocation *b=find_buffer(d,&pool->backing);
    void *cpu=0;
    if (b && b->shared && (prior==DMA_SETUP || prior==DMA_RUNNING || prior==DMA_SEALED) &&
        iova>=b->map.iova && bytes<=b->assigned && iova-b->map.iova<=b->assigned-bytes) {
        if (!pinned(b)) { quarantine(d); return 0; }
        cpu=pmm_phys_to_virt(b->map.physical+(iova-b->map.iova));
    }
    return leave(d,prior,true) ? cpu : 0;
}

bool dma_pool_close(struct dma_domain *key,struct dma_pool *pool) {
    return pool && unmap(key,&pool->backing,true);
}
