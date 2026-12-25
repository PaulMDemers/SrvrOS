/* Feed copies in the same order as poll_event, including cycle rollover. */
static struct xhci_trb reply(unsigned type,unsigned slot,unsigned dci,uint64_t p,unsigned cc,unsigned left) {
    return (struct xhci_trb){.control=(slot<<24)|(dci<<16)|(type<<10)|xhci.event_cycle,
        .parameter_low=p,.parameter_high=p>>32,.status=(cc<<24)|left};
}

static void deliver(struct xhci_trb t) {
    event_observe(&t);
    assert(!event_trace.fault);
    if (++xhci.event_dequeue==64) {
        xhci.event_dequeue=0;
        xhci.event_cycle=!xhci.event_cycle;
    }
#ifdef SRVROS_PRO112_USBOWNER
    rt_write64(XHCI_INTR0+XHCI_INTR_ERDP,(xhci.event_ring_phys+xhci.event_dequeue*16)|8);
#endif
}

static void transfer_reply(unsigned slot,unsigned dci,uint64_t p,unsigned cc,unsigned left) {
    deliver(reply(32,slot,dci,p,cc,left));
}

#ifdef SRVROS_PRO112_USBIDLE
#include "test_pro112_usb_idle.inc"
#else
static void input_request(struct xhci_device *d,bool pad) {
    struct xhci_trackpad_endpoint *t=&d->trackpad;
    struct xhci_trb trb={.control=1u<<10|XHCI_TRB_IOC|XHCI_TRB_ISP,.status=16,
        .parameter_low=pad?t->buffer_phys:d->interrupt_buffer_phys};
    if (pad) {
        t->trb=ring_push(t->ring,t->ring_phys,&t->enqueue,&t->cycle,&trb);
        t->pending=true;
    } else {
        d->interrupt_trb=ring_push(d->interrupt_ring,d->interrupt_ring_phys,&d->interrupt_enqueue,
                                   &d->interrupt_cycle,&trb);
        d->interrupt_pending=true;
    }
}

static void hub_request(void) {
    struct xhci_device *d=&xhci.devices[2];
    struct xhci_trb trbs[]={
        {.status=8,.control=2u<<10|XHCI_TRB_IDT,.parameter_high=4u<<16},
        {.status=4,.control=3u<<10|XHCI_TRB_ISP,.parameter_low=d->descriptor_buffer_phys},
        {.control=4u<<10|XHCI_TRB_IOC}
    };
    for (unsigned i=0;i<3;i++)
        d->control_td[i]=ring_push(d->ep0_ring,d->ep0_ring_phys,&d->ep0_enqueue,&d->ep0_cycle,trbs+i);
    d->control_td_count=3;
    d->control_pending=d->hub_status_pending=true;
}

static void event_faults(void) {
    struct xhci_device *d=&xhci.devices[6],*hub=&xhci.devices[2];
    struct event_totals n;
    assert(event_snapshot(&n) && n.pad && n.keyboard && n.hub);
    d->trackpad.trb+=16; assert(!event_snapshot(&n)); d->trackpad.trb-=16;
    d->interrupt_pending=false; assert(!event_snapshot(&n)); d->interrupt_pending=true;
    hub->control_td[2]++; assert(!event_snapshot(&n)); hub->control_td[2]--;
    xhci.command_pending=true; assert(!event_snapshot(&n)); xhci.command_pending=false;
    xhci.event_cycle=!xhci.event_cycle; assert(!event_snapshot(&n)); xhci.event_cycle=!xhci.event_cycle;
    struct xhci_trb good=reply(32,7,7,d->interrupt_trb,1,0);
    __typeof__(event_trace) saved=event_trace;
    struct xhci_trb cmd={.control=XHCI_TRB_TYPE_NOOP<<10};
    event_command(&cmd,XHCI_TRB_TYPE_NOOP,saved.totals.commands);
    assert(event_trace.command && !event_snapshot(&n));
    struct xhci_trb wrong=reply(33,0,0,event_trace.command-16,1,0);
    event_observe(&wrong);
    assert(event_trace.fault==5 && event_trace.command);
    event_trace=saved;
    struct xhci_trb normal={.status=512,.control=1u<<10|XHCI_TRB_IOC};
    unsigned in=SPAN_RINGS,out=SPAN_RINGS;
    for (unsigned j=0;j<usb_trace.count;j++) {
        if (usb_trace.rings[j].slot!=2) continue;
        if (usb_trace.rings[j].kind==EP_IN) in=j;
        if (usb_trace.rings[j].kind==EP_OUT) out=j;
    }
    assert(in<SPAN_RINGS && out<SPAN_RINGS);
    assert(event_submit(in,1,&normal) && !event_submit(out,1,&normal));
    assert(!event_snapshot(&n));
    assert(!event_transfer(in,event_trace.live[in].terminal,13,1));
    assert(event_trace.live[in].terminal);
    event_trace=saved;
    for (unsigned i=0;i<15;i++) {
        struct xhci_trb t=good;
        switch (i) {
        case 0: t.control^=1; break;
        case 1: t.control|=4; break;
        case 2: t.control^=1u<<24; break;
        case 3: t.control^=4u<<16; break;
        case 4: t.parameter_low+=16; break;
        case 5: t.parameter_high++; break;
        case 6: t.status=2u<<24; break;
        case 7: t.status|=1; break;
        case 8: t.status=13u<<24|17; break;
        case 9: t=reply(33,0,0,xhci.command_ring_phys,1,0); break;
        case 10: t=reply(34,0,0,22u<<24,1,0); break;
        case 11: t=reply(35,0,0,0,1,0); break;
        case 12: t=reply(32,3,1,hub->control_td[0],1,0); break;
        case 13: t=reply(32,3,1,hub->control_td[1],1,0); break;
        case 14: t=reply(32,3,1,hub->control_td[2],13,1); break;
        }
        event_observe(&t);
        unsigned fault=event_trace.fault;
        assert(fault && !event_snapshot(&n));
        event_observe(&good);
        assert(event_trace.fault==fault && event_trace.totals.events==saved.totals.events);
        event_trace=saved; /* Test reset only. */
    }
}
#endif
