/* Synchronous transitions and return to the original surface. No mode, plane
 * control, tiling fence, PCI, interrupt or firmware pixel stores here. */
#ifdef SRVROS_PRO81_NORMAL
/* S3 can reset all rings. Never start a command streamer to recreate the
 * firmware's parked geometry. Pin the observed empty state until next S3. */
static bool rings_reset(const struct ring_sample *s) {
    for (unsigned i = 0; i < COUNT(ring_bases); i++)
        if (s[i].ctl || s[i].start || s[i].head || s[i].tail) return false;
    return true;
}
#endif

static bool engines_idle(void) {
#if SRVROS_PRO81_PRIVATE >= 5
    struct ring_sample live[COUNT(ring_bases)];
    struct parser_state p;
    if (!trial.awake || !held() || !read_rings(live)) return false;
#ifdef SRVROS_PRO81_NORMAL
    if (trial.reset_rings ? !rings_reset(live) : !captured_rings(live, 0xf000)) return false;
#else
    if (!captured_rings(live, 0xf000)) return false;
#endif
    return parser_idle(&p) && p.mode == 0x200 && !p.pending && !p.batch && !p.instpm;
#else
    static const uint32_t engines[] = {0x2000, 0x12000, 0x22000};
    if (!trial.awake || !wake_ack(true)) return false;
    for (unsigned i = 0; i < COUNT(engines); i++) {
        uint32_t base = engines[i], ctl = RD(base + 0x3c);
        uint32_t head = RD(base + 0x34), tail = RD(base + 0x30);
        if ((ctl & 1) || head == UINT32_MAX || tail == UINT32_MAX ||
            ((head ^ tail) & 0x1ffffc)) {
            console_printf("pro81-private: engine=%x ctl=%x head=%x tail=%x\n",
                (uint64_t)base, (uint64_t)ctl, (uint64_t)head, (uint64_t)tail);
            return false;
        }
    }
    return wake_ack(true);
#endif
}

static bool invalidate(void) {
    if (!held() || !page_ok(0x101000) || !engines_idle()) return false;
    store_reg(INVALIDATE, 1);
    /* Posting read only. Never certify translation retirement or free backing. */
    return RD(INVALIDATE) != UINT32_MAX;
}

static unsigned journal_slot(unsigned i) {
    return slots[i / SLOT_PAGES].first + i % SLOT_PAGES;
}

static bool bind(void) {
    while (trial.written < BIND_PAGES) {
        unsigned i = trial.written;
        uint32_t reg = GGTT_OFFSET + 4 * journal_slot(i);
        if (!(i % 64) && (!route(0, trial.flips) || !engines_idle() || !page_ok(reg & ~4095u))) return false;
        if (RD(reg) != trial.snapshot[journal_slot(i)]) return false;
        trial.published = true;
        store_reg(reg, binding(i));
        trial.written++;
        if (RD(reg) != binding(i)) return false;
    }
    return invalidate() && census(false);
}

static bool clear_bindings(void) {
    if (!route(0, trial.flips) || !engines_idle() || !census(false)) return false;
    while (trial.written) {
        unsigned i = trial.written - 1;
        uint32_t reg = GGTT_OFFSET + 4 * journal_slot(i);
        if (!(trial.written % 64) && (!route(0, trial.flips) || !engines_idle() || !page_ok(reg & ~4095u)))
            return false;
        if (RD(reg) != binding(i)) return false;
        uint32_t original = trial.snapshot[journal_slot(i)];
        store_reg(reg, original);
        if (RD(reg) != original) return false;
        trial.written--;
    }
    return invalidate() && census(false) && route(0, trial.flips);
}

static bool present(uint32_t from, uint32_t to, unsigned frames) {
    DESKTOP_PHASE("pre-arm");
    if (from == to || (to && to != FIRST && !(SLOT_COUNT == 2 && to == SECOND))) return false;
    if (trial.written != BIND_PAGES || !engines_idle() || !page_ok(0x70000) || !route(from, trial.flips)) return false;
    DESKTOP_PHASE("destination");
    /* Never arm a changed destination. The firmware image has no backup. */
    for (unsigned i = 0; i < (to ? SLOT_PAGES : PAGES); i++) {
        uint32_t reg = GGTT_OFFSET + to / 1024 + i * 4;
#if SRVROS_PRO81_PRIVATE == 7
        if (trial.runtime && !(i % 1024) && !page_ok(reg)) return false;
#endif
        if (!reg_matches(reg, UINT32_MAX, to ? binding((to == SECOND ? SLOT_PAGES : 0) + i) : samples[1].entries[i])) return false;
    }
    DESKTOP_PHASE("ready");
    if (!route(from, trial.flips) || !engines_idle()) return false;
    uint32_t first = RD(FRAME_COUNT), latch = first;
    uint64_t start = timer_monotonic_us();
    bool live = false;
    DESKTOP_PHASE("arm");
#if SRVROS_PRO81_PRIVATE == 7
    trial.arm_frame = first;
    trial.poll_frame = trial.poll_live = trial.poll_delta = 0;
#endif
    trial.arms++;
    store_reg(PLANE_SURF, to);
    if (!reg_matches(PLANE_SURF, UINT32_MAX, to)) return false;
    DESKTOP_PHASE("poll");
    for (unsigned i = 0; i < 20000 && timer_monotonic_us() - start < 800000; i++) {
#if SRVROS_PRO81_PRIVATE == 7
        if (!(i % 8) && !desktop_checkpoint()) return false;
#endif
        if (!timer_delay_us(100) || !identity()) return false;
#if SRVROS_PRO81_PRIVATE >= 5
        if (!awake_now()) return false;
#endif
        uint32_t actual = RD(PLANE_LIVE), delta = RD(FLIPS) - trial.flips;
        uint32_t frame = RD(FRAME_COUNT);
#if SRVROS_PRO81_PRIVATE == 7
        trial.poll_frame = frame;
        trial.poll_live = actual;
        trial.poll_delta = delta;
#endif
        if (delta > 1 || frame - first > 50 || !reg_matches(PLANE_SURF, UINT32_MAX, to) ||
            (actual != from && actual != to)) return false;
        if (!live && actual == to && delta == 1 && frame != first) {
            live = true;
            latch = frame;
        }
        if (live && (actual != to || delta != 1 || frame - latch > 50)) return false;
        if (live && frame - latch >= frames) {
            trial.flips++;
            trial.latched++;
#if SRVROS_PRO81_PRIVATE >= 6
            trial.latch = latch;
#else
            console_printf("pro81-private: surface=%x frame=%u latch=%u end=%u flip=%u\n",
                (uint64_t)to, (uint64_t)first, (uint64_t)latch, (uint64_t)frame, (uint64_t)trial.flips);
#endif
            DESKTOP_PHASE("latched-route");
            return route(to, trial.flips);
        }
    }
    return false;
}

#if SRVROS_PRO81_PRIVATE == 2
static enum pro81_display_result flip_once(const char **stage) {
    enum pro81_display_result result = PRO81_REFUSED;
    *stage = "wake";
    if (!route(0, trial.flips) || !page_ok(0xa000) || RD(FORCE) || !wake_ack(false)) return result;
    request_wake(true);
    trial.awake = wake_ack(true);
    if (!trial.awake) goto release;
    *stage = "engines";
    if (!engines_idle() || !census(false) || !engines_idle() || !memory_ok(true)) goto release;
    *stage = "bind";
    if (!bind()) goto undo;
    *stage = "flip";
    if (!present(0, FIRST, 24)) {
        if (trial.arms) return PRO81_MAPPING_FAULT;
        goto undo;
    }
    *stage = "restore";
    if (!present(FIRST, 0, 3) || !framebuffer(trial.fb, trial.root)) return PRO81_MAPPING_FAULT;
    result = PRO81_CAPTURED;
undo:
    if (trial.published && !clear_bindings()) {
        *stage = "unbind";
        return PRO81_MAPPING_FAULT;
    }
release:
    if (!identity() || !page_ok(0xa000)) return PRO81_MAPPING_FAULT;
    request_wake(false);
    if (!wake_ack(false) || RD(FORCE) || !route(0, trial.flips)) {
        *stage = "wake-release";
        return PRO81_MAPPING_FAULT;
    }
    trial.awake = false;
    if (result == PRO81_CAPTURED) *stage = "restored";
    return result;
}
#else
/* This is a boot-only takeover of reserved GPU intervals. An aliased
 * PTE is never an allocation grant. Require the cooperative boot owner,
 * live exclusive pins, all readers parked, exact command backing, both
 * complete table checks and the original panel. Leave the firmware image untouched. */
static bool takeover_ready(void) {
    if (trial.written || trial.arms || trial.latched || !survey_matches() ||
        !engines_idle() || !memory_ok(true) || !framebuffer(trial.fb, trial.root) ||
        !route(0, trial.flips) || !command_pages()) return false;
    for (unsigned i = 0; i < COMMAND_PAGES; i++)
        if (trial.snapshot[COMMAND_BASE / 4096 + i] != 0x8da00003u + i * 4096) return false;
    for (unsigned i = 0; i < PAGES; i++)
        if (trial.snapshot[i] != 0x8ba00003u + i * 4096) return false;
    return census(false) && route(0, trial.flips) && engines_idle();
}

#if SRVROS_PRO81_PRIVATE >= 6
#include "pro81_motion.inc"
#endif

static enum pro81_display_result present_parked(const char **stage) {
    *stage = "takeover";
    if (!takeover_ready()) return PRO81_REFUSED;
    /* First exercise the entire journal without arming a surface. A
     * partial or unverified publication is never followed by a flip. */
    *stage = "rehearsal-bind";
    if (!bind()) return trial.published ? PRO81_MAPPING_FAULT : PRO81_REFUSED;
    *stage = "rehearsal-restore";
    if (!clear_bindings() || !takeover_ready()) return PRO81_MAPPING_FAULT;
    console_printf("pro81-present: rehearsal=restored pages=%u original=%x arms=0\n",
        (uint64_t)BIND_PAGES, (uint64_t)trial.snapshot[slots[0].first]);

#ifdef SRVROS_PRO81_NORMAL
    /* No surface is armed until the first desktop acquires its lease. */
    *stage = "ready";
    return PRO81_CAPTURED;
#elif SRVROS_PRO81_PRIVATE >= 6
    if (!motion_trial(stage)) return PRO81_MAPPING_FAULT;
#else
    *stage = "surface-bind";
    if (!bind()) return PRO81_MAPPING_FAULT;
    *stage = "surface-out";
    if (!present(0, FIRST, 24)) return PRO81_MAPPING_FAULT;
    *stage = "surface-return";
    if (!present(FIRST, 0, 3) || !framebuffer(trial.fb, trial.root)) return PRO81_MAPPING_FAULT;
    *stage = "surface-unbind";
    if (!clear_bindings() || !engines_idle() || !memory_ok(true)) return PRO81_MAPPING_FAULT;
#endif
    console_printf("pro81-present: handback=verified entries=%u flips=%u retained=2\n",
        (uint64_t)(trial.table_bytes / 4), (uint64_t)trial.flips);
#if SRVROS_PRO81_PRIVATE == 7
    if (trial.incomplete) { *stage = "desktop-incomplete"; return PRO81_REFUSED; }
#endif
    *stage = "restored";
    return PRO81_CAPTURED;
}
#endif
