/* Sample live hardware, not just the completed software drain objects.
 * Each read uses the original owner's guarded alias. No peer destination
 * fence is implied by these system-memory invalidation results. */
static struct {
    bool selected;
    uint32_t context;
    unsigned checks, rounds, phases, pairs, fault;
    uint64_t begin, end;
} peer_watch;

static bool peer_watch_units(void)
{
    uint32_t value;
    static const struct { unsigned offset, expected; } graphics[] = {
        {0x1c,0}, {0x34,0}, {0x24,0}, {0x20,0}, {0x24,0},
        {0x2c,0x08000000}, {0x28,0}, {0x50c,0x12030000},
        {0x508,0}, {0x50c,0x12030000}, {0x2c,0x08000000}, {0x34,0}, {0x1c,0},
    };
    for (unsigned pass=0; pass<2; ++pass) {
        peer_watch.fault = 2;
        if (!peer_active_root_held() ||
            !peer_remap_read(&peer_trial,0x2c,&value) ||
            (value != 0x28000000 && value != 0x08000000) ||
            (peer_watch.context && value != peer_watch.context)) return false;
        peer_watch.context = value;
        if (!peer_remap_read(&peer_trial,0x10c,&value) || value != 0x12030000 ||
            !peer_active_root_held()) return false;
        if (pass) break;
        for (unsigned i=0; i<sizeof(graphics)/sizeof(graphics[0]); ++i) {
            peer_watch.fault = 3+i;
            if (!edp_span_drain_read(&edp_span_drain,graphics[i].offset,&value) ||
                value != graphics[i].expected) return false;
        }
    }
    ++peer_watch.rounds;
    return true;
}

/* Broadwell PRM vol. 12 pp. 22-24. Core Active and Wakeup Request
 * are live signals. Only the RAM rehearsal may tolerate their movement.
 * Count accepted core reads, including one preceding a later refusal. */
#define PEER_CORE_STABLE 0x3fffffffu
static struct {
    bool selected;
    uint32_t counts[4];
} peer_signals;

/* Broadwell PRM vol. 2c p. 493. Only the low half of FORCE_WAKE
 * contains requests. Never apply the write mask to the ACK register. */
static struct {
    bool selected;
    unsigned zero, nonzero, seen;
} peer_mask;

static bool peer_request_clear(uint32_t value)
{
    return peer_mask.selected ? !(value & 0xffffu) : value == 0x10000u;
}

static bool peer_core_admitted(uint32_t value)
{
    return peer_signals.selected ? (value & PEER_CORE_STABLE) == 0x00800000u :
        value == 0x40800000u;
}

/* Preserve the first failure before unwinding the PCI hold. An unavailable
 * MMIO read has no value. Never retry the access for logging. */
static bool peer_trace_selected;
static struct {
    unsigned phase, sample, step, valid;
    uint32_t reg, expected, observed;
    uint64_t at;
} peer_trace;

static bool peer_watch_compare(struct edp_adapter *a, unsigned step, uint32_t reg, uint32_t expected)
{
    uint32_t value = 0;
    bool valid = true;
    if (step == 5) value = edp_smi();
    else valid = edp_read(a,reg,&value);
    if (valid && peer_mask.selected && step == 1) {
        if (reg == INTEL_GT_REQUEST && peer_request_clear(value)) {
            unsigned mask = value >> 16;
            peer_mask.seen |= mask;
            if (mask) ++peer_mask.nonzero;
            else ++peer_mask.zero;
            return true;
        }
    } else if (valid && peer_signals.selected && step == 3) {
        if (reg == 0x138060 && peer_core_admitted(expected) && peer_core_admitted(value)) {
            ++peer_signals.counts[value >> 30];
            return true;
        }
    } else if (valid && value == expected) return true;
    if (peer_trace_selected && !peer_trace.step) {
        peer_trace.phase = peer_owner.phase;
        peer_trace.sample = peer_watch.checks + 1;
        peer_trace.step = step;
        peer_trace.reg = reg;
        peer_trace.valid = valid;
        peer_trace.expected = expected;
        peer_trace.observed = valid ? value : 0;
        peer_trace.at = now(NULL);
    }
    return false;
}

static bool peer_watch_live(struct edp_adapter *a)
{
    if (!peer_watch.selected) return true;
    if (peer_watch.fault) return false;
    peer_watch.fault = 1;
    const unsigned phase = peer_owner.phase;
    const struct peer_cold_sample *cold = &peer_graphics.cold[2];
    if (phase < BDW_FRAME_ADMIT || phase > BDW_FRAME_CLOSE ||
        a->smi != peer_proxy.smi || edp_smi() != a->smi ||
        !peer_core_admitted(cold->core[0]) || !peer_core_admitted(cold->core[1]) ||
        !peer_request_clear(cold->request[0]) || !peer_request_clear(cold->request[1]) ||
        cold->ack[0] || cold->ack[1]) return false;
    const unsigned bit = 1u << (phase-1);
    if (!peer_watch.checks) peer_watch.begin = now(NULL);
    if (!(peer_watch.phases & bit) || !(peer_watch.checks % 64) || peer_watch.end)
        if (!peer_watch_units()) return false;
    peer_watch.fault = 16;
    if (!peer_watch_compare(a,1,INTEL_GT_REQUEST,peer_mask.selected ? 0 : 0x10000) ||
        !peer_watch_compare(a,2,INTEL_GT_ACK,0) ||
        !peer_watch_compare(a,3,0x138060,cold->core[1]) ||
        !peer_watch_compare(a,4,0x138108,cold->residency) ||
        !peer_watch_compare(a,5,0x34,a->smi)) return false;
    ++peer_watch.checks;
    peer_watch.phases |= bit;
    peer_watch.fault = 0;
    return true;
}

static bool peer_watch_close(struct bdw_frame_owner *o)
{
    if (!peer_watch.selected || o->phase != BDW_FRAME_CLOSE) return true;
    struct edp_adapter *a = o->parent;
    if (peer_watch.fault || peer_watch.pairs || peer_watch.end || peer_watch.phases != 15 ||
        !bdw_frame_held(o,BDW_FRAME_CLOSE)) return false;
    for (unsigned i=0; i<BDW_EDP_BACKING_PAGES; ++i) {
        if (!(i % 64) && !bdw_frame_held(o,BDW_FRAME_CLOSE)) return false;
        peer_watch.fault = 17;
        if (!peer_pair_matches(a,PEER_UPPER_PTE + i*8u,0x8c001001ull)) return false;
        peer_watch.fault = 18;
        if (!peer_pair_matches(a,PEER_TILE_PTE + i*8u,0x8d081001ull + i*4096ull)) return false;
        ++peer_watch.pairs;
        peer_watch.fault = 0;
    }
    peer_watch.fault = 19;
    if (!peer_fenced_geometry(a)) return false;
    peer_watch.end = now(NULL);
    peer_watch.fault = 0;
    return peer_watch.end > o->planned && bdw_frame_held(o,BDW_FRAME_CLOSE);
}

static void peer_watch_report(void)
{
    if (peer_mask.selected)
        console_printf("intel-peer-mask: v=1 zero=%u nonzero=%u seen=%x authority=none\n",
            (uint64_t)peer_mask.zero,(uint64_t)peer_mask.nonzero,(uint64_t)peer_mask.seen);
    if (peer_signals.selected)
        console_printf("intel-peer-signals: v=1 neither=%u wake=%u active=%u both=%u engines=0 destination=0 authority=none\n",
            (uint64_t)peer_signals.counts[0],(uint64_t)peer_signals.counts[1],
            (uint64_t)peer_signals.counts[2],(uint64_t)peer_signals.counts[3]);
    if (peer_trace_selected)
        console_printf("intel-peer-trace: v=1 phase=%u sample=%u step=%u reg=%x valid=%u expected=%x observed=%x at=%u authority=none\n",
            (uint64_t)peer_trace.phase,(uint64_t)peer_trace.sample,(uint64_t)peer_trace.step,
            (uint64_t)peer_trace.reg,(uint64_t)peer_trace.valid,(uint64_t)peer_trace.expected,
            (uint64_t)peer_trace.observed,peer_trace.at);
    console_printf("intel-peer-watch: v=1 checks=%u rounds=%u context=%x phases=%u pairs=%u fault=%u begin=%u end=%u destination=0 engines=0 l3=0 authority=none\n",
        (uint64_t)peer_watch.checks,(uint64_t)peer_watch.rounds,(uint64_t)peer_watch.context,(uint64_t)peer_watch.phases,
        (uint64_t)peer_watch.pairs,(uint64_t)peer_watch.fault,peer_watch.begin,peer_watch.end);
}
