/* Reuse the real event ring and MMIO fixtures with the diagnostic enabled. */
#define SRVROS_AIR71_CPU_WAKE
#define main xhci_fixture_main
#include "test_xhci.c"
#undef main

struct wake_counts air71_wakes;
struct air71_pair_state air71_pair;
void air71_pair_return(uint64_t now) { (void)now;assert(0); }
bool air71_counting;

static struct xhci_device *internal_fixture(void) {
    struct xhci_device *d=control_fixture();
    xhci.port_count=3;
    *(uint32_t *)(registers+xhci.op_base+XHCI_OP_PORTS+32)=XHCI_PORTSC_CCS|XHCI_PORTSC_PED;
    d->port_id=3;
    d->hub_ports=3;
    d->vendor_id=0x0a5c;
    d->product_id=0x4500;
    control_model=d;
    test_time=1000000;
    test_time_step=0;
    air71_wakes=(struct wake_counts){0};
    air71_wakes.hub.start_us=test_time;
    air71_counting=true;
    return d;
}

static void hub_cycle(struct xhci_device *d,uint32_t status) {
    hub_model_status=status;
    service_hub_changes();
    assert(d->hub_status_pending);
    struct xhci_trb event;
    assert(poll_event(&event));
    dispatch_transfer_event(&event);
    assert(!d->hub_status_pending);
}

static void test_internal_hub(void) {
    struct xhci_device *d=internal_fixture();
    struct hub_counts *h=&air71_wakes.hub;
    struct usb_counts pass={0};
    worker_pass=&pass;
    d->product_id++;
    assert(!air71_internal_hub(d));
    d->product_id--;
    assert(air71_internal_hub(d));
    hub_cycle(d,3);
    hub_cycle(d,0);
    hub_cycle(d,3);
    assert(h->seen==7 && !h->changed && !h->deferred);
    test_time=60990000;
    hub_cycle(d,3);
    assert(h->requests==4 && !h->slowed);
    for (unsigned i=1;i<5;i++) {
        test_time+=10000;
        service_hub_changes();
        assert(!d->hub_status_pending && h->deferred==i && d->hub_poll_port==2);
    }
    test_time+=10000;
    hub_cycle(d,3|(1u<<16));
    assert(h->slowed==1 && h->changed==1 && h->connection==1 && h->flagged==1);
    /* An observed change restores full cadence, even on the same tick. */
    hub_cycle(d,3);
    assert(h->requests==6 && h->replies==6 && h->slowed==1);
    d=internal_fixture();
    h->seen=7;
    test_time=61000000;
    control_model=NULL;
    service_hub_changes();
    assert(d->control_pending && h->slowed==1);
    test_time+=2000000;
    service_hub_changes();
    service_hub_changes();
    assert(h->timeouts==1 && d->removed && d->control_pending);
    d=internal_fixture();
    control_model_cc=6;
    hub_cycle(d,3);
    assert(h->errors==1 && !h->replies && d->removed);
    air71_counting=false;
    assert(!air71_internal_hub(d));
    worker_pass=NULL;
    puts("PASS internal hub port history, cadence, change fallback, timeout and error quarantine");
}

int main(void) {
    reset_test();
    static struct xhci_trb events[XHCI_EVENT_TRB_COUNT];
    xhci.event_ring=events;
    xhci.event_cycle=true;
    xhci.rt_base=0x2000;
    assert(air71_usb_wait(input_poll_due) && !air71_usb_wait(storage_bulk_ready));
    struct usb_counts pass={0};
    worker_pass=&pass;
    poll_hid_events_once();
    worker_pass=NULL;
    record_worker_pass(&pass);
    struct usb_counts *u=&air71_wakes.usb;
    assert(!u->passes);
    air71_counting=true;
    record_worker_pass(&pass);
    assert(u->passes==1 && u->quiet==1);
    struct xhci_device *d=&xhci.devices[0];
    *d=(struct xhci_device){.present=true,.slot_id=1,.bulk_pending=true,.bulk_dci=3,.bulk_trb=0xa000};
    xhci.storage_sync_owner=d;
    events[0]=(struct xhci_trb){.parameter_low=0xa000,.status=1u<<24,
        .control=1|(32u<<10)|(1u<<24)|(3u<<16)};
    worker_pass=&pass;
    poll_hid_events_once();
    worker_pass=NULL;
    record_worker_pass(&pass);
    assert(d->bulk_done && u->storage==1 && u->events==1 && u->transfers==1 && u->guarded==1);
    record_worker_pass(&(struct usb_counts){.repeat_armed=1,.repeat_due=1});
    record_worker_pass(&(struct usb_counts){.submits=1});
    record_worker_pass(&(struct usb_counts){.hub_requests=1});
    assert(u->passes==5 && u->quiet==1 && u->repeat_due==1);
    /* Both late pad and failed HID completions count as service, even
     * though neither can deliver input. A stale duplicate counts neither. */
    xhci.storage_sync_owner=NULL;
    d->trackpad.pending=true;
    d->trackpad.trb=0xb000;
    d->trackpad.dci=4;
    d->interrupt_pending=true;
    d->interrupt_dci=3;
    d->interrupt_trb=0xc000;
    events[1]=(struct xhci_trb){.parameter_low=0xb000,.status=1u<<24,
        .control=1|(32u<<10)|(1u<<24)|(4u<<16)};
    events[2]=(struct xhci_trb){.parameter_low=0xc000,.status=6u<<24,
        .control=1|(32u<<10)|(1u<<24)|(3u<<16)};
    events[3]=events[2];
    pass=(struct usb_counts){0};
    worker_pass=&pass;
    poll_hid_events_once();
    worker_pass=NULL;
    record_worker_pass(&pass);
    assert(u->passes==6 && u->quiet==1 && u->hid==1 && u->pad==1 && u->transfers==4);
    struct tick_observation tick={.timer=true,.usb_due=true,.sleep_due=true};
    usb_deadline_record(u,&tick);
    tick.other_wait=true;
    usb_deadline_record(u,&tick);
    assert(u->due==2 && !u->alone && u->with_sleep==1);
    test_internal_hub();
    d=internal_fixture();
    xhci.hubs_seen=1;
    air71_wakes.hub.seen=7;
    air71_wakes.hub.slowed=1;
    air71_wakes.hub.last_tick=6100;
    pass=(struct usb_counts){0};
    assert(air71_extend_wait(&pass,6102,61020000));
    assert(!air71_extend_wait(&pass,6104,61040000));
    assert(!air71_extend_wait(&pass,6102,60000000));
    assert(!air71_extend_wait(&pass,6102,96000000));
    assert(!air71_extend_wait(&(struct usb_counts){.events=1},6102,61020000));
    assert(!air71_extend_wait(&(struct usb_counts){.repeat_armed=1},6102,61020000));
    d->bulk_pending=true;
    assert(!air71_extend_wait(&pass,6102,61020000));
    d->bulk_pending=false;
    d->trackpad.frame.count=1;
    assert(!air71_extend_wait(&pass,6102,61020000));
    d->trackpad.frame.count=0;
    d->hub_status_pending=true;
    assert(!air71_extend_wait(&pass,6102,61020000));
    d->hub_status_pending=false;
    air71_wakes.hub.changed=1;
    assert(!air71_extend_wait(&pass,6102,61020000));
    puts("PASS bounded quiet worker intervals and activity guards");
    puts("PASS Air7,1 quiet USB, storage drain, maintenance and competing waits");
}
