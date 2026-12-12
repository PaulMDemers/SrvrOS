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

static bool peer_watch_live(struct edp_adapter *a)
{
    if (!peer_watch.selected) return true;
    if (peer_watch.fault) return false;
    peer_watch.fault = 1;
    const unsigned phase = peer_owner.phase;
    const struct peer_cold_sample *cold = &peer_graphics.cold[2];
    uint32_t req, ack, core, ticks;
    if (phase < BDW_FRAME_ADMIT || phase > BDW_FRAME_CLOSE ||
        a->smi != peer_proxy.smi || edp_smi() != a->smi ||
        cold->core[0] != 0x40800000 || cold->core[1] != cold->core[0] ||
        cold->request[0] != 0x10000 || cold->request[1] != 0x10000 ||
        cold->ack[0] || cold->ack[1]) return false;
    const unsigned bit = 1u << (phase-1);
    if (!peer_watch.checks) peer_watch.begin = now(NULL);
    if (!(peer_watch.phases & bit) || !(peer_watch.checks % 64) || peer_watch.end)
        if (!peer_watch_units()) return false;
    peer_watch.fault = 16;
    if (!edp_read(a,INTEL_GT_REQUEST,&req) || req != 0x10000 ||
        !edp_read(a,INTEL_GT_ACK,&ack) || ack ||
        !edp_read(a,0x138060,&core) || core != cold->core[1] ||
        !edp_read(a,0x138108,&ticks) || ticks != cold->residency ||
        edp_smi() != a->smi) return false;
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
    console_printf("intel-peer-watch: v=1 checks=%u rounds=%u context=%x phases=%u pairs=%u fault=%u begin=%u end=%u destination=0 engines=0 l3=0 authority=none\n",
        (uint64_t)peer_watch.checks,(uint64_t)peer_watch.rounds,(uint64_t)peer_watch.context,(uint64_t)peer_watch.phases,
        (uint64_t)peer_watch.pairs,(uint64_t)peer_watch.fault,peer_watch.begin,peer_watch.end);
}
