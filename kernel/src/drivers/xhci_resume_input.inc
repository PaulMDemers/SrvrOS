/* Resume the internal top case independently of Bluetooth and the SD
 * reader. Neither of those links is needed to use the recovered disk.
 * The disposable VM supplies a keyboard after wake on a spare USB2 port. */
static bool sleep_input_identity(const struct xhci_device *d,uint16_t n,bool air) {
    if(!d->addressed || d->parent_slot_id || d->slot_disabled || d->removed ||
       n<9 || n>PMM_FRAME_SIZE || !d->descriptor_buffer)return false;
    if(!air)return d->vendor_id==0x0627 && d->product_id==1;
    return d->port_id==5 && d->speed==1 && d->vendor_id==0x05ac && d->product_id==0x0291 &&
        n==sleep_input.length && bytes_equal(d->workspace_descriptor,sleep_input.descriptor,18) &&
        bytes_equal(d->descriptor_buffer,sleep_input.config,n);
}

static unsigned fixture_input_port(unsigned disk) {
    console_write("q35-s3-input: attach keyboard\n");
    for(unsigned wait=0;wait<500;wait++) {
        unsigned found=0;
        for(unsigned i=0;i<xhci.port_count;i++) {
            if(i+1==disk || !(op_read32(port_offset(i))&XHCI_PORTSC_CCS))continue;
            if(found)return 0;
            found=i+1;
        }
        if(found)return found;
        if(!timer_delay_us(10000))break;
    }
    return 0;
}

static bool resume_keyboard(struct xhci_device **out,bool air,struct block_device *mounted) {
    struct xhci_device *disk=sleep_input.disk;
    if(!disk || !disk->present || !disk->storage.block || !sleep_idle_check(disk->storage.block,NULL,mounted) ||
       !xhci.operational || xhci.addressed_devices!=1 || xhci.hid_keyboards ||
       xhci.hid_mice || sleep_private || sleep_input.attempted)return false;
    sleep_input.attempted=true;
    unsigned port=air ? 5 : fixture_input_port(disk->port_id);
    if(!port || port>xhci.port_count || port==disk->port_id)return false;
    unsigned i=port-1;
    xhci.ports[i].reset_attempts=0;
    reset_selected_ports(NULL,port);
    uint8_t speed=port_speed(xhci.ports[i].portsc);
    if((air ? speed!=1 : (speed!=1 && speed!=3)) || !(xhci.ports[i].portsc&XHCI_PORTSC_PED) ||
       (!xhci.ports[i].reset_attempts && !reset_port(i)) || !workspace_port_check(i,false))return false;
    struct xhci_device *d=allocate_device_record();
    if(!d)return false;
    *d=(struct xhci_device){.present=true,.hotplug_managed=true,.port_id=port,.speed=speed,
        .ep0_max_packet=default_ep0_packet_for_speed(speed),.slot_type=root_port_slot_type(port)};
    uint16_t n=0;
    uint8_t configuration=0;
    if(!read_device_descriptors(d,&n) || !sleep_input_identity(d,n,air) ||
       !parse_hid_input_config(d,n,&configuration) || !d->hid_keyboard ||
       !configure_hid_device(d,n,configuration) || !d->interrupt_ready ||
       (air && (!d->trackpad.candidate || !d->trackpad.ready)) ||
       device_removed(d) || device_removed(disk))return false;
    submit_interrupt_poll(d);
    if(air)submit_trackpad_poll(d);
    if(!d->interrupt_pending || (air && !d->trackpad.pending))return false;
    *out=d;
    return true;
}

static bool resume_input(struct block_device *mounted) {
    uint64_t flags=event_irq_save();
    bool air=xhci.pci && xhci.pci->vendor_id==0x8086;
    struct xhci_device *input=NULL;
    bool owner=air ? (trackpad_pointer_enabled && air_arena && air72_usb_owner(xhci.pci,true) && sleep_input.length) :
        (xhci.pci && xhci.pci->vendor_id==0x1b36 && xhci.pci->device_id==0xd);
    bool ok=owner && resume_keyboard(&input,air,mounted);
    if(ok) {
        xhci_poll_worker_started=scheduler_spawn_io_service("xhci-hid",xhci_poll_worker,0,xhci_io_service_ready);
        ok=xhci_poll_worker_started;
    }
    event_irq_restore(flags);
    if(!ok || air)return ok;
    /* Only the VM has a cooperating QMP input source. Require both
     * transitions through the regular polling and HID paths. */
    console_write("q35-s3-input: keyboard ready\n");
    uint64_t start=timer_monotonic_us(),tick=timer_ticks();
    do {
        scheduler_yield();
        flags=event_irq_save();
        bool received=input->hid_reports>=2 && !input->interrupt_failed &&
            !input->interrupt_errors && input->interrupt_pending && !input->keyboard_state.repeat_usage;
        event_irq_restore(flags);
        if(received)return true;
    } while(timer_monotonic_us()-start<5000000);
    console_printf("q35-s3-input: timeout ticks=%u reports=%u errors=%u pending=%u\n",
        timer_ticks()-tick,input->hid_reports,input->interrupt_errors,(uint64_t)input->interrupt_pending);
    return false;
}

bool xhci_resume_input(void) { return resume_input(NULL); }

bool xhci_resume_home_input(struct block_device *mounted_parent) {
    return mounted_parent && resume_input(mounted_parent);
}
