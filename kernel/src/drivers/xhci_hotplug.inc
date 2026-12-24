/* Runtime enumeration runs on a normal kernel thread. Event-ring consumers
 * only report changes. Never sleep in a transfer callback or reset the
 * shared controller to recover one port. */
#include <srvros/usb_media.h>
#include <srvros/workspace.h>

struct hotplug_port {
    uint64_t after;
    unsigned attempts;
    bool blocked;
};
static struct hotplug_port hot_ports[XHCI_MAX_PORTS];
static uint64_t keyboard_cycles, mouse_cycles;

static bool hotplug_child(const struct xhci_device *parent,unsigned port) {
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        struct xhci_device *d=&xhci.devices[i];
        if(!d->present)continue;
        if(!parent && d->port_id==port)return true;
        if(parent && d->parent_slot_id==parent->slot_id && (!port || d->hub_port_id==port))return true;
    }
    return false;
}

/* A successful Disable Slot is the retirement fence on this controller's
 * single interrupter. The command loop drains earlier events. Uncertain
 * completion, a referenced filesystem, or a foreign driver pins the record. */
static bool hotplug_retire(struct xhci_device *d) {
    if(!d->present || d->slot_disabled || d->network || d->wifi_probe_attempted ||
       d->uvc_candidate || d->tt_cleanup_owner || d->tt_cleanup_failed ||
       !d->hotplug_managed ||
       !device_removed(d))return false;
    if(d->hub_ports) {
        quarantine_subtree(d);
        if(hotplug_child(d,0))return false;
    }
    struct block_device *disk=d->storage.block;
    if(disk && (workspace_references_disk(disk) || !usb_media_remove(disk)))return false;
    if(d->slot_id && !xhci_retire_slot(d->slot_id))return false;
    if(disk && !block_release_removable(disk))return false;
    /* Exit logs are bounded tails. Repeat boot totals without recording
     * keys or pointer coordinates. A report alone does not prove both axes. */
    if(d->hid_keyboard && d->hid_reports)keyboard_cycles++;
    if(d->hid_mouse && d->mouse_directions==15)mouse_cycles++;
    console_printf("usb-hotplug: removed port=%u slot=%u keyboard_reports=%u mouse_reports=%u width=%u directions=%u\n",
        (uint64_t)d->port_id,(uint64_t)d->slot_id,d->hid_reports,d->mouse_reports,
        (uint64_t)d->mouse_layout.width,(uint64_t)d->mouse_directions);
    console_printf("usb-hotplug: totals safe=%u keyboards=%u mice_xy=%u\n",
        (uint64_t)usb_media_safe_removals(),keyboard_cycles,mouse_cycles);
    if(d->hid_counted) {
        if(d->hid_keyboard)xhci.hid_keyboards--;
        else if(d->hid_mouse)xhci.hid_mice--;
    }
    if(d->configuration_counted)xhci.configured_devices--;
    if(d->addressed)xhci.addressed_devices--;
    if(d->parent_slot_id)xhci.routed_devices--;
    if(d->hub_ports)xhci.hubs_seen--;
    unsigned budget=16;
    if(reclaim_device_pages(d,&budget))return false;
    zero_bytes(d,sizeof *d);
    return true;
}

static bool hotplug_root(unsigned i,uint64_t now) {
    struct hotplug_port *p=&hot_ports[i];
    if(hotplug_child(NULL,i+1))return false; /* includes dedicated Wi-Fi owners */
    uint32_t state=op_read32(port_offset(i));
    if(state==UINT32_MAX)return false;
    if(state&XHCI_PORTSC_CSC) {
        op_write32(port_offset(i),portsc_neutral(state)|XHCI_PORTSC_CSC);
        *p=(struct hotplug_port){.after=now+100000};
        return false;
    }
    if(!(state&XHCI_PORTSC_CCS)) {
        *p=(struct hotplug_port){0};
        return false;
    }
    if(p->blocked)return false;
    if(!p->after)p->after=now+100000;
    if(now<p->after || (state&XHCI_PORTSC_PR))return false;
    if(!drain_replacement_events())return false;
    if(!reset_port_mode(i,true)) {
        p->after=timer_monotonic_us()+200000;
        p->blocked=++p->attempts>=3;
        return true;
    }
    hotplug_enumerating=true;
    bool ok=enumerate_port(i);
    hotplug_enumerating=false;
    p->blocked=true;
    console_printf("usb-hotplug: port=%u attached=%u\n",(uint64_t)i+1,(uint64_t)ok);
    return true;
}

static bool hotplug_hub(struct xhci_device *hub,uint64_t now) {
    if(!hub->present || !hub->hub_insertions || hub->removed || hub->control_failed ||
       hub->control_pending || hub->tt_cleanup_owner || now<hub->hub_insert_after)return false;
    hub->hub_powering=false;
    for(unsigned port=1;port<=hub->hub_ports;port++) {
        if(!(hub->hub_insertions&(1u<<port)))continue;
        if(hotplug_child(hub,port)) {
            /* A file still holds the old volume. Keep polling sibling ports. */
            hub->hub_insert_after=now+100000;
            continue;
        }
        if(!drain_replacement_events() || hub->removed || hub->control_pending)return false;
        hub->hub_insertions&=~(1u<<port);
        console_printf("usb-hub: probe slot=%u port=%u at_us=%u\n",
            (uint64_t)hub->slot_id,(uint64_t)port,now);
        hotplug_enumerating=true;
        bool ok=enumerate_hub_port(hub,port);
        hotplug_enumerating=false;
        if(hub->control_failed)quarantine_subtree(hub);
        console_printf("usb-hotplug: hub=%u port=%u attached=%u\n",
            (uint64_t)hub->slot_id,(uint64_t)port,(uint64_t)ok);
        return true;
    }
    return false;
}

static void hotplug_step(void) {
    usb_media_service();
    /* Report once outside the interrupt path, even if the mouse stays in. */
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        struct xhci_device *d=&xhci.devices[i];
        if(!d->present || d->wheel_reported || d->wheel_directions!=3)continue;
        d->wheel_reported=true;
        console_printf("usb-hotplug: wheel slot=%u width=%u up=1 down=1\n",
            (uint64_t)d->slot_id,(uint64_t)d->mouse_layout.wheel.width);
    }
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++)
        if(hotplug_retire(&xhci.devices[i]))return;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        struct xhci_device *d=&xhci.devices[i];
        /* Workspace selection precedes the worker. In a bare monitor keep
         * boot disks available for manual mounts until Files or usbmedia
         * asks for them. Never adopt the active or parked workspace. */
        if(d->boot_media && (workspace_active() || usb_media_requested())) {
            d->boot_media=false;
            d->media_pending=!workspace_references_disk(d->storage.block);
        }
        if(d->media_pending && !d->removed && !d->retiring && !d->slot_disabled) {
            d->media_pending=false;
            usb_media_insert(d->storage.block);
            return;
        }
    }
    uint64_t now=timer_monotonic_us();
    for(unsigned i=0;i<xhci.port_count && i<XHCI_MAX_PORTS;i++)
        if(hotplug_root(i,now))return;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++)
        if(hotplug_hub(&xhci.devices[i],now))return;
}

static bool hotplug_finishing,hotplug_clean;
static void hotplug_worker(void *arg) {
    (void)arg;
    struct scheduler_wait_queue wait={0};
    for(;;) {
        uint64_t flags=event_irq_save();
        if(xhci.stopping || !xhci.operational) {event_irq_restore(flags);return;}
        if(!xhci_input_probe_active && !xhci.command_pending && !xhci.command_failed &&
           !xhci.sync_users && !xhci.poll_users && !xhci.diagnostic_users &&
           !strict_control.device && !scheduler_io_active() && scheduler_io_begin()) {
            if(hotplug_finishing) {
                /* One final snapshot per hub, outside the polling path.
                 * Distinguish an empty port from a stalled status worker. */
                for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
                    struct xhci_device *d=&xhci.devices[i];
                    if(d->present && d->hub_ports)
                        console_printf("usb-hub: slot=%u root=%u empty=%x queued=%x last_request_us=%u pending=%u failed=%u removed=%u\n",
                            (uint64_t)d->slot_id,(uint64_t)d->port_id,(uint64_t)d->hub_empty_ports,
                            (uint64_t)d->hub_insertions,d->hub_status_since,(uint64_t)d->hub_status_pending,
                            (uint64_t)d->control_failed,(uint64_t)d->removed);
                }
                hotplug_clean=usb_media_finish();
                scheduler_io_end();
                hotplug_enabled=false;
                event_irq_restore(flags);
                return;
            }
            hotplug_step();
            scheduler_io_end();
        }
        event_irq_restore(flags);
        uint64_t due=timer_ticks()+5;
        if(!scheduler_wait_timeout(&wait,input_poll_due,&due,due))scheduler_yield();
    }
}

bool xhci_hotplug_finish(void) {
    uint64_t flags=event_irq_save();
    if(!hotplug_enabled) {event_irq_restore(flags);return !hotplug_finishing || hotplug_clean;}
    hotplug_finishing=true;
    event_irq_restore(flags);
    uint64_t start=timer_monotonic_us();
    while(timer_monotonic_us()-start<5000000) {
        flags=event_irq_save();
        bool done=!hotplug_enabled,ok=hotplug_clean;
        event_irq_restore(flags);
        if(done)return ok;
        scheduler_yield();
    }
    return false;
}

bool xhci_hotplug_start(void) {
#ifdef SRVROS_PRO112_USBIDLE
    if(idle_block_hotplug())return false;
#endif
    if(hotplug_enabled || hotplug_finishing || !xhci.operational || !xhci.controller_owned || xhci.stopping)return false;
    if(!xhci_poll_worker_started)
        xhci_poll_worker_started=scheduler_spawn_io_service("xhci-hid",xhci_poll_worker,0,xhci_io_service_ready);
    hotplug_enabled=xhci_poll_worker_started && scheduler_spawn("usb-hotplug",hotplug_worker,NULL);
    console_printf("usb-hotplug: enabled=%u\n",(uint64_t)hotplug_enabled);
    return hotplug_enabled;
}
