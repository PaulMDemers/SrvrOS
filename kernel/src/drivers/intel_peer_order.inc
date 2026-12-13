/* Indices in intel_peer_pci_hold.c, including bridges. The integrated
 * functions require separate evidence. Transactions Pending covers only
 * non-posted traffic. No value here certifies posted write retirement. */
#define AIR_EXPRESS 0x03ff1f00u
struct peer_order_bits {
    uint32_t relaxed, snoop_off, ido, pending;
};

static struct {
    bool selected;
    unsigned rounds, fault;
    uint64_t before, after;
    struct peer_order_bits bits;
    uint32_t config[INTEL_AIR7_2_PCI_FUNCTIONS];
} peer_order;

static bool peer_order_cap(const struct pci_device *dev, uint32_t bit,
                           struct peer_order_bits *bits, uint32_t *config, uint64_t limit)
{
    uint64_t seen = 0;
    unsigned pos = pci_read_config8(dev, 0x34);
    while (pos >= 0x40 && pos <= 0xfc && !(pos & 3) && now(NULL) < limit) {
        uint64_t slot = 1ull << (pos / 4);
        if (seen & slot) return false;
        seen |= slot;
        uint32_t cap = pci_read_config32(dev, pos);
        if ((cap & 255) != 0x10) {
            pos = (cap >> 8) & 255;
            continue;
        }
        unsigned version = (cap >> 16) & 15;
        if ((version != 1 && version != 2) || pos > (version == 2 ? 0xd4u : 0xf4u))
            return false;
        uint32_t control = pci_read_config32(dev, pos + 8);
        uint16_t ext = version == 2 ? pci_read_config16(dev, pos + 0x28) : 0;
        if ((control >> 16) == UINT16_MAX || (uint16_t)control == UINT16_MAX ||
            ext == UINT16_MAX) return false;
        *config = (control & 0xffff) | ((uint32_t)(ext & 0x300) << 8) |
            (version << 20) | (pos << 24);
        if (control & 0x10) bits->relaxed |= bit;
        if (control & 0x800) bits->snoop_off |= bit;
        if (ext & 0x100) bits->ido |= bit;
        if (control & (1u << 21)) bits->pending |= bit;
        return true;
    }
    return false;
}

static bool peer_order_sample(unsigned round, uint16_t held)
{
    if (!peer_order.selected) return true;
    struct peer_order_bits bits = {0};
    uint64_t limit = edp_span_drain.begin + EDP_SPAN_PCI_LIMIT_US - 5000;
    if (edp_span_drain.frame_deadline < limit) limit = edp_span_drain.frame_deadline;
    if (peer_trial.scanout_limit < limit) limit = peer_trial.scanout_limit;
    if (peer_trial.remap.deadline < limit) limit = peer_trial.remap.deadline;
    peer_order.fault = 1;
    if (round != peer_order.rounds || round > 1 || peer_order.after ||
        pci_device_count() != INTEL_AIR7_2_PCI_FUNCTIONS) return false;
    for (unsigned i = 0; i < INTEL_AIR7_2_PCI_FUNCTIONS; ++i) {
        struct intel_peer_pci_function live, *base = &peer_trial.inventory[i];
        peer_order.fault = 2 + i;
        if (now(NULL) >= limit || !peer_pci_sample(NULL, i, &live) ||
            live.identity != base->identity || live.requester != base->requester ||
            live.header != base->header || live.command != (i == 1 ? held : base->command))
            return false;
        uint32_t bit = 1u << i, config;
        if (!(AIR_EXPRESS & bit)) continue;
        peer_order.fault = 32 + i;
        if (!peer_order_cap(pci_device_at(i), bit, &bits, &config, limit) ||
            (round && config != peer_order.config[i])) return false;
        peer_order.config[i] = config;
    }
    peer_order.fault = 1;
    uint64_t at = now(NULL);
    if (!at || at >= limit || (round && at <= peer_order.before)) return false;
    if (round) {
        peer_order.after = at;
        peer_order.bits.pending |= bits.pending;
    } else {
        peer_order.before = at;
        peer_order.bits = bits;
    }
    ++peer_order.rounds;
    peer_order.fault = 0;
    return true;
}

static void peer_order_report(void)
{
    if (!peer_order.selected) return;
    console_printf("intel-peer-order: v=1 rounds=%u fault=%u before=%u after=%u relaxed=%x no_snoop=%x ido=%x pending=%x destination=0 engines=0 authority=none\n",
        (uint64_t)peer_order.rounds, (uint64_t)peer_order.fault, peer_order.before, peer_order.after,
        (uint64_t)peer_order.bits.relaxed, (uint64_t)peer_order.bits.snoop_off,
        (uint64_t)peer_order.bits.ido, (uint64_t)peer_order.bits.pending);
}
