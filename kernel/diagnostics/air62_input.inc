/* Dedicated Air6,2 and Air7 desktops only. Never yield, dequeue past an unrelated
 * event, or submit control traffic from a presentation callback. */
#include "../src/drivers/air62_input.h"
#include "pointer_hub.inc"
static bool air62_running;
static struct air62_counts air62_stats;

void air62_input_begin(void) {
    uint64_t irq=event_irq_save();
    air62_stats=(struct air62_counts){0};
    air62_running=true;
    event_irq_restore(irq);
}
struct air62_counts air62_input_end(void) {
    uint64_t irq=event_irq_save();
    air62_running=false;
    struct air62_counts result=air62_stats;
    event_irq_restore(irq);
    return result;
}

static bool air62_connected(unsigned port) {
    if(port>xhci.port_count)return false;
    uint32_t state=op_read32(XHCI_OP_PORTS+(port-1)*16);
    return (state&(XHCI_PORTSC_CCS|XHCI_PORTSC_CSC))==XHCI_PORTSC_CCS;
}
static struct xhci_trackpad_endpoint *air62_pad(const struct xhci_trb *e) {
#ifdef SRVROS_AIR71_INPUT
    const uint16_t product=0x0290;
#else
    /* Air6,2 and Air7,2 share the same Type 3 top case. */
    const uint16_t product=0x0291;
#endif
    unsigned cc=e->status>>24;
    if(((e->control>>10)&63)!=XHCI_TRB_TYPE_TRANSFER_EVENT || (e->control&4) ||
       ((e->control>>16)&31)!=7 || (cc!=1 && cc!=13) ||
       (e->status&0xffffff)>apple_trackpad_request_bytes(3))return NULL;
    struct xhci_device *d=device_by_slot(e->control>>24);
    if(!d || !d->present || d->vendor_id!=0x05ac || d->product_id!=product ||
       d->device_bcd!=0x0171 || d->speed!=1 || d->port_id!=5 || d->parent_slot_id ||
       d->route_string || !d->addressed || !d->configured || d->removed || d->retiring ||
       d->slot_disabled || d->ep0_quarantined || d->control_failed || d->control_pending ||
       !d->hid_keyboard || !d->interrupt_ready || d->interrupt_failed || d->interrupt_dci!=5 ||
       !trackpad_pointer_enabled || !trackpad_gestures)return NULL;
    struct xhci_trackpad_endpoint *t=&d->trackpad;
    uint64_t addr=e->parameter_low|((uint64_t)e->parameter_high<<32);
    return t->candidate && t->ready && t->pending && t->report_type==3 && t->dci==7 &&
        t->packet==64 && t->interval==1 && t->buffer && t->ring && t->buffer_phys &&
        t->ring_phys && addr && t->trb==addr && air62_connected(5) ? t : NULL;
}
static bool air62_head(unsigned index,bool cycle,struct xhci_trb *event) {
    const volatile struct xhci_trb *src=xhci.event_ring+index;
    uint32_t control=src->control;
    if(!!(control&1)!=cycle)return false;
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    *event=(struct xhci_trb){src->parameter_low,src->parameter_high,src->status,control};
    return true;
}

void air62_input_poll(enum air62_site site) {
    uint64_t irq=event_irq_save();
    if(!air62_running)goto done;
    if(site==AIR62_WAIT)air62_stats.waits++;
    else if(site==AIR62_SCAN)air62_stats.scans++;
    else air62_stats.uploads++;
    if(!xhci.operational || !xhci.event_ring || xhci.stopping || xhci.poll_users ||
       xhci.sync_users || xhci.diagnostic_users || xhci.storage_sync_owner ||
       xhci.command_pending || xhci.command_failed || xhci_input_probe_active ||
       xhci.event_dequeue>=XHCI_EVENT_TRB_COUNT) {
        air62_stats.blocked++;
        goto done;
    }
    unsigned index=xhci.event_dequeue;
    bool cycle=xhci.event_cycle;
    struct xhci_trb event;
    if(!air62_head(index,cycle,&event))goto done;
    /* Only an already completed, unchanged hub status can precede the
     * matching trackpad transfer. Validate both before acknowledging either. */
    struct xhci_device *hub=pointer_hub(&event,3);
    if(hub) {
        if(hub->slot_disabled || !pointer_quiet(hub) || !air62_connected(3))goto done;
        if(++index==XHCI_EVENT_TRB_COUNT){index=0;cycle=!cycle;}
        if(!air62_head(index,cycle,&event))goto done;
    }
    struct xhci_trackpad_endpoint *t=air62_pad(&event);
    if(!t)goto done;
    uint64_t start=timer_monotonic_us();
    xhci.poll_users++;
    if(hub) {
        struct xhci_trb first;
        if(!poll_event(&first))goto release;
        dispatch_transfer_event(&first);
        if(hub->hub_status_pending || hub->control_pending || hub->control_failed ||
           hub->removed || xhci.event_dequeue!=index || xhci.event_cycle!=cycle ||
           air62_pad(&event)!=t)goto release;
    }
    if(poll_event(&event)) {
        dispatch_transfer_event(&event);
        air62_stats.served++;
        if(site==AIR62_WAIT)air62_stats.during_wait++;
        if(hub)air62_stats.pairs++;
        if(t->pending && t->ready)air62_stats.rearmed++;
    }
release:
    xhci.poll_users--;
    uint64_t us=timer_monotonic_us()-start;
    if(us>air62_stats.longest)air62_stats.longest=us;
done:
    event_irq_restore(irq);
}
