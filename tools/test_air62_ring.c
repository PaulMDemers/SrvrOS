/* Real worker dispatch and Type 3 rearm with fake controller registers. */
#ifdef SRVROS_AIR71_INPUT
#define TOPCASE 0x0290
#define OTHER_TOPCASE 0x0291
#define CAPTURE "tools/fixtures/apple-05ac-0290-config.bin"
#else
#ifndef SRVROS_AIR72_INPUT
#define SRVROS_AIR62_PRESENT
#endif
#define TOPCASE 0x0291
#define OTHER_TOPCASE 0x0290
#define CAPTURE "tools/fixtures/apple-05ac-0291-config.bin"
#endif
#define main xhci_suite_main
#include "test_xhci.c"
#undef main

int main(void) {
    reset_test();
    test_time=10;test_time_step=1;
    struct xhci_trb events[64]={0},requests[256]={0};
    uint8_t report[512]={0};
    xhci.operational=true;xhci.event_ring=events;xhci.event_cycle=true;
    xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring_phys=0x3000;
    xhci.port_count=9;
    uint32_t *ports=(uint32_t *)(registers+xhci.op_base+XHCI_OP_PORTS);
    ports[4*4]=ports[2*4]=XHCI_PORTSC_CCS;
    xhci_set_trackpad_pointer(true);xhci_set_trackpad_gestures(true);
    /* Interface zero is generic HID. Let the production parsers select
     * the keyboard and trackpad independently from the captured topcase. */
    uint8_t descriptor[84],config=0;
    FILE *file=fopen(CAPTURE,"rb");
    assert(file && fread(descriptor,1,sizeof descriptor,file)==sizeof descriptor);
    assert(fgetc(file)==EOF && !ferror(file));
    fclose(file);
    struct xhci_device *d=xhci.devices;
    *d=(struct xhci_device){.present=true,.addressed=true,.configured=true,.port_id=5,
        .slot_id=7,.vendor_id=0x05ac,.product_id=TOPCASE,.device_bcd=0x0171,.speed=1,
        .descriptor_buffer=descriptor,.interrupt_ready=true};
    assert(parse_hid_input_config(d,sizeof descriptor,&config));
    assert(d->hid_keyboard && d->interface_number==1 && d->interrupt_dci==5);
    assert(parse_trackpad_config(d,sizeof descriptor));
    struct xhci_trackpad_endpoint *t=&d->trackpad;
    assert(t->candidate && t->dci==7 && t->report_type==3);
    t->ready=t->pending=t->cycle=true;
    t->trb=0x100004000ull;
    t->ring=requests;t->ring_phys=0x5000;
    t->buffer=report;t->buffer_phys=0x6000;
    struct xhci_trb pad={.control=(7u<<24)|(7u<<16)|(32u<<10)|1,
        .status=(13u<<24)|(apple_trackpad_request_bytes(3)-66),.parameter_low=0x4000,.parameter_high=1};
    events[0]=pad;
    air62_input_poll(AIR62_WAIT);
    assert(!xhci.event_dequeue);
    air62_input_begin();
#define REFUSE(member,value) do { __typeof__(member) old=(member); (member)=(value); \
    air62_input_poll(AIR62_WAIT); assert(!xhci.event_dequeue && !d->trackpad.reports); (member)=old; } while(0)
    REFUSE(events[0].control,pad.control^1);
    REFUSE(events[0].control,pad.control|4);
    REFUSE(events[0].parameter_high,0);
    REFUSE(events[0].status,6u<<24);
    REFUSE(events[0].status,(13u<<24)|0xffff);
    REFUSE(d->interrupt_dci,3);
    REFUSE(d->port_id,12);
    REFUSE(d->product_id,OTHER_TOPCASE);
    REFUSE(d->device_bcd,0);
    REFUSE(d->trackpad.report_type,2);
    REFUSE(d->trackpad.pending,false);
    REFUSE(d->removed,true);
    REFUSE(d->retiring,true);
    REFUSE(d->control_pending,true);
    REFUSE(xhci.operational,false);
    REFUSE(trackpad_gestures,false);
    REFUSE(ports[4*4],XHCI_PORTSC_CCS|XHCI_PORTSC_CSC);
    REFUSE(xhci.stopping,true);
    REFUSE(xhci.sync_users,1);
    REFUSE(xhci.poll_users,1);
    REFUSE(xhci.command_pending,true);
    REFUSE(xhci.diagnostic_users,1);
    REFUSE(xhci.storage_sync_owner,d);
#undef REFUSE
    air62_input_poll(AIR62_WAIT);
    assert(d->trackpad.reports==1 && xhci.event_dequeue==1 && d->trackpad.pending &&
           d->trackpad.trb==0x5000 && !xhci.poll_users);
    struct air62_counts a=air62_input_end();
    assert(a.served==1 && a.during_wait==1 && !a.pairs && a.rearmed==1 && a.blocked==7 && a.waits==24);
    air62_input_begin();
    uint8_t reply[4]={3,1,0,0};
    struct xhci_device *hub=xhci.devices+1;
    *hub=(struct xhci_device){.present=true,.addressed=true,.configured=true,
        .port_id=3,.slot_id=2,.vendor_id=0x0a5c,.product_id=0x4500,.hub_ports=3,
        .hub_poll_port=1,.hub_status_pending=true,.control_pending=true,
        .control_td_count=3,.control_td={0x7000,0x7010,0x7020},.descriptor_buffer=reply};
    xhci.event_dequeue=63;xhci.event_cycle=true;
    events[63]=(struct xhci_trb){.control=(2u<<24)|(1u<<16)|(32u<<10)|1,
        .parameter_low=0x7010,.status=1u<<24};
    events[0].control^=1;events[0].parameter_high=0;events[0].parameter_low=0x5000;
    air62_input_poll(AIR62_SCAN);
    events[63].parameter_low=0x7020;
    reply[2]=1;air62_input_poll(AIR62_SCAN);reply[2]=0;
    hub->port_id=8;air62_input_poll(AIR62_SCAN);hub->port_id=3;
    events[0].status=6u<<24;air62_input_poll(AIR62_SCAN);events[0].status=pad.status;
    assert(xhci.event_dequeue==63 && hub->hub_status_pending && d->trackpad.reports==1);
    air62_input_poll(AIR62_UPLOAD);
    assert(xhci.event_dequeue==1 && !xhci.event_cycle && d->trackpad.reports==2);
    assert(!hub->hub_status_pending && !hub->control_pending && hub->hub_poll_port==2);
    a=air62_input_end();
    assert(!a.waits && !a.during_wait && a.scans==4 && a.uploads==1 && a.pairs==1 && a.rearmed==1 && a.served==1);
    printf("Apple %04x bounded FIFO service, refusal, paired wrap and Type 3 rearm passed\n",TOPCASE);
}
