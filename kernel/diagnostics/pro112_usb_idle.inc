/* Private unattended RAM trial. Preserve enumeration and the USB return
 * path. No controller stop, live remapper operation, or resource release.
 * All observations are local to the boot CPU and the driver-owned rings. */
static struct {
    struct xhci_device *logger;
    unsigned fault, samples;
    bool closed, hotplug_checked;
    uint64_t start, end, ticks, bells, incoming, outgoing, initial_in, initial_out;
    uint64_t next[2];
} logger_window;

#ifdef SRVROS_PRO112_USBOWNER
#include "pro112_usb_owner.inc"
#endif
static bool idle_refuse(unsigned cause) {
    if (!logger_window.fault) logger_window.fault=cause;
    return false;
}

/* Only the board-specific allocator can establish usb_trace.base. A VM
 * or a failed native preflight keeps ordinary recovery behaviour. */
#ifdef SRVROS_PRO112_LOGDISK
#ifdef SRVROS_PRO112_TIMER_LINK
static unsigned logger_port;
#else
enum { logger_port=PRO112_PORT };
#endif
static bool allow_boot_port(uint64_t index) {
    return !usb_trace.base || (logger_port && index==logger_port-1 && owner_device());
}

static bool direct_workspace(const struct xhci_device *d) {
    return d && d->slot_id==PRO112_LOGGER && logger_port && d->port_id==logger_port &&
        d->speed==(logger_port==PRO112_PORT ? 3 : 4) &&
        !d->parent_slot_id && !d->hub_port_id && !d->route_string &&
        d->vendor_id==0x13fe && d->product_id==0x6700;
}
#endif

static bool idle_reserve(void) {
    if (logger_window.logger) {
        idle_refuse(9);
        return true;
    }
    if (!usb_trace.base) return false;
    struct xhci_device *d=device_by_slot(PRO112_LOGGER);
#ifdef SRVROS_PRO112_LOGDISK
    if (!direct_workspace(d) || xhci.hubs_seen || xhci.hid_keyboards || xhci.hid_mice)
        return idle_refuse(1);
#endif
    if (!d || d->vendor_id!=0x13fe || d->product_id!=0x6700 || !d->storage.block ||
        network_count || xhci_poll_worker_started || hotplug_enabled ||
        usb_trace.failure || event_trace.fault || usb_trace.count!=SPAN_RINGS)
        return idle_refuse(1);
    for (unsigned i=0;i<2;i++) logger_window.next[i]=d->bulk_ep[i].enqueue;
    logger_window.logger=d;
    logger_window.initial_in=usb_trace.logger_in;
    logger_window.initial_out=usb_trace.logger_out;
    return true;
}

/* The desktop starts hotplug after mounting the workspace. Hotplug
 * would create a new input service even if enumeration skipped it. */
static bool idle_block_hotplug(void) {
#ifdef SRVROS_PRO112_LOGDISK
    if (usb_trace.base && !logger_window.logger) {
        idle_refuse(10);
        return true;
    }
#endif
    if (!logger_window.logger) return false;
    if (logger_window.hotplug_checked || usb_trace.next!=1 ||
        xhci_poll_worker_started || hotplug_enabled || xhci.poll_users ||
        logger_window.logger!=device_by_slot(PRO112_LOGGER) || logger_window.fault) {
        idle_refuse(10);
        return true;
    }
    logger_window.hotplug_checked=true;
    console_printf("pro112-logger: slot=" PRO112_STRING(PRO112_LOGGER) " hotplug=0 worker=0\n");
    return true;
}

/* Last common point before an xHCI doorbell store. Reject unrelated
 * commands, control traffic, other slots and duplicate notifications.
 * A refusal never grants a retry or removes the restriction. */
static bool idle_doorbell(uint64_t index,uint32_t value) {
    struct xhci_device *d=logger_window.logger;
    if (!d) return true;
    if (logger_window.closed || index!=PRO112_LOGGER || d!=device_by_slot(PRO112_LOGGER) ||
        !d->bulk_pending || d->bulk_dci!=value || !xhci.sync_users ||
        xhci.storage_sync_owner!=d || xhci.command_pending || xhci.stopping)
        return idle_refuse(2);
    for (unsigned i=0;i<usb_trace.count;i++) {
        const struct span_ring *r=&usb_trace.rings[i];
        if (r->slot!=index || r->dci!=value || (r->kind!=EP_IN && r->kind!=EP_OUT)) continue;
        bool in=r->kind==EP_IN;
        uint64_t pos=logger_window.next[in], next=(pos+1)%(XHCI_TRB_COUNT-1);
        const struct xhci_bulk_endpoint *ep=&d->bulk_ep[in];
        if (pos>=XHCI_TRB_COUNT-1 || ep->enqueue!=next || ep->dci!=value ||
            d->bulk_trb!=r->address+pos*sizeof(struct xhci_trb) ||
            r->buffer!=d->bulk_buffer_phys || r->address!=ep->ring_phys ||
            !span_page(r->address,ep->ring) || !span_payload(r,ep->ring+pos) ||
            ep->ring[pos].status!=d->bulk_length) return idle_refuse(3);
        /* Keep the logger usable after an observer fault. Its owner,
         * ring, length and single-use position are checked separately. */
        const struct event_td *td=&event_trace.live[i];
        if (td->terminal!=d->bulk_trb || td->length!=d->bulk_length ||
            usb_trace.logger_in!=logger_window.initial_in+logger_window.incoming+in ||
            usb_trace.logger_out!=logger_window.initial_out+logger_window.outgoing+!in)
            idle_refuse(4);
        logger_window.next[in]=next;
        if (in) logger_window.incoming++;
        else logger_window.outgoing++;
        logger_window.bells++;
        return true;
    }
    return idle_refuse(5);
}

/* A matching cycle would mean an unread event. Do not consume it or
 * write ERDP here. No inference about internal queues or posted writes. */
static bool idle_sample(void) {
    struct event_totals n;
    if (!logger_window.logger || logger_window.fault || !logger_window.closed ||
        !logger_window.hotplug_checked || hotplug_enabled || hotplug_enumerating ||
        xhci_poll_worker_started || xhci.poll_users || xhci.diagnostic_users ||
        xhci.storage_sync_owner || !xhci.operational || xhci.stopping || !span_roots() ||
        !event_snapshot(&n) || n.hub || n.keyboard || n.pad || n.input ||
        n.incoming!=logger_window.initial_in+logger_window.incoming ||
        n.outgoing!=logger_window.initial_out+logger_window.outgoing ||
        logger_window.bells!=logger_window.incoming+logger_window.outgoing)
        return idle_refuse(6);
    const volatile struct xhci_trb *head=xhci.event_ring+xhci.event_dequeue;
    if ((head->control&1)==xhci.event_cycle) return idle_refuse(7);
#ifdef SRVROS_PRO112_USBOWNER
    (void)owner_check(3+logger_window.samples);
#endif
    logger_window.samples++;
    return true;
}

/* Called after the durable window snapshot, before exit logging. Pause
 * maskable delivery only around the short individual samples. Require a
 * ticking timer as well as a bounded reference clock. */
static bool idle_interval(void) {
    uint64_t flags=event_irq_save();
    logger_window.closed=true;
    uint64_t tick=timer_ticks(), events=event_trace.totals.events;
    logger_window.start=timer_monotonic_us();
    bool ok=usb_trace.next==1 && !logger_window.samples && logger_window.start &&
        logger_window.incoming && logger_window.outgoing && idle_sample();
    event_irq_restore(flags);
    if (ok) ok=pro112_usb_revocation_model();
    for (unsigned i=0;ok && i<5;i++) {
        if (!timer_delay_us(10000)) { ok=false; break; }
        flags=event_irq_save();
        ok=idle_sample() && event_trace.totals.events==events;
        event_irq_restore(flags);
    }
    flags=event_irq_save();
    logger_window.end=timer_monotonic_us();
    uint64_t now=timer_ticks();
    uint64_t elapsed=logger_window.end-logger_window.start;
    ok=ok && now>tick && logger_window.end>logger_window.start &&
        elapsed>=50000 && elapsed<=150000 && logger_window.samples==6;
    logger_window.ticks=now-tick;
    /* Resume only logger admission for the exit record and unmount.
     * Even a failed check leaves every pinned page in place. */
    logger_window.closed=false;
    if (!ok) idle_refuse(8);
    event_irq_restore(flags);
    return ok;
}

static void idle_report(unsigned phase,bool ok) {
    if (!ok) {
        console_printf("pro112-usbidle: refused phase=%u fault=%u samples=%u bells=%u\n",
            (uint64_t)phase,(uint64_t)logger_window.fault,(uint64_t)logger_window.samples,logger_window.bells);
    } else if (!phase) {
        console_printf("pro112-usbidle: phase=0 worker=0 logger=" PRO112_STRING(PRO112_LOGGER) " pending=0 bells=0\n");
    } else {
        console_printf("pro112-usbidle: phase=1 worker=0 logger=" PRO112_STRING(PRO112_LOGGER) " pending=0 bells=%u in=%u out=%u samples=6 begin=%u end=%u ticks=%u revoked_model=1 published=0 released=0\n",
            logger_window.bells,logger_window.incoming,logger_window.outgoing,
            logger_window.start,logger_window.end,logger_window.ticks);
    }
}
