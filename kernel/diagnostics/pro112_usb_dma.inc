#include "pro112_usb_dma.h"
/* The internal hub's first two ports can answer the descriptor
 * request on some boots only. Keep their addressed EP0s in the trace,
 * but do not configure input that the private logger cannot service. */
static bool dma_defer_hid(struct xhci_device *d) {
    if (!usb_trace.base || hotplug_enumerating || usb_trace.next ||
        !d->present || !d->addressed || d->removed || d->configured ||
        d->interrupt_ready || d->interrupt_ring || d->interrupt_buffer ||
        d->port_id!=8 || d->parent_slot_id!=3 || d->route_string!=d->hub_port_id ||
        !((d->slot_id==4 && d->hub_port_id==1) || (d->slot_id==5 && d->hub_port_id==2)) ||
        device_by_slot(d->slot_id)!=d || (!d->hid_keyboard && !d->hid_mouse)) return false;
    const struct xhci_device *hub=device_by_slot(3);
    if (!hub || hub->removed || !hub->configured || hub->parent_slot_id || hub->route_string ||
        hub->port_id!=8 || hub->hub_ports!=3 || hub->vendor_id!=0x0a5c || hub->product_id!=0x4500)
        return false;
    d->stage="pro112-hid-ep0-only";
    console_printf("pro112-usbhid: slot=%u hub_port=%u keyboard=%u mouse=%u ep0_only=1\n",
        (uint64_t)d->slot_id,(uint64_t)d->hub_port_id,(uint64_t)d->hid_keyboard,(uint64_t)d->hid_mouse);
    return true;
}

/* A successful controller stop is required before touching Command.
 * Compare only the 63 driver-issued pages. Never follow a DMA pointer
 * from a register, copy bytes to the log, publish a map or free a page. */
static struct {
    bool attempted, armed, taken;
    volatile unsigned char copy[SPAN_PAGES][4096];
} dma_watch;

static bool dma_compare(bool capture) {
    if (!pro112_stop_pool()) return false;
    for (unsigned i=0;i<SPAN_PAGES;i++) {
        uint64_t address=usb_trace.base+4096ull*i;
        const void *cpu=controller_cpu(address);
        if (!usb_trace.used[i] || !span_page(address,cpu)) return false;
        const volatile unsigned char *page=cpu;
        for (unsigned j=0;j<4096;j++) {
            unsigned char value=page[j];
            if (capture) dma_watch.copy[i][j]=value;
            else if (dma_watch.copy[i][j]!=value) return false;
        }
    }
    return true;
}

static bool dma_held(void) {
    return terminal.attempted && terminal.prepared && !terminal.result.fault &&
        terminal.result.samples==6 && terminal.result.writes==3 &&
        xhci.stopped && xhci.stopping && !xhci.operational &&
        !workspace_active() && !workspace_log_active() && terminal.disk &&
        block_parent(workspace_parked_device())==terminal.disk &&
        logger_window.logger && logger_window.logger->storage.block==terminal.disk &&
        pro112_stop_fence() && stop_pair(false,17,0) && pro112_stop_peers();
}

bool pro112_dma_take(const struct pci_device *d) {
    bool armed=dma_watch.armed;
    dma_watch.armed=false;
    if (!armed || dma_watch.taken || !d || d!=xhci.pci || !dma_held()) return false;
    dma_watch.taken=true;
    return true;
}

bool pro112_dma_once(struct pro112_dma_result *out) {
    if (!out || dma_watch.attempted) return false;
    dma_watch.attempted=true;
    *out=(struct pro112_dma_result){0};
    uint64_t flags=event_irq_save();
    if (!dma_held() || !dma_compare(true) || !dma_compare(false)) out->fault=1;
    else {
        dma_watch.armed=true;
        bool ok=pro112_dma_disable(xhci.pci,&out->writes);
        dma_watch.armed=false;
        if (!ok || !dma_watch.taken || out->writes!=1) out->fault=2;
    }
    uint64_t start=timer_monotonic_us(),tick=timer_ticks();
    for (unsigned i=0;!out->fault && i<6;i++) {
        if (i) {
            event_irq_restore(flags);
            bool delayed=timer_delay_us(10000);
            flags=event_irq_save();
            if (!delayed) { out->fault=3; break; }
        }
        if (!pro112_dma_intact(xhci.pci) || !dma_held()) out->fault=4;
        else if (!dma_compare(false)) out->fault=5;
        else out->samples++;
    }
    out->us=timer_monotonic_us()-start;
    out->ticks=timer_ticks()-tick;
    if (!out->fault && (!start || out->us<50000 || out->us>150000 ||
        !out->ticks || out->ticks>out->us/10000+1 || !dma_held() ||
        !pro112_dma_intact(xhci.pci) || !dma_compare(false))) out->fault=6;
    /* Discard the temporary CPU snapshot, never the pinned device pages. */
    for (unsigned i=0;i<SPAN_PAGES;i++)
        for (unsigned j=0;j<4096;j++) dma_watch.copy[i][j]=0;
    event_irq_restore(flags);
    return !out->fault;
}
