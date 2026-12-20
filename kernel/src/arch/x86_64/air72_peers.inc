/* Workspace-only Air7,2. Called on the sole CPU before driver attachment,
 * with xHCI halted and interrupts masked. This tests reversible permission
 * changes and PCIe Transactions Pending, not retirement of posted writes. */
struct air_peer_spec {
    unsigned index, bus;
    uint32_t id, class_revision, subsystem;
    uint16_t original, held;
};

static const struct air_peer_spec air_peers[] = {
    {16, 2, 0x157014e4, 0x04800000, 0x157014e4, 6, 2}, /* camera */
    {17, 3, 0x43a014e4, 0x02800003, 0x0117106b, 6, 2}, /* WLAN */
    {18, 4, 0xa801144d, 0x01060101, 0xa801144d, 6, 6}, /* SSD, observe only */
    {25, 7, 0x156a8086, 0x08800000, 0x00000000, 7, 3}, /* Thunderbolt NHI */
};
enum { AIR_PEER_COUNT = sizeof air_peers / sizeof *air_peers };
struct air_peer_hold {
    uint8_t express[AIR_PEER_COUNT];
    uint16_t status[AIR_PEER_COUNT];
    unsigned attempted, verified, checked, failed_bus;
};

/* Type 0 headers only. Bound the conventional list and reject cycles,
 * misalignment, multiple Express capabilities and truncated Device Status. */
static uint8_t air_peer_cap(const struct pci_device *p) {
    uint16_t status = pci_read_config16(p, 6);
    if (status == UINT16_MAX || !(status & 0x10)) return 0;
    uint64_t seen = 0;
    uint8_t cap = 0;
    for (unsigned off = pci_read_config8(p, 0x34); off; ) {
        if (off < 0x40 || (off & 3) || (seen & (1ull << (off / 4)))) return 0;
        seen |= 1ull << (off / 4);
        uint32_t h = pci_read_config32(p, off);
        if (h == UINT32_MAX) return 0;
        if ((h & 255) == 0x10) {
            unsigned version = (h >> 16) & 15, type = (h >> 20) & 15;
            if (cap || off > 0xf4 || (version != 1 && version != 2) || type > 1) return 0;
            cap = off;
        }
        off = (h >> 8) & 255;
    }
    return cap;
}

static const struct pci_device *air_peer_match(struct air_peer_hold *hold, unsigned i, bool capture) {
    const struct air_peer_spec *s = &air_peers[i];
    const struct pci_device *p = pci_device_at(s->index);
    if (!p || p->bus != s->bus || p->device || p->function ||
        (((uint32_t)p->device_id << 16) | p->vendor_id) != s->id ||
        pci_read_config32(p, 0) != s->id || pci_read_config32(p, 8) != s->class_revision ||
        pci_read_config32(p, 0x2c) != s->subsystem || (pci_read_config8(p, 0xe) & 127)) return NULL;
    for (unsigned j = 0; j < 6; j++)
        if (pci_read_config32(p, 0x10 + j * 4) != p->bar[j]) return NULL;
    uint8_t cap = air_peer_cap(p);
    if (!cap || (!capture && cap != hold->express[i])) return NULL;
    if (capture) hold->express[i] = cap;
    return p;
}

static bool air_peer_idle(struct air_peer_hold *hold, unsigned i, const struct pci_device *p,
                          uint16_t command, bool wait) {
    if (!p || pci_read_config16(p, 4) != command) return false;
    for (unsigned n = 0; n < 1000; n++) {
        uint16_t status = pci_read_config16(p, hold->express[i] + 10);
        hold->status[i] = status;
        if (status == UINT16_MAX || (status & 6)) return false;
        if (!(status & 0x20)) return pci_read_config16(p, 4) == command;
        if (!wait || !timer_delay_us(10)) break;
    }
    return false;
}

static bool air_peers_check(struct air_peer_hold *hold, bool capture) {
    const struct pci_device *usb = pci_device_at(3);
    if (pci_device_count() != 26 || !usb || usb->bus || usb->device != 20 || usb->function ||
        pci_read_config32(usb, 0) != 0x9cb18086 || pci_read_config16(usb, 4) != 2) return false;
    for (unsigned i = 0; i < AIR_PEER_COUNT; i++) {
        const struct air_peer_spec *s = &air_peers[i];
        const struct pci_device *p = air_peer_match(hold, i, capture);
        if (!air_peer_idle(hold, i, p, capture ? s->original : s->held, false)) {
            hold->failed_bus = s->bus;
            return false;
        }
    }
    hold->checked++;
    return true;
}

static bool air_peers_begin(struct air_peer_hold *hold) {
    if (hold->checked || hold->attempted || !air_peers_check(hold, true)) return false;
    for (unsigned i = 0; i < AIR_PEER_COUNT; i++) {
        const struct air_peer_spec *s = &air_peers[i];
        if (s->original == s->held) continue;
        hold->failed_bus = s->bus;
        const struct pci_device *p = air_peer_match(hold, i, false);
        if ((s->original ^ s->held) != 4 || (s->held & 4) ||
            !air_peer_idle(hold, i, p, s->original, false)) return false;
        hold->attempted |= 1u << i;
        pci_write_config16(p, 4, s->held);
        if (!air_peer_idle(hold, i, p, s->held, true)) return false;
        hold->verified |= 1u << i;
        hold->failed_bus = 0;
    }
    return air_peers_check(hold, false);
}

/* Include a write whose readback failed. Never enable a replacement
 * function or overwrite a command that changed outside the transaction. */
static bool air_peers_restore(struct air_peer_hold *hold) {
    bool ok = true;
    for (unsigned i = AIR_PEER_COUNT; i-- > 0; ) {
        if (!(hold->attempted & (1u << i))) continue;
        const struct air_peer_spec *s = &air_peers[i];
        const struct pci_device *p = air_peer_match(hold, i, false);
        uint16_t live = p ? pci_read_config16(p, 4) : UINT16_MAX;
        if (live == s->held && s->held != s->original) {
            pci_write_config16(p, 4, s->original);
            live = pci_read_config16(p, 4);
        }
        if (live != s->original) {
            hold->failed_bus = s->bus;
            ok = false;
        }
    }
    return ok;
}
