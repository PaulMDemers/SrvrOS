static struct {
    const struct pci_device *slot;
    uint64_t base, partition_lba;
    struct block_device partition;
    enum srv_sdxc_state state;
    bool running, powered, mounted, present, removed, trial, boot_present;
    unsigned empty_samples;
    uint32_t detect_bits;
    uint64_t mounts, ejects, insertions, removals, checked;
} sdxc_desktop;

static volatile uint8_t *const sdxc_desktop_regs = (volatile uint8_t *)window;

static bool sdxc_desktop_media_live(void) {
    return sdxc_card_present(SDHCI32(sdxc_desktop_regs, SDHCI_PRESENT)) &&
        !(SDHCI32(sdxc_desktop_regs, SDHCI_IRQ_STATUS) & SDHCI_CARD_REMOVAL);
}

static bool sdxc_desktop_read(struct block_device *device, uint64_t offset, void *buffer, uint64_t length) {
    uint64_t lba = offset / SDXC_BLOCK_BYTES;
    bool ok = sdxc_desktop_media_live() && !(offset % SDXC_BLOCK_BYTES) &&
        length == SDXC_BLOCK_BYTES && lba < device->block_count &&
        (!sdxc_io.io_deadline || timer_monotonic_us() < sdxc_io.io_deadline) &&
        sdxc_read_sector(&sdxc_io, (uint32_t)(sdxc_desktop.partition_lba + lba), buffer);
    scheduler_io_checkpoint();
    return ok;
}

static uint32_t sdxc_mbr_u32(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static bool sdxc_desktop_mbr(uint64_t sectors, uint64_t *first, uint64_t *length) {
    uint8_t mbr[SDXC_BLOCK_BYTES];
    if (!sdxc_desktop_media_live() || !sdxc_read_sector(&sdxc_io, 0, mbr) ||
        mbr[510] != 0x55 || mbr[511] != 0xaa) return false;
    const uint8_t *entry = mbr + 446;
    if (entry[4] != 0x07 || (entry[0] && entry[0] != 0x80)) return false;
    for (unsigned i = 1; i < 4; i++)
        if (entry[i * 16 + 4]) return false;
    *first = sdxc_mbr_u32(entry + 8);
    *length = sdxc_mbr_u32(entry + 12);
    return *first && *length && *first < sectors && *length <= sectors - *first;
}

static bool sdxc_desktop_power_off(void) {
    if (!sdxc_desktop.powered) return true;
    bool off = sdxc_retire_pio(sdxc_desktop_regs);
    sdxc_desktop.powered = !off;
    return off;
}

static void sdxc_desktop_mount(void) {
    const struct pci_device *slot = sdxc_desktop.slot;
    uint16_t command = pci_read_config16(slot, PCI_COMMAND);
    if (!sdxc_desktop.present || sdxc_desktop.mounted ||
        pci_read_config32(slot, PCI_BAR0) != (sdxc_desktop.base | 0xc) ||
        pci_read_config32(slot, PCI_BAR0 + 4) || command == UINT16_MAX ||
        !(command & PCI_MEMORY) || !sdxc_fence(slot, command)) {
        sdxc_desktop.state = SRV_SDXC_ERROR;
        return;
    }
    uint64_t start = timer_monotonic_us();
    sdxc_io = (struct sdxc_pio){.regs = sdxc_desktop_regs, .trace_init = sdxc_desktop.trial,
        .io_deadline = start + SDXC_MOUNT_READ_BUDGET_US};
    sdxc_desktop.powered = true;
    bool powered = sdxc_power_on(&sdxc_io, 0x176ec8b0, true);
    uint64_t sectors = powered ? sdxc_identify(&sdxc_io) : 0;
    if (powered) sdxc_trace_state(&sdxc_io, "identify", sectors != 0, start);
    uint64_t first, length;
    bool partition = sectors > 2048 && sectors - 1 <= UINT32_MAX &&
        sdxc_desktop_mbr(sectors, &first, &length);
    if (sectors) sdxc_trace_state(&sdxc_io, "partition", partition, start);
    sdxc_io.trace_init = false;
    if (partition) {
        /* Private descriptor: only the exFAT owner can retain this pointer.
         * It may be reused after unmount and cache retirement. */
        sdxc_desktop.partition_lba = first;
        sdxc_desktop.partition = (struct block_device){
            .used = true, .name = "sdxc0p1", .block_size = SDXC_BLOCK_BYTES,
            .block_count = length, .read = sdxc_desktop_read,
        };
        sdxc_desktop.mounted = fs_mount_block(fs_driver_named("exfat"), SRV_SDXC_PATH, &sdxc_desktop.partition, FS_BOOT_IMAGE);
    }
    if (!sdxc_desktop.mounted) {
        block_forget(&sdxc_desktop.partition);
        (void)sdxc_desktop_power_off();
        sdxc_desktop.state = SRV_SDXC_ERROR;
    } else {
        sdxc_desktop.mounts++;
        if (sdxc_desktop.trial && sdxc_mount_listing(SRV_SDXC_PATH)) sdxc_desktop.checked++;
        sdxc_io.io_deadline = 0;
        sdxc_desktop.state = SRV_SDXC_MOUNTED;
    }
    console_printf("pro81-sdxc-files: mount=%u sectors=%u count=%u read_only=1\n",
        (uint64_t)sdxc_desktop.mounted, sectors, sdxc_desktop.mounts);
}

static bool sdxc_desktop_unmount(void) {
    if (sdxc_desktop.mounted && !fs_unmount(SRV_SDXC_PATH)) return false;
    sdxc_desktop.mounted = false;
    block_forget(&sdxc_desktop.partition);
    sdxc_desktop.partition = (struct block_device){0};
    return true;
}

static void sdxc_desktop_poll(void) {
    uint32_t raw = SDHCI32(sdxc_desktop_regs, SDHCI_PRESENT);
    /* The captured empty BCM57765 slot clears CARD_STABLE as well as
     * both detect bits. Require stable insertion and debounce removal. */
    bool empty = raw != UINT32_MAX && !(raw & (SDHCI_CARD_INSERTED | SDHCI_CARD_DETECT));
    bool present = sdxc_card_present(raw);
    if (!empty) sdxc_desktop.empty_samples = 0;
    else if (sdxc_desktop.empty_samples < 2) sdxc_desktop.empty_samples++;
    bool absent = sdxc_desktop.empty_samples == 2;
    uint32_t detect = raw == UINT32_MAX ? UINT32_MAX : raw & SDHCI_CARD_PRESENT;
    if (detect != sdxc_desktop.detect_bits) {
        sdxc_desktop.detect_bits = detect;
        if (sdxc_desktop.trial) console_printf("pro81-sdxc-files: present-register=%x\n", (uint64_t)raw);
    }
    bool lost = sdxc_desktop.powered && (raw == UINT32_MAX ||
        (SDHCI32(sdxc_desktop_regs, SDHCI_IRQ_STATUS) & SDHCI_CARD_REMOVAL) ||
        empty);
    if (lost && sdxc_desktop.mounted && !sdxc_desktop.removed) {
        sdxc_desktop.removed = true;
        block_invalidate(&sdxc_desktop.partition);
        console_write("pro81-sdxc-files: removed while mounted\n");
    }
    if (sdxc_desktop.removed) {
        sdxc_desktop.state = SRV_SDXC_REMOVED;
        if (!sdxc_desktop_unmount() || !sdxc_desktop_power_off()) return;
        if (!present && !absent) return;
        sdxc_desktop.removed = false;
        sdxc_desktop.state = present ? SRV_SDXC_READY : SRV_SDXC_EMPTY;
    }
    if ((present && !sdxc_desktop.present) || (absent && sdxc_desktop.present)) {
        sdxc_desktop.present = present;
        if (present) sdxc_desktop.insertions++;
        else sdxc_desktop.removals++;
        console_printf("pro81-sdxc-files: card=%s insertions=%u removals=%u\n",
            present ? "inserted" : "removed", sdxc_desktop.insertions, sdxc_desktop.removals);
        if (!sdxc_desktop.mounted) sdxc_desktop.state = present ? SRV_SDXC_READY : SRV_SDXC_EMPTY;
    }
    if (sdxc_desktop.state == SRV_SDXC_MOUNTING && present) sdxc_desktop_mount();
    if (sdxc_desktop.state == SRV_SDXC_EJECTING) {
        if (!sdxc_desktop_unmount()) sdxc_desktop.state = SRV_SDXC_BUSY;
        else if (!sdxc_desktop_power_off()) sdxc_desktop.state = SRV_SDXC_ERROR;
        else {
            sdxc_desktop.state = present ? SRV_SDXC_EJECTED : SRV_SDXC_EMPTY;
            sdxc_desktop.ejects++;
        }
        console_printf("pro81-sdxc-files: eject_state=%u count=%u\n",
            (uint64_t)sdxc_desktop.state, sdxc_desktop.ejects);
    }
}

static bool sdxc_desktop_due(void *arg) {
    return !sdxc_desktop.running || timer_ticks() >= *(const uint64_t *)arg;
}

static void sdxc_desktop_worker(void *arg) {
    (void)arg;
    struct scheduler_wait_queue wait = {0};
    while (sdxc_desktop.running) {
        uint64_t flags;
        __asm__ volatile ("pushfq; pop %0; cli" : "=r"(flags) : : "memory");
        if (scheduler_io_begin()) {
            sdxc_desktop_poll();
            scheduler_io_end();
        }
        __asm__ volatile ("push %0; popfq" : : "r"(flags) : "memory", "cc");
        uint64_t deadline = timer_ticks() + 10;
        if (!scheduler_wait_timeout(&wait, sdxc_desktop_due, &deadline, deadline)) scheduler_yield();
    }
}

bool pro81_sdxc_desktop_start(bool trial) {
    const struct pci_device *slot = sdxc_slot();
    uint16_t command;
    uint64_t base = slot ? sdxc_map(slot, true, &command) : 0;
    if (!base) return false;
    uint32_t raw = SDHCI32(sdxc_desktop_regs, SDHCI_PRESENT);
    bool admitted = timer_reference_ready() && raw != UINT32_MAX &&
        SDHCI32(sdxc_desktop_regs, SDHCI_CAPABILITIES) == 0x176ec8b0 &&
        SDHCI32(sdxc_desktop_regs, SDHCI_CAPABILITIES_1) == 0x03002177 &&
        SDHCI32(sdxc_desktop_regs, SDHCI_SLOT_AND_VERSION) >> 16 == 0x1502 &&
        pci_read_config8(slot, PCI_EXPRESS_CAP) == 0x10 && sdxc_fence(slot, command);
    if (admitted) {
        sdxc_desktop.slot = slot;
        sdxc_desktop.base = base;
        sdxc_desktop.trial = trial;
        sdxc_desktop.detect_bits = raw & SDHCI_CARD_PRESENT;
        sdxc_desktop.boot_present = sdxc_desktop.present = sdxc_card_present(raw);
        sdxc_desktop.state = sdxc_desktop.present ? SRV_SDXC_READY : SRV_SDXC_EMPTY;
        sdxc_desktop.running = true;
        if (scheduler_spawn("pro81-sdxc", sdxc_desktop_worker, NULL)) {
            console_printf("pro81-sdxc-files: ready=1 boot_present=%u\n", (uint64_t)sdxc_desktop.boot_present);
            return true;
        }
        sdxc_desktop.running = false;
    }
    uint64_t removed;
    (void)vmm_unmap_page_in_space(vmm_kernel_address_space(), window, &removed);
    return false;
}

int64_t pro81_sdxc_desktop_control(uint64_t operation) {
    if (!sdxc_desktop.running) return SRV_SDXC_UNAVAILABLE;
    enum srv_sdxc_state state = sdxc_desktop.state;
    if (operation == SRV_SDXC_MOUNT && (state == SRV_SDXC_READY || state == SRV_SDXC_EJECTED ||
        state == SRV_SDXC_ERROR)) {
        sdxc_desktop.state = SRV_SDXC_MOUNTING;
    } else if (operation == SRV_SDXC_EJECT && (state == SRV_SDXC_MOUNTED || state == SRV_SDXC_BUSY)) {
        sdxc_desktop.state = SRV_SDXC_EJECTING;
    }
    return sdxc_desktop.state;
}

bool pro81_sdxc_desktop_can_sleep(void) {
    return !sdxc_desktop.running || (!sdxc_desktop.powered && !sdxc_desktop.mounted &&
        sdxc_desktop.state != SRV_SDXC_MOUNTING && sdxc_desktop.state != SRV_SDXC_EJECTING);
}

/* The scheduler is still parked. Never let the polling worker use the
 * retained window until both bridge routing and the PIO-only BAR match. */
bool pro81_sdxc_desktop_resume(bool routed) {
    const struct pci_device *slot = sdxc_desktop.slot;
    bool ready = routed && sdxc_desktop.running && pro81_sdxc_desktop_can_sleep() &&
        slot && sdxc_slot() == slot &&
        (pci_read_config16(slot, PCI_COMMAND) & (PCI_MEMORY | PCI_BUS_MASTER)) == PCI_MEMORY &&
        pci_read_config32(slot, PCI_BAR0) == (sdxc_desktop.base | 0xc) &&
        !pci_read_config32(slot, PCI_BAR0 + 4) &&
        SDHCI32(sdxc_desktop_regs, SDHCI_CAPABILITIES) == 0x176ec8b0 &&
        SDHCI32(sdxc_desktop_regs, SDHCI_PRESENT) != UINT32_MAX;
    if (!ready) sdxc_desktop.running = false;
    console_printf("pro81-sdxc-files: resumed=%u\n", (uint64_t)ready);
    return ready;
}

static bool sdxc_action_done(void *arg) {
    return sdxc_desktop.state != *(const enum srv_sdxc_state *)arg;
}

static bool sdxc_capture_action(enum srv_sdxc_operation operation, enum srv_sdxc_state pending,
    enum srv_sdxc_state completed, uint64_t timeout_ticks) {
    __asm__ volatile ("cli" : : : "memory");
    bool accepted = pro81_sdxc_desktop_control(operation) == pending;
    __asm__ volatile ("sti" : : : "memory");
    if (!accepted) return false;
    struct scheduler_wait_queue wait = {0};
    uint64_t deadline = timer_ticks() + timeout_ticks;
    while (!sdxc_action_done(&pending) && timer_ticks() < deadline) {
        uint64_t next = timer_ticks() + 10;
        if (!scheduler_wait_timeout(&wait, sdxc_action_done, &pending, next)) scheduler_yield();
    }
    return sdxc_desktop.state == completed;
}

void pro81_sdxc_desktop_capture(void) {
    for (unsigned i = 1; i <= 2; i++) {
        console_printf("pro81-sdxc-auto: mount attempt %u of 2\n", (uint64_t)i);
        bool mounted = sdxc_capture_action(SRV_SDXC_MOUNT, SRV_SDXC_MOUNTING, SRV_SDXC_MOUNTED, 9500);
        bool ejected = mounted &&
            sdxc_capture_action(SRV_SDXC_EJECT, SRV_SDXC_EJECTING, SRV_SDXC_EJECTED, 200);
        console_printf("pro81-sdxc-auto: attempt=%u mounted=%u ejected=%u state=%u\n",
            (uint64_t)i, (uint64_t)mounted, (uint64_t)ejected, (uint64_t)sdxc_desktop.state);
        if (mounted && !ejected) break;
        if (sdxc_desktop.state != SRV_SDXC_EJECTED && sdxc_desktop.state != SRV_SDXC_ERROR) break;
    }
}

bool pro81_sdxc_desktop_finish(bool automatic, bool *retired) {
    *retired = true;
    if (!sdxc_desktop.running) return false;
    bool passed = sdxc_desktop.boot_present && sdxc_desktop.mounts >= 2 &&
        sdxc_desktop.ejects == sdxc_desktop.mounts && sdxc_desktop.checked == sdxc_desktop.mounts &&
        (automatic || (sdxc_desktop.insertions && sdxc_desktop.removals));
    sdxc_desktop.running = false;
    bool storage = sdxc_desktop_unmount() && sdxc_desktop_power_off();
    uint64_t removed;
    *retired = storage && vmm_unmap_page_in_space(vmm_kernel_address_space(), window, &removed) &&
        removed == sdxc_desktop.base;
    if (!sdxc_desktop.trial) {
        console_printf("pro81-sdxc-files: retired=%u\n", (uint64_t)*retired);
        return *retired;
    }
    console_printf("pro81-sdxc-files: boot_present=%u inserts=%u removals=%u mounts=%u ejects=%u checked=%u retired=%u result=%s\n",
        (uint64_t)sdxc_desktop.boot_present, sdxc_desktop.insertions, sdxc_desktop.removals,
        sdxc_desktop.mounts, sdxc_desktop.ejects, sdxc_desktop.checked, (uint64_t)*retired,
        passed && *retired ? "PASS" : "INCOMPLETE");
    return passed && *retired;
}
