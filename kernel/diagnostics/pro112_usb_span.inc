/* Observe only the CPU's outgoing structures in this private xHCI build.
 * Never dereference a controller-supplied pointer, read a payload or issue
 * a transaction. A fault invalidates the receipt without interrupting
 * recovery logging. The ordinary driver still owns all submissions. */
#ifdef SRVROS_PRO112_LOGDISK
enum { SPAN_SLOTS=1, SPAN_PAGES=PRO112_PAGES, SPAN_RINGS=3 };
#else
enum { SPAN_SLOTS=8, SPAN_PAGES=PRO112_PAGES, SPAN_RINGS=14 };
#endif
enum span_kind { EP_CONTROL, EP_INPUT, EP_OUT, EP_IN };
struct span_ring {
    uint64_t address, buffer;
    unsigned slot, dci, position;
    enum span_kind kind;
};
static struct {
    uint64_t base, outputs[SPAN_SLOTS+1], inputs[SPAN_SLOTS+1];
    struct span_ring rings[SPAN_RINGS];
    uint64_t commands, transfers, logger_in, logger_out, wraps;
    unsigned slots, count, next, failure;
    bool used[SPAN_PAGES];
} usb_trace;

static uint64_t span_parameter(const struct xhci_trb *t) {
    return t->parameter_low | (uint64_t)t->parameter_high << 32;
}

#ifdef SRVROS_PRO112_USBEVENTS
#include "pro112_usb_events.inc"
#endif

/* Authorize inspection only of already issued whole pages with the
 * original direct-map pointer. Unused capacity is outside the model. */
static bool span_page(uint64_t address, const void *cpu) {
    uint64_t pages;
    uint64_t base=pro112_usb_issued(&pages);
    return base && base==usb_trace.base && address>=base && !(address & 4095) &&
        pages<=SPAN_PAGES && (address-base)/4096<pages && cpu &&
        cpu==controller_cpu(address);
}

static bool span_claim(uint64_t address, const void *cpu) {
    if (!span_page(address,cpu)) return false;
    unsigned i=(address-usb_trace.base)/4096;
    if (usb_trace.used[i]) return false;
    usb_trace.used[i]=true;
    return true;
}

static bool span_link(const struct xhci_trb *ring, uint64_t address) {
    if (!span_page(address,ring)) return false;
    const struct xhci_trb *link=&ring[XHCI_TRB_COUNT-1];
    return span_parameter(link)==address && !link->status &&
        (link->control & ~1u)==((XHCI_TRB_TYPE_LINK<<10)|2u);
}

static bool span_roots(void) {
    uint64_t b=usb_trace.base;
    if (xhci.dcbaa_phys!=b || !span_page(b,xhci.dcbaa) ||
        xhci.scratchpad_array_phys!=b+4096 || xhci.dcbaa[0]!=b+4096 ||
        xhci.scratchpads_allocated!=16 || xhci.scratchpad_array_pages!=1 ||
        xhci.command_ring_phys!=b+18*4096 || !span_link(xhci.command_ring,xhci.command_ring_phys) ||
        xhci.event_ring_phys!=b+19*4096 || !span_page(xhci.event_ring_phys,xhci.event_ring) ||
        xhci.erst_phys!=b+20*4096 || !span_page(xhci.erst_phys,xhci.erst) ||
        xhci.erst->ring_segment_base!=xhci.event_ring_phys ||
        xhci.erst->ring_segment_size!=XHCI_EVENT_TRB_COUNT || xhci.erst->reserved) return false;
    const uint64_t *array=controller_cpu(b+4096);
    if (!array) return false;
    for (unsigned i=0;i<16;i++)
        if (array[i]!=b+(2+i)*4096) return false;
    for (unsigned i=1;i<=255;i++)
        if (xhci.dcbaa[i]!=(i<=SPAN_SLOTS ? usb_trace.outputs[i] : 0)) return false;
    return true;
}

static void span_program(void) {
    uint64_t pages, base=pro112_usb_issued(&pages);
    if (!base) return; /* Non-native guest or ordinary recovery path. */
    if (usb_trace.base) { usb_trace.failure=1; return; }
    usb_trace.base=base;
    if (pages!=21 || !span_roots()) { usb_trace.failure=1; return; }
    for (unsigned i=0;i<21;i++) usb_trace.used[i]=true;
}

static bool span_endpoint(const struct xhci_device *d,unsigned dci,bool evaluate) {
    uint64_t address,buffer;
    const struct xhci_trb *ring;
    const void *cpu;
    enum span_kind kind;
    if (dci==1) {
        address=d->ep0_ring_phys; ring=d->ep0_ring;
        buffer=d->descriptor_buffer_phys; cpu=d->descriptor_buffer; kind=EP_CONTROL;
    } else if (dci==d->interrupt_dci && d->interrupt_ring) {
        address=d->interrupt_ring_phys; ring=d->interrupt_ring;
        buffer=d->interrupt_buffer_phys; cpu=d->interrupt_buffer; kind=EP_INPUT;
    } else if (dci==d->trackpad.dci && d->trackpad.ring) {
        address=d->trackpad.ring_phys; ring=d->trackpad.ring;
        buffer=d->trackpad.buffer_phys; cpu=d->trackpad.buffer; kind=EP_INPUT;
    } else {
        unsigned in=dci==d->bulk_ep[1].dci;
        if (dci!=d->bulk_ep[in].dci || (dci&1)!=in ||
            (d->slot_id==PRO112_LOGGER && (d->vendor_id!=0x13fe || d->product_id!=0x6700))) return false;
        address=d->bulk_ep[in].ring_phys; ring=d->bulk_ep[in].ring;
        buffer=d->bulk_buffer_phys; cpu=d->bulk_buffer; kind=in ? EP_IN : EP_OUT;
    }
#ifdef SRVROS_PRO112_LOGDISK
    if (kind==EP_INPUT) return false;
#endif
    uint64_t ptr=context_read32(d->input_context,dci+1,2) |
        (uint64_t)context_read32(d->input_context,dci+1,3)<<32;
    if (!span_link(ring,address) || !span_page(buffer,cpu)) return false;
    bool shared=false;
    for (unsigned i=0;i<usb_trace.count;i++) {
        const struct span_ring *r=&usb_trace.rings[i];
        if (r->slot!=d->slot_id) continue;
        if (r->dci==dci)
            return evaluate && dci==1 && address==r->address && buffer==r->buffer &&
                (ptr&~1ull)>=address && (ptr&~1ull)-address<XHCI_TRB_COUNT*sizeof(*ring) && !(ptr&14);
        if ((kind==EP_OUT && r->kind==EP_IN) || (kind==EP_IN && r->kind==EP_OUT))
            shared=r->buffer==buffer;
    }
    if (evaluate || usb_trace.count==SPAN_RINGS || ptr!=(address|1) ||
        !span_claim(address,ring) || (!shared && !span_claim(buffer,cpu))) return false;
    usb_trace.rings[usb_trace.count++]=(struct span_ring){address,buffer,d->slot_id,dci,0,kind};
    return true;
}

static bool span_context(const struct xhci_trb *t,unsigned type) {
    unsigned slot=t->control>>24;
    if (!slot || slot>SPAN_SLOTS || !span_page(usb_trace.base,xhci.dcbaa)) return false;
    const struct xhci_device *d=NULL;
    for (unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        const struct xhci_device *p=&xhci.devices[i];
        if (!p->present || p->slot_id!=slot) continue;
        if (d || p->removed || p->slot_disabled) return false;
        d=p;
    }
    if (!d || span_parameter(t)!=d->input_context_phys || xhci.dcbaa[slot]!=d->output_context_phys ||
        !span_page(d->input_context_phys,d->input_context) ||
        !span_page(d->output_context_phys,d->output_context)) return false;
    uint32_t add=context_read32(d->input_context,0,1);
    if (!add || context_read32(d->input_context,0,0)) return false;
    if (type==XHCI_TRB_TYPE_ADDRESS_DEVICE) {
        if (add!=3 || usb_trace.outputs[slot] ||
            !span_claim(d->input_context_phys,d->input_context) ||
            !span_claim(d->output_context_phys,d->output_context)) return false;
        usb_trace.outputs[slot]=d->output_context_phys;
        usb_trace.inputs[slot]=d->input_context_phys;
        usb_trace.slots++;
    } else if (usb_trace.outputs[slot]!=d->output_context_phys ||
               usb_trace.inputs[slot]!=d->input_context_phys ||
               (type==XHCI_TRB_TYPE_EVALUATE_CONTEXT ? add!=2 : !(add&1))) return false;
    for (unsigned dci=1;dci<32;dci++)
        if ((add&(1u<<dci)) && !span_endpoint(d,dci,type==XHCI_TRB_TYPE_EVALUATE_CONTEXT))
            return false;
    return true;
}

static void span_command(const struct xhci_trb *t,uint64_t index) {
    if (!usb_trace.base || usb_trace.failure) return;
    unsigned type=(t->control>>10)&63;
    bool plain=type==XHCI_TRB_TYPE_ENABLE_SLOT || type==XHCI_TRB_TYPE_NOOP;
    bool context=type==XHCI_TRB_TYPE_ADDRESS_DEVICE || type==XHCI_TRB_TYPE_CONFIGURE_ENDPOINT ||
                 type==XHCI_TRB_TYPE_EVALUATE_CONTEXT;
    if (usb_trace.next || index!=usb_trace.commands || index>=XHCI_TRB_COUNT-1 || t->status ||
        xhci.command_ring_phys!=usb_trace.base+18*4096 ||
        !span_link(xhci.command_ring,xhci.command_ring_phys) ||
        !(plain ? !span_parameter(t) : context && span_context(t,type))) usb_trace.failure=2;
    else {
#ifdef SRVROS_PRO112_USBEVENTS
        event_command(t,type,index);
#endif
        usb_trace.commands++;
    }
}

static bool span_payload(const struct span_ring *r,const struct xhci_trb *t) {
    unsigned type=(t->control>>10)&63;
    bool immediate=t->control&XHCI_TRB_IDT;
    if (r->kind==EP_CONTROL) {
        if (type==XHCI_TRB_TYPE_SETUP_STAGE) return immediate && t->status==8;
        if (type==XHCI_TRB_TYPE_STATUS_STAGE) return !immediate && !t->status && !span_parameter(t);
        if (type!=XHCI_TRB_TYPE_DATA_STAGE) return false;
    } else if (type!=XHCI_TRB_TYPE_NORMAL) return false;
    return !immediate && span_parameter(t)==r->buffer && t->status && t->status<=4096;
}

static void span_transfer(const struct xhci_trb *ring,uint64_t address,uint64_t index,
                          const struct xhci_trb *t) {
    if (!usb_trace.base || usb_trace.failure) return;
    if (index<XHCI_TRB_COUNT-1 && span_link(ring,address)) {
        for (unsigned i=0;i<usb_trace.count;i++) {
            struct span_ring *r=&usb_trace.rings[i];
            if (r->address!=address) continue;
            if (index!=r->position || !span_payload(r,t)) break;
#ifdef SRVROS_PRO112_USBEVENTS
            if (!event_trace.fault && !event_submit(i,index,t)) event_refuse(3,r->slot,r->dci,0);
#endif
            usb_trace.transfers++;
            if (++r->position==XHCI_TRB_COUNT-1) {
                usb_trace.wraps++;
                r->position=0;
            }
            if (r->slot==PRO112_LOGGER && r->kind==EP_IN) usb_trace.logger_in++;
            if (r->slot==PRO112_LOGGER && r->kind==EP_OUT) usb_trace.logger_out++;
            return;
        }
    }
    usb_trace.failure=3;
}

#ifdef SRVROS_PRO112_USBIDLE
#include "pro112_usb_idle.inc"
#endif

bool pro112_usb_submissions(unsigned phase) {
#ifdef SRVROS_PRO112_USBIDLE
    bool idle_ok=phase==0 || (phase==1 && idle_interval());
#endif
    static uint64_t prior_in,prior_out;
    uint64_t flags=event_irq_save();
    bool ok=usb_trace.base && !usb_trace.failure && phase==usb_trace.next && phase<2 &&
        usb_trace.slots==SPAN_SLOTS && usb_trace.count==SPAN_RINGS && span_roots() &&
        usb_trace.logger_in>prior_in && usb_trace.logger_out>prior_out &&
        (!phase || usb_trace.wraps);
    for (unsigned i=0;ok && i<SPAN_PAGES;i++) ok=usb_trace.used[i];
    for (unsigned i=0;ok && i<SPAN_RINGS;i++) {
        uint64_t addr=usb_trace.rings[i].address;
        ok=span_link(controller_cpu(addr),addr);
    }
#ifdef SRVROS_PRO112_USBEVENTS
    struct event_totals totals;
    bool matched=event_snapshot(&totals);
    if (!matched) event_refuse(8,0,0,0);
    ok=ok && matched;
#ifdef SRVROS_PRO112_USBIDLE
#ifdef SRVROS_PRO112_USBOWNER
    if (!phase && ok) (void)owner_check(2);
#endif
    ok=ok && idle_ok && logger_window.logger && !logger_window.fault &&
        !xhci_poll_worker_started && !totals.hub && !totals.keyboard && !totals.pad &&
        !totals.input && (phase || !logger_window.bells);
#endif
#endif
    if (ok) {
        prior_in=usb_trace.logger_in;
        prior_out=usb_trace.logger_out;
        usb_trace.next++;
    } else if (!usb_trace.failure) usb_trace.failure=4;
    uint64_t commands=usb_trace.commands, transfers=usb_trace.transfers, wraps=usb_trace.wraps;
    event_irq_restore(flags);
#ifdef SRVROS_PRO112_USBEVENTS
#ifdef SRVROS_PRO112_USBIDLE
#ifdef SRVROS_PRO112_USBOWNER
    owner_report(phase,ok);
#endif
    idle_report(phase,ok);
#endif
    event_report(phase,&totals,ok);
#endif
    if (!ok) {
        console_printf("pro112-usbspan: refused phase=%u fault=%u slots=%u rings=%u commands=%u transfers=%u\n",
                       (uint64_t)phase,(uint64_t)usb_trace.failure,(uint64_t)usb_trace.slots,
                       (uint64_t)usb_trace.count,commands,transfers);
        return false;
    }
    console_printf("pro112-usbspan: phase=%u slots=%u rings=%u covered=%u commands=%u transfers=%u in=%u out=%u wraps=%u\n",
                   (uint64_t)phase,(uint64_t)SPAN_SLOTS,(uint64_t)SPAN_RINGS,(uint64_t)SPAN_PAGES,
                   commands,transfers,prior_in,prior_out,wraps);
    return true;
}
