static uint8_t uvc_adapter_desc[]={
 9,2,0,0,2,1,0,0x80,50,9,4,0,0,0,14,1,0,0,
 13,0x24,1,0x10,1,13,0,0,0,0,0,1,1,9,4,1,0,1,14,2,0,0,
 14,0x24,1,1,55,0,0x81,0,0,0,0,0,1,0,
 11,0x24,6,1,1,0,1,0,0,0,0,
 30,0x24,7,1,0,2,0,2,0,0,0,0,0,0,0,0,0,0,0x10,0,0,0x15,0x16,0x05,0,1,0x15,0x16,0x05,0,
 7,5,0x81,2,0,2,0
};
static void test_uvc_adapter(void) {
 uvc_adapter_desc[2]=sizeof(uvc_adapter_desc);
 struct xhci_device *d=&xhci.devices[0];*d=(struct xhci_device){.present=true,.slot_id=1,.speed=3,.configuration_count=1,.descriptor_buffer=uvc_adapter_desc};
 assert(!xhci_uvc_admit(d,sizeof(uvc_adapter_desc)));assert(xhci_uvc_probe_enable());assert(!xhci_uvc_probe_enable());
 d->speed=4;assert(!xhci_uvc_admit(d,sizeof(uvc_adapter_desc)));d->speed=3;
 d->parent_slot_id=2;assert(!xhci_uvc_admit(d,sizeof(uvc_adapter_desc)));d->parent_slot_id=0;
 assert(xhci_uvc_admit(d,sizeof(uvc_adapter_desc)) && d->uvc_candidate && xhci_uvc_status()==XHCI_UVC_READY);
 uint8_t buf[8];size_t size=99;
 assert(!xhci_uvc_capture_once(buf,sizeof(buf),1,&size) && size==99);
 xhci_uvc.attempted=true;assert(!xhci_uvc_capture_once(buf,sizeof(buf),1,&size));
 assert(xhci_uvc_status()==XHCI_UVC_FINISHED);xhci_uvc.attempted=false;
 d->bulk_pending=true;d->bulk_dci=3;d->bulk_trb=0x1000;
 struct xhci_trb e={.parameter_low=0x2000,.status=1u<<24,.control=(32u<<10)|(3u<<16)|(1u<<24)};
 dispatch_transfer_event(&e);assert(d->bulk_pending && !d->bulk_done);
 e.parameter_low=0x1000;e.control|=4;dispatch_transfer_event(&e);
 assert(d->bulk_pending && !d->bulk_done && d->bulk_failed);
 d->bulk_failed=false;e.control&=~4u;dispatch_transfer_event(&e);
 assert(!d->bulk_pending && d->bulk_done && d->bulk_completion==1);
 d->slot_disabled=true;xhci_uvc.attempted=true;
 assert(!xhci_uvc_capture_once(buf,sizeof(buf),1,&size));
 puts("xhci-uvc: PASS opt-in, route, matched transfer, event-data refusal and reuse gate");
}

#ifdef SRVROS_UVC_CAPTURE_HOST_TEST
#include <srvros/camera_export.h>
struct uvc_capture_model {
    const uint8_t *jpeg;size_t length,offset;
    const char *output;
    unsigned fault,controls,commands,configures,disables,bulk_requests,payloads,eofs,saves;
};
static struct uvc_capture_model uvc_model;
static void uvc_capture_mmio(uint64_t offset,uint32_t value) {
    struct xhci_device *d=&xhci.devices[0];unsigned at=xhci.event_dequeue,cycle=xhci.event_cycle;
    if(offset==xhci.db_base && !value) {
        unsigned i=(xhci.command_enqueue+XHCI_TRB_COUNT-2)%(XHCI_TRB_COUNT-1);
        const struct xhci_trb *cmd=&xhci.command_ring[i];unsigned type=(cmd->control>>10)&63;
        assert(type==XHCI_TRB_TYPE_CONFIGURE_ENDPOINT || type==XHCI_TRB_TYPE_DISABLE_SLOT);
        if(type==XHCI_TRB_TYPE_CONFIGURE_ENDPOINT)uvc_model.configures++;else uvc_model.disables++;
        unsigned slot=type==XHCI_TRB_TYPE_DISABLE_SLOT && uvc_model.fault==3?2:1;
        uint64_t ptr=xhci.command_ring_phys+i*sizeof(*cmd);uvc_model.commands++;
        xhci.event_ring[at]=(struct xhci_trb){.parameter_low=ptr,.parameter_high=ptr>>32,
            .status=1u<<24,.control=cycle|(XHCI_TRB_TYPE_COMMAND_COMPLETION<<10)|(slot<<24)};
        return;
    }
    if(offset!=xhci.db_base+4)return;
    if(value==1) {
        bool strict=strict_control.device==d;
        uint64_t sp=strict?strict_control.setup:d->control_td[0];
        const struct xhci_trb *setup=(void *)(uintptr_t)sp;
        unsigned type=setup->parameter_low&255,request=(setup->parameter_low>>8)&255;
        unsigned selector=(setup->parameter_low>>24)&255,length=setup->parameter_high>>16;
        uint64_t ptr=strict?strict_control.status:d->control_td[d->control_td_count-1];
        if(!strict)assert(type==0 && request==USB_REQ_SET_CONFIGURATION && length==0);
        else {
            assert(length==34 && ((type==0xa1 && request==0x81 && selector==1) ||
                (type==0x21 && request==1 && (selector==1 || selector==2))));
            if(type==0xa1 && uvc_model.controls==2) {
                uint8_t *b=d->descriptor_buffer;b[2]=1;b[3]=1;
                b[4]=0x15;b[5]=0x16;b[6]=5;b[7]=0; /* 333333 */
                b[18]=0;b[19]=0x10;b[20]=b[21]=0; /* 4096 */
                b[22]=0;b[23]=1;b[24]=b[25]=0; /* 256 */
            }
            uvc_model.controls++;
        }
        xhci.event_ring[at]=(struct xhci_trb){.parameter_low=ptr,.parameter_high=ptr>>32,
            .status=1u<<24,.control=cycle|(XHCI_TRB_TYPE_TRANSFER_EVENT<<10)|(1u<<16)|(1u<<24)};
        return;
    }
    if(value==d->bulk_dci && d->bulk_pending) {
        uvc_model.bulk_requests++;
        if(uvc_model.fault==2)return; /* Timed-out DMA remains owned until Disable Slot. */
        size_t data=0;uint8_t flags=0;
        if(!uvc_model.payloads)flags=2; /* Initial partial frame ends. */
        else {
            flags=1;
            data=uvc_model.length-uvc_model.offset;if(data>254)data=254;
            memcpy(d->bulk_buffer+2,uvc_model.jpeg+uvc_model.offset,data);uvc_model.offset+=data;
            if(uvc_model.offset==uvc_model.length && uvc_model.fault!=1)flags|=2;
        }
        d->bulk_buffer[0]=2;d->bulk_buffer[1]=flags;uvc_model.payloads++;
        if(flags&2)uvc_model.eofs++;
        uint64_t ptr=d->bulk_trb;unsigned used=(unsigned)data+2;
        xhci.event_ring[at]=(struct xhci_trb){.parameter_low=ptr,.parameter_high=ptr>>32,
            .status=((used<256?13u:1u)<<24)|(256-used),
            .control=cycle|(XHCI_TRB_TYPE_TRANSFER_EVENT<<10)|((uint32_t)value<<16)|(1u<<24)};
    }
}
static bool uvc_export_capture(void *ctx,uint8_t *frame,size_t cap,size_t *length) {
    assert(ctx==&uvc_model);return xhci_uvc_capture_once(frame,cap,32,length);
}
static bool uvc_export_retired(void *ctx) {
    assert(ctx==&uvc_model);return xhci_uvc_status()==XHCI_UVC_FINISHED && xhci.devices[0].slot_disabled;
}
static bool uvc_export_save(void *ctx,const char *path,const uint8_t *frame,size_t length) {
    assert(ctx==&uvc_model && !strcmp(path,"/work/capture.jpg"));
    assert(xhci.devices[0].slot_disabled && xhci.dcbaa[1]==0 && !test_io_active);
    assert(length==uvc_model.length && !memcmp(frame,uvc_model.jpeg,length));
    FILE *f=fopen(uvc_model.output,"wb");assert(f);
    bool ok=fwrite(frame,1,length,f)==length && fclose(f)==0;uvc_model.saves++;return ok;
}
static void test_uvc_capture(const char *input,const char *directory) {
    FILE *f=fopen(input,"rb");assert(f);static uint8_t image[4096],frame[4096];
    size_t size=fread(image,1,sizeof(image),f);assert(!ferror(f) && feof(f));fclose(f);
    assert(size>=4 && size<4096 && image[0]==0xff && image[1]==0xd8 && image[size-2]==0xff && image[size-1]==0xd9);
    char output[1024];int path_length=snprintf(output,sizeof(output),"%s/capture.jpg",directory);
    assert(path_length>0 && (size_t)path_length<sizeof(output));
    const struct camera_export_ops ops={uvc_export_capture,uvc_export_retired,uvc_export_save};
    FILE *existing=fopen(output,"rb");assert(!existing);
    for(unsigned run=0;run<4;run++) {
        unsigned fault=(run+1)%4;
        struct xhci_device *d=control_fixture();static uint64_t dcbaa[256];memset(dcbaa,0,sizeof(dcbaa));
        memset(&xhci_uvc,0,sizeof(xhci_uvc));xhci.dcbaa=dcbaa;xhci.port_count=2;xhci.event_ring_phys=(uint64_t)xhci.event_ring;
        xhci_init_attempted=false;d->speed=3;d->configuration_count=1;dcbaa[1]=d->output_context_phys;
        memcpy(d->descriptor_buffer,uvc_adapter_desc,sizeof(uvc_adapter_desc));d->descriptor_buffer[2]=sizeof(uvc_adapter_desc);
        for(size_t off=9;off<sizeof(uvc_adapter_desc);off+=d->descriptor_buffer[off]) {
            uint8_t *q=d->descriptor_buffer+off;
            if(q[1]==0x24 && q[2]==7) {q[5]=32;q[6]=0;q[7]=24;q[8]=0;}
        }
        /* Preserve a separately owned sibling slot across terminal camera retirement. */
        xhci.devices[1]=(struct xhci_device){.present=true,.slot_id=2,.port_id=2,.configured=true};dcbaa[2]=0x1234000;
        *(uint32_t *)(registers+xhci.op_base+XHCI_OP_PORTS+16)=XHCI_PORTSC_CCS|XHCI_PORTSC_PED;
        assert(xhci_uvc_probe_enable() && xhci_uvc_admit(d,sizeof(uvc_adapter_desc)));
        uvc_model=(struct uvc_capture_model){.jpeg=image,.length=size,.output=output,.fault=fault};
        native_boundary_mmio_hook=uvc_capture_mmio;test_io_gate_allowed=true;test_io_active=false;test_time=0;test_time_step=1000;
        memset(frame,0xcc,sizeof(frame));size_t n=99;
        enum camera_export_result r=camera_export_capture(&ops,&uvc_model,"/work/capture.jpg",frame,sizeof(frame),&n);
        native_boundary_mmio_hook=NULL;test_io_gate_allowed=false;
        assert(!test_io_active && xhci.devices[1].configured && !xhci.devices[1].removed && dcbaa[2]==0x1234000 && !freed);
        assert(uvc_model.controls==4 && uvc_model.configures==1 && uvc_model.disables==1 && uvc_model.commands==2);
        assert(uvc_model.bulk_requests>0 && d->bulk_buffer_phys && d->bulk_ep[1].ring_phys);
        if(!fault) {
            assert(r==CAMERA_EXPORT_OK && n==size && uvc_model.saves==1 && uvc_model.controls==4 && uvc_model.payloads>2);
            assert(d->slot_disabled && !dcbaa[1] && d->bulk_buffer_phys && d->bulk_ep[1].ring_phys);
            assert(!xhci_uvc_capture_once(frame,sizeof(frame),32,&n));
        } else {
            assert(r==CAMERA_EXPORT_CAPTURE_FAILED && n==0 && uvc_model.saves==0);
            FILE *absent=fopen(output,"rb");assert(!absent);
            if(fault==1)assert(uvc_model.bulk_requests==32 && uvc_model.payloads==32 && uvc_model.eofs==1 && uvc_model.offset==size);
            if(fault==2)assert(uvc_model.bulk_requests==1 && !uvc_model.payloads && d->bulk_failed);
            if(fault==3)assert(xhci_uvc_status()==XHCI_UVC_HELD && !d->slot_disabled &&
                dcbaa[1]==d->output_context_phys && uvc_model.offset==size && uvc_model.eofs==2 && !memcmp(frame,image,size));
            else assert(d->slot_disabled && !dcbaa[1]);
        }
        printf("xhci-uvc-capture: case=%u result=%u bytes=%zu payloads=%u saves=%u retired=%u held=%u sibling=1 controls=%u configure=%u disable=%u bulk=%u eofs=%u\n",
            fault,(unsigned)r,n,uvc_model.payloads,uvc_model.saves,d->slot_disabled,xhci_uvc_status()==XHCI_UVC_HELD,
            uvc_model.controls,uvc_model.configures,uvc_model.disables,uvc_model.bulk_requests,uvc_model.eofs);
    }
}

#endif /* SRVROS_UVC_CAPTURE_HOST_TEST */
