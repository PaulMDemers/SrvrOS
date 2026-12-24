/* Exercise the actual doorbell write path against mock MMIO. */
static const char *scenario;
static uint64_t clock_us=2705000, tick=9;

uint64_t timer_ticks(void) { return tick; }
uint64_t timer_monotonic_us(void) { return clock_us; }
bool timer_delay_us(uint64_t delay) {
    assert(delay==10000 && logger_window.closed);
    clock_us+=delay;
    if (strcmp(scenario,"stalled")) tick++;
    if (logger_window.samples==3) {
        if (!strcmp(scenario,"timer")) return false;
        if (!strcmp(scenario,"head")) xhci.event_ring[xhci.event_dequeue].control=xhci.event_cycle;
        if (!strcmp(scenario,"blocked")) {
            unsigned before=bell_writes;
            db_write32(2,2);
            assert(bell_writes==before && logger_window.fault==2);
        }
    }
    return true;
}

static void idle_fixture_begin(void) {
    assert(!logger_window.logger && idle_doorbell(0,0));
    /* The same driver must retain normal startup outside the reservation. */
    assert(xhci_hotplug_start() && hid_spawns==1 && hotplug_spawns==1);
    assert(hotplug_enabled && xhci_poll_worker_started);
    hotplug_enabled=false;
    hid_spawns=hotplug_spawns=0;
    assert(!idle_reserve() && logger_window.fault);
    xhci_poll_worker_started=false;
    logger_window.fault=0;
    assert(idle_reserve() && logger_window.logger==&xhci.devices[1]);
    assert(!pro112_usb_revocation_model());
}

static void idle_fixture_hotplug(void) {
    assert(!xhci_poll_worker_started && !hotplug_enabled);
    if (!strcmp(scenario,"missing")) return;
    bool started=xhci_hotplug_start();
    if (started) fprintf(stderr,"unexpected hotplug startup: HID=%u hotplug=%u\n",hid_spawns,hotplug_spawns);
    assert(!started && !xhci_poll_worker_started && !hotplug_enabled);
    assert(!hid_spawns && !hotplug_spawns && logger_window.hotplug_checked);
    if (!strcmp(scenario,"repeated")) {
        assert(!xhci_hotplug_start() && logger_window.fault==10);
        assert(!hid_spawns && !hotplug_spawns);
    }
    if (!strcmp(scenario,"restarted")) xhci_poll_worker_started=true;
}

static void idle_fixture_submit(struct xhci_device *d,unsigned in,uint64_t ptr) {
    if (!logger_window.logger) return;
    unsigned before=bell_writes;
    xhci.storage_sync_owner=d;
    xhci.sync_users=1;
    d->bulk_pending=true;
    d->bulk_dci=d->bulk_ep[in].dci;
    d->bulk_trb=ptr;
    d->bulk_length=4096;
    if (!before && strcmp(scenario,"repeated")) {
        for (unsigned i=0;i<10;i++) {
            __typeof__(logger_window) saved=logger_window;
            switch(i) {
            case 0: logger_window.closed=true; break;
            case 1: xhci.storage_sync_owner=NULL; break;
            case 2: d->bulk_pending=false; break;
            case 3: d->bulk_length--; break;
            case 4: d->bulk_trb+=16; break;
            case 5: xhci.command_pending=true; break;
            case 6: d->bulk_buffer_phys++; break;
            case 7: xhci.sync_users=0; break;
            default: break;
            }
            db_write32(i==8 ? 8 : 2,i==9 ? 1 : d->bulk_dci);
            assert(bell_writes==before && logger_window.fault);
            logger_window=saved; /* Only the host test can reset a refusal. */
            xhci.storage_sync_owner=d;
            xhci.sync_users=1;
            d->bulk_pending=true;
            d->bulk_length=4096;
            d->bulk_trb=ptr;
            xhci.command_pending=false;
            if (i==6) d->bulk_buffer_phys--;
        }
    }
    db_write32(2,d->bulk_dci);
    assert(bell_writes==before+1 && (!logger_window.fault || !strcmp(scenario,"repeated")));
    if (!before && strcmp(scenario,"repeated")) {
        db_write32(2,d->bulk_dci);
        assert(bell_writes==1 && logger_window.fault);
        logger_window.fault=0;
    }
    d->bulk_pending=false;
    xhci.storage_sync_owner=NULL;
    xhci.sync_users=0;
}

static bool idle_fixture_end(void) {
    assert(!logger_window.closed && !pro112_usb_revocation_model());
    assert(bell_writes==150 && logger_window.bells==150);
    if (strcmp(scenario,"normal") && !fixture) {
        assert(accepted==1 && refused==1 && logger_window.fault);
        puts("PASS retained on failed idle check");
        return false;
    }
    assert(logger_window.samples==6 && logger_window.ticks==5 && !logger_window.fault);
    if (!fixture) puts("PASS logger-only doorbells, empty ring, six checks, pinned revocation model");
    return true;
}
