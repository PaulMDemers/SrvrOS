/* Workspace-only Air7,2. The peer hold runs on the sole CPU before driver attachment,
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
    bool wlan_parked, retained;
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
    if (!hold->retained || s->bus==3) {
        for (unsigned j = 0; j < 6; j++)
            if (pci_read_config32(p, 0x10 + j * 4) != p->bar[j]) return NULL;
    }
    uint8_t cap = air_peer_cap(p);
    if (!cap || (!capture && cap != hold->express[i])) return NULL;
    if (capture) hold->express[i] = cap;
    return p;
}

/* Before the readiness light, allow a slow returning Thunderbolt
 * switch to settle while USB is still online. This is read-only. The
 * later hold must independently revalidate the entire peer set. */
struct air_nhi_sample {
    uint16_t bridge, command;
    unsigned polls;
};
static bool air_nhi_ready(struct air_nhi_sample *result) {
    const struct pci_device *bridge=pci_device_at(19), *nhi=pci_device_at(25);
    *result=(struct air_nhi_sample){UINT16_MAX,UINT16_MAX,0};
    if (pci_device_count()!=26 || !bridge || bridge->bus!=5 || bridge->device ||
        bridge->function || bridge->vendor_id!=0x8086 || bridge->device_id!=0x156b ||
        !nhi || nhi->bus!=7 || nhi->device || nhi->function) return false;
    for (unsigned i=0;i<=250;i++) {
        if (i && !timer_delay_us(1000)) break;
        result->polls++;
        if (pci_read_config32(bridge,0)!=0x156b8086) return false;
        result->bridge=pci_read_config16(bridge,4);
        if (result->bridge==UINT16_MAX) return false;
        if (!result->bridge) continue;
        if (result->bridge!=7) return false;
        uint32_t id=pci_read_config32(nhi,0);
        if (id==UINT32_MAX) continue;
        if (id!=air_peers[3].id) return false;
        result->command=pci_read_config16(nhi,4);
        struct air_peer_hold probe={0};
        return result->command==air_peers[3].original && air_peer_match(&probe,3,true) &&
            pci_read_config16(nhi,4)==result->command && pci_read_config16(bridge,4)==result->bridge;
    }
    return false;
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

/* After S3 the camera, SSD and upstream switch have lost their
 * assignments. Require disabled paths and an inaccessible lower switch
 * on every check. Never replay boot commands into these functions. */
static bool air_dormant_paths(void) {
    static const unsigned disabled[] = {9,11,12,16,18,19};
    for (unsigned i=0; i<sizeof disabled/sizeof disabled[0]; i++) {
        const struct pci_device *p=pci_device_at(disabled[i]);
        if (!p || pci_read_config16(p,4) ||
            pci_read_config32(p,0)!=((uint32_t)p->device_id<<16|p->vendor_id)) return false;
    }
    const struct pci_device *bridge=pci_device_at(19);
    if (bridge->bus!=5 || bridge->device || bridge->function ||
        pci_read_config32(bridge,0)!=0x156b8086 || (pci_read_config32(bridge,0x18)&0xffff00)) return false;
    for (unsigned i=20;i<26;i++) {
        const struct pci_device *p=pci_device_at(i);
        if (!p || pci_read_config32(p,0)!=UINT32_MAX) return false;
    }
    return true;
}

static bool air_peer_devices(struct air_peer_hold *hold, bool capture) {
    if (hold->retained && (!hold->wlan_parked || !air_dormant_paths())) return false;
    for (unsigned i = 0; i < AIR_PEER_COUNT; i++) {
        const struct air_peer_spec *s = &air_peers[i];
        if (hold->retained && s->bus==7) continue;
        const struct pci_device *p = air_peer_match(hold, i, capture);
        uint16_t expected=hold->wlan_parked && s->bus==3 ? 0x402 :
            hold->retained ? 0 : capture ? s->original : s->held;
        if (!air_peer_idle(hold, i, p, expected, false)) {
            hold->failed_bus = s->bus;
            return false;
        }
    }
    hold->checked++;
    return true;
}

static bool air_peers_check(struct air_peer_hold *hold, bool capture) {
    const struct pci_device *usb = pci_device_at(3);
    if (pci_device_count() != 26 || !usb || usb->bus || usb->device != 20 || usb->function ||
        pci_read_config32(usb, 0) != 0x9cb18086 || pci_read_config16(usb, 4) != 2) return false;
    return air_peer_devices(hold,capture);
}

static bool air_peers_begin(struct air_peer_hold *hold) {
    if (hold->checked || hold->attempted || !air_peers_check(hold, true)) return false;
    if (hold->retained) return air_peers_check(hold, false);
    for (unsigned i = 0; i < AIR_PEER_COUNT; i++) {
        const struct air_peer_spec *s = &air_peers[i];
        /* Before STA starts, its controller holds MMIO with INTx masked
         * and no bus mastering. Never give this device inherited DMA. */
        if (s->original == s->held || (s->bus==3 && hold->wlan_parked)) continue;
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

/* Captured after peer DMA permissions are removed. Compare resources
 * against enumeration and keep the bridge windows separately. Never
 * write configuration to try to recreate a missing or moved function. */
enum { AIR_FUNCTIONS = 26, AIR_BRIDGES = 11 };
struct air_routes {
    uint16_t command[AIR_FUNCTIONS];
    uint32_t window[AIR_BRIDGES][7];
    uint32_t dormant_bar[2][6];
    bool captured, command_only, downstream, retained;
};

static bool air_routes_check(struct air_routes *saved, bool capture) {
    /* A command mismatch must not hide a later lost bridge or BAR.
     * Classify it only after the entire resource comparison succeeds. */
    saved->command_only = saved->downstream = false;
    bool changed = false;
    if (saved->captured == capture || pci_device_count() != AIR_FUNCTIONS) return false;
    if (saved->retained && !air_dormant_paths()) return false;
    unsigned bridges = 0;
    for (unsigned i = 0; i < (saved->retained ? 20u : AIR_FUNCTIONS); ++i) {
        const struct pci_device *p = pci_device_at(i);
        saved->downstream = p && p->bus;
        if (!p || pci_read_config32(p, 0) != ((uint32_t)p->device_id << 16 | p->vendor_id) ||
            pci_read_config8(p, 0x0e) != p->header_type) return false;
        bool bridge = p->class_code == 6 && p->subclass == 4;
        if ((p->header_type & 127) != (unsigned)bridge) return false;
        uint16_t command = pci_read_config16(p, 4);
        if (command == UINT16_MAX) return false;
        if (capture) saved->command[i] = command;
        else if (saved->command[i] != command) changed = true;
        for (unsigned k = 0; k < (bridge ? 2u : 6u); ++k) {
            uint32_t bar=pci_read_config32(p, 0x10 + 4*k);
            if (saved->retained && (i==16 || i==18)) {
                uint32_t *word=&saved->dormant_bar[i==18][k];
                if (command || bar==UINT32_MAX) return false;
                if (capture) *word=bar;
                else if (*word!=bar) return false;
            } else if (bar!=p->bar[k]) return false;
        }
        if (!bridge) continue;
        if (bridges >= AIR_BRIDGES) return false;
        for (unsigned k = 0; k < 7; ++k) {
            /* Bus numbers, I/O range (exclude secondary status),
             * memory, prefetchable memory and upper address fields. */
            uint32_t word = pci_read_config32(p, 0x18 + 4*k);
            if (k == 1) word &= 0xffff;
            if (capture) saved->window[bridges][k] = word;
            else if (saved->window[bridges][k] != word) return false;
        }
        ++bridges;
    }
    if (bridges != (saved->retained ? 6u : AIR_BRIDGES)) return false;
    saved->downstream = false;
    saved->captured = true;
    saved->command_only = changed;
    return !changed;
}
