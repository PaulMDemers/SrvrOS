/* Observe the copy already consumed by poll_event. No device address is
 * dereferenced. Match only this boot's submissions, starting with ring
 * creation. Keep the first error, never acknowledge or retry from here. */
struct event_totals {
    uint64_t events, commands, control, data, early_short, bulk, input, ports;
    uint64_t incoming, outgoing, hub, keyboard, pad;
};
struct event_td {
    uint64_t data, terminal;
    unsigned length;
    bool setup, short_seen;
};
static struct {
    struct event_totals totals;
    struct event_td live[SPAN_RINGS];
    uint64_t command;
    unsigned slot, enabled, fault, failed_slot, failed_dci, failed_cc;
} event_trace;

static void event_refuse(unsigned fault,unsigned slot,unsigned dci,unsigned cc) {
    if (event_trace.fault) return;
    event_trace.fault=fault;
    event_trace.failed_slot=slot;
    event_trace.failed_dci=dci;
    event_trace.failed_cc=cc;
}

static void event_command(const struct xhci_trb *trb,unsigned type,unsigned index) {
    unsigned slot=trb->control>>24;
    if (event_trace.fault) return;
    if (event_trace.command || index!=event_trace.totals.commands) {
        event_refuse(1,slot,0,0);
        return;
    }
    if (type==XHCI_TRB_TYPE_ENABLE_SLOT) slot=++event_trace.enabled;
    else if (type==XHCI_TRB_TYPE_NOOP ? slot!=0 : (!slot || slot>event_trace.enabled)) {
        event_refuse(2,slot,0,0);
        return;
    }
    event_trace.slot=slot;
    event_trace.command=xhci.command_ring_phys+index*sizeof(*trb);
}

/* This profile serializes EP0 per slot and shares one bulk buffer
 * between directions. Never let an outstanding pointer be overwritten. */
static bool event_submit(unsigned i,unsigned index,const struct xhci_trb *t) {
    const struct span_ring *r=&usb_trace.rings[i];
    struct event_td *td=&event_trace.live[i];
    unsigned type=(t->control>>10)&63;
    uint64_t pointer=r->address+index*sizeof(*t);
    if (td->terminal) return false;
    if (r->kind==EP_CONTROL) {
        if (type==XHCI_TRB_TYPE_SETUP_STAGE) {
            if (td->setup || (t->control&XHCI_TRB_IOC)) return false;
            td->setup=true;
            td->length=t->parameter_high>>16;
            return true;
        }
        if (!td->setup) return false;
        if (type==XHCI_TRB_TYPE_DATA_STAGE) {
            if (td->data || td->length!=t->status || (t->control&XHCI_TRB_IOC)) return false;
            td->data=pointer;
            return true;
        }
        if (type!=XHCI_TRB_TYPE_STATUS_STAGE || !!td->length!=!!td->data) return false;
    } else {
        for (unsigned j=0;j<usb_trace.count;j++)
            if (usb_trace.rings[j].buffer==r->buffer && event_trace.live[j].terminal) return false;
        td->length=t->status;
    }
    if (!(t->control&XHCI_TRB_IOC)) return false;
    td->terminal=pointer;
    return true;
}

static bool event_transfer(unsigned i,uint64_t pointer,unsigned cc,unsigned residual) {
    const struct span_ring *r=&usb_trace.rings[i];
    struct event_td *td=&event_trace.live[i];
    struct event_totals *n=&event_trace.totals;
    if (!td->terminal || !pointer || residual>td->length) return false;
    if (pointer==td->data) {
        /* EP0 short data is followed by a separate status event. */
        if (cc!=13 || td->short_seen || !residual) return false;
        td->short_seen=true;
        n->early_short++;
        return true;
    }
    if (pointer!=td->terminal || (cc!=1 && cc!=13) ||
        (cc==1 && residual) || (cc==13 && !residual)) return false;
    if (r->kind==EP_CONTROL) {
        if (cc!=1) return false;
        n->control++;
        if (td->data) n->data++;
    } else if (r->kind==EP_INPUT) {
        n->input++;
    } else {
        if (r->slot==PRO112_LOGGER) {
            if (cc!=1) return false;
            if (r->kind==EP_IN) n->incoming++;
            else n->outgoing++;
        } else if (r->kind==EP_OUT && cc!=1) return false;
        n->bulk++;
    }
    *td=(struct event_td){0};
    return true;
}

static bool event_position(void) {
    uint64_t count=event_trace.totals.events;
    return xhci.event_dequeue==count%XHCI_EVENT_TRB_COUNT &&
        xhci.event_cycle==!(count/XHCI_EVENT_TRB_COUNT%2);
}

static void event_observe(const struct xhci_trb *t) {
    if (!usb_trace.base || usb_trace.failure || event_trace.fault) return;
    unsigned type=(t->control>>10)&63,slot=t->control>>24,dci=(t->control>>16)&31;
    unsigned cc=t->status>>24,residual=t->status&0xffffff;
    uint64_t pointer=span_parameter(t);
    if (!event_position() || (t->control&1)!=xhci.event_cycle) {
        event_refuse(4,slot,dci,cc);
        return;
    }
    if (type==XHCI_TRB_TYPE_COMMAND_COMPLETION) {
        if (cc!=1 || residual || !pointer || pointer!=event_trace.command || slot!=event_trace.slot) {
            event_refuse(5,slot,dci,cc);
            return;
        }
        event_trace.command=0;
        event_trace.totals.commands++;
    } else if (type==XHCI_TRB_TYPE_TRANSFER_EVENT) {
        unsigned i=0;
        while (i<usb_trace.count &&
               (slot!=usb_trace.rings[i].slot || dci!=usb_trace.rings[i].dci)) i++;
        if ((t->control&4) || i==usb_trace.count || !event_transfer(i,pointer,cc,residual)) {
            event_refuse(6,slot,dci,cc);
            return;
        }
    } else if (type==34 && cc==1 && !residual && pointer>>24 &&
               (pointer>>24)<=xhci.port_count && !(pointer&0xffffff)) {
        event_trace.totals.ports++;
    } else {
        event_refuse(7,slot,dci,cc);
        return;
    }
    event_trace.totals.events++;
}

static struct xhci_device *device_by_slot(uint8_t slot_id);

/* Called under the same interrupt exclusion as the submission check.
 * Account for the hub status poll and input requests still awaiting a
 * matching event. These buffers must remain pinned, even on failure. */
static bool event_snapshot(struct event_totals *n) {
    *n=event_trace.totals;
    if (event_trace.fault || !event_position() || event_trace.command ||
        event_trace.enabled!=SPAN_SLOTS || n->commands!=usb_trace.commands ||
        xhci.command_pending || xhci.command_failed || xhci.sync_users ||
        n->incoming!=usb_trace.logger_in || n->outgoing!=usb_trace.logger_out) return false;
    for (unsigned i=0;i<usb_trace.count;i++) {
        const struct span_ring *r=&usb_trace.rings[i];
        const struct event_td *td=&event_trace.live[i];
        const struct xhci_device *d=device_by_slot(r->slot);
        if (!d || d->removed || d->bulk_pending) return false;
        bool pending=td->terminal!=0;
        if (r->kind==EP_CONTROL) {
            if (d->control_pending!=pending || d->hub_status_pending!=pending ||
                td->setup!=pending) return false;
            if (!pending) continue;
            if (r->slot!=3 || !td->data || td->length!=4 || td->short_seen ||
                d->control_td_count!=3 || d->control_td[1]!=td->data ||
                d->control_td[2]!=td->terminal) return false;
            n->hub=1;
        } else if (r->kind==EP_INPUT) {
            if (r->slot!=7) return false;
            if (r->dci==7 && d->interrupt_dci==7) {
                if (d->interrupt_pending!=pending || (pending && d->interrupt_trb!=td->terminal)) return false;
                n->keyboard=pending;
            } else if (r->dci==3 && d->trackpad.dci==3) {
                if (d->trackpad.pending!=pending || (pending && d->trackpad.trb!=td->terminal)) return false;
                n->pad=pending;
            } else return false;
        } else if (pending) return false;
    }
    return n->events==n->ports+n->commands+n->control+n->early_short+n->bulk+n->input &&
        usb_trace.transfers==2*n->control+n->data+n->bulk+n->input+3*n->hub+n->keyboard+n->pad;
}

static void event_report(unsigned phase,const struct event_totals *n,bool ok) {
    if (!ok) {
        console_printf("pro112-usbevents: refused phase=%u fault=%u slot=%u dci=%u cc=%u events=%u\n",
            (uint64_t)phase,(uint64_t)event_trace.fault,(uint64_t)event_trace.failed_slot,
            (uint64_t)event_trace.failed_dci,(uint64_t)event_trace.failed_cc,n->events);
        return;
    }
    console_printf("pro112-usbevents: phase=%u events=%u commands=%u ports=%u control=%u data=%u short=%u bulk=%u input=%u in=%u out=%u hub=%u keyboard=%u pad=%u\n",
        (uint64_t)phase,n->events,n->commands,n->ports,n->control,n->data,n->early_short,
        n->bulk,n->input,n->incoming,n->outgoing,n->hub,n->keyboard,n->pad);
}
