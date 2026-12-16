/* Normal startup keeps one provider and one receive worker for the whole boot.
 * This service owns PHY sampling and DHCP, and never waits in the desktop. */
static struct {
    struct bcm_packet nic;
    struct net_device_ops provider;
    struct scheduler_wait_queue wait;
    enum bcm57765_wired_trial trial;
    uint64_t sample_due, dhcp_due, traffic_due, traffic_start;
    unsigned leases, losses, windows, attempts, replies;
    unsigned s3_wakes, s3_echoes;
    uint32_t s3_host_control;
    uint16_t sequence;
    bool initial_carrier, leased, unsafe, running, failed;
    volatile bool stop, stopped;
    volatile bool pause_requested, paused;
    bool s3_quiet, s3_echo_pending;
} bcm_wired;

static bool wired_sample(bool *up) {
    return cable_sample(false, &bcm_wired.unsafe, up);
}

static bool wired_dhcp_current(void *context) {
    const struct bcm_packet *nic = context;
    return !bcm_wired.stop && !bcm_wired.pause_requested && nic->active && nic->carrier && !nic->fault;
}

static bool wired_dhcp_retry(void *context) {
    const struct bcm_packet *nic = context;
    packet_barrier();
    return wired_dhcp_current(context) && nic->memory->status.tx_consumer == nic->tx_post;
}

static bool wired_stopping(void *context) {
    (void)context;
    return bcm_wired.stop || bcm_wired.pause_requested;
}

static bool wired_stopped(void *context) {
    (void)context;
    return bcm_wired.stopped;
}

static bool wired_paused(void *context) {
    (void)context;
    return bcm_wired.paused || bcm_wired.stopped;
}

static bool wired_unpaused(void *context) {
    (void)context;
    return !bcm_wired.pause_requested || bcm_wired.stop;
}

static void wired_link_down(void) {
    bcm_wired.nic.carrier = false;
    bool clear = net_managed_link_down(&bcm_wired.provider, false);
    struct srv_net_status_info status;
    clear = clear && net_status_info(&status) == 0 && status.worker_started &&
        !status.dhcp_configured && !status.local_ip && !status.router_ip;
    bcm_wired.losses++;
    console_printf("bcm57765-wired: link-down loss=%u deconfigured=%u worker=%u\n",
        (uint64_t)bcm_wired.losses, (uint64_t)clear, (uint64_t)(clear && status.worker_started));
    bcm_wired.leased = false;
    if (!clear) bcm_wired.failed = true;
}

static void wired_dhcp(void) {
    struct net_dhcp_retry_guard guard = {
        .context = &bcm_wired.nic, .current = wired_dhcp_current, .retry_ready = wired_dhcp_retry,
    };
    int64_t address = net_dhcp_request_discover_retry(&guard);
    if (bcm_wired.stop || bcm_wired.pause_requested) return;
    if (address <= 0) {
        if (!net_managed_link_down(&bcm_wired.provider, false)) bcm_wired.failed = true;
        bcm_wired.dhcp_due = timer_monotonic_us() + 3000000;
        console_write("bcm57765-wired: DHCP retry pending\n");
        return;
    }
    bcm_wired.leased = true;
    bcm_wired.leases++;
    bcm_wired.attempts = bcm_wired.replies = 0;
    bcm_wired.traffic_due = bcm_wired.traffic_start = timer_monotonic_us();
    console_printf("bcm57765-wired: lease=%u worker=1\n", (uint64_t)bcm_wired.leases);
}

static void wired_trial_traffic(uint64_t now) {
    struct srv_net_status_info status;
    if (net_status_info(&status) != 0 || !status.router_ip) return;
    bcm_wired.traffic_due = now + 500000;
    bcm_wired.attempts++;
    if (net_ping(status.router_ip, ++bcm_wired.sequence, 25, NULL) == 0) bcm_wired.replies++;
    /* Record one sustained window per lease while probes continue until loss.
     * Leave margin before the desktop's 20-second unplug prompt. */
    if (bcm_wired.attempts == 35) {
        uint64_t elapsed = timer_monotonic_us() - bcm_wired.traffic_start;
        bool passed = elapsed >= 17000000 && bcm_wired.replies >= 30;
        if (passed) bcm_wired.windows++;
        console_printf("bcm57765-wired: traffic lease=%u elapsed_us=%u probes=%u replies=%u result=%s\n",
            (uint64_t)bcm_wired.leases, elapsed, (uint64_t)bcm_wired.attempts,
            (uint64_t)bcm_wired.replies, passed ? "PASS" : "INCOMPLETE");
    }
}

static void wired_s3_echo(uint64_t now) {
    struct srv_net_status_info status;
    if (!bcm_wired.s3_echo_pending || net_status_info(&status) != 0 || !status.router_ip) return;
    bcm_wired.traffic_due = now + 500000;
    if (net_ping(status.router_ip, ++bcm_wired.sequence, 25, NULL) != 0) return;
    bcm_wired.s3_echo_pending = false;
    bcm_wired.s3_echoes++;
    console_printf("bcm57765-lid: gateway=1 wake=%u lease=%u\n",
        (uint64_t)bcm_wired.s3_wakes, (uint64_t)bcm_wired.leases);
}

static void wired_worker(void *context) {
    (void)context;
    unsigned differing = 0;
    while (!bcm_wired.stop && !bcm_wired.failed) {
        uint64_t flags;
        __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
        bool park = bcm_wired.pause_requested;
        if (park) {
            bcm_wired.nic.carrier = false;
            bcm_wired.leased = false;
            bcm_wired.paused = net_managed_link_down(&bcm_wired.provider, true);
            bcm_wired.failed = !bcm_wired.paused;
        }
        if (flags & (1ull << 9)) __asm__ volatile("sti" ::: "memory");
        if (park) {
            scheduler_wake_all(&bcm_wired.wait);
            if (!bcm_wired.paused) break;
            while (!wired_unpaused(NULL)) {
                if (!scheduler_wait(&bcm_wired.wait, wired_unpaused, NULL)) scheduler_yield();
            }
            differing = 0;
            continue;
        }
        uint64_t now = timer_monotonic_us();
        if (now >= bcm_wired.sample_due) {
            bcm_wired.sample_due = now + 100000;
            bool up;
            if (!wired_sample(&up) || bcm_wired.nic.fault) {
                bcm_wired.failed = true;
                break;
            }
            differing = up == bcm_wired.nic.carrier ? 0 : differing + 1;
            if (differing == 3) {
                differing = 0;
                if (up) {
                    bcm_wired.nic.carrier = true;
                    bcm_wired.dhcp_due = now + 1000000;
                    console_write("bcm57765-wired: link-up speed_mbps=1000 duplex=full\n");
                } else wired_link_down();
            }
        }
        if (bcm_wired.nic.carrier && !differing && !bcm_wired.failed) {
            if (!bcm_wired.leased && now >= bcm_wired.dhcp_due) wired_dhcp();
            else if (bcm_wired.leased && bcm_wired.trial && now >= bcm_wired.traffic_due) {
                if (bcm_wired.trial == BCM57765_WIRED_LID) wired_s3_echo(now);
                else wired_trial_traffic(now);
            }
        }
        scheduler_wait_timeout(&bcm_wired.wait, wired_stopping, NULL, timer_ticks() + 5);
    }
    bcm_wired.nic.carrier = false;
    if (!net_managed_link_down(&bcm_wired.provider, true)) bcm_wired.unsafe = true;
    if (bcm_wired.failed) console_write("bcm57765-wired: link service stopped after fault\n");
    bcm_wired.stopped = true;
    scheduler_wake_all(&bcm_wired.wait);
}

bool bcm57765_wired_start(enum bcm57765_wired_trial trial) {
    if (!trial && !display_profile_is_pro81()) return false;
    struct bcm_packet *nic = &bcm_wired.nic;
    enum bcm57765_probe_result result = packet_open(nic, false);
    if (result != BCM57765_LINK_DOWN && result != BCM57765_LINK_UP) {
        bcm_wired.unsafe = result == BCM57765_UNSAFE;
        console_write("bcm57765-wired: provider unavailable\n");
        return false;
    }
    bcm_wired.trial = trial;
    bcm_wired.s3_echo_pending = trial == BCM57765_WIRED_LID;
    bcm_wired.provider = packet_provider(nic);
    bool sampled = wired_sample(&bcm_wired.initial_carrier);
    nic->carrier = bcm_wired.initial_carrier;
    bcm_wired.dhcp_due = timer_monotonic_us() + 1000000;
    bool registered = sampled && net_device_register(&bcm_wired.provider);
    bool managed = registered && net_start_managed_worker(&bcm_wired.provider);
    if (managed && scheduler_spawn("bcm57765-link", wired_worker, NULL)) {
        bcm_wired.running = true;
        console_printf("bcm57765-wired: startup carrier=%u worker=1 trial=%u\n",
            (uint64_t)bcm_wired.initial_carrier, (uint64_t)trial);
        return true;
    }
    if (managed) (void)net_managed_link_down(&bcm_wired.provider, true);
    bool detached = !registered || net_device_retire(&bcm_wired.provider), fenced;
    if (!packet_stop(nic, detached, &fenced)) bcm_wired.unsafe = true;
    console_write("bcm57765-wired: provider unavailable after controller start\n");
    return false;
}

const struct pci_device *bcm57765_wired_s3_device(void) {
    /* Ordinary desktops can park an unplugged port. The wired acceptance
     * trial still requires its lease and verified echo before every sleep. */
    if ((bcm_wired.trial != BCM57765_WIRED_LID && bcm_wired.trial != BCM57765_WIRED_NORMAL) ||
        !bcm_wired.running || bcm_wired.stop ||
        bcm_wired.stopped || bcm_wired.unsafe || bcm_wired.failed || !bcm_wired.nic.active ||
        bcm_wired.nic.fault || (bcm_wired.trial == BCM57765_WIRED_LID &&
            (!bcm_wired.leased || !bcm_wired.nic.carrier || bcm_wired.s3_echo_pending)) ||
        !net_device_sole_selected_idle(&bcm_wired.provider)) return NULL;
    return bcm_wired.nic.pci;
}

bool bcm57765_wired_s3_pause(void) {
    __asm__ volatile("cli" ::: "memory");
    if (!bcm57765_wired_s3_device() || bcm_wired.pause_requested) {
        __asm__ volatile("sti" ::: "memory");
        return false;
    }
    bcm_wired.pause_requested = true;
    __asm__ volatile("sti" ::: "memory");
    scheduler_wake_all(&bcm_wired.wait);
    (void)scheduler_wait_timeout(&bcm_wired.wait, wired_paused, NULL, timer_ticks() + 200);
    __asm__ volatile("cli" ::: "memory");
    bool paused = bcm_wired.paused && !bcm_wired.stopped;
    if (!paused) bcm_wired.pause_requested = false;
    __asm__ volatile("sti" ::: "memory");
    console_printf("bcm57765-lid: worker_parked=%u\n", (uint64_t)paused);
    return paused;
}

bool bcm57765_wired_s3_quiesce(void) {
    if (!bcm_wired.paused || !scheduler_s3_parked() ||
        !vmm_kernel_root_current(bcm_wired.nic.root) ||
        !net_device_sole_selected_idle(&bcm_wired.provider)) return false;
    struct bcm_packet *nic = &bcm_wired.nic;
    packet_tx_reap(nic);
    bool fenced;
    bcm_wired.s3_quiet = packet_quiesce(nic, true, &fenced);
    if (bcm_wired.s3_quiet) nic->programmed = false;
    else bcm_wired.unsafe = true;
    console_printf("bcm57765-lid: dma_quiet=%u bus_master_off=%u\n",
        (uint64_t)bcm_wired.s3_quiet, (uint64_t)fenced);
    bcm_wired.s3_host_control = pci_read_config32(nic->pci, HOST_CONTROL);
    bool saved = bcm_wired.s3_quiet && bcm_wired.s3_host_control != UINT32_MAX &&
        (bcm_wired.s3_host_control & IRQ_MASK) && pro81_network_s3_save(nic->pci);
    console_printf("pro81-network-pci: routing_saved=%u\n", (uint64_t)saved);
    return saved;
}

void pro81_network_s3_trace(const char *phase) {
    if (!wired_s3_pci.active || !scheduler_s3_parked() ||
        !vmm_kernel_root_current(vmm_kernel_address_space())) return;

    for (uint64_t i = 0; i < pci_device_count(); i++) {
        const struct pci_device *p = pci_device_at(i);
        bool bridge = !p->bus && p->device == 28 && p->function <= 1 &&
            p->vendor_id == 0x8086 && p->device_id == (p->function ? 0x1c12 : 0x1c10) &&
            p->class_code == 6 && p->subclass == 4 && (p->header_type & 0x7f) == 1;
        bool endpoint = p == wired_s3_pci.ethernet || p == wired_s3_pci.sdxc || p == wired_s3_pci.wifi;
        if (!bridge && !endpoint) continue;

        uint32_t id = pci_read_config32(p, 0);
        uint16_t command = pci_read_config16(p, PCI_COMMAND);
        if (bridge) {
            console_printf("pro81-network-pci: phase=%s bridge=00:1c.%u id=%x command=%x buses=%x memory=%x prefetch=%x\n",
                phase, (uint64_t)p->function, (uint64_t)id, (uint64_t)command,
                (uint64_t)pci_read_config32(p, 0x18), (uint64_t)pci_read_config32(p, 0x20),
                (uint64_t)pci_read_config32(p, 0x24));
            if (id == ((uint32_t)p->device_id << 16 | p->vendor_id) &&
                pci_read_config8(p, 0x40) == 0x10 && pci_read_config8(p, 0xa0) == 1) {
                console_printf("pro81-network-pci: phase=%s bridge=00:1c.%u bridge_control=%x pm=%x link_control=%x link_status=%x\n",
                    phase, (uint64_t)p->function, (uint64_t)pci_read_config16(p, 0x3e),
                    (uint64_t)pci_read_config16(p, 0xa4), (uint64_t)pci_read_config16(p, 0x50),
                    (uint64_t)pci_read_config16(p, 0x52));
            }
        } else {
            console_printf("pro81-network-pci: phase=%s endpoint=%u:0.%u id=%x command=%x bar0=%x\n",
                phase, (uint64_t)p->bus, (uint64_t)p->function, (uint64_t)id, (uint64_t)command,
                (uint64_t)pci_read_config32(p, 0x10));
        }
    }
}

static bool wired_s3_restart(struct bcm_packet *nic, bool woke) {
    const struct pci_device *device = nic->pci;
    uint16_t command = pci_read_config16(device, PCI_COMMAND);
    uint16_t pm = pci_read_config16(device, PCI_PM_CONTROL);
    uint32_t bar = pci_read_config32(device, 0x10);
    console_printf("bcm57765-lid: wake_command=%x wake_pm=%x wake_bar=%x\n",
        (uint64_t)command, (uint64_t)pm, (uint64_t)bar);
    if (!scheduler_s3_parked() || !vmm_kernel_root_current(nic->root) ||
        !net_device_sole_selected_idle(&bcm_wired.provider) || controller() != device ||
        pci_read_config32(device, 0) != 0x16b414e4 ||
        command == UINT16_MAX || (command & (PCI_MEMORY | PCI_BUS_MASTER)) != PCI_MEMORY ||
        (pm & PM_STATE) || bar != (nic->bar | 0xcu) || pci_read_config32(device, 0x14) ||
        !packet_pci_idle(device)) return false;
    if (woke && !packet_restore_host_control(device, bcm_wired.s3_host_control)) return false;
    if (!packet_firmware_idle(nic)) return false;
    packet_init_ring_memory(nic);
    bcm_wired.s3_quiet = false;
    if (packet_start(nic, false, bcm_wired.provider.mac)) return true;
    bool fenced;
    bcm_wired.s3_quiet = packet_quiesce(nic, true, &fenced);
    if (bcm_wired.s3_quiet) nic->programmed = false;
    return false;
}

bool bcm57765_wired_s3_resume(bool woke) {
    if (!bcm_wired.paused) return false;
    bool routed = !woke || (bcm_wired.s3_quiet && pro81_network_s3_restore(bcm_wired.nic.pci));
    if (woke) pro81_network_s3_trace("after-routing");
    if (woke && !routed) console_write("bcm57765-lid: PCI routing recovery refused\n");
    bool worker = routed && !bcm_wired.unsafe && net_managed_worker_resume(&bcm_wired.provider);
    bool resumed = worker && (!bcm_wired.s3_quiet || wired_s3_restart(&bcm_wired.nic, woke));
    if (!resumed) {
        if (worker) (void)net_managed_link_down(&bcm_wired.provider, true);
        bcm_wired.failed = true;
        bcm_wired.stop = true;
    } else {
        bcm_wired.s3_quiet = false;
        bcm_wired.sample_due = 0;
        bcm_wired.dhcp_due = 0;
        if (woke) {
            bcm_wired.s3_wakes++;
            bcm_wired.s3_echo_pending = bcm_wired.trial == BCM57765_WIRED_LID;
        }
    }
    bcm_wired.paused = false;
    bcm_wired.pause_requested = false;
    scheduler_wake_all(&bcm_wired.wait);
    console_printf("bcm57765-lid: provider_resumed=%u woke=%u\n", (uint64_t)resumed, (uint64_t)woke);
    return resumed;
}

bool bcm57765_wired_s3_verified(unsigned cycles) {
    return bcm_wired.s3_wakes == cycles && bcm_wired.s3_echoes == cycles + 1 &&
        !bcm_wired.failed && !bcm_wired.unsafe;
}

/* A resume refusal can leave the firmware endpoint hidden. Use only PCI
 * configuration to fence it, and leave MMIO and DMA allocations pinned. */
static bool wired_s3_config_fence(void) {
    const struct pci_device *p = bcm_wired.nic.pci;
    if (pci_read_config32(p, 0) != 0x16b414e4) return false;
    uint16_t command = pci_read_config16(p, PCI_COMMAND);
    if (command == UINT16_MAX) return false;
    command = (command | PCI_INT_DISABLE) & ~PCI_BUS_MASTER;
    pci_write_config16(p, PCI_COMMAND, command);
    return pci_read_config16(p, PCI_COMMAND) == command && packet_pci_idle(p);
}

bool bcm57765_wired_finish(bool *retired) {
    *retired = !bcm_wired.unsafe;
    if (!bcm_wired.running) return false;
    bcm_wired.stop = true;
    scheduler_wake_all(&bcm_wired.wait);
    if (!scheduler_wait_timeout(&bcm_wired.wait, wired_stopped, NULL, timer_ticks() + 700) || !bcm_wired.stopped) {
        *retired = false;
        return false;
    }
    __asm__ volatile("cli" ::: "memory");
    struct bcm_packet *nic = &bcm_wired.nic;
    if ((bcm_wired.trial == BCM57765_WIRED_LID || bcm_wired.trial == BCM57765_WIRED_NORMAL) && (bcm_wired.unsafe || bcm_wired.failed)) {
        (void)net_device_retire(&bcm_wired.provider);
        *retired = wired_s3_config_fence();
        if (*retired) {
            bcm_wired.running = false;
            bcm_wired.unsafe = false;
        }
        __asm__ volatile("sti" ::: "memory");
        console_printf("bcm57765-lid: failure fence=%u dma=retained\n", (uint64_t)*retired);
        return false;
    }
    packet_tx_reap(nic);
    bool detached = net_device_retire(&bcm_wired.provider), fenced;
    bool clean = packet_stop(nic, detached, &fenced);
    if (fenced) bcm_wired.running = false;
    *retired = !bcm_wired.unsafe && clean;
    __asm__ volatile("sti" ::: "memory");
    console_printf("bcm57765-wired: final leases=%u losses=%u windows=%u tx_completed=%u rx_completed=%u dropped=%u dma=%s bus_master_off=%u\n",
        (uint64_t)bcm_wired.leases, (uint64_t)bcm_wired.losses, (uint64_t)bcm_wired.windows,
        (uint64_t)nic->sent, (uint64_t)nic->received, (uint64_t)nic->dropped,
        clean ? "released" : "retained", (uint64_t)fenced);
    bool connected = bcm_wired.trial == BCM57765_WIRED_CONNECTED;
    unsigned leases = connected ? 1 : 4;
    return *retired && !bcm_wired.failed && !nic->fault && connected == bcm_wired.initial_carrier &&
        bcm_wired.leases == leases && bcm_wired.losses == leases - 1 && bcm_wired.windows == leases;
}

/* Reboot can originate inside a user address space. Fence DMA here, keeping
 * those mappings pinned until the reset. The trial uses full retirement. */
bool bcm57765_wired_fence(void) {
    if (!bcm_wired.running) return !bcm_wired.unsafe;
    bcm_wired.stop = true;
    bcm_wired.nic.carrier = false;
    bool fenced;
    if ((bcm_wired.trial == BCM57765_WIRED_LID || bcm_wired.trial == BCM57765_WIRED_NORMAL) && (bcm_wired.paused || bcm_wired.failed || bcm_wired.unsafe))
        fenced = wired_s3_config_fence();
    else (void)packet_stop(&bcm_wired.nic, false, &fenced);
    if (fenced) bcm_wired.running = false;
    return fenced;
}
