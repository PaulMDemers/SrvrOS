/* Gen6 wake and ring profiles share the same initial observations.
 * Only the ring and presentation profiles include the BCS control store. */
static bool survey_matches(void) {
    const unsigned tail = 32784;
    if (trial.table_bytes != 0x200000 || trial.cap != 0xc280619e ||
        trial.occupied != 2 * SLOT_PAGES || trial.snapshot[0] != 0x8ba00003 ||
        trial.snapshot[tail - 1] == trial.snapshot[0]) return false;
    for (unsigned i = tail; i < COUNT(trial.snapshot); i++)
        if (trial.snapshot[i] != trial.snapshot[0]) return false;
    return true;
}

struct ring_sample { uint32_t ctl, start, head, tail; };
static const unsigned ring_bases[] = {0x2000, 0x12000, 0x22000};

/* The ACK must stay high. A second successful wake cannot repair a lost
 * observation. Read every ring even if the first is enabled. */
static bool awake_now(void) {
    uint32_t ack = RD(ACK);
    return ack != UINT32_MAX && (ack & 1) && !(RD(0x13805c) & 7) && !(RD(0x138060) & 7);
}

static bool read_rings(struct ring_sample *out) {
    for (unsigned i = 0; i < COUNT(ring_bases); i++) {
        unsigned base = ring_bases[i];
        if (!page_ok(base) || !awake_now()) return false;
        out[i].ctl = RD(base + 0x3c);
        out[i].start = RD(base + 0x38);
        out[i].head = RD(base + 0x34);
        out[i].tail = RD(base + 0x30);
        if (!awake_now()) return false;
    }
    return true;
}

static bool sample_rings(struct ring_sample *out) {
    return route(0, trial.flips) && read_rings(out);
}

static bool report_rings(const struct ring_sample *a, const struct ring_sample *b) {
    bool quiet = true;
    for (unsigned i = 0; i < COUNT(ring_bases); i++) {
        bool stable = a[i].ctl == b[i].ctl && a[i].start == b[i].start &&
            a[i].head == b[i].head && a[i].tail == b[i].tail;
        bool disabled = !(a[i].ctl & 1) && a[i].start != UINT32_MAX &&
            a[i].head != UINT32_MAX && a[i].tail != UINT32_MAX &&
            !((a[i].head ^ a[i].tail) & 0x1ffffc);
        console_printf("pro81-wake: ring=%x ctl=%x start=%x head=%x tail=%x stable=%u disabled_empty=%u\n",
            (uint64_t)ring_bases[i], (uint64_t)a[i].ctl, (uint64_t)a[i].start,
            (uint64_t)a[i].head, (uint64_t)a[i].tail, (uint64_t)stable, (uint64_t)disabled);
        if (!stable || !disabled) quiet = false;
    }
    return quiet;
}

#if SRVROS_PRO81_PRIVATE >= 4
#include "pro81_ring.inc"
#endif
#if SRVROS_PRO81_PRIVATE >= 5
#include "pro81_flip.inc"
#endif

static enum pro81_display_result wake_trial(const char **stage) {
    struct ring_sample a[COUNT(ring_bases)], b[COUNT(ring_bases)];
    *stage = "wake-entry";
    if (!route(0, trial.flips) || !page_ok(0xa000) || RD(FORCE) || RD(ACK)) return PRO81_REFUSED;
    request_wake(true);
    bool acknowledged = wake_ack(true);
    bool first = acknowledged && sample_rings(a);
    bool unchanged = first && census(false);
    bool second = unchanged && sample_rings(b);
    bool lost = acknowledged && (!first || !second || !awake_now());

#if SRVROS_PRO81_PRIVATE >= 4
    bool attempted = false;
    bool parked = second && !lost && ring_check(a, b, &attempted, &lost);
    if (second && !awake_now()) lost = true;
#endif
#if SRVROS_PRO81_PRIVATE >= 5
    enum pro81_display_result presentation = PRO81_REFUSED;
    const char *phase = "park-check";
    if (parked && !lost) {
        trial.awake = true;
        presentation = present_parked(&phase);
        if (presentation == PRO81_MAPPING_FAULT) {
            /* No further stores when scanout or a published PTE is unknown. */
            *stage = phase;
            return presentation;
        }
        if (!awake_now()) lost = true;
        trial.awake = false;
    }
#endif
    /* Always return our request when its identity is still established.
     * Neither a missed acknowledgement nor an active ring permits a retry. */
    *stage = "wake-release";
    if (!identity() || !page_ok(0xa000)) return PRO81_MAPPING_FAULT;
    request_wake(false);
    bool released = wake_ack(false) && !RD(FORCE) && !RD(ACK);
    bool restored = released && route(0, trial.flips) && census(false) &&
        framebuffer(trial.fb, trial.root) && route(0, trial.flips);
    console_printf("pro81-wake: acknowledged=%u samples=%u released=%u unchanged=%u\n",
        (uint64_t)acknowledged, (uint64_t)first + second, (uint64_t)released, (uint64_t)restored);
#if SRVROS_PRO81_PRIVATE >= 4
    console_printf("pro81-ring: attempts=%u verified=%u\n", (uint64_t)attempted, (uint64_t)parked);
    if (attempted && !parked) { *stage = "disable-fault"; return PRO81_MAPPING_FAULT; }
#endif
    if (!restored || lost) return PRO81_MAPPING_FAULT;
    if (!acknowledged) { *stage = "wake-timeout"; return PRO81_REFUSED; }
#if SRVROS_PRO81_PRIVATE >= 4
    (void)report_rings(a, b);
    if (!parked) { *stage = "ring-entry"; return PRO81_REFUSED; }
#if SRVROS_PRO81_PRIVATE >= 5
    *stage = phase;
    return presentation;
#else
    *stage = "parked";
#endif
#else
    if (!report_rings(a, b)) { *stage = "rings"; return PRO81_REFUSED; }
    *stage = "quiet";
#endif
    return PRO81_CAPTURED;
}
