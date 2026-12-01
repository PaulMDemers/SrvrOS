/* A CPU0 worker owns the radio from pre-userspace admission through desktop
 * shutdown. Settings only queues requests. The resident network worker owns
 * packet delivery after DHCP and parks before the station disassociates. */
struct bcm4331_desktop_link {
    struct bcm4331_security security;
    struct net_bounded_probe scope;
    struct net_bounded_probe_io io;
    bool worker;
};

static struct {
    struct scheduler_wait_queue wait;
    const struct pci_device *pci;
    uint64_t owner, auto_connect_at;
    unsigned connects, disconnects;
    volatile bool stop, done;
    enum bcm4331_desktop_trial trial;
    bool starting, published, passed, unsafe, beacon_missed, reset_deferred;
    struct net_device_ops lid_provider;
    uint64_t lid_epoch;
    uint8_t lid_anonce_digest[32];
    unsigned lid_wakes;
    volatile bool lid_pause, lid_parked, lid_ready;
    bool lid_enabled, lid_registered, lid_routed, lid_reconnect;
} bcm_desktop;

struct bcm4331_signal_trial {
    uint64_t before, lost, returned, return_beacons, next_echo;
    unsigned issued, replies;
};

struct bcm4331_local_gap {
    uint64_t started, duration;
    bool probed, echo_blocked;
};

static void desktop_wifi_local_gap(struct bcm4331_station *s, const struct bcm4331_signal_trial *signal,
        struct bcm4331_local_gap *gap) {
    enum { GAP_US = 15000000 };
    uint64_t now = timer_monotonic_us();
    if (!gap->started && signal->before && !signal->lost && now >= signal->before + 2000000 &&
        now >= s->signal_beacon_at && now - s->signal_beacon_at < 500000) {
        gap->started = now;
        s->rx_muted = true;
        console_printf("bcm4331-local-gap: event=muted epoch=%u at_us=%u\n", s->epoch, now);
    }
    if (!s->rx_muted) return;
    if (now - gap->started >= GAP_US) {
        s->rx_muted = false;
        gap->duration = now - gap->started;
        console_printf("bcm4331-local-gap: event=unmuted epoch=%u duration_us=%u dropped_frames=%u\n",
            s->epoch, gap->duration, s->muted_frames);
    } else if (signal->lost && !gap->probed) {
        gap->probed = true;
        struct srv_net_status_info status;
        bool worker = !net_status_info(&status) && status.worker_started && status.dhcp_configured && status.router_ip;
        unsigned sent = s->sent, acked = s->acked;
        bool reply = worker && !net_ping(status.router_ip, 0x4601, 50, NULL);
        unsigned posted = s->sent - sent, acknowledged = s->acked - acked;
        gap->echo_blocked = worker && !reply && posted == 1 && acknowledged == 1;
        console_printf("bcm4331-local-gap: epoch=%u during_muted=1 worker=%u posted=%u acknowledged=%u reply=%u\n",
            s->epoch, (uint64_t)worker, (uint64_t)posted, (uint64_t)acknowledged, (uint64_t)reply);
    }
}

static void desktop_wifi_observe_signal(struct bcm4331_station *s, struct bcm4331_signal_trial *trial) {
    enum { QUIET_US = 4000000, SETTLE_US = 2000000, ECHO_INTERVAL_US = 1500000, ECHOES = 5 };
    uint64_t now = timer_monotonic_us();
    uint64_t beacon = s->signal_beacon_at;
    uint64_t quiet = s->range_trial ? 18000000 : QUIET_US;
    if (!beacon) return;
    if (!trial->before) {
        trial->before = beacon;
        console_printf("bcm4331-signal: event=tracking epoch=%u at_us=%u\n", s->epoch, beacon);
    }
    if (!trial->lost && now >= beacon && now - beacon >= quiet) {
        trial->lost = beacon;
        console_printf("bcm4331-signal: event=lost epoch=%u quiet_us=%u beacons=%u\n",
            s->epoch, now - beacon, s->signal_beacons);
    }
    if (trial->lost && !trial->returned && beacon > trial->lost) {
        trial->returned = beacon;
        trial->return_beacons = s->signal_beacons;
        trial->next_echo = beacon + SETTLE_US;
        console_printf("bcm4331-signal: event=returned epoch=%u gap_us=%u beacons=%u\n",
            s->epoch, beacon - trial->lost, s->signal_beacons);
    }
    if (!trial->returned || now < trial->next_echo || now < beacon || now - beacon >= QUIET_US ||
        trial->issued == ECHOES) return;
    if (s->range_trial && (now - beacon >= 500000 || s->signal_beacons - trial->return_beacons < 10)) return;
    struct srv_net_status_info status;
    bool worker = !net_status_info(&status) && status.worker_started && status.dhcp_configured && status.router_ip;
    trial->issued++;
    bool reply = worker && !net_ping(status.router_ip, (uint16_t)(0x4700 + trial->issued), 50, NULL);
    if (reply) trial->replies++;
    trial->next_echo = now + ECHO_INTERVAL_US;
    console_printf("bcm4331-signal-echo: epoch=%u attempt=%u worker=%u reply=%u\n",
        s->epoch, (uint64_t)trial->issued, (uint64_t)worker, (uint64_t)reply);
}

static bool desktop_wifi_present(void *context) {
    const struct bcm4331_station *s = context;
    return s->desktop && !bcm_desktop.stop;
}

static bool desktop_wifi_due(void *context) { return timer_ticks() >= *(const uint64_t *)context; }

static void desktop_wifi_turn(void) {
    uint64_t tick = timer_ticks() + 1;
    if (!scheduler_wait_timeout(&bcm_desktop.wait, desktop_wifi_due, &tick, tick)) scheduler_yield();
}

static bool desktop_wifi_take(struct bcm4331_station *s, struct wifi_service_command *command) {
    uint64_t flags = station_irq_save();
    bool taken = wifi_service_take(bcm_desktop.owner, s, command);
    station_irq_restore(flags);
    return taken;
}

static const char *desktop_wifi_automatic_trial_name(void) {
    switch (bcm_desktop.trial) {
    case BCM4331_DESKTOP_LOCAL_GAP: return "local-gap";
    case BCM4331_DESKTOP_RANGE: return "range";
    case BCM4331_DESKTOP_STARTUP: return "startup";
    case BCM4331_DESKTOP_LID: return "lid";
    default: return NULL;
    }
}

static void desktop_wifi_connect_if_due(const char *trial_name, uint64_t generation) {
    if (!bcm_desktop.auto_connect_at || timer_monotonic_us() < bcm_desktop.auto_connect_at) return;
    uint64_t flags = station_irq_save();
    bcm_desktop.auto_connect_at = 0;
    struct srv_wifi_select request = {
        .version = SRV_WIFI_VERSION, .size = sizeof request, .owner = bcm_desktop.owner,
        .generation = generation, .index = 0,
    };
    bool queued = wifi_service_request(SRV_WIFI_CONNECT, &request) == SRV_WIFI_OK;
    station_irq_restore(flags);
    console_printf("bcm4331-%s: connect_queued=%u\n", trial_name, (uint64_t)queued);
}

static bool desktop_wifi_finish_request(struct bcm4331_station *s, const struct wifi_service_command *command,
        bool connected, bool success) {
    uint64_t flags = station_irq_save();
    bool ok = !connected && success ? wifi_service_rearm_connection(bcm_desktop.owner, s, command, s->epoch + 1) :
        wifi_service_finish(bcm_desktop.owner, s, command, success);
    station_irq_restore(flags);
    return ok;
}

static bool desktop_wifi_gateway(struct bcm4331_station *s) {
    enum { ECHOES = 14 };
    struct srv_net_status_info status;
    if (net_status_info(&status) || !status.router_ip || !status.dhcp_configured || !status.worker_started) return false;
    unsigned replies = 0;
    for (unsigned i = 0; i < ECHOES && !bcm_desktop.stop; i++) {
        if (net_ping(status.router_ip, (uint16_t)(0x4200 + s->epoch * 32 + i), 50, NULL)) break;
        replies++;
        desktop_wifi_turn();
    }
    console_printf("bcm4331-desktop-gateway: epoch=%u issued=%u replies=%u\n",
        s->epoch, (uint64_t)ECHOES, (uint64_t)replies);
    return replies == ECHOES;
}

/* Poll data through the normal worker after the lease is installed. */
static bool desktop_wifi_connect(struct bcm4331_station *s, struct bcm4331_desktop_link *link,
        const struct net_device_ops *provider, const uint8_t *key) {
    s->epoch++;
    s->signal_beacon_at = s->signal_beacons = 0;
    s->security = &link->security;
    s->deadline = timer_monotonic_us() + 15000000;
    s->peer = (struct wpa2_hs_peer){0};
    s->beacon = s->authenticated = s->associated = false;
    s->aid = 0;
    s->auth_status = s->assoc_status = UINT16_MAX;
    bool joined = station_join(s);
    if (bcm_desktop.lid_enabled) {
        console_printf("bcm4331-lid-join: epoch=%u beacon=%u authenticated=%u auth_status=%u assoc_status=%u sent=%u acked=%u fault=%u tx=%x dma=%x error=%x\n",
            s->epoch, (uint64_t)s->beacon, (uint64_t)s->authenticated,
            (uint64_t)s->auth_status, (uint64_t)s->assoc_status, (uint64_t)s->sent, (uint64_t)s->acked,
            (uint64_t)s->fault, (uint64_t)s->tx_status, (uint64_t)s->tx_dma_status, (uint64_t)s->tx_dma_error);
    }
    bool secured = joined && station_wpa(s, key);
    bool lease = false;
    if (secured) {
        s->provider_live = true;
        link->io = (struct net_bounded_probe_io){s, station_dhcp_current, station_dhcp_retry};
        bool admitted = net_bounded_probe_init_connection(&link->scope, &link->io, provider, s->epoch,
            timer_monotonic_us() + 10000000);
        const char *trial_name = desktop_wifi_automatic_trial_name();
        if (bcm_desktop.lid_enabled) trial_name = "lid";
        lease = admitted && (trial_name ? net_dhcp_request_bounded_paced_retry_request(&link->scope) :
            net_dhcp_request_bounded_paced(&link->scope)) > 0;
        link->worker = lease && net_bounded_connection_start_worker(&link->scope, NULL);
        if (trial_name) {
            const struct net_dhcp_observation *dhcp = &link->scope.dhcp_observation;
            console_printf("bcm4331-%s-dhcp: admitted=%u discovers=%u offers=%u requests=%u acks=%u observed_acks=%u naks=%u last_reject=%u end=%u\n",
                trial_name, (uint64_t)admitted,
                dhcp->discover_queued, dhcp->accepted_offer, dhcp->request_queued,
                dhcp->accepted_ack, dhcp->acks, dhcp->naks, dhcp->last_reject, dhcp->end_reason);
        }
    }
    console_printf("bcm4331-desktop-connect: epoch=%u associated=%u wpa2=%u dhcp=%u worker=%u\n",
        s->epoch, (uint64_t)joined, (uint64_t)secured, (uint64_t)lease, (uint64_t)link->worker);
    return link->worker && (!bcm_desktop.trial || desktop_wifi_gateway(s));
}

static bool desktop_wifi_disconnect(struct bcm4331_station *s, struct bcm4331_desktop_link *link) {
    bool closed = !link->worker;
    uint64_t deadline = timer_ticks() + 300;
    while (!closed) {
        uint64_t flags = station_irq_save();
        station_tx_reap(s);
        closed = !s->tx_pending && net_bounded_connection_stop_worker(&link->scope);
        station_irq_restore(flags);
        if (closed || timer_ticks() >= deadline) break;
        desktop_wifi_turn();
    }
    if (!closed) return false;
    if (link->scope.identity && !link->scope.closed && !net_bounded_probe_disconnect(&link->scope))
        net_bounded_probe_finish(&link->scope);
    s->provider_live = false;
    bool erased = station_key_retire(s);
    uint64_t now = timer_monotonic_us();
    bool absent = (bcm_desktop.trial == BCM4331_DESKTOP_SIGNAL_LOSS || s->range_trial) &&
        s->signal_beacon_at && now >= s->signal_beacon_at &&
        now - s->signal_beacon_at >= 4000000;
    bool ack = !s->associated || (!absent && station_disconnect(s));
    if (absent) station_addresses(s, true);
    s->associated = false;
    struct srv_net_status_info status;
    bool cleared = net_status_info(&status) == 0 && !status.dhcp_configured && !status.local_ip &&
        !status.router_ip && !status.worker_started;
    console_printf("bcm4331-desktop-disconnect: epoch=%u stopped=1 ip_cleared=%u keys_erased=%u disassoc_ack=%u\n",
        s->epoch, (uint64_t)cleared, (uint64_t)erased, (uint64_t)ack);
    s->security = NULL;
    kfree(link);
    return cleared && erased && (ack || absent);
}

static bool station_desktop(struct bcm4331_station *s, const uint8_t *key) {
    struct net_device_ops provider = station_provider(s);
    struct bcm4331_signal_trial signal = {0};
    struct bcm4331_local_gap gap = {0};
    const char *trial_name = desktop_wifi_automatic_trial_name();
    bool lid = bcm_desktop.lid_enabled;
    bool local_gap = bcm_desktop.trial == BCM4331_DESKTOP_LOCAL_GAP;
    s->range_trial = bcm_desktop.trial == BCM4331_DESKTOP_RANGE;
    s->signal_trial = local_gap || s->range_trial || bcm_desktop.trial == BCM4331_DESKTOP_SIGNAL_LOSS;
    uint8_t beacon[RX_BUFFER_BYTES];
    s->epoch = 1;
    uint64_t scan_started = timer_monotonic_us();
    s->deadline = scan_started + 3000000;
    s->startup_observing = true;
    bool beacon_found = station_management(s, beacon, sizeof beacon, 0x80) != 0;
    s->startup_observing = false;
    bcm_desktop.beacon_missed = !beacon_found && !s->fault && !bcm_desktop.stop;
    console_printf("bcm4331-startup-rx: matched=%u elapsed_us=%u descriptors=%u valid=%u beacons=%u channel=%x status=%x error=%x fault=%u\n",
        (uint64_t)beacon_found, timer_monotonic_us() - scan_started, (uint64_t)s->startup_descriptors,
        (uint64_t)s->startup_valid, (uint64_t)s->startup_beacons, (uint64_t)s->startup_channel,
        (uint64_t)s->regs[RX_DMA_STATUS / 4], (uint64_t)s->regs[RX_DMA_ERROR / 4], (uint64_t)s->fault);
    if (!beacon_found || bcm_desktop.stop) return false;
    for (unsigned i = 0; i < 6; i++) s->bssid[i] = beacon[16 + i];
    s->epoch = lid ? bcm_desktop.lid_epoch : 0;
    if (lid) for (unsigned i = 0; i < sizeof s->last_anonce_digest; i++)
        s->last_anonce_digest[i] = bcm_desktop.lid_anonce_digest[i];
    const struct wifi_service_provider wifi = {s, "Broadcom BCM4331", desktop_wifi_present};
    uint64_t flags = station_irq_save();
    bool registered;
    if (lid && bcm_desktop.lid_registered) {
        registered = net_device_selected_is(&provider) &&
            radio_equal(provider.mac, bcm_desktop.lid_provider.mac, sizeof provider.mac);
    } else {
        registered = net_device_registry_empty() && net_device_register(&provider);
        if (lid && registered) {
            bcm_desktop.lid_provider = provider;
            bcm_desktop.lid_registered = true;
            registered = net_device_select();
        }
    }
    if (registered) bcm_desktop.owner = wifi_service_publish_fixed(&wifi, s->epoch + 1, BEACON_CHANNEL,
        station_ssid, sizeof station_ssid - 1, 1);
    bcm_desktop.published = bcm_desktop.owner != 0;
    /* The initial request is armed after the desktop USB checkpoint.
     * Later connections start after the restored desktop settles. */
    if (lid && bcm_desktop.published) {
        if (bcm_desktop.lid_reconnect) bcm_desktop.auto_connect_at = timer_monotonic_us() + 1000000;
        else bcm_desktop.lid_ready = true;
    }
    station_irq_restore(flags);
    scheduler_wake_all(&bcm_desktop.wait);
    struct bcm4331_desktop_link *link = NULL;
    bool healthy = bcm_desktop.published;
    while (healthy && !bcm_desktop.stop && !s->fault && !(lid && bcm_desktop.lid_pause)) {
        if (lid || trial_name) desktop_wifi_connect_if_due(lid ? "lid" : trial_name, s->epoch + 1);
        struct wifi_service_command command;
        if (!desktop_wifi_take(s, &command)) {
            if (s->signal_trial && link && s->epoch == 1) {
                desktop_wifi_observe_signal(s, &signal);
                if (local_gap) desktop_wifi_local_gap(s, &signal, &gap);
            }
            if (!link) for (unsigned i = 0; i < STATION_RX_SLOTS; i++) {
                unsigned previous = s->rx_next;
                station_rx(s, beacon, sizeof beacon);
                if (s->rx_next == previous) break;
            }
            desktop_wifi_turn();
            continue;
        }
        bool connect = command.operation == SRV_WIFI_CONNECT;
        bool success = false;
        if (connect && !link && s->epoch < UINT64_MAX - 1) {
            link = kcalloc(1, sizeof *link);
            success = link && desktop_wifi_connect(s, link, &provider, key);
            if (success) bcm_desktop.connects++;
        } else if (!connect && link) {
            success = desktop_wifi_disconnect(s, link);
            if (!s->security) link = NULL;
            if (success) bcm_desktop.disconnects++;
        }
        bool published = desktop_wifi_finish_request(s, &command, connect, success);
        healthy = success && published;
        if (lid) {
            bcm_desktop.lid_ready = healthy;
            if (connect && healthy)
                console_printf("bcm4331-lid: ready=1 wake=%u epoch=%u\n", (uint64_t)bcm_desktop.lid_wakes, s->epoch);
        }
        console_printf("bcm4331-desktop-command: serial=%u epoch=%u operation=%u success=%u published=%u\n",
            command.serial, s->epoch, (uint64_t)command.operation, (uint64_t)success, (uint64_t)published);
    }
    s->rx_muted = false;
    bool reconnect = link && link->worker;
    if (link) {
        healthy = desktop_wifi_disconnect(s, link) && healthy;
        s->provider_pinned = s->security != NULL;
    }
    flags = station_irq_save();
    wifi_service_remove(bcm_desktop.owner);
    bool park = lid && bcm_desktop.lid_pause && !bcm_desktop.stop && healthy && !s->fault && !s->provider_pinned;
    if (park) {
        bcm_desktop.lid_epoch = s->epoch;
        bcm_desktop.lid_reconnect = reconnect;
        for (unsigned i = 0; i < sizeof s->last_anonce_digest; i++)
            bcm_desktop.lid_anonce_digest[i] = s->last_anonce_digest[i];
    } else if (registered) {
        if (!net_device_retire(&provider)) s->provider_pinned = true;
        else if (lid) bcm_desktop.lid_registered = false;
    }
    if(healthy && !s->fault && !s->provider_pinned)
        (void)wifi_service_release(bcm_desktop.owner,s);
    if (lid) {
        bcm_desktop.owner = 0;
        bcm_desktop.published = false;
        bcm_desktop.lid_ready = false;
    }
    station_irq_restore(flags);
    console_printf("bcm4331-desktop-final: connect=%u disconnect=%u sent=%u acked=%u provider_retired=%u\n",
        (uint64_t)bcm_desktop.connects, (uint64_t)bcm_desktop.disconnects, (uint64_t)s->sent,
        (uint64_t)s->acked, (uint64_t)!s->provider_pinned);
    if (s->signal_trial)
        console_printf("bcm4331-signal-final: epoch=%u tracked=%u loss=%u restored=%u attempts=%u replies=%u\n",
            s->epoch, (uint64_t)(signal.before != 0), (uint64_t)(signal.lost != 0),
            (uint64_t)(signal.returned != 0), (uint64_t)signal.issued, (uint64_t)signal.replies);
    bool goal = s->signal_trial ? bcm_desktop.connects == 1 && !bcm_desktop.disconnects &&
        signal.issued == 5 && signal.replies == signal.issued :
        bcm_desktop.connects == 2 && bcm_desktop.disconnects == 1;
    if (local_gap) goal = goal && gap.duration && s->muted_frames && gap.echo_blocked;
    if (bcm_desktop.trial == BCM4331_DESKTOP_STARTUP)
        goal = bcm_desktop.connects == 1 && !bcm_desktop.disconnects;
    bcm_desktop.passed = healthy && !s->fault && !s->provider_pinned && goal;
    return healthy && !s->fault && !s->provider_pinned;
}

static void desktop_wifi_worker(void *unused) {
    (void)unused;
    uint64_t flags = station_irq_save();
    enum bcm4331_probe_result result = bcm4331_probe(BCM4331_STATION_DESKTOP);
    bool reset_retry = result == BCM4331_INCOMPLETE && bcm_desktop.reset_deferred;
    if ((result == BCM4331_BEACON_TIMEOUT || reset_retry) && !bcm_desktop.stop) {
        bcm_desktop.pci = NULL;
        console_write(reset_retry ? "bcm4331-startup-reset: retrying after verified hardware retirement\n" :
            "bcm4331-startup-rx: retrying after verified hardware retirement\n");
        station_irq_restore(flags);
        uint64_t until = timer_ticks() + 25;
        bool settled = scheduler_wait_timeout(&bcm_desktop.wait, desktop_wifi_due, &until, until) &&
            desktop_wifi_due(&until);
        flags = station_irq_save();
        if (settled && !bcm_desktop.stop) {
            bcm_desktop.beacon_missed = false;
            bcm_desktop.reset_deferred = false;
            result = bcm4331_probe(BCM4331_STATION_DESKTOP);
        }
    }
    bcm_desktop.unsafe = result == BCM4331_UNSAFE;
    if (bcm_desktop.lid_registered && !net_device_retire(&bcm_desktop.lid_provider)) bcm_desktop.unsafe = true;
    if (!bcm_desktop.unsafe) bcm_desktop.pci = NULL;
    bcm_desktop.done = true;
    station_irq_restore(flags);
    scheduler_wake_all(&bcm_desktop.wait);
}

static bool desktop_wifi_ready(void *unused) {
    (void)unused;
    return bcm_desktop.published || bcm_desktop.done;
}

static bool desktop_wifi_done(void *unused) {
    (void)unused;
    return bcm_desktop.done;
}

bool bcm4331_desktop_configured(void) {
    return display_profile_is_pro81() && station_key() != NULL;
}

bool bcm4331_desktop_start(enum bcm4331_desktop_trial trial, bool lid_resume) {
    if (bcm_desktop.starting) return false;
    bcm_desktop.trial = trial;
    bcm_desktop.lid_enabled = lid_resume;
    if (!bcm4331_desktop_configured()) return false;
    bcm_desktop.starting = scheduler_spawn("bcm4331-wifi", desktop_wifi_worker, NULL);
    if (!bcm_desktop.starting) return false;
    if (!scheduler_wait_timeout(&bcm_desktop.wait, desktop_wifi_ready, NULL, timer_ticks() + 1400) ||
        !desktop_wifi_ready(NULL)) bcm_desktop.stop = true;
    return bcm_desktop.published && !bcm_desktop.done && !bcm_desktop.stop;
}

void bcm4331_desktop_begin_automatic_trial(void) {
    uint64_t flags = station_irq_save();
    const char *trial_name = desktop_wifi_automatic_trial_name();
    bool armed = trial_name && bcm_desktop.published && !bcm_desktop.stop && !bcm_desktop.auto_connect_at;
    if (armed) bcm_desktop.auto_connect_at = timer_monotonic_us() + 18000000;
    station_irq_restore(flags);
    if (trial_name) console_printf("bcm4331-%s: armed=%u\n", trial_name, (uint64_t)armed);
}

bool bcm4331_desktop_finish(bool *retired) {
    bcm_desktop.stop = true;
    if (bcm_desktop.starting) {
        scheduler_wake_all(&bcm_desktop.wait);
        scheduler_wait_timeout(&bcm_desktop.wait, desktop_wifi_done, NULL, timer_ticks() + 1400);
    }
    *retired = (!bcm_desktop.starting || bcm_desktop.done) && !bcm_desktop.unsafe;
    return *retired && bcm_desktop.passed;
}

/* Emergency reset may originate in a desktop process. Keep DMA memory
 * pinned and fence PCI through configuration space without using MMIO. */
bool bcm4331_desktop_fence(void) {
    bcm_desktop.stop = true;
    const struct pci_device *p = bcm_desktop.pci;
    if (!p) return !bcm_desktop.unsafe;
    uint16_t command = pci_read_config16(p, PCI_COMMAND);
    if (command == UINT16_MAX) return false;
    command &= ~PCI_BUS_MASTER;
    pci_write_config16(p, PCI_COMMAND, command);
    return pci_read_config16(p, PCI_COMMAND) == command && pci_transactions_drained(p);
}

const struct pci_device *bcm4331_desktop_s3_device(void) {
    if (!bcm_desktop.lid_enabled || !bcm_desktop.lid_ready || bcm_desktop.stop ||
        !bcm_desktop.lid_registered || !net_device_sole_selected_idle(&bcm_desktop.lid_provider)) return NULL;
    struct srv_wifi_snapshot wifi;
    if (bcm_desktop.auto_connect_at || wifi_service_snapshot(bcm_desktop.owner, &wifi) != SRV_WIFI_OK ||
        (wifi.flags & (SRV_WIFI_CONNECTING | SRV_WIFI_DISCONNECTING))) return NULL;
    return bcm_desktop.pci;
}

static bool desktop_wifi_lid_parked(void *unused) {
    (void)unused;
    return bcm_desktop.lid_parked || bcm_desktop.done;
}

bool bcm4331_desktop_s3_pause(void) {
    uint64_t flags = station_irq_save();
    bool requested = bcm4331_desktop_s3_device() && !bcm_desktop.lid_pause;
    if (requested) {
        bcm_desktop.lid_ready = false;
        bcm_desktop.lid_pause = true;
    }
    station_irq_restore(flags);
    if (!requested) return false;
    scheduler_wake_all(&bcm_desktop.wait);
    (void)scheduler_wait_timeout(&bcm_desktop.wait, desktop_wifi_lid_parked, NULL, timer_ticks() + 700);
    flags = station_irq_save();
    bool parked = bcm_desktop.lid_parked && !bcm_desktop.done;
    if (!parked) bcm_desktop.stop = true;
    station_irq_restore(flags);
    console_printf("bcm4331-lid: worker_parked=%u\n", (uint64_t)parked);
    return parked;
}

void bcm4331_desktop_s3_resume(bool woke, bool routed) {
    if (!bcm_desktop.lid_parked) return;
    bcm_desktop.lid_routed = routed;
    bcm_desktop.lid_pause = false;
    if (woke && routed) bcm_desktop.lid_wakes++;
    scheduler_wake_all(&bcm_desktop.wait);
    console_printf("bcm4331-lid: resume_routed=%u woke=%u\n", (uint64_t)routed, (uint64_t)woke);
}

static bool desktop_wifi_lid_woken(void *unused) {
    (void)unused;
    return !bcm_desktop.lid_pause || bcm_desktop.stop;
}

/* DMA and microcode have retired. Keep the original kernel mappings and
 * registry slot while the worker waits for the compositor's PCI restore. */
static bool desktop_wifi_lid_wait(void) {
    bcm_desktop.lid_routed = true;
    bcm_desktop.lid_parked = true;
    __asm__ volatile ("sti" ::: "memory");
    scheduler_wake_all(&bcm_desktop.wait);
    while (!desktop_wifi_lid_woken(NULL)) {
        if (!scheduler_wait(&bcm_desktop.wait, desktop_wifi_lid_woken, NULL)) scheduler_yield();
    }
    __asm__ volatile ("cli" ::: "memory");
    bcm_desktop.lid_parked = false;
    return !bcm_desktop.stop && bcm_desktop.lid_routed;
}

bool bcm4331_desktop_s3_verified(unsigned cycles) {
    return cycles == 2 && bcm_desktop.lid_wakes == cycles && bcm_desktop.connects == cycles + 1 &&
        bcm_desktop.lid_ready && !bcm_desktop.unsafe;
}
