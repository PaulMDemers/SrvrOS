/* Exercise actual xHCI ring ownership, consume, decode and doorbell paths. */
#define SRVROS_PRO112_POINTER
#define main xhci_suite_main
#include "test_xhci.c"
#undef main

static unsigned reports;
void ptr112_record(unsigned kind,uint64_t now,uint64_t a,uint64_t b,uint64_t c,unsigned flags) {
    (void)b;(void)c;
    assert(kind==1 && a && now>=a && (flags&(1u<<21)));
    reports++;
}
int main(void) {
    reset_test();
    test_time=10;test_time_step=1;
    struct xhci_trb events[64]={0},requests[256]={0};
    uint8_t report[512]={0};
    xhci.operational=true;xhci.event_ring=events;xhci.event_cycle=true;
    xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring_phys=0x3000;
    xhci.port_count=12;
    *(uint32_t *)(registers+xhci.op_base+XHCI_OP_PORTS+11*16)=XHCI_PORTSC_CCS;
    xhci_set_trackpad_pointer(true);xhci_set_trackpad_gestures(true);
    struct xhci_device *d=xhci.devices;
    *d=(struct xhci_device){.present=true,.addressed=true,.configured=true,.port_id=12,
        .slot_id=7,.vendor_id=0x05ac,.product_id=0x0262,.hid_keyboard=true,
        .interrupt_ready=true,.interrupt_dci=7};
    d->trackpad=(struct xhci_trackpad_endpoint){.ready=true,.candidate=true,.dci=3,
        .report_type=2,.trb=0x100004000ull,.pending=true,.ring=requests,.ring_phys=0x5000,
        .buffer=report,.buffer_phys=0x6000,.cycle=true};
    struct xhci_trb pad={.control=(7u<<24)|(3u<<16)|(32u<<10)|1,
        .status=(13u<<24)|(apple_trackpad_request_bytes(2)-58),.parameter_low=0x4000,.parameter_high=1};
    assert(PTR112_SERVICE==1);
    events[1]=pad;
    ptr112_peek(PTR112_SERVICE);assert(!ptr112_seen[1]); /* unpublished head */
    for(unsigned i=0;i<8;i++)events[i].control=1;
    events[8]=pad;ptr112_peek(PTR112_SERVICE);assert(!ptr112_seen[8] && ptr112_counts[1].full==1);
    memset(events,0,sizeof events);
    events[0]=pad;
    events[0].control|=4;ptr112_peek(PTR112_SERVICE);assert(!ptr112_seen[0]);
    events[0]=pad;events[0].parameter_high=0;ptr112_peek(PTR112_SERVICE);assert(!ptr112_seen[0]);
    events[0]=pad;events[0].status=6u<<24;ptr112_peek(PTR112_SERVICE);
    assert(!xhci.event_dequeue && !reports);
    memset(ptr112_seen,0,sizeof ptr112_seen);
    events[0]=pad;events[0].control^=1;
    xhci.event_dequeue=63;events[63].control=1;
    ptr112_peek(PTR112_SERVICE);
    uint64_t seen=ptr112_seen[0];
    assert(seen && ptr112_depth[0]==1 && xhci.event_dequeue==63);
    struct xhci_trb out;
    assert(poll_event(&out) && !xhci.event_cycle && !xhci.event_dequeue);
    ptr112_peek(0);assert(!reports && ptr112_seen[0]==seen);
    xhci.sync_users=1;ptr112_peek(PTR112_SERVICE);xhci.sync_users=0;
    xhci.stopping=true;ptr112_peek(PTR112_SERVICE);xhci.stopping=false;
    d->removed=true;ptr112_peek(PTR112_SERVICE);d->removed=false;
    assert(!reports && !xhci.event_dequeue);
    ptr112_peek(PTR112_SERVICE);
    assert(reports==1 && xhci.event_dequeue==1 && ptr112_polled==seen && !ptr112_seen[0]);
    assert(d->trackpad.pending && d->trackpad.trb==0x5000 && !xhci.poll_users);
    assert(ptr112_counts[1].served==1 && !ptr112_counts[0].served && !ptr112_servicing);
    /* The worker would normally retire a hub Status TRB first. Test an
     * exact pair across wrap, including refusal paths before either ack. */
    uint8_t reply[4]={3,1,0,0};
    struct xhci_device *hub=xhci.devices+1;
    *hub=(struct xhci_device){.present=true,.addressed=true,.configured=true,
        .port_id=8,.slot_id=2,.vendor_id=0x0a5c,.product_id=0x4500,.hub_ports=3,
        .hub_poll_port=1,.hub_status_pending=true,.control_pending=true,
        .control_td_count=3,.control_td={0x7000,0x7010,0x7020},.descriptor_buffer=reply};
    *(uint32_t *)(registers+xhci.op_base+XHCI_OP_PORTS+7*16)=XHCI_PORTSC_CCS;
    xhci.event_dequeue=63;xhci.event_cycle=true;
    events[63]=(struct xhci_trb){.control=(2u<<24)|(1u<<16)|(32u<<10)|1,
        .parameter_low=0x7010,.status=1u<<24};
    events[0].parameter_high=0;events[0].parameter_low=0x5000;
    ptr112_peek(PTR112_SERVICE); /* Data, not Status */
    events[63].parameter_low=0x7020;
    reply[2]=1;ptr112_peek(PTR112_SERVICE);reply[2]=0;
    hub->control_short=true;ptr112_peek(PTR112_SERVICE);hub->control_short=false;
    hub->port_id=3;ptr112_peek(PTR112_SERVICE);hub->port_id=8;
    events[0].status=6u<<24;ptr112_peek(PTR112_SERVICE);events[0].status=pad.status;
    ptr112_peek(0);
    assert(xhci.event_dequeue==63 && reports==1 && hub->hub_status_pending);
    ptr112_peek(PTR112_SERVICE);
    assert(xhci.event_dequeue==1 && !xhci.event_cycle && reports==2);
    assert(!hub->hub_status_pending && !hub->control_pending && hub->hub_poll_port==2);
    assert(ptr112_counts[1].pairs==1 && ptr112_counts[1].served==2 && d->trackpad.pending);
    puts("Pro11,2 xHCI observation, exclusions, wrap, dispatch and rearm passed");
}
