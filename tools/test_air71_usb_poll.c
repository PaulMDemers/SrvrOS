/* Reuse the real event ring and MMIO fixtures with the diagnostic enabled. */
#define SRVROS_AIR71_CPU_WAKE
#define main xhci_fixture_main
#include "test_xhci.c"
#undef main

struct wake_counts air71_wakes;
bool air71_counting;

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
    puts("PASS Air7,1 quiet USB, storage drain, maintenance and competing waits");
}
