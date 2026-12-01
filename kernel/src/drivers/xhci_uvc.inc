/* Opt-in, one-shot UVC bulk camera. Camera DMA and slot records are retained
 * after Disable Slot; this path never recycles or re-enumerates them. */
static struct {
    bool enabled,ambiguous,attempted,held;
    struct xhci_device *device;
    struct usb_uvc_profile profile;
    uint8_t payload[PMM_FRAME_SIZE];
} xhci_uvc;

bool xhci_uvc_probe_enable(void) {
    if(xhci_init_attempted || xhci_uvc.enabled) return false;
    xhci_uvc.enabled=true;return true;
}
/* Refuse composite devices, hubs and superspeed companion requirements. */
static bool xhci_uvc_admit(struct xhci_device *d,uint16_t n) {
    if(!xhci_uvc.enabled || d->speed!=3 || d->parent_slot_id || d->configuration_count!=1 ||
       n<9 || d->descriptor_buffer[4]!=2) return false;
    struct usb_uvc_profile p;
    if(!usb_uvc_parse(d->descriptor_buffer,n,&p) || p.packet_size!=512) return false;
    unsigned interfaces=0;
    for(unsigned off=9;off<n;) {
        const uint8_t *q=d->descriptor_buffer+off;unsigned len=q[0];
        if(len<2 || len>n-off)return false;
        if(q[1]==4) {
            if(len<9 || q[3]!=0 || q[5]!=14 ||
               !((q[2]==p.control_interface && q[6]==1) || (q[2]==p.stream_interface && q[6]==2)))return false;
            interfaces++;
        }
        off+=len;
    }
    if(interfaces!=2 || p.control_interface==p.stream_interface) return false;
    if(xhci_uvc.device) { xhci_uvc.ambiguous=true;return false; }
    xhci_uvc.device=d;xhci_uvc.profile=p;d->uvc_candidate=true;d->stage="uvc-candidate";return true;
}
static bool xhci_uvc_control(void *ctx,uint8_t type,uint8_t req,uint8_t sel,uint8_t iface,uint8_t data[34]) {
    struct xhci_device *d=ctx;bool in=(type&0x80)!=0;
    if(d!=xhci_uvc.device || iface!=xhci_uvc.profile.stream_interface ||
       !((type==0xa1 && req==0x81 && sel==1) || (type==0x21 && req==1 && (sel==1 || sel==2))))return false;
    if(!in)copy_bytes(d->descriptor_buffer,data,34);
    struct usb_setup_packet setup={.request_type=type,.request=req,.value=(uint16_t)sel<<8,.index=iface,.length=34};
    int actual=-1;
    if(!control_transfer_internal(d,&setup,d->descriptor_buffer_phys,34,in,&actual) || actual!=34)return false;
    if(in)copy_bytes(data,d->descriptor_buffer,34);
    return true;
}
static bool xhci_uvc_start_endpoint(void *ctx,uint8_t address,uint16_t packet) {
    struct xhci_device *d=ctx;
    if(d!=xhci_uvc.device || address!=xhci_uvc.profile.endpoint || packet!=512 || d->bulk_ep[1].ring || d->bulk_buffer)return false;
    void *virt;struct xhci_bulk_endpoint *ep=&d->bulk_ep[1];
    ep->dci=endpoint_dci(address);ep->packet=packet;
    if(!alloc_frame_zero(&ep->ring_phys,&virt))return false;
    ep->ring=virt;ep->cycle=true;write_link_trb(ep->ring,ep->ring_phys,true);
    if(!alloc_frame_zero(&d->bulk_buffer_phys,&virt))return false;
    d->bulk_buffer=virt;
    zero_bytes(d->input_context,PMM_FRAME_SIZE);
    context_write32(d->input_context,0,1,1u|(1u<<ep->dci));
    uint32_t slot0=context_read32(d->output_context,0,0);
    context_write32(d->input_context,1,0,(slot0&~(31u<<27))|((uint32_t)ep->dci<<27));
    for(unsigned i=1;i<3;i++)context_write32(d->input_context,1,i,context_read32(d->output_context,0,i));
    uint64_t idx=ep->dci+1;
    context_write32(d->input_context,idx,1,(3u<<1)|(6u<<3)|((uint32_t)packet<<16));
    context_write32(d->input_context,idx,2,(uint32_t)(ep->ring_phys|1));
    context_write32(d->input_context,idx,3,(uint32_t)(ep->ring_phys>>32));
    context_write32(d->input_context,idx,4,4096);
    struct xhci_trb cmd={.parameter_low=(uint32_t)d->input_context_phys,
        .parameter_high=(uint32_t)(d->input_context_phys>>32),
        .control=(XHCI_TRB_TYPE_CONFIGURE_ENDPOINT<<10)|((uint32_t)d->slot_id<<24)};
    return submit_command_trb(&cmd,XHCI_TRB_TYPE_CONFIGURE_ENDPOINT,0);
}
static bool xhci_uvc_read(void *ctx,uint8_t *buffer,size_t cap,size_t *actual) {
    if(cap>PMM_FRAME_SIZE)return false;
    uint32_t got=0;
    if(!storage_bulk_transfer(ctx,true,buffer,(uint32_t)cap,&got))return false;
    *actual=got;return true;
}
static bool xhci_uvc_retire(void *ctx) {
    struct xhci_device *d=ctx;
    if(d!=xhci_uvc.device)return false;
    bool ok=xhci_retire_slot(d->slot_id) && d->slot_disabled && !xhci.dcbaa[d->slot_id];
    if(!ok)xhci_uvc.held=true;
    return ok;
}
enum xhci_uvc_status xhci_uvc_status(void) {
    if(xhci_uvc.held)return XHCI_UVC_HELD;
    if(xhci_uvc.ambiguous)return XHCI_UVC_AMBIGUOUS;
    if(xhci_uvc.attempted)return XHCI_UVC_FINISHED;
    if(xhci_uvc.device)return XHCI_UVC_READY;
    return XHCI_UVC_ABSENT;
}
bool xhci_uvc_capture_once(uint8_t *frame,size_t capacity,unsigned max_payloads,size_t *actual) {
    uint64_t flags=event_irq_save();
    struct xhci_device *d=xhci_uvc.device;
    if(!frame || !actual || !capacity || !max_payloads || max_payloads>32 || !d ||
       xhci_uvc.ambiguous || xhci_uvc.attempted || xhci_uvc.held || !xhci.operational ||
       xhci.stopping || !xhci.controller_owned || device_removed(d) || xhci.sync_users ||
       xhci.poll_users || xhci.diagnostic_users || xhci.command_pending || xhci.command_failed ||
       strict_control.device || scheduler_io_active() || !scheduler_io_begin()) {
        event_irq_restore(flags);return false;
    }
    xhci_uvc.attempted=true;event_irq_restore(flags);
    struct usb_uvc_transport t={d,xhci_uvc_control,xhci_uvc_start_endpoint,xhci_uvc_read,xhci_uvc_retire};
    struct usb_uvc_session session={0};size_t got=0;bool ok=false;
    if(set_configuration(d,xhci_uvc.profile.configuration) &&
       usb_uvc_start(&session,&xhci_uvc.profile,&t,sizeof(xhci_uvc.payload),capacity)) {
        ok=usb_uvc_capture(&session,xhci_uvc.payload,sizeof(xhci_uvc.payload),frame,capacity,max_payloads,&got);
    }
    bool retired=session.state==USB_UVC_IDLE ? (d->slot_disabled || xhci_uvc_retire(d)) : usb_uvc_stop(&session);
    if(!retired)xhci_uvc.held=true;
    scheduler_io_end();
    if(ok && retired) {*actual=got;return true;}
    return false;
}
