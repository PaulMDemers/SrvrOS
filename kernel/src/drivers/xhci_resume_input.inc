#include <srvros/workspace.h>

/* Preserve the original configuration before class requests reuse the
 * descriptor buffer. The mounted disk and the deferred devices keep
 * their slots until the existing controller-wide sleep transaction. */
bool xhci_air72_start_input(void) {
    uint64_t flags=event_irq_save();
    struct xhci_device *disk=NULL,*d=NULL,*lan=NULL;
    bool ok=false;
    if(!air_arena || !air72_reset_armed || air72_reset_attempted || !trackpad_pointer_enabled ||
       !air72_usb_owner(xhci.pci,true) || air_input.device || sleep_input.length ||
       xhci.hid_keyboards || xhci.hid_mice || xhci.worker_retired)goto done;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        struct xhci_device *candidate=&xhci.devices[i];
        if(!candidate->present)continue;
        if(candidate->storage.block)disk=candidate;
        if(candidate->port_id==5)d=candidate;
        if(candidate->port_id==12 && !candidate->storage.block)lan=candidate;
    }
    if(lan && !sleep_deferred_lan(lan,disk))goto done;
    air_input.deferred_lan=lan;
    air_had_lan=lan!=NULL;
    if(!disk || !d || !workspace_references_disk(disk->storage.block) ||
       !sleep_idle_check(disk->storage.block,NULL,disk->storage.block) ||
       !sleep_topology(disk,XHCI_SLEEP_AIR72,0) || !sleep_capture_input())goto done;
    console_printf("xhci-air72: lan_port=%u deferred=%u\n",(uint64_t)(lan?lan->port_id:0),(uint64_t)(lan!=NULL));
    uint8_t configuration=0;
    if(!parse_hid_input_config(d,sleep_input.length,&configuration) || !d->hid_keyboard ||
       d->interrupt_dci!=5 || !configure_hid_device(d,sleep_input.length,configuration) ||
       !d->interrupt_ready || !d->trackpad.ready || d->trackpad.dci!=7 ||
       device_removed(d) || device_removed(disk))goto done;
    submit_interrupt_poll(d);
    submit_trackpad_poll(d);
    if(!d->interrupt_pending || !d->trackpad.pending)goto done;
    air_input.device=d;
    xhci_poll_worker_started=scheduler_spawn_io_service("xhci-hid",xhci_poll_worker,0,xhci_io_service_ready);
    ok=xhci_poll_worker_started;
done:
    event_irq_restore(flags);
    return ok;
}

/* A Stop Endpoint command completion plus the Stopped context fences
 * the transfer even when there was no transfer event. Keep both old rings
 * pinned. Never let a failed second stop admit the slot to sleep_idle. */
static bool air_input_stop(struct xhci_device *d) {
    if(!d || d!=air_input.device || !air_input.retire || air_input.stopping ||
       xhci_poll_worker_started || xhci.poll_users || xhci.sync_users || xhci.stopping ||
       xhci.command_pending || xhci.command_failed || xhci.storage_sync_owner ||
       !d->present || d->removed || d->slot_disabled || !d->output_context ||
       !d->hid_keyboard || !d->interrupt_ready || !d->trackpad.ready ||
       d->interrupt_dci!=5 || d->trackpad.dci!=7 || d->interrupt_errors ||
       d->trackpad.errors || d->trackpad.malformed || !d->interrupt_pending ||
       !d->trackpad.pending || d->control_pending || d->control_failed)return false;
    air_input.stopping=true;
    d->interrupt_ready=false;
    d->trackpad.ready=false;
    if(!sleep_stop_endpoint(d,7) || !sleep_stop_endpoint(d,5))return false;
    d->trackpad.pending=d->interrupt_pending=false;
    cancel_hid_input(d);
    cancel_trackpad_pointer(&d->trackpad);
    air_input.parked=true;
    return air_input_stopped(d);
}

bool xhci_air72_park_input(void) {
    uint64_t flags=event_irq_save();
    struct xhci_device *d=air_input.device;
    bool ok=d && scheduler_home_held() && !air_input.retire && air_arena && air72_usb_owner(xhci.pci,true) &&
        xhci_poll_worker_started && !hotplug_enabled && !scheduler_io_active();
    if(ok)air_input.retire=true;
    event_irq_restore(flags);
    if(!ok)return false;
    uint64_t start=timer_monotonic_us();
    do {
        scheduler_yield();
        flags=event_irq_save();
        bool closed=!xhci_poll_worker_started;
        if(closed) {
            ok=air72_usb_owner(xhci.pci,true) && !scheduler_io_active() && air_input_stop(d);
            event_irq_restore(flags);
            console_printf("air72-input-park: worker=1 stopped=%u keyboard=%u trackpad=%u\n",
                (uint64_t)ok,d->hid_reports,d->trackpad.reports);
            return ok;
        }
        event_irq_restore(flags);
    } while(timer_monotonic_us()-start<500000);
    return false;
}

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

/* Only the fresh disk and top case have slots after HCRST. Do not
 * reuse any old device record to account for unaddressed root links. */
static bool air_adopt_input(struct xhci_device *d) {
    struct xhci_device *disk=sleep_input.disk;
    if(!workspace_only || !sleep_input.attempted || !disk || disk==d || !disk->present ||
       !disk->addressed || !disk->storage.block || disk->slot_disabled || disk->removed ||
       !d || !d->present || !d->addressed || !d->configured || d->removed || d->slot_disabled ||
       d->port_id!=5 || d->speed!=1 || d->parent_slot_id || d->vendor_id!=0x05ac ||
       d->product_id!=0x0291 || !d->hid_keyboard || !d->interrupt_pending || !d->trackpad.pending ||
       d->interrupt_dci!=5 || d->trackpad.dci!=7 || xhci.port_count!=15 ||
       xhci.addressed_devices!=2 || xhci.configured_devices!=2 || xhci.enable_slot_completions!=2 ||
       air_input.device || air_input.deferred_lan || air_input.retire || air_input.stopping ||
       air_input.parked || xhci_poll_worker_started || !xhci.dcbaa ||
       !d->slot_id || d->slot_id>xhci.max_slots || !disk->slot_id || disk->slot_id>xhci.max_slots ||
       disk->slot_id==d->slot_id || !d->output_context_phys || !disk->output_context_phys ||
       xhci.dcbaa[d->slot_id]!=d->output_context_phys ||
       xhci.dcbaa[disk->slot_id]!=disk->output_context_phys)return false;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++)
        if(xhci.devices[i].present && &xhci.devices[i]!=disk && &xhci.devices[i]!=d)return false;
    air_input.device=d;
    air_recovered=true;
    return true;
}

static void air_report_links(void) {
    uint32_t connected=0,enabled=0;
    for(unsigned i=0;i<xhci.port_count;i++) {
        uint32_t state=op_read32(port_offset(i));
        if(state&XHCI_PORTSC_CCS)connected|=1u<<i;
        if(state&XHCI_PORTSC_PED)enabled|=1u<<i;
        if((state&XHCI_PORTSC_CCS) || i==2 || i==11 || i==13)
            console_printf("air72-resume-port: port=%u state=%x\n",(uint64_t)i+1,(uint64_t)state);
    }
    console_printf("air72-resume-usb: slots=2 disk=%u input=5 connected=%x enabled=%x\n",
        (uint64_t)sleep_input.disk->port_id,(uint64_t)connected,(uint64_t)enabled);
}

static bool resume_input(struct block_device *mounted) {
    uint64_t flags=event_irq_save();
    bool air=xhci.pci && xhci.pci->vendor_id==0x8086;
    struct xhci_device *input=NULL;
    bool owner=air ? (trackpad_pointer_enabled && air_arena && air72_usb_owner(xhci.pci,true) && sleep_input.length) :
        (xhci.pci && xhci.pci->vendor_id==0x1b36 && xhci.pci->device_id==0xd);
    bool ok=owner && resume_keyboard(&input,air,mounted);
    if(ok && air) {
        ok=air_adopt_input(input);
        if(ok)air_report_links();
    }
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
