/* Private single-boot-CPU Pro trial only. No release, device enable,
 * interrupt store or DMA transition. Retain even partial acquisitions. */
enum { PEERS = 22, INPUTS = 24, OTHERS = PEERS - 2,
       GROUPS = (OTHERS + PCI_CLAIM_MEMBERS - 1) / PCI_CLAIM_MEMBERS };
static struct pci_claim groups[GROUPS];
static struct ioapic_hold inputs[INPUTS];
static const struct pci_device *host_usb, *held_card, *held_port;
static bool started, acquired, usb_skipped;
static unsigned snapshots;

bool pro112_peer_fail(void) {
    lost = true;
    pci_claim_quarantine(&route_claim);
    for (unsigned i=0; i<GROUPS; i++) pci_claim_quarantine(&groups[i]);
    return false;
}

static bool intact(void) {
    if (!acquired || lost || pci_device_count() != PEERS + 1 ||
        pci_claim_state(&route_claim) != PCI_CLAIMED) return false;
    for (unsigned i=0; i<GROUPS; i++)
        if (pci_claim_state(&groups[i]) != PCI_CLAIMED) return false;
    for (unsigned i=0; i<INPUTS; i++)
        if (!ioapic_hold_check(&inputs[i])) return false;
    return !lost;
}

bool pro112_peer_start(const struct pci_device *const *devices, unsigned count) {
    if (started || active || lost || !devices || count != PEERS) return pro112_peer_fail();
    started = true;
    const struct pci_device *rest[OTHERS];
    unsigned n = 0;
    for (unsigned i=0; i<PEERS; i++) {
        const struct pci_device *d = devices[i];
        if (!d || d != pci_device_at(i+(i>=2))) return pro112_peer_fail();
        unsigned rid = (d->bus << 8) | (d->device << 3) | d->function;
        if (rid == 0x200) held_card = d;
        else if (rid == 0xe2) held_port = d;
        else {
            if (rid == 0xa0) host_usb = d;
            if (n >= OTHERS) return pro112_peer_fail();
            rest[n++] = d;
        }
    }
    const struct pci_device *pair[] = {held_card, held_port};
    if (n != OTHERS || !host_usb || !held_card || !held_port ||
        !pci_claim_open(&route_claim, pair, 2)) return pro112_peer_fail();
    for (unsigned i=0; i<GROUPS; i++) {
        unsigned at = i * PCI_CLAIM_MEMBERS, size = OTHERS - at;
        if (size > PCI_CLAIM_MEMBERS) size = PCI_CLAIM_MEMBERS;
        if (!pci_claim_open(&groups[i], rest + at, size)) return pro112_peer_fail();
    }
    /* The only unmasked route is the existing edge-triggered serial input.
     * GSI 18 also gets its original independent route-hold key at entry. */
    const struct acpi_ioapic_info *info = acpi_ioapic();
    if (!info || !info->present || info->id != 2 || info->address != 0xfec00000 ||
        info->gsi_base) return pro112_peer_fail();
    for (unsigned i=0; i<INPUTS; i++)
        if (!ioapic_hold_gsi(&inputs[i], i, i == 4 ? 36 : MASKED, 0)) return pro112_peer_fail();
    acquired = true;
    if (!intact()) return pro112_peer_fail();
    return true;
}

bool pro112_peer_snapshot(unsigned phase) {
    static const unsigned route_checks[] = {0, 0, 3, 4};
    if (phase >= 4 || snapshots != phase || next != route_checks[phase] ||
        (phase >= 2) != consumed || (phase == 3) != usb_skipped || !intact()) return pro112_peer_fail();
    snapshots++;
    console_printf("pro112-peerhold: phase=%u claims=22 inputs=24 masked=23 serial=36 usb_skipped=%u\n",
                   (uint64_t)phase, (uint64_t)usb_skipped);
    return true;
}

/* Normal xHCI initialization requests the already observed Command word.
 * Suppress just that redundant store. No aliased or copied descriptors. */
bool pro112_peer_skip(const struct pci_device *d, uint8_t off, uint16_t value) {
    if (!started || !d || d != host_usb || off != 4 || value != 6) return false;
    uint32_t command, id;
    if (usb_skipped || snapshots != 3 || !intact() ||
        !pro112_census_read(d, 0, &id) || id != 0x8c318086 ||
        !pro112_census_read(d, 4, &command) || (uint16_t)command != value) return reject();
    usb_skipped = true;
    return true;
}
