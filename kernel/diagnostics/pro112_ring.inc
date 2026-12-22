/* One CPU. Called only from the private live plane wait, never from
 * handback. No MMIO on the observation path. Ownership follows poll_event:
 * stop at the first unpublished TRB, including across the single segment wrap. */
static struct {
    uint64_t probes,blocked,empty,other,head,behind,full,served,us_max;
    uint64_t transfers,ep0,hub,quiet,pairs;
} ptr112_counts[2];

static bool ptr112_match(const struct xhci_trb *e) {
    unsigned slot=e->control>>24;
    if (((e->control>>10)&63)!=XHCI_TRB_TYPE_TRANSFER_EVENT ||
        (e->control&4) || ((e->control>>16)&31)!=3) return false;
    const struct xhci_device *d=device_by_slot(slot);
    if (!d || d->vendor_id!=0x05ac || d->product_id!=0x0262 ||
        d->port_id!=12 || d->parent_slot_id || d->removed || d->retiring ||
        !d->configured || d->control_failed || d->control_pending) return false;
    const struct xhci_trackpad_endpoint *t=&d->trackpad;
    uint64_t addr=e->parameter_low|((uint64_t)e->parameter_high<<32);
    return t->ready && t->pending && t->dci==3 && t->report_type==2 &&
        addr && t->trb==addr;
}

#include "pointer_hub.inc"

void ptr112_peek(unsigned mode) {
    if (mode>1) return;
    uint64_t irq=event_irq_save();
    __typeof__(*ptr112_counts) *c=ptr112_counts+mode;
    c->probes++;
    if (!xhci.operational || !xhci.event_ring || xhci.stopping || xhci.poll_users ||
        xhci.sync_users || xhci.diagnostic_users || xhci.storage_sync_owner ||
        xhci.command_pending || xhci_input_probe_active || ptr112_servicing ||
        xhci.event_dequeue>=XHCI_EVENT_TRB_COUNT) {
        c->blocked++;
        goto done;
    }
    unsigned index=xhci.event_dequeue;
    bool cycle=xhci.event_cycle;
    struct xhci_device *hub=NULL;
    bool quiet=false;
    for (unsigned depth=0;depth<8;depth++) {
        const volatile struct xhci_trb *src=&xhci.event_ring[index];
        uint32_t control=src->control;
        if (((control&1)!=0)!=cycle) {
            if (!depth) c->empty++;
            goto done;
        }
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        struct xhci_trb e={src->parameter_low,src->parameter_high,src->status,control};
        if (ptr112_match(&e)) {
            if (!ptr112_seen[index]) {
                ptr112_seen[index]=timer_monotonic_us();
                ptr112_depth[index]=depth;
                if (depth) c->behind++; else c->head++;
            }
            unsigned cc=e.status>>24;
            if ((depth && (depth!=1 || !quiet)) || !mode || (cc!=1 && cc!=13) ||
                (e.status&0xffffff)>apple_trackpad_request_bytes(2) ||
                !xhci_pro112_trial_input_ready()) goto done;
            /* Same immutable head, same poll/ack/dispatch and rearm path as
             * the worker. Never bypass an earlier event or drain a batch. */
            uint64_t start=timer_monotonic_us();
            ptr112_servicing=true;
            xhci.poll_users++;
            if (depth) {
                struct xhci_trb first;
                if (!poll_event(&first)) goto release;
                dispatch_transfer_event(&first);
                if (hub->hub_status_pending || hub->control_pending || hub->control_failed ||
                    xhci.event_dequeue!=index || xhci.event_cycle!=cycle ||
                    !ptr112_match(&e)) goto release;
                c->pairs++;
            }
            if (poll_event(&e)) {
                dispatch_transfer_event(&e);
                c->served++;
            }
release:
            xhci.poll_users--;
            ptr112_servicing=false;
            uint64_t us=timer_monotonic_us()-start;
            if (us>c->us_max) c->us_max=us;
            goto done;
        }
        if (!depth) {
            c->other++;
            if (((control>>10)&63)==XHCI_TRB_TYPE_TRANSFER_EVENT) {
                c->transfers++;
                if (((control>>16)&31)==1) c->ep0++;
            }
            hub=pointer_hub(&e,8);
            if (hub) {
                c->hub++;
                quiet=pointer_quiet(hub);
                if (quiet) c->quiet++;
            }
        }
        if (++index==XHCI_EVENT_TRB_COUNT) {index=0;cycle=!cycle;}
    }
    c->full++;
done:
    event_irq_restore(irq);
}

void ptr112_ring_dump(void) {
    for (unsigned mode=0;mode<2;mode++) {
        const __typeof__(*ptr112_counts) *c=ptr112_counts+mode;
        console_printf("pro112-hubpair: v=1 mode=%u transfers=%u ep0=%u hub=%u quiet=%u pairs=%u\n",
            (uint64_t)mode,c->transfers,c->ep0,c->hub,c->quiet,c->pairs);
        console_printf("pro112-ring: v=1 mode=%u probes=%u blocked=%u empty=%u other=%u head=%u behind=%u full=%u served=%u max_us=%u\n",
            (uint64_t)mode,c->probes,c->blocked,c->empty,c->other,c->head,c->behind,c->full,c->served,c->us_max);
    }
}
