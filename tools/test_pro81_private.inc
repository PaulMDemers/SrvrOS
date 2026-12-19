/* One child per boot. Use real boot policy, display pins, and interval registry. */
#if SRVROS_PRO81_PRIVATE >= 6
#include "test_pro81_motion.inc"
#else
bool display_present_handoff_idle(void) { return scenario != BUSY; }
#endif
bool pro81_test_memory(bool buffers) { return !buffers || scenario != NO_ALIAS; }

uint64_t pmm_alloc_frames_above_tagged(uint64_t count, uint64_t base, enum pmm_frame_tag tag) {
    assert(count == 1152 && base == 0x10000000 && tag == PMM_FRAME_DMA && allocated < 2);
    if (allocated && scenario == ALLOCATION) return 0;
    return base + 0x800000 * allocated++;
}
void *pmm_phys_to_virt(uint64_t p) {
#if SRVROS_PRO81_PRIVATE >= 6
    if (p == 0x12000000) return linear;
#endif
    return backing[(p - 0x10000000) / 0x800000];
}
bool pmm_frames_have_tag(uint64_t p, uint64_t count, enum pmm_frame_tag tag) {
    return (p == 0x10000000 || p == 0x10800000) && count == 1152 && tag == PMM_FRAME_DMA && !freed;
}
void pmm_free_frame_range(uint64_t p, uint64_t count) {
#if SRVROS_PRO81_PRIVATE >= 6
    if (p == 0x12000000) {
        assert(staged && count == 1000 && !regs[LIVE/4]);
        staged = false;
        releases++;
        return;
    }
#endif
    assert(!bound && count == 1152 && (p == 0x10000000 || p == 0x10800000));
    freed++;
}
void pro81_test_write(uint32_t reg, uint32_t value) {
    assert(!display_access_allowed() && writable[reg/4096] && aliases[reg/4096] && !freed);
    if (reg == 0x48254) { regs[reg/4] = value; return; }
    writes++;
#if SRVROS_PRO81_PRIVATE >= 4
    if (reg == 0x2203c) {
        assert(writes == 2 && regs[0x130090/4] == 1 && value == 0xf000 && regs[reg/4] == 0xf001);
        assert(ring_reads >= 36 && private_reads >= 5*524288);
        if (scenario != LOST_STORE) regs[reg/4] = value;
        if (scenario == POST_HEAD) regs[0x22034/4] = 0x48;
        if (scenario == POST_ACK) regs[0x130090/4] = 0;
        if (scenario == POST_TABLE) regs[GTT/4+12345] = 3;
        if (scenario == POST_PARSER) regs[0x2209c/4] = 0;
        return;
    }
#if SRVROS_PRO81_PRIVATE >= 6
    if (reg != 0xa18c) { motion_write(reg, value); return; }
    assert(value == !regs[reg/4]);
#elif SRVROS_PRO81_PRIVATE == 5
    if (reg != 0xa18c) {
        assert(regs[0x2203c/4] == 0xf000 && regs[0x130090/4] == 1);
        if (reg == SURF) {
            assert(bound == 2304 && cleared == 1152 && invalidations == 3);
            assert((!arms && value == SLOT) || (arms == 1 && !value && regs[LIVE/4] == SLOT && polls >= 3750));
            arms++;
            if (scenario == SURFACE_LOST) return;
            if (scenario != NO_FLIP_COUNT) regs[FLIPS/4] += scenario == FOREIGN_FLIP ? 2 : 1;
        } else if (reg == 0x101008) {
            assert(value == 1 && invalidations < 4);
            invalidations++;
            if (scenario == BAD_REHEARSAL && invalidations == 2) regs[GTT/4+65536]++;
            if (scenario == LATE_RING && invalidations == 3) regs[0x2203c/4] = 0xf001;
        } else {
            assert(reg >= PTE && reg < PTE + 1152*4 && !regs[LIVE/4] && !regs[SURF/4]);
            unsigned i = (reg - PTE)/4;
            uint32_t private_entry = 0x10000003 + i*4096;
            if (value == 0x8ba00003) {
                assert(regs[reg/4] == private_entry && i == 1151 - cleared%1152);
                if (cleared < 1152) assert(!arms && invalidations == 1);
                else assert(arms == 2 && polls >= 4350 && invalidations == 3);
                cleared++;
                if ((scenario == FAILED_CLEAR && cleared == 1) ||
                    (scenario == FINAL_CLEAR && cleared == 2304)) return;
            } else {
                assert(value == private_entry && regs[reg/4] == 0x8ba00003);
                assert(!arms && i == bound%1152 && bound < 2304);
                if (bound >= 1152) assert(cleared == 1152 && invalidations == 2);
                bound++;
                if (scenario == LOST && bound == 17) return;
                if (scenario == LATE_ALIAS && bound == 1153) regs[reg/4+1] = 0x12345003;
            }
        }
        regs[reg/4] = value;
        return;
    }
    assert(value == (writes == 1));
#else
    assert(reg == 0xa18c && writes <= 3 && value == (writes == 1));
#endif
#elif SRVROS_PRO81_PRIVATE == 3
    assert(reg == 0xa18c && writes <= 2 && value == (writes == 1));
#endif
    if (reg == 0xa18c) {
        /* Preserve the whole word as seen on the second native close. */
        assert(value <= 1);
        regs[reg/4] = value;
#ifdef SRVROS_PRO81_NORMAL
        if (!value && arms == 6 && scenario >= S3_RELEASE_STUCK) {
            regs[reg/4] = scenario == S3_RELEASE_HIGH ? 0x10000 : scenario == S3_RELEASE_FORCE;
            regs[0x130090/4] = scenario == S3_RELEASE_STUCK ? 1 : scenario == S3_RELEASE_ACK ? 2 : 0;
            return;
        }
#endif
        regs[0x130090/4] = scenario == WAKE ? 0 : scenario == WAKE_STUCK ? 1 : value;
        return;
    }
    assert(regs[0x130090/4] == 1 && backing[0][0] == 0x096370 && backing[1][1152*1024-1] == 0x322050);
    if (reg == SURF) {
        assert(bound == 1152 && !cleared && invalidations == 1);
        assert((!arms && value == SLOT) || (arms == 1 && !value && regs[LIVE/4] == SLOT && polls >= 3750));
        arms++;
        regs[FLIPS/4] += scenario == FOREIGN_FLIP ? 2 : 1;
    } else if (reg == 0x101008) {
        assert(value == 1);
        invalidations++;
    } else {
        assert(reg >= PTE && reg < PTE + 1152*4);
        if (value) {
            assert(!arms && !regs[reg/4] && reg == PTE + 4*bound && value == 0x10000003 + 4096*bound);
            bound++;
            if (scenario == LOST && bound == 17) return;
        } else {
            assert(arms == 2 && regs[LIVE/4] == 0 && polls >= 4350 && reg == PTE + 4*(1151-cleared));
            if (scenario == FAILED_CLEAR) return;
            cleared++;
        }
    }
    regs[reg/4] = value;
}

static void simulate(enum fault which) {
    scenario = which;
    reset();
    struct limine_memmap_entry *ram[] = {&region, &usable};
    map.entries = ram;
    map.entry_count = 2;
    struct scanout_interval conflict = {0};
    regs[FRAME/4] = UINT32_MAX - 8;
    regs[FLIPS/4] = UINT32_MAX;
    if (which == FILLED || which == GAPS || which == SURVEY_DRIFT) {
        for (unsigned i = 1000; i < 524288; i++) regs[GTT/4 + i] = regs[GTT/4];
        if (which == GAPS) {
            regs[GTT/4 + 65536] = 2;
            memset(&regs[GTT/4 + 65537], 0, (63 + 2*1152) * 4);
            memset(&regs[GTT/4 + 262144 - 1151], 0, 1151 * 4);
        }
    }
    if (which == MIRROR)
        for (unsigned i = 1000; i < 524288; i++) regs[GTT/4 + i] = regs[GTT/4 + (i % 4096)];
#if SRVROS_PRO81_PRIVATE >= 4
    regs[0x22030/4] = regs[0x22034/4] = 0x40;
    regs[0x22038/4] = 0x08000000;
    regs[0x2203c/4] = 0xf001;
    regs[0x2209c/4] = 0x200;
    regs[0x120008/4] = 64;
    /* Simulate a contiguous range between the two captured endpoints. */
    for (unsigned i = 0; i < 16; i++) regs[GTT/4 + 32768+i] = 0x8da00003 + i*4096;
    if (which == FOREIGN_COMMAND) regs[GTT/4 + 32771] = 0x83000003;
    if (which == FOREIGN_PANEL) regs[GTT/4 + 900] = 0x84000003;
    if (which == BAD_PAGES) regs[GTT/4 + 32770] = regs[GTT/4];
    if (which == BAD_FIFO) regs[0x120008/4] = 20;
    if (which == FIFO_ERROR) regs[0x120000/4] = 1;
    if (which == BAD_START) regs[0x22038/4] = 0x8100000;
    if (which == BAD_OFFSET) regs[0x22030/4] = regs[0x22034/4] = 0x80;
    if (which == BUSY_PARSER) regs[0x2209c/4] = 0;
    if (which == PENDING_HEAD) regs[0x22134/4] = 1;
    if (which == ACTIVE_BATCH) regs[0x22140/4] = 1;
    if (which == FLUSH) regs[0x220c0/4] = 32;
#endif
#if SRVROS_PRO81_PRIVATE >= 3
    for (unsigned i = 32784; i < 524288; i++) regs[GTT/4 + i] = regs[GTT/4];
    if (which == WRONG_TAIL) regs[GTT/4 + 32783] = regs[GTT/4];
    if (which == ACK_BUSY) regs[0x130090/4] = 1;
    if (which == NONEMPTY) regs[0x12030/4] = 8;
#endif
    if (which == PLATFORM) board = false;
    if (which == DIRTY) regs[PTE/4+2048+1151] = 3;
    if (which == DUPLICATE) regs[GTT/4+0x70000] = 0x10800003;
    if (which == CURSOR) regs[0x70080/4] = 7;
    if (which == ENGINE) regs[0x2203c/4] = 1;
    if (which == MAP) fail_map = 37;
    if (which == RETIRE) fail_unmap = 16;
    if (which == LEASE) {
        assert(scanout_interval_protect_boot_framebuffer(MMIO, 0x90000000, 0x10000000, 0x1000000));
        assert(scanout_interval_claim_gpu_only(&conflict, MMIO, 0x90000000, 0x10000000,
            0x1000000, 0x200000, (struct scanout_space_range){SLOT/4096 + 100, 1}));
    }
#if SRVROS_PRO81_PRIVATE >= 6
    if (which == BUSY) assert(display_access_enter());
    if (which == SWIZZLED) regs[0x45000/4] = 8192;
#endif
#ifdef SRVROS_PRO81_NORMAL
    if (which == S3_WAKE) {
        regs[0x48250/4] = regs[0xc8250/4] = 0x80000000u;
        regs[0xc8254/4] = 1808u << 16;
        regs[0x48254/4] = 904;
        pro81_display_request_pwm(MMIO);
    }
    enum pro81_display_result result = pro81_display_init(&fb, &map);
    if (which >= S3_WAKE) {
        assert(result == PRO81_CAPTURED);
        power_client();
        return;
    }
    if (result == PRO81_CAPTURED) {
        assert(!arms && !regs[0xa18c/4] && bound == cleared && cleared == 2304);
        for (unsigned pass = 0; pass < 2; ++pass) {
            assert(display_present_handoff_idle() && display_present_available() && display_access_enter());
            display_access_leave();
            bool ok = pro81_desktop_client(pass);
            if (!display_present_handoff_idle()) { result = PRO81_MAPPING_FAULT; break; }
            assert(display_access_allowed() && !regs[0xa18c/4] && !regs[LIVE/4]);
            if (!ok) { result = PRO81_REFUSED; break; }
            assert(pro81_display_session_restored(pass+1));
        }
    }
#else
    enum pro81_display_result result = pro81_private_trial(&fb, &map);
#endif
#if SRVROS_PRO81_PRIVATE >= 6
    check_motion(result);
#elif SRVROS_PRO81_PRIVATE == 5
    assert(!survey_rows && !periods);
    bool fault = which == ACK_LOST || which == TABLE_DURING || which == TABLE_AFTER ||
        which == RETIRE || (which >= LOST_STORE && which <= POST_PARSER) ||
        (which >= LOST && which <= WAKE_STUCK) || which >= BAD_REHEARSAL;
    if (fault) {
        assert(result == PRO81_MAPPING_FAULT && !display_access_allowed() && !freed);
        if (which == FAILED_CLEAR || which == LOST || which == BAD_REHEARSAL ||
            which == LATE_ALIAS || which == LATE_RING) assert(!arms);
        if (which == LATE_ALIAS) assert(regs[PTE/4+1] == 0x12345003 && bound == 1153);
        if (which == CORRUPT || which == STUCK || which == FOREIGN_FLIP || which == NO_FLIP_COUNT ||
            which == SURFACE_LOST) assert(arms == 1 && cleared == 1152);
        if (which == LIVE_ACK_LOST) assert(arms == 1 && polls == 301 && cleared == 1152);
        if (which == NO_RESTORE) assert(arms == 2 && cleared == 1152);
        if (which == FINAL_CLEAR) assert(arms == 2 && cleared == 2304);
        return;
    }
    assert(display_access_allowed() && maps == unmaps);
    if (which == GOOD) {
        assert(result == PRO81_CAPTURED && !freed && arms == 2 && bound == 2304 && cleared == 2304);
        assert(invalidations == 4 && !regs[SURF/4] && !regs[LIVE/4] && regs[FLIPS/4] == 1);
        assert(!regs[0xa18c/4] && regs[0x2203c/4] == 0xf000);
        for (unsigned i = 32784; i < 524288; i++) assert(regs[GTT/4+i] == 0x8ba00003);
    } else {
        assert(result == PRO81_REFUSED && !bound && !cleared && !arms && !invalidations);
        assert(freed == (which == DUPLICATE ? 0 : allocated));
    }
#elif SRVROS_PRO81_PRIVATE == 4
    assert(!arms && !bound && !cleared && !invalidations && !survey_rows && !periods);
    bool store = which == GOOD || which == RETIRE || which == WAKE_STUCK ||
        which == TABLE_AFTER || (which >= LOST_STORE && which <= POST_PARSER);
    assert((writes == 3) == store);
    if (store && which != LOST_STORE) assert(regs[0x2203c/4] == 0xf000);
    if ((store && which != GOOD) || which == ACK_LOST || which == TABLE_DURING) {
        assert(result == PRO81_MAPPING_FAULT && !display_access_allowed() && !freed);
        return;
    }
    assert(display_access_allowed() && maps == unmaps && freed == (which == DUPLICATE ? 0 : allocated));
    assert(result == (which == GOOD ? PRO81_CAPTURED : PRO81_REFUSED));
    if (which == GOOD) assert(ring_reads >= 60 && private_reads >= 7*524288);
    if (which >= BUSY_PARSER && which <= BAD_START) assert(writes == 2);
#elif SRVROS_PRO81_PRIVATE == 3
    assert(!arms && !bound && !cleared && !invalidations && !survey_rows && !periods);
    if (which == RETIRE || which == WAKE_STUCK || which == ACK_LOST ||
        which == TABLE_AFTER || which == TABLE_DURING) {
        assert(result == PRO81_MAPPING_FAULT && !display_access_allowed() && !freed && writes == 2);
        return;
    }
    assert(display_access_allowed() && maps == unmaps && freed == (which == DUPLICATE ? 0 : allocated));
    assert(result == (which == GOOD ? PRO81_CAPTURED : PRO81_REFUSED));
    if (which == GOOD || which == ENGINE || which == NONEMPTY || which == RING_DRIFT) {
        assert(writes == 2 && ring_reads == 24 && private_reads == 5*524288);
    } else {
        assert(!ring_reads && writes == (which == WAKE || which == THREAD_ASLEEP ? 2u : 0u));
    }
#else
#if SRVROS_PRO81_PRIVATE == 1
    if (which == DIRTY || which == FILLED || which == GAPS || which == MIRROR) {
        assert(survey_rows == 4 && periods == 1 && summary[0] == 524288);
        assert(private_reads == 2*524288 && !backing[0][0] && !writes);
        assert(survey[0][0] == 65536 && survey[0][1] == 196608 && survey[1][0] == 262144);
        assert(survey[2][0] == SLOT/4096 && survey[3][0] == SLOT/4096+2048);
        if (which == FILLED) {
            assert(survey[0][4] == 196608 && !survey[0][2] && !survey[0][6]);
            assert(!summary[1] && summary[2] == 1000 && summary[3] == 0x8ba00003);
        }
        if (which == MIRROR) assert(summary[1] == 4096 && survey[2][4] == 1);
        if (which == GAPS) {
            assert(survey[0][3] == 1 && survey[0][5] == 63+2*1152);
            assert(survey[0][6] == 65600 && survey[0][7] == 65600+1152);
        }
    } else
#endif
    {
        assert(!survey_rows && !periods);
    }
    if (which == RETIRE || (which >= LOST && which <= WAKE_STUCK)) {
        assert(result == PRO81_MAPPING_FAULT && !display_access_allowed() && !freed);
        if (which == STUCK || which == CORRUPT || which == FOREIGN_FLIP) assert(arms == 1 && !cleared);
        if (which == NO_RESTORE) assert(arms == 2 && !cleared);
        if (which == LOST) assert(!arms && !cleared);
        return;
    }
    assert(display_access_allowed() && maps == unmaps);
    if (which == GOOD || which == SHORT_TABLE) {
        assert(result == PRO81_CAPTURED && allocated == 2);
#if SRVROS_PRO81_PRIVATE == 2
        assert(arms == 2 && bound == 1152 && cleared == 1152 && !freed && invalidations == 2);
        assert(!regs[LIVE/4] && !regs[SURF/4] && regs[FLIPS/4] == 1);
#else
        assert(!writes && freed == 2);
#endif
    } else {
        assert(result == PRO81_REFUSED && freed == (which == DUPLICATE ? 0 : allocated) && !bound && !arms);
        assert(writes == ((which == ENGINE || which == WAKE) ? 2u : 0u));
    }
#endif
}

int main(void) {
#if SRVROS_PRO81_PRIVATE >= 3
#if SRVROS_PRO81_PRIVATE >= 6
    const enum fault cases[] = {GOOD, SWIZZLED, BAD_SECOND, FRONT_ALIAS, SWIZZLE_DRIFT, PLATFORM, DMA,
#if SRVROS_PRO81_PRIVATE == 7
        LIVE_ROOT, LIVE_MMIO, CLIENT_ABORT, POST_LATCH, PF_RESERVED, PF_ENABLED, PF_FILTER, OTHER_BIT29,
#ifndef SRVROS_PRO81_NORMAL
        ROOT_LEAK,
#else
        S3_WAKE, S3_ABORT, S3_REMAP, S3_CHANGED, S3_RING, S3_PANEL, S3_UNMAP, S3_CLOCK,
        S3_RELEASE_STUCK, S3_RELEASE_FORCE, S3_RELEASE_HIGH, S3_RELEASE_ACK,
#endif
#endif
        BUSY, NO_ALIAS, DIRTY, BAD_FIFO, FOREIGN_COMMAND, FOREIGN_PANEL, WRONG_TAIL,
        BAD_REHEARSAL, LOST, FAILED_CLEAR, LIVE_ACK_LOST, STUCK, FOREIGN_FLIP, NO_RESTORE, REOPEN_FAIL};
#else
    const enum fault cases[] = {GOOD, PLATFORM, DMA, NO_ALIAS, ALLOCATION, LEASE, BUSY, DIRTY,
        DUPLICATE, CHANGED, CURSOR, WAKE, ENGINE, WAKE_STUCK, RETIRE, MAP, SURVEY_DRIFT, SHORT_TABLE,
        ACK_BUSY, ACK_LOST, RING_DRIFT, NONEMPTY, TABLE_AFTER, TABLE_DURING, WRONG_TAIL, THREAD_ASLEEP,
#if SRVROS_PRO81_PRIVATE == 5
        LOST, STUCK, CORRUPT, NO_RESTORE, FOREIGN_FLIP, FAILED_CLEAR, FOREIGN_COMMAND, FOREIGN_PANEL,
        BAD_REHEARSAL, LATE_RING, LATE_ALIAS, FINAL_CLEAR, NO_FLIP_COUNT, SURFACE_LOST, LIVE_ACK_LOST,
#endif
#if SRVROS_PRO81_PRIVATE >= 4
        BUSY_PARSER, ACTIVE_BATCH, PENDING_HEAD, FLUSH, BAD_PAGES, BAD_FIFO, FIFO_ERROR,
        BAD_OFFSET, BAD_START, LOST_STORE, POST_HEAD, POST_ACK, POST_TABLE, POST_PARSER, LATE_BATCH,
#endif
    };
#endif
    for (unsigned n = 0; n < sizeof cases / sizeof cases[0]; n++) {
        unsigned i = cases[n];
#else
    for (unsigned i = GOOD; i <= SHORT_TABLE; i++) {
#endif
#if SRVROS_PRO81_PRIVATE == 1
        if (i >= WAKE && i <= WAKE_STUCK) continue;
#endif
        pid_t pid = fork();
        assert(pid >= 0);
        if (!pid) { simulate(i); _exit(0); }
        int code;
        assert(waitpid(pid, &code, 0) == pid);
        if (!WIFEXITED(code) || WEXITSTATUS(code)) {
            fprintf(stderr, "pro81-private: failed scenario %u\n", i);
            return 1;
        }
    }
#if SRVROS_PRO81_PRIVATE == 7
#ifdef SRVROS_PRO81_NORMAL
    puts("pro81-normal: PASS boot, console access, two S3 cycles, aborted sleep, repaint, reopening and quarantine");
#else
    puts("pro81-desktop: PASS live client roots, service checkpoints, release, reopen, refusal and quarantine");
#endif
#elif SRVROS_PRO81_PRIVATE == 6
    puts("pro81-motion: PASS two tiled surfaces, damage, both swizzles, release, reopen and quarantine");
#elif SRVROS_PRO81_PRIVATE == 5
    puts("pro81-present: PASS parked admission, journal rehearsal, two latches, original mappings and quarantine");
#elif SRVROS_PRO81_PRIVATE == 4
    puts("pro81-ring: PASS exact source, parser and FIFO admission, one disable, postconditions and quarantine");
#elif SRVROS_PRO81_PRIVATE == 3
    puts("pro81-wake: PASS sole writer, tail, ack, rings, mapping drift, cleanup and quarantine");
#else
    puts("pro81-private: PASS allocation, conflicts, occupied table survey, ownership, bounded transitions and cleanup");
#endif
}
