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
    assert(ptr112_mode(119)==0 && ptr112_mode(120)==1 && ptr112_mode(240)==0);
    events[1]=pad;
    ptr112_peek(120);assert(!ptr112_seen[1]); /* unpublished head */
    for(unsigned i=0;i<8;i++)events[i].control=1;
    events[8]=pad;ptr112_peek(120);assert(!ptr112_seen[8] && ptr112_counts[1].full==1);
    memset(events,0,sizeof events);
    events[0]=pad;
    events[0].control|=4;ptr112_peek(120);assert(!ptr112_seen[0]);
    events[0]=pad;events[0].parameter_high=0;ptr112_peek(120);assert(!ptr112_seen[0]);
    events[0]=pad;events[0].status=6u<<24;ptr112_peek(120);
    assert(!xhci.event_dequeue && !reports);
    memset(ptr112_seen,0,sizeof ptr112_seen);
    events[0]=pad;events[0].control^=1;
    xhci.event_dequeue=63;events[63].control=1;
    ptr112_peek(120);
    uint64_t seen=ptr112_seen[0];
    assert(seen && ptr112_depth[0]==1 && xhci.event_dequeue==63);
    struct xhci_trb out;
    assert(poll_event(&out) && !xhci.event_cycle && !xhci.event_dequeue);
    ptr112_peek(0);assert(!reports && ptr112_seen[0]==seen);
    xhci.sync_users=1;ptr112_peek(120);xhci.sync_users=0;
    xhci.stopping=true;ptr112_peek(120);xhci.stopping=false;
    d->removed=true;ptr112_peek(120);d->removed=false;
    assert(!reports && !xhci.event_dequeue);
    ptr112_peek(120);
    assert(reports==1 && xhci.event_dequeue==1 && ptr112_polled==seen && !ptr112_seen[0]);
    assert(d->trackpad.pending && d->trackpad.trb==0x5000 && !xhci.poll_users);
    assert(ptr112_counts[1].served==1 && !ptr112_counts[0].served && !ptr112_servicing);
    puts("Pro11,2 xHCI observation, exclusions, wrap, dispatch and rearm passed");
}
