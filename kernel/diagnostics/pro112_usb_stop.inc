/* Terminal xHCI stop for the private Pro11,2 RAM profile. No restart,
 * event consumption, IMAN enable, reset, PCI store or memory release. */
#include "pro112_usb_stop.h"
#include <srvros/workspace.h>
#include <srvros/workspace_log.h>
#include <srvros/block.h>

static struct {
    bool requested, prepared, attempted;
    uint64_t events, bells;
    struct block_device *disk;
    struct pro112_stop_result result;
} terminal;

static bool stop_fail(unsigned reason) {
    if (!terminal.result.fault) terminal.result.fault=reason;
    return false;
}

static bool stop_empty(void) {
    struct event_totals n;
    struct xhci_device *d=logger_window.logger;
    if (!d || d!=device_by_slot(PRO112_LOGGER) || !d->storage.block || d->storage.failed || d->bulk_failed ||
        d->storage.busy || d->storage.retiring || d->storage.retired || d->storage.initializing ||
        usb_owner.offset<32 || (usb_owner.offset&3) || usb_owner.offset>XHCI_MMIO_MAP_SIZE-8 ||
        !logger_window.hotplug_checked || logger_window.fault || logger_window.samples!=6 ||
        usb_owner.fault || usb_owner.next!=9 || usb_trace.next!=2 || usb_trace.failure ||
        xhci_poll_worker_started || hotplug_enabled || hotplug_enumerating || network_count ||
        xhci.poll_users || xhci.diagnostic_users || xhci.storage_sync_owner ||
        xhci.reclaiming || xhci.reclaimed || !xhci.controller_owned ||
        !owner_device() || xhci.mmio_virt!=usb_owner.mapping || xhci.op_base!=usb_owner.op ||
        xhci.rt_base!=usb_owner.rt || !span_roots() || !event_snapshot(&n) ||
        n.hub || n.keyboard || n.pad || n.input ||
        n.incoming!=logger_window.initial_in+logger_window.incoming ||
        n.outgoing!=logger_window.initial_out+logger_window.outgoing ||
        logger_window.bells!=logger_window.incoming+logger_window.outgoing) return false;
    const volatile struct xhci_trb *head=xhci.event_ring+xhci.event_dequeue;
    return (head->control&1)!=xhci.event_cycle;
}

bool pro112_stop_prepare(void) {
    if (terminal.requested || terminal.attempted) return stop_fail(1);
    terminal.requested=true;
    if (!xhci.operational || xhci.stopping || xhci.stopped || logger_window.closed ||
        !workspace_active() || !workspace_log_active() || !pro112_stop_fence() ||
        !pro112_stop_pool() || !stop_empty()) return stop_fail(2);
    for (unsigned i=2;i<9;i++) {
        const struct owner_row *r=&usb_owner.rows[i];
        if (r->command!=1 || r->status!=24 || r->iman!=1) return stop_fail(3);
    }
    terminal.disk=logger_window.logger->storage.block;
    terminal.events=event_trace.totals.events;
    terminal.bells=logger_window.bells;
    terminal.prepared=true;
    return true;
}

/* All original DMA pages stay pinned. The event ring and its pointer
 * must remain stationary. Refuse a new notification rather than service
 * it while stopping. Preserve the unrelated port-change indication. */
static bool stop_pair(bool run,uint32_t status,uint32_t iman) {
    if (!logger_window.closed || !stop_empty() || !pro112_stop_guard() ||
        event_trace.totals.events!=terminal.result.events ||
        logger_window.bells!=terminal.result.bells) return false;
    for (unsigned i=0;i<2;i++) {
        struct owner_row r={0};
        if (!owner_read(&r,run) || (!run && !owner_runtime(&r)) ||
            r.legacy!=usb_owner.rows[8].legacy || r.command!=(uint32_t)run ||
            r.status!=status || r.iman!=iman) return false;
    }
    return true;
}

static bool stop_transition(void) {
    if (!terminal.prepared || terminal.result.fault || !xhci.operational ||
        xhci.stopping || xhci.stopped || logger_window.closed ||
        workspace_active() || workspace_log_active() || !terminal.disk ||
        block_parent(workspace_parked_device())!=terminal.disk ||
        !stop_empty() || logger_window.logger->storage.block!=terminal.disk ||
        !pro112_stop_pool() || !pro112_stop_peers()) return stop_fail(4);
    terminal.result.events=event_trace.totals.events;
    terminal.result.bells=logger_window.bells;
    logger_window.closed=true;
    if (terminal.result.events<=terminal.events || terminal.result.bells<=terminal.bells ||
        terminal.result.events-terminal.events!=terminal.result.bells-terminal.bells ||
        !stop_pair(true,24,1)) return stop_fail(5);

    /* Retire software admission before clearing Run. Unlike the general
     * shutdown path, never write ERDP, consume a late event or retry. */
    xhci.stopping=true;
    xhci.operational=false;
    xhci.stage="pro112-stop-retained";
    uint64_t start=timer_monotonic_us();
    terminal.result.writes++;
    op_write32(XHCI_OP_USBCMD,0);
    for (unsigned i=0;;i++) {
        uint32_t s=op_read32(XHCI_OP_USBSTS);
        if (i>=100000 || timer_monotonic_us()-start>20000 ||
            (s&~XHCI_USBSTS_HCH)!=24) return stop_fail(6);
        if (s&XHCI_USBSTS_HCH) break;
    }
    if (!stop_pair(false,25,1)) return stop_fail(7);
    /* W1C only EINT, flush and verify before acknowledging primary IP.
     * Neither a read-modify-write nor a second attempt is permitted. */
    terminal.result.writes++;
    op_write32(XHCI_OP_USBSTS,XHCI_USBSTS_EINT);
    if (!stop_pair(false,17,1)) return stop_fail(8);
    terminal.result.writes++;
    rt_write32(XHCI_INTR0+XHCI_INTR_IMAN,1);
    if (!stop_pair(false,17,0)) return stop_fail(9);
    terminal.result.samples=1;
    return true;
}

bool pro112_stop_once(bool saved,struct pro112_stop_result *out) {
    if (!out || terminal.attempted) return false;
    terminal.attempted=true;
    uint64_t f=event_irq_save();
    bool ok=saved ? stop_transition() : stop_fail(10);
    uint64_t start=timer_monotonic_us(),tick=timer_ticks();
    event_irq_restore(f);
    for (unsigned i=1;ok && i<6;i++) {
        if (!timer_delay_us(10000)) { ok=stop_fail(11); break; }
        f=event_irq_save();
        if (!stop_pair(false,17,0)) ok=stop_fail(12);
        else terminal.result.samples++;
        event_irq_restore(f);
    }
    f=event_irq_save();
    terminal.result.us=timer_monotonic_us()-start;
    uint64_t now=timer_ticks();
    terminal.result.ticks=now-tick;
    if (ok && (now<=tick || terminal.result.us<50000 || terminal.result.us>150000 ||
               terminal.result.ticks>terminal.result.us/10000+1 ||
               !pro112_stop_pool() || !pro112_stop_peers() || !stop_pair(false,17,0)))
        ok=stop_fail(13);
    if (ok) {
        xhci.stopped=true;
        xhci.stage="pro112-halted-retained";
    }
    *out=terminal.result;
    event_irq_restore(f);
    return ok;
}

#ifdef SRVROS_PRO112_USBDMA
#include "pro112_usb_dma.inc"
#endif
