/* Eight slots on the private Pro profile, including two that stop at EP0.
 * Exercise the actual context constructors and ring writer in host RAM. */
#ifdef SRVROS_PRO112_USBEVENTS
#include "test_pro112_usb_events.inc"
#endif

static void command(unsigned type, struct xhci_device *d) {
    struct xhci_trb t={.control=type<<10};
    if (d) {
        t.parameter_low=d->input_context_phys;
        t.control|=(unsigned)d->slot_id<<24;
    }
    span_command(&t,usb_trace.commands);
#ifdef SRVROS_PRO112_USBEVENTS
    deliver(reply(33,event_trace.slot,0,xhci.command_ring_phys+(usb_trace.commands-1)*16,1,0));
#endif
    assert(!usb_trace.failure);
}

static void *new_page(uint64_t *phys) {
    void *cpu;
    assert(alloc_frame_zero(phys,&cpu));
    return cpu;
}

static struct xhci_trb *new_ring(uint64_t *phys) {
    struct xhci_trb *ring=new_page(phys);
    write_link_trb(ring,*phys,true);
    return ring;
}

static void push_bulk(struct xhci_device *d,unsigned in) {
    struct xhci_bulk_endpoint *ep=&d->bulk_ep[in];
    struct xhci_trb t={.parameter_low=d->bulk_buffer_phys,.status=4096,
                       .control=(XHCI_TRB_TYPE_NORMAL<<10)|XHCI_TRB_IOC|XHCI_TRB_ISP};
    uint64_t ptr=ring_push(ep->ring,ep->ring_phys,&ep->enqueue,&ep->cycle,&t);
#ifdef SRVROS_PRO112_USBEVENTS
#ifdef SRVROS_PRO112_USBIDLE
    idle_fixture_submit(d,in,ptr);
#endif
    transfer_reply(d->slot_id,ep->dci,ptr,1,0);
#else
    (void)ptr;
#endif
    assert(!usb_trace.failure);
}

#ifdef SRVROS_PRO112_USBDMA
/* Model a complete descriptor on either hub port. The production HID
 * parser chooses an interrupt endpoint, but its pages must never issue. */
static unsigned hub_inputs;
static void hub_input(struct xhci_device *d) {
    struct xhci_device *hub=device_by_slot(3);
    hub->port_id=8;
    hub->configured=true;
    hub->hub_ports=3;
    hub->vendor_id=0x0a5c;
    hub->product_id=0x4500;
    d->addressed=true;
    d->port_id=8;
    d->parent_slot_id=3;
    d->route_string=d->hub_port_id=d->slot_id-3;
    uint8_t config[]={9,2,25,0,1,1,0,128,50, 9,4,0,0,1,3,1,d->hub_port_id,0,
                      7,5,0x81,3,d->slot_id==5?4:8,0,10};
    memcpy(d->descriptor_buffer,config,sizeof config);
    uint8_t value;
    assert(parse_hid_input_config(d,sizeof config,&value) && value==1 && d->interrupt_dci==3);
    assert(d->hid_keyboard==(d->slot_id==4) && d->hid_mouse==(d->slot_id==5));
    uint64_t pages,after,base=pro112_usb_issued(&pages);
    assert(base && base==usb_trace.base);
    usb_trace.base=0;
    assert(!dma_defer_hid(d));
    usb_trace.base=base;
    hotplug_enumerating=true;
    assert(!dma_defer_hid(d));
    hotplug_enumerating=false;
    hub->product_id++;
    assert(!dma_defer_hid(d));
    hub->product_id--;
    d->route_string++;
    assert(!dma_defer_hid(d));
    d->route_string--;
    d->configured=true;
    assert(!dma_defer_hid(d));
    d->configured=false;
    assert(dma_defer_hid(d) && !d->configured && !d->interrupt_ready);
    assert(!d->interrupt_ring && !d->interrupt_buffer && d->ep0_ring && d->descriptor_buffer);
    assert(pro112_usb_issued(&after)==base && after==pages);
}
#endif

#ifdef SRVROS_PRO112_TIMER_LINK
#include "test_pro112_usb_link.inc"
#endif
static void populate(void) {
    xhci.port_count=21;
#ifdef SRVROS_PRO112_USBEVENTS
    deliver(reply(34,0,0,2u<<24,1,0));
#endif
    command(XHCI_TRB_TYPE_NOOP,NULL);
    for (unsigned slot=1;slot<=SPAN_SLOTS;slot++) {
        struct xhci_device *d=&xhci.devices[slot-1];
        d->present=true;
        d->speed=3;
        d->port_id=slot;
#ifdef SRVROS_PRO112_LOGDISK
        d->port_id=logger_port;
        if (logger_port==17) d->speed=4;
#endif
        d->slot_id=slot;
        d->ep0_max_packet=default_ep0_packet_for_speed(d->speed);
        assert(allocate_device_runtime(d));
        command(XHCI_TRB_TYPE_ENABLE_SLOT,NULL);
        xhci.dcbaa[slot]=d->output_context_phys;
        assert(setup_address_input_context(d));
        command(XHCI_TRB_TYPE_ADDRESS_DEVICE,d);
        struct xhci_trb setup={.status=8,.control=(2u<<10)|XHCI_TRB_IDT,.parameter_low=0x1000680,.parameter_high=18u<<16};
        ring_push_owned(d->ep0_ring,d->ep0_ring_phys,&d->ep0_enqueue,&d->ep0_cycle,&setup,true);
        struct xhci_trb data={.status=18,.control=3u<<10,.parameter_low=d->descriptor_buffer_phys};
        uint64_t ptr=ring_push(d->ep0_ring,d->ep0_ring_phys,&d->ep0_enqueue,&d->ep0_cycle,&data);
#ifdef SRVROS_PRO112_USBEVENTS
        struct xhci_trb status={.control=4u<<10|XHCI_TRB_IOC};
        uint64_t end=ring_push(d->ep0_ring,d->ep0_ring_phys,&d->ep0_enqueue,&d->ep0_cycle,&status);
        if (slot==4 || slot==5) {
#ifdef SRVROS_PRO112_USBDMA
            if (!(hub_inputs & (1u<<slot)))
#endif
                transfer_reply(slot,1,ptr,13,10);
        }
        transfer_reply(slot,1,end,1,0);
#else
        (void)ptr;
#endif
#ifdef SRVROS_PRO112_USBDMA
        if (hub_inputs & (1u<<slot)) hub_input(d);
        if (slot==7) assert(!dma_defer_hid(d));
#endif
        if (slot==PRO112_LOGGER || slot==8) {
            d->vendor_id=slot==PRO112_LOGGER ? 0x13fe : 0x05ac;
            d->product_id=slot==PRO112_LOGGER ? 0x6700 : 0x8406;
            d->configured=true;
            if (slot==PRO112_LOGGER) d->storage.block=(void *)&ram;
#ifdef SRVROS_PRO112_TIMER_LINK
            link_descriptors(d);
#endif
            for (unsigned j=0;j<2;j++) {
#ifndef SRVROS_PRO112_TIMER_LINK
                d->bulk_ep[j].dci=2+j;
#endif
                d->bulk_ep[j].ring=new_ring(&d->bulk_ep[j].ring_phys);
            }
            d->bulk_buffer=new_page(&d->bulk_buffer_phys);
            setup_bulk_input_context(d);
            command(XHCI_TRB_TYPE_CONFIGURE_ENDPOINT,d);
            push_bulk(d,0);
            push_bulk(d,1);
        }
        if (slot==7) {
            d->interrupt_dci=7;
            d->interrupt_interval=1;
            d->interrupt_ring=new_ring(&d->interrupt_ring_phys);
            d->interrupt_buffer=new_page(&d->interrupt_buffer_phys);
            setup_interrupt_input_context(d);
            command(XHCI_TRB_TYPE_CONFIGURE_ENDPOINT,d);
            d->trackpad.dci=3;
            d->trackpad.interval=1;
            d->trackpad.ring=new_ring(&d->trackpad.ring_phys);
            d->trackpad.buffer=new_page(&d->trackpad.buffer_phys);
            setup_trackpad_input_context(d);
            command(XHCI_TRB_TYPE_CONFIGURE_ENDPOINT,d);
        }
    }
}

static void faults(void) {
    struct xhci_device *d=&xhci.devices[PRO112_LOGGER-1];
    struct xhci_bulk_endpoint *ep=&d->bulk_ep[0];
    struct xhci_trb t={.parameter_low=d->bulk_buffer_phys,.status=4096,.control=1u<<10};
    struct xhci_trb cmd={.control=(12u<<10)|(2u<<24),.parameter_low=d->input_context_phys};
    uint64_t *array=controller_cpu(xhci.scratchpad_array_phys);
    for (unsigned i=0;i<18;i++) {
        struct xhci_trb bad=t;
        switch (i) {
        case 0: bad.parameter_high=1; break;
        case 1: bad.status++; break;
        case 2: bad.status=0; break;
        case 3: bad.parameter_low=xhci.devices[7].bulk_buffer_phys; break;
        case 4: bad.control|=XHCI_TRB_IDT; break;
        case 5: bad.control=3u<<10; break;
        case 6: bad.parameter_low=TEST_BASE+63*4096; break;
        case 7: bad.parameter_low=TEST_BASE-4096; break;
        case 8: ep->ring[63].parameter_low^=16; break;
        case 9: xhci.dcbaa[2]^=4096; assert(!span_roots()); xhci.dcbaa[2]^=4096; continue;
        case 10: array[7]++; assert(!span_roots()); array[7]--; continue;
        case 11: xhci.erst->ring_segment_size++; assert(!span_roots()); xhci.erst->ring_segment_size--; continue;
        case 12: span_command(&cmd,usb_trace.commands); break; /* Duplicate DCI. */
        case 13: cmd.parameter_high=1; span_command(&cmd,usb_trace.commands); cmd.parameter_high=0; break;
        case 14: span_transfer(ep->ring,ep->ring_phys,63,&t); break;
        case 15: span_transfer(d->ep0_ring,ep->ring_phys,ep->enqueue,&t); break;
        case 16: span_transfer(ep->ring,ep->ring_phys,ep->enqueue+1,&t); break;
        case 17: span_command(&cmd,usb_trace.commands+1); break;
        }
        if (i<=8) span_transfer(ep->ring,ep->ring_phys,ep->enqueue,&bad);
        if (i==8) ep->ring[63].parameter_low^=16;
        assert(usb_trace.failure);
        uint64_t before=usb_trace.transfers;
        span_transfer(ep->ring,ep->ring_phys,ep->enqueue,&t);
        assert(usb_trace.failure && usb_trace.transfers==before);
        usb_trace.failure=0; /* Fixture reset only. */
    }
}

#ifdef SRVROS_PRO112_USBSTOP
#include "test_pro112_usb_stop.inc"
#endif
int main(int argc,char **argv) {
    assert(argc==2);
    fixture=!strcmp(argv[1],"--fixture");
#ifdef SRVROS_PRO112_USBIDLE
#ifdef SRVROS_PRO112_USBSTOP
    stop_case=fixture ? "normal" : argv[1];
#ifdef SRVROS_PRO112_TIMER_LINK
    bool fast=!strcmp(stop_case,"superspeed");
    if (fast) stop_case="normal";
#endif
#ifdef SRVROS_PRO112_USBDMA
    if (!strcmp(stop_case,"hub-mouse")) hub_inputs=1u<<5;
    if (!strcmp(stop_case,"hub-both")) hub_inputs=(1u<<5)|(1u<<4);
    if (hub_inputs) stop_case="normal";
#endif
    scenario="normal";
#else
    scenario=argv[1];
#endif
#endif
    if (!strcmp(argv[1],"low")) offered=0xfff000;
    if (!strcmp(argv[1],"high")) offered=0x7af7a000-127*4096;
    struct pci_device pci={.vendor_id=0x8086,.device_id=0x8c31,.device=20};
    xhci.pci=&pci;
    xhci.controller_owned=xhci.operational=true;
    xhci.page_size=1;
    xhci.hcs_params2=16u<<27;
#ifdef SRVROS_PRO112_LOGDISK
    for (unsigned i=0;i<21;i++) assert(allow_boot_port(i));
#endif
    pro112_usb_begin();
    if (offered!=TEST_BASE) {
        uint64_t n;
        assert(!pro112_usb_issued(&n) && !n);
        pro112_usb_check(0);
        assert(!accepted && refused==1);
        return 0;
    }
#ifdef SRVROS_PRO112_USBOWNER
    owner_fixture_boot();
#endif
    assert(allocate_runtime_structures());
#ifdef SRVROS_PRO112_USBOWNER
    owner_fixture_start();
#else
    span_program();
#endif
    assert(!usb_trace.failure);
#ifdef SRVROS_PRO112_LOGDISK
#ifdef SRVROS_PRO112_TIMER_LINK
    link_fixture(fast);
#endif
    for (unsigned i=0;i<21;i++) assert(allow_boot_port(i)==(i+1==logger_port));
    pci.device_id++;
    for (unsigned i=0;i<21;i++) assert(!allow_boot_port(i));
    pci.device_id--;
#endif
    populate();
    assert(usb_trace.count==SPAN_RINGS && usb_trace.slots==SPAN_SLOTS);
#ifdef SRVROS_PRO112_USBDMA
#ifdef SRVROS_PRO112_LOGDISK
    if (inject("bad-port") || inject("bad-id") || inject("bad-hub") || inject("bad-speed")) {
        struct xhci_device *d=device_by_slot(PRO112_LOGGER);
        if (inject("bad-port")) d->port_id++;
        if (inject("bad-id")) d->product_id++;
        if (inject("bad-hub")) d->parent_slot_id=3;
        if (inject("bad-speed")) d->speed=1;
        assert(!direct_workspace(d) && !idle_reserve() && logger_window.fault);
        assert(!xhci_hotplug_start() && !hid_spawns && !hotplug_spawns);
        pro112_usb_check(0);
        assert(!accepted && refused==1 && !pro112_stop_prepare() && !stores && !pci_stores);
        return 0;
    }
#endif
    if (inject("extra-pages")) {
        struct xhci_device *mouse=device_by_slot(SPAN_SLOTS==1 ? PRO112_LOGGER : 5);
        mouse->interrupt_ring=new_ring(&mouse->interrupt_ring_phys);
        mouse->interrupt_buffer=new_page(&mouse->interrupt_buffer_phys);
        uint64_t pages;
        assert(pro112_usb_issued(&pages) && pages==SPAN_PAGES+2);
        pro112_usb_check(0);
        assert(refused==1 && !accepted && !pro112_stop_prepare());
        struct pro112_stop_result r={0};
        assert(!pro112_stop_once(true,&r) && r.fault==2 && !r.writes && !stores && !pci_stores);
        return 0;
    }
#endif
    if (!fixture) faults();
#ifdef SRVROS_PRO112_USBIDLE
    idle_fixture_begin();
#ifdef SRVROS_PRO112_USBOWNER
    if (!fixture) owner_fixture_faults();
#endif
#elif defined(SRVROS_PRO112_USBEVENTS)
    struct xhci_device *input=&xhci.devices[6],*hub=&xhci.devices[2];
    input_request(input,true);
    input_request(input,false);
    hub_request();
    if (!fixture) event_faults();
#endif
    pro112_usb_check(0);
    assert(accepted==1 && !refused);
#ifdef SRVROS_PRO112_USBIDLE
    idle_fixture_hotplug();
    clock_us=2705000;
#endif
    for (unsigned i=0;i<150;i++) push_bulk(&xhci.devices[PRO112_LOGGER-1],i&1);
    assert(usb_trace.wraps==2);
#if defined(SRVROS_PRO112_USBEVENTS) && !defined(SRVROS_PRO112_USBIDLE)
    transfer_reply(7,3,input->trackpad.trb,13,4);
    input->trackpad.pending=false;
    transfer_reply(3,1,hub->control_td[2],1,0);
    hub->control_pending=hub->hub_status_pending=false;
#endif
    pro112_usb_check(1);
#ifdef SRVROS_PRO112_USBIDLE
    if (!idle_fixture_end()) return 0;
#endif
    assert(accepted==2 && !refused);
#ifdef SRVROS_PRO112_USBSTOP
    stop_fixture();
    return 0;
#endif
#if defined(SRVROS_PRO112_USBEVENTS) && !defined(SRVROS_PRO112_USBIDLE)
    struct xhci_trb duplicate=reply(32,7,3,input->trackpad.trb,13,4);
    event_observe(&duplicate);
    assert(event_trace.fault==6);
    if (!fixture) puts("PASS completion matching, short control data, outstanding hub and input, stale events");
#endif
    if (!fixture) puts("Pro11,2 checked 63 pages, command contexts, transfer lengths and ring wraps");
    return 0;
}
