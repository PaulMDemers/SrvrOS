/* Single direct disk only. Keep the pre-sleep descriptor bytes outside
 * retired DMA pages. No mounted filesystem or second disk registration. */
static struct sleep_disk_source {
    struct xhci_device *old;
    struct xhci_sleep_ops ops;
    struct sleep_serial serial;
    uint8_t sector[512],descriptor[18],config[PMM_FRAME_SIZE];
    uint16_t length;
    uint8_t port,speed;
} sleep_source;

static struct {
    uint8_t descriptor[18],config[PMM_FRAME_SIZE];
    uint16_t length;
    bool attempted;
    struct xhci_device *disk;
} sleep_input;

/* The old DMA buffers may be overwritten when a free record is reused.
 * Save the identity before stopping EP0, never after controller reset. */
static bool sleep_capture_input(void) {
    const struct xhci_device *input=NULL;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        const struct xhci_device *d=&xhci.devices[i];
        if(!d->present || d->port_id!=5)continue;
        if(input || d->parent_slot_id || !d->addressed || d->configured || d->speed!=1 ||
           d->vendor_id!=0x05ac || d->product_id!=0x0291 || !d->descriptor_buffer ||
           d->workspace_config_length<9 || d->workspace_config_length>PMM_FRAME_SIZE)return false;
        input=d;
    }
    if(!input)return false;
    sleep_input.length=input->workspace_config_length;
    copy_bytes(sleep_input.descriptor,input->workspace_descriptor,18);
    copy_bytes(sleep_input.config,input->descriptor_buffer,sleep_input.length);
    return true;
}

static bool sleep_capture_disk(struct xhci_device *d,const struct sleep_serial *serial,const uint8_t *before) {
    unsigned n=d->workspace_config_length;
    if(sleep_source.old || !workspace_only || !d->present || !d->addressed || d->parent_slot_id ||
       !d->storage.block || !d->descriptor_buffer || n<9 || n>PMM_FRAME_SIZE ||
       !sleep_serial_equal(serial,serial))return false;
    sleep_source.port=d->port_id;
    sleep_source.speed=d->speed;
    sleep_source.length=n;
    copy_bytes(sleep_source.config,d->descriptor_buffer,n);
    copy_bytes(sleep_source.descriptor,d->workspace_descriptor,18);
    copy_bytes(sleep_source.serial.data,serial->data,serial->data[0]);
    copy_bytes(sleep_source.sector,before,512);
    sleep_source.old=d;
    return true;
}

static bool sleep_select_disk_port(unsigned port,uint8_t speed) {
    if(!port || port>xhci.port_count || port>XHCI_MAX_PORTS || (speed!=3 && speed!=4))return false;
    unsigned i=port-1;
    struct xhci_port_state *p=&xhci.ports[i];
    p->reset_attempts=0;
    reset_selected_ports(NULL,port);
    return (p->portsc&XHCI_PORTSC_PED) && port_speed(p->portsc)==speed &&
        (p->reset_attempts || reset_port(i)) && workspace_port_check(i,false);
}

static enum xhci_air72_command_result sleep_read_disk(struct sleep_disk_source *src,
        struct xhci_device *fresh,bool q35) {
    uint16_t n=0;
    if(!read_device_descriptors(fresh,&n))return XHCI_AIR_DESCRIPTOR;
    struct sleep_serial actual;
    if(n!=src->length || !bytes_equal(src->descriptor,fresh->workspace_descriptor,18) ||
       !bytes_equal(src->config,fresh->descriptor_buffer,n) || !parse_storage_config(fresh,n) ||
       !sleep_read_serial(fresh,&actual) || !sleep_serial_equal(&src->serial,&actual) ||
       !sleep_port_at(fresh,0))return XHCI_AIR_SERIAL;
    if(!set_configuration(fresh,fresh->configuration_value) || !configure_bulk_endpoints(fresh) ||
       (!q35 && (sleep_used!=SLEEP_DISK_PAGES || !sleep_air_disk(fresh))))return XHCI_AIR_ENDPOINTS;
    fresh->configured=fresh->configuration_counted=true;
    xhci.configured_devices++;
    struct usb_storage *old=&src->old->storage,*next=&fresh->storage;
    if(q35) {
        /* The disposable VM owns exactly one attached device. */
        for(unsigned i=0;i<xhci.port_count;i++)
            if(i+1!=src->port && (op_read32(port_offset(i))&XHCI_PORTSC_CCS))return XHCI_AIR_LINK;
    }
    next->diagnose=storage_bulk_diagnostics;
    next->transfer_timing=storage_bulk_timing;
    /* Reuse the existing read-only block and partition views. No new
     * devices or hot-plug callbacks. Keep the binding private until the receipt and final checks pass. */
    if(!usb_storage_resume_readonly(old,next,fresh,storage_bulk_transfer,src->sector))return XHCI_AIR_MEDIA;
    if(!usb_storage_inspect_readonly(next,src->ops.inspect,true))return XHCI_AIR_WORKSPACE;
    bool saved=sleep_port_at(fresh,0) && !fresh->bulk_failed && !fresh->bulk_pending &&
        !xhci.command_failed && !xhci.command_pending && !xhci.sync_users &&
        !scheduler_io_active() && src->ops.record(next->block);
    if(!saved) {
        if(!usb_storage_retire(next) || !next->retired || next->bulk || !next->block ||
           next->block->private_data || next->block->write || next->block->flush)return XHCI_AIR_FINAL;
    }
    if(!saved)return XHCI_AIR_RECEIPT;
    if(!sleep_port_at(fresh,0) || fresh->bulk_failed || fresh->bulk_pending || fresh->control_failed ||
       fresh->control_pending || xhci.sync_users || xhci.storage_sync_owner || xhci.command_pending ||
       xhci.command_failed || xhci.command_pointer_mismatches || xhci.addressed_devices!=1 ||
       xhci.configured_devices!=1 || xhci.enable_slot_completions!=1)return XHCI_AIR_FINAL;
    return XHCI_AIR_DONE;
}

/* A fresh slot is the sole candidate for publication on both platforms.
 * The Air must use its reserved arena even when returning to normal I/O. */
static enum xhci_air72_command_result sleep_recover_disk(struct sleep_disk_source *src,
        uint64_t pool,struct xhci_device **out) {
    struct xhci_device *old=src->old;
    bool q35=xhci.pci && xhci.pci->vendor_id==0x1b36;
    if(!out || !old || !src->ops.inspect || !src->ops.record || !workspace_only || !xhci.pci || sleep_private || xhci.operational || scheduler_io_active() ||
       xhci.command_pending || xhci.command_failed || xhci.sync_users || xhci.storage_sync_owner ||
       xhci_poll_worker_started || hotplug_enabled || !old->present || !old->storage.block ||
       old->storage.block->private_data!=&old->storage || old->storage.block->write || old->storage.block->flush ||
       old->port_id!=src->port || old->speed!=src->speed || old->parent_slot_id ||
       (q35 ? pool!=0 : (xhci.pci->vendor_id!=0x8086 || !pool || !sleep_air_disk(old))))
        return XHCI_AIR_LINK;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++)
        if(xhci.devices[i].present)xhci.devices[i].slot_disabled=true;
    xhci.configured_devices=xhci.addressed_devices=xhci.enable_slot_completions=0;
    xhci.ports_reset=xhci.ports_enabled=0;
    struct xhci_device *fresh=allocate_device_record();
    if(!fresh)return XHCI_AIR_DESCRIPTOR;
    *fresh=(struct xhci_device){.present=true,.hotplug_managed=true,.port_id=src->port,
        .speed=src->speed,.ep0_max_packet=default_ep0_packet_for_speed(src->speed),
        .slot_type=root_port_slot_type(src->port)};
    sleep_pool=pool;
    sleep_used=0;
    sleep_private=fresh;
    enum xhci_air72_command_result result=XHCI_AIR_LINK;
    if(sleep_select_disk_port(src->port,src->speed) && sleep_port_at(old,0))
        result=sleep_read_disk(src,fresh,q35);
    sleep_private=NULL;
    sleep_pool=0;
    if(result==XHCI_AIR_DONE)*out=fresh;
    return result;
}

/* HCRST invalidated every old slot. No HID, polling or hotplug worker
 * exists under the storage-only owner. Retain old DMA, but remove stale
 * slot IDs from normal completion lookup before switching dispatch on. */
static bool sleep_adopt_disk(struct xhci_device *fresh) {
    struct xhci_device *old=sleep_source.old;
    if(!old || !fresh || old==fresh || !old->slot_disabled || !old->present ||
       !fresh->present || fresh->slot_disabled || !fresh->storage.block ||
       fresh->storage.block->private_data!=&fresh->storage || sleep_private ||
       xhci.operational || !workspace_only || hotplug_enabled || xhci_poll_worker_started)return false;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        struct xhci_device *d=&xhci.devices[i];
        if(d!=fresh && d->present && !d->slot_disabled)return false;
    }
    if(air_input.device) {
        if(!air_input.parked || !air_input.device->slot_disabled || xhci.hid_keyboards!=1)return false;
        xhci.hid_keyboards=0;
        zero_bytes(&air_input,sizeof air_input);
    }
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++)
        if(&xhci.devices[i]!=fresh)xhci.devices[i].present=false;
    if(!sleep_idle(fresh->storage.block))return false;
    sleep_input.disk=fresh;
    fresh->stage="storage-ready";
    xhci.operational=true;
    return true;
}
