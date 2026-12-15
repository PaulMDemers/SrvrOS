/* Gen6 BCS_RINGBUF, Intel SNB PRM vol 1 part 5, pp. 101-105.
 * One exact change to the inherited empty queue. The ring remains disabled
 * until reset. No write to HEAD, TAIL, START, MI_MODE or command memory. */
enum {
    BCS_CTL = 0x2203c, BCS_MODE = 0x2209c, BCS_INSTPM = 0x220c0,
    BCS_UHPTR = 0x22134, BCS_BATCH = 0x22140,
    FIFO_DEBUG = 0x120000, FIFO_CTL = 0x120008,
    COMMAND_BASE = 0x08000000, COMMAND_PAGES = 16
};
struct parser_state {
    uint32_t mode, pending, batch, instpm, fifo, errors;
};

static bool captured_rings(const struct ring_sample *s, uint32_t ctl) {
    for (unsigned i = 0; i < 2; i++)
        if (s[i].ctl || s[i].start || s[i].head || s[i].tail) return false;
    return s[2].ctl == ctl && s[2].start == COMMAND_BASE &&
        s[2].head == 0x40 && s[2].tail == 0x40;
}

static bool command_pages(void) {
    for (unsigned i = 0; i < COMMAND_PAGES; i++) {
        unsigned slot = COMMAND_BASE / 4096 + i;
        uint32_t entry = trial.snapshot[slot];
        /* Require 16 distinct valid, uncached low pages outside both
         * inherited display fences. The full census excluded private RAM. */
        if ((entry & 4095) != 3 || entry < 4096 || RD(GGTT_OFFSET + 4 * slot) != entry)
            return false;
        for (unsigned j = 0; j < 8192; j++)
            if ((trial.snapshot[j] & 1) && (trial.snapshot[j] >> 12) == (entry >> 12)) return false;
        for (unsigned j = 0; j < i; j++)
            if (trial.snapshot[COMMAND_BASE / 4096 + j] == entry) return false;
    }
    return true;
}

static bool parser_idle(struct parser_state *p) {
    if (!page_ok(0x22000) || !page_ok(0x120000) || !awake_now()) return false;
    p->mode = RD(BCS_MODE);
    p->pending = RD(BCS_UHPTR);
    p->batch = RD(BCS_BATCH);
    p->instpm = RD(BCS_INSTPM);
    p->errors = RD(FIFO_DEBUG);
    p->fifo = RD(FIFO_CTL);
    /* Require idle, no Stop Ring, suspended flush, preemption, active batch,
     * flush request, or FIFO error. Never acknowledge sticky error bits. */
    return awake_now() && (p->mode & 0x8300) == 0x200 &&
        !(p->pending & 1) && !(p->batch & 1) && !(p->instpm & 0x60) &&
        !(p->errors & 0x7f) && p->fifo != UINT32_MAX && (p->fifo & 0x7f) > 20;
}

static bool same_parser(const struct parser_state *a, const struct parser_state *b) {
    return a->mode == b->mode && a->pending == b->pending &&
        a->batch == b->batch && a->instpm == b->instpm;
}

static bool ring_check(const struct ring_sample *first, const struct ring_sample *second,
                       bool *attempted, bool *uncertain) {
    struct ring_sample live[COUNT(ring_bases)];
    struct parser_state before = {0}, check = {0};
    bool geometry = captured_rings(first, 0xf001) && captured_rings(second, 0xf001);
    bool pages_ok = geometry && command_pages();
    bool idle = geometry && parser_idle(&before);
    console_printf("pro81-ring: geometry=%u pages=%u first=%x last=%x idle=%u mode=%x pending=%x batch=%x instpm=%x fifo=%x errors=%x\n",
        (uint64_t)geometry, (uint64_t)pages_ok, (uint64_t)trial.snapshot[COMMAND_BASE / 4096],
        (uint64_t)trial.snapshot[COMMAND_BASE / 4096 + COMMAND_PAGES - 1], (uint64_t)idle,
        (uint64_t)before.mode, (uint64_t)before.pending, (uint64_t)before.batch,
        (uint64_t)before.instpm, (uint64_t)before.fifo, (uint64_t)before.errors);
    if (!geometry) return false;
    if (!awake_now()) { *uncertain = true; return false; }
    if (!pages_ok || !idle) return false;

    /* Recheck immediately after the last long operation. No console
     * logging or waiting between the final admission and the one store. */
    if (!census(false) || !command_pages() || !sample_rings(live)) {
        *uncertain = true;
        return false;
    }
    if (!captured_rings(live, 0xf001) || !parser_idle(&check) ||
        !same_parser(&before, &check) || !held() || !awake_now() ||
        RD(BCS_CTL) != 0xf001) return false;
    *attempted = true;
#ifdef SRVROS_PRO81_DISPLAY_HOST_TEST
    extern void pro81_test_write(uint32_t, uint32_t);
    pro81_test_write(BCS_CTL, 0xf000);
#else
    *(volatile uint32_t *)(uintptr_t)(window + BCS_CTL) = 0xf000;
    __asm__ volatile("mfence" ::: "memory");
#endif
    /* A missing or ambiguous completion is sticky. Never retry the write. */
    if (!awake_now() || RD(BCS_CTL) != 0xf000) return false;
    for (unsigned pass = 0; pass < 2; pass++) {
        if ((pass && !census(false)) || !sample_rings(live) ||
            !captured_rings(live, 0xf000) || !parser_idle(&check) ||
            !same_parser(&before, &check)) return false;
    }
    return true;
}
