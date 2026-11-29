/* Exact eDP Pipe A inherited mode. Only the existing RO resource pages are used. */
#define HSW_VTOTALEDP 0x6f00cu
#define HSW_VBLANKEDP 0x6f010u
#define HSW_PIPEADSL 0x70000u
#define HSW_PIPEA_FRAME 0x70040u
#define HSW_VBLANK_LIMIT_US 100000u
#define HSW_VBLANK_POLLS 65536u
#define HSW_VBLANK_GAP_US 250u
#define HSW_VBLANK_PAIRS 3u

struct hsw_vblank_mode {
    uint32_t total_word, blank_word, ddi;
    uint32_t total, blank_start, blank_end;
    uint64_t fb_va, fb_pa, fb_bytes, aperture, fb_class;
};

struct hsw_timing_bracket { uint64_t low, high; };
struct hsw_timing_span { uint64_t low, high; unsigned count; };
struct hsw_vblank_observation {
    struct hsw_timing_bracket time;
    struct scheduler_stats scheduler;
    uint32_t frame;
    unsigned poll;
    bool blank;
};

struct hsw_vblank_gap {
    struct scheduler_stats first, last;
    uint64_t begin, end, between, read;
    uint32_t first_frame, last_frame;
    unsigned skipped;
};

static struct hsw_vblank_mode hsw_vblank_mode;

static bool hsw_vblank_mode_read(struct hsw_vblank_mode *mode) {
    struct hwb_endpoint endpoint;
    if (!hsw_endpoint(NULL, &endpoint) || endpoint.v[HW_CONTROL] != 0x98004400 ||
        endpoint.v[HW_CONTROL2] != endpoint.v[HW_CONTROL] ||
        endpoint.v[HW_STRIDE] != 5632 || endpoint.v[HW_SOURCE] != ((1365u << 16) | 767u) ||
        endpoint.v[HW_WIDTH] != 1366 || endpoint.v[HW_HEIGHT] != 768 || endpoint.v[HW_PITCH] != 5632 ||
        endpoint.v[HW_SURF] || endpoint.v[HW_SURF2] || endpoint.v[HW_LIVE] ||
        endpoint.v[HW_LINOFF] || endpoint.v[HW_OFFSET] ||
        resource_read(0x7f008) != 0xc0000018)
        return false;
    mode->ddi = resource_read(0x6f400);
    mode->total_word = resource_read(HSW_VTOTALEDP);
    mode->blank_word = resource_read(HSW_VBLANKEDP);
    if (mode->ddi == UINT32_MAX || !(mode->ddi & (1u << 31)) ||
        ((mode->ddi >> 12) & 7u) > 4 || ((mode->ddi >> 12) & 3u) ||
        (mode->total_word | mode->blank_word) & 0xe000e000u)
        return false;
    mode->total = (mode->total_word >> 16) + 1;
    mode->blank_start = (mode->blank_word & 0xffffu) + 1;
    mode->blank_end = (mode->blank_word >> 16) + 1;
    mode->fb_va = endpoint.v[HW_VA];
    mode->fb_pa = endpoint.v[HW_PA];
    mode->fb_bytes = endpoint.v[HW_SPAN];
    mode->aperture = endpoint.v[HW_AP_LO] & 0xf0000000u;
    mode->fb_class = endpoint.v[HW_CLASS];
    return (mode->total_word & 0xffffu) == 767 && mode->total <= 1024 &&
           mode->blank_start >= 768 && mode->blank_start < mode->blank_end &&
           mode->blank_end <= mode->total;
}

static bool hsw_vblank_mode_matches(const struct hsw_vblank_mode *mode) {
    struct hsw_vblank_mode current;
    return hsw_vblank_mode_read(&current) && current.total_word == mode->total_word &&
           current.blank_word == mode->blank_word && current.ddi == mode->ddi &&
           current.fb_va == mode->fb_va && current.fb_pa == mode->fb_pa &&
           current.fb_bytes == mode->fb_bytes && current.aperture == mode->aperture &&
           current.fb_class == mode->fb_class;
}

#define HSW_COPY_WIDTH 256u
#define HSW_COPY_STEP_ROWS 16u
#define HSW_COPY_BOTTOM 768u
#define HSW_COPY_MAX_ROWS (HSW_COPY_STEP_ROWS * (HSW_VBLANK_SERIES_PASSES / 2))
#define HSW_COPY_LARGE_PASSES 4u
#define HSW_COPY_LARGE_FIRST_ROWS (HSW_COPY_MAX_ROWS + HSW_COPY_STEP_ROWS)
#define HSW_COPY_LARGE_MAX_ROWS (HSW_COPY_MAX_ROWS + HSW_COPY_STEP_ROWS * (HSW_COPY_LARGE_PASSES / 2))
#define HSW_COPY_PITCH 5632u
#define HSW_COPY_DEADLINE_US 500u
#define HSW_COPY_START_LIMIT_US 400u
#define HSW_COPY_EDGE_US 128u
#define HSW_COPY_READ_US 32u
#define HSW_COPY_REPEATS 3u
_Static_assert(HSW_COPY_LARGE_MAX_ROWS <= HSW_COPY_BOTTOM && HSW_COPY_WIDTH * 4u <= HSW_COPY_PITCH,
               "copy series must fit in the inherited framebuffer");

static bool hsw_copy_target_valid(const struct hsw_vblank_mode *mode) {
    /* The contiguous boot mapping must begin at BAR2 and end below protected
     * slot 4096. The pixel stores use that existing mapping only. */
    return mode->total == 800 && mode->blank_start == 768 && mode->blank_end == 800 &&
           mode->fb_class == 1 && mode->fb_pa == mode->aperture && !(mode->fb_va & 4095u) &&
           mode->fb_bytes == 768u * HSW_COPY_PITCH && mode->fb_bytes < 4096u * 4096u;
}

unsigned platform_haswell_vblank_passes(enum hsw_vblank_trial trial) {
    if (trial == HSW_VBLANK_SERIES) return HSW_VBLANK_SERIES_PASSES;
    if (trial == HSW_VBLANK_RETRY) return HSW_VBLANK_RETRY_PASSES;
    if (trial == HSW_VBLANK_COPY_LARGE) return HSW_COPY_LARGE_PASSES;
    return 2;
}

bool platform_haswell_vblank_prepare(enum hsw_vblank_trial trial) {
    bool ready = hsw_bind() && hsw_vblank_mode_read(&hsw_vblank_mode);
    if (trial != HSW_VBLANK_TIMING) {
        ready = ready && hsw_copy_target_valid(&hsw_vblank_mode);
        if (trial == HSW_VBLANK_COPY_LARGE) {
            console_printf("hsw-copy: v=7 state=%s width=256 first_rows=%u max_rows=%u step_rows=16 bottom=768 engine=rep-movsl clock=pm-shared-brackets budget_us=500 display_stores=0 ggtt_reads=0 ggtt_stores=0\n",
                           ready ? "ready" : "refused", (uint64_t)HSW_COPY_LARGE_FIRST_ROWS,
                           (uint64_t)HSW_COPY_LARGE_MAX_ROWS);
        } else if (trial == HSW_VBLANK_SHARED_CLOCK) {
            console_printf("hsw-copy: v=6 state=%s width=256 first_rows=96 max_rows=96 step_rows=16 bottom=768 engine=rep-movsl clock=pm-shared-brackets budget_us=500 display_stores=0 ggtt_reads=0 ggtt_stores=0\n",
                           ready ? "ready" : "refused");
        } else if (trial == HSW_VBLANK_ROW_TIMING) {
            console_printf("hsw-copy: v=5 state=%s width=256 first_rows=96 max_rows=96 step_rows=16 bottom=768 engine=rep-movsl clock=pm-three-samples budget_us=500 display_stores=0 ggtt_reads=0 ggtt_stores=0\n",
                           ready ? "ready" : "refused");
        } else if (trial == HSW_VBLANK_RETRY) {
            console_printf("hsw-copy: v=4 state=%s width=256 first_rows=80 max_rows=96 step_rows=16 bottom=768 engine=rep-movsl budget_us=500 display_stores=0 ggtt_reads=0 ggtt_stores=0\n",
                           ready ? "ready" : "refused");
        } else if (trial == HSW_VBLANK_SERIES) {
            console_printf("hsw-copy: v=3 state=%s width=%u max_rows=%u step_rows=%u bottom=%u budget_us=500 display_stores=0 ggtt_reads=0 ggtt_stores=0\n",
                           ready ? "ready" : "refused", (uint64_t)HSW_COPY_WIDTH, (uint64_t)HSW_COPY_MAX_ROWS,
                           (uint64_t)HSW_COPY_STEP_ROWS, (uint64_t)HSW_COPY_BOTTOM);
        } else {
            console_printf("hsw-copy: v=2 state=%s width=256 height=16 y=752 budget_us=500 display_stores=0 ggtt_reads=0 ggtt_stores=0\n",
                           ready ? "ready" : "refused");
        }
        return ready;
    }
    console_printf("hsw-vblank: v=2 state=%s total_word=%x blank_word=%x ddi=%x stores=0 ggtt_reads=0\n",
                   ready ? "ready" : "refused", (uint64_t)hsw_vblank_mode.total_word,
                   (uint64_t)hsw_vblank_mode.blank_word, (uint64_t)hsw_vblank_mode.ddi);
    return ready;
}

static void hsw_span_record(struct hsw_timing_span *span, struct hsw_timing_bracket start,
                            struct hsw_timing_bracket end) {
    if (!start.high || end.low <= start.high) return;
    uint64_t low = end.low - start.high, high = end.high - start.low;
    if (!span->count || low < span->low) span->low = low;
    if (high > span->high) span->high = high;
    span->count++;
}

bool platform_haswell_vblank_measure(unsigned phase) {
    const struct hsw_vblank_mode *mode = &hsw_vblank_mode;
    struct hsw_timing_span period = {0}, blank = {0};
    struct hsw_timing_bracket frame_start = {0}, blank_start = {0};
    struct hsw_vblank_observation previous = {0};
    struct hsw_vblank_gap worst = {0};
    uint64_t begin = timer_monotonic_us(), end = begin, max_read = 0;
    unsigned polls = 0, discarded = 0, kept = 0, dropped = 0;
    uint32_t smi_begin = 0, smi_end = 0;
    bool complete = false, smi_valid = false;
    if (!mode->total || !begin || !hsw_vblank_mode_matches(mode)) goto report;
    smi_valid = hsw_smi_count(&smi_begin);

    for (; polls < HSW_VBLANK_POLLS; ) {
        struct scheduler_stats scheduler;
        scheduler_snapshot(&scheduler);
        uint64_t before = timer_monotonic_us();
        if (before < end || before - begin >= HSW_VBLANK_LIMIT_US) break;
        uint32_t frame = resource_read(HSW_PIPEA_FRAME);
        uint32_t dsl = resource_read(HSW_PIPEADSL);
        uint32_t stable = resource_read(HSW_PIPEA_FRAME);
        end = timer_monotonic_us();
        polls++;
        if (end < before) break;
        uint64_t read = end - before;
        if (read > max_read) max_read = read;
        if (end - begin >= HSW_VBLANK_LIMIT_US || dsl == UINT32_MAX) break;
        uint32_t line = dsl & 0xfffffu;
        /* Haswell can report a transient zero before vblank. A frame change
         * during the read also leaves its scanline association ambiguous. */
        if (frame != stable || !line || line >= mode->total || read > HSW_VBLANK_GAP_US) {
            discarded++;
            continue;
        }
        line = (line + 1) % mode->total; /* i915's Haswell DP/eDP adjustment. */
        struct hsw_vblank_observation sample = {
            .time = {before, end}, .scheduler = scheduler, .frame = frame, .poll = polls,
            .blank = line >= mode->blank_start && line < mode->blank_end,
        };
        if (previous.time.high) {
            uint64_t gap = end - previous.time.low;
            if (gap > worst.end - worst.begin) {
                worst = (struct hsw_vblank_gap){
                    .first = previous.scheduler, .begin = previous.time.low, .end = end,
                    .between = before - previous.time.high, .read = read,
                    .first_frame = previous.frame, .last_frame = frame, .skipped = polls - previous.poll - 1,
                };
                scheduler_snapshot(&worst.last);
            }
            uint32_t advance = frame - previous.frame;
            bool uncertain_edge = gap > HSW_VBLANK_GAP_US || advance > 1;
            struct hsw_timing_bracket edge = {previous.time.low, end};
            if (advance && uncertain_edge) {
                frame_start = (struct hsw_timing_bracket){0};
                dropped++;
            } else if (advance) {
                hsw_span_record(&period, frame_start, edge);
                frame_start = edge;
            } else if (uncertain_edge && frame_start.high) {
                /* The unchanged counter rules out a frame edge in this gap.
                 * Keep the earlier observed frame edge, even across a delay. */
                kept++;
            }
            if (uncertain_edge) {
                /* Scanline position alone cannot prove blank stayed stable. */
                blank_start = (struct hsw_timing_bracket){0};
            } else if (sample.blank && !previous.blank) {
                blank_start = edge;
            } else if (!sample.blank && previous.blank) {
                hsw_span_record(&blank, blank_start, edge);
                blank_start = (struct hsw_timing_bracket){0};
            }
        }
        previous = sample;
        if (period.count >= HSW_VBLANK_PAIRS && blank.count >= HSW_VBLANK_PAIRS) {
            complete = hsw_vblank_mode_matches(mode);
            end = timer_monotonic_us();
            complete = complete && end >= begin && end - begin <= HSW_VBLANK_LIMIT_US;
            break;
        }
    }
report:
    smi_valid = smi_valid && hsw_smi_count(&smi_end);
    console_printf("hsw-vblank-pass: phase=%u state=%s begin=%u end=%u polls=%u discarded=%u gap_us=%u period=%u,%u,%u blank=%u,%u,%u\n",
                   (uint64_t)phase, complete ? "observed" : "incomplete", begin, end,
                   (uint64_t)polls, (uint64_t)discarded, worst.end - worst.begin,
                   (uint64_t)period.count, period.low, period.high,
                   (uint64_t)blank.count, blank.low, blank.high);
    console_printf("hsw-vblank-gap: phase=%u begin=%u end=%u between_us=%u last_read_us=%u max_read_us=%u skipped=%u frames=%u,%u ticks=%u switches=%u preemptions=%u smi_valid=%u pass_smis=%u kept=%u dropped=%u\n",
                   (uint64_t)phase, worst.begin, worst.end, worst.between, worst.read, max_read,
                   (uint64_t)worst.skipped, (uint64_t)worst.first_frame, (uint64_t)worst.last_frame,
                   worst.last.sampled_ticks - worst.first.sampled_ticks, worst.last.switches - worst.first.switches,
                   worst.last.preemptions - worst.first.preemptions, (uint64_t)smi_valid,
                   smi_valid ? (uint64_t)(uint32_t)(smi_end - smi_begin) : 0, (uint64_t)kept, (uint64_t)dropped);
    return complete;
}

struct hsw_copy_position {
    uint64_t before, after;
    uint32_t frame, line;
};

struct hsw_copy_sample {
    struct hsw_copy_position first, last, limit;
    uint64_t edge;
    unsigned rows;
    bool exclude_frame;
    uint32_t excluded_frame;
};

static bool hsw_copy_position(struct hsw_copy_position *position, bool irq_clock, uint64_t lower_bound) {
    position->before = lower_bound ? lower_bound :
        irq_clock ? timer_monotonic_us_irq_disabled() : timer_monotonic_us();
    position->frame = resource_read(HSW_PIPEA_FRAME);
    uint32_t raw = resource_read(HSW_PIPEADSL);
    uint32_t frame_after = resource_read(HSW_PIPEA_FRAME);
    position->after = irq_clock ? timer_monotonic_us_irq_disabled() : timer_monotonic_us();
    uint32_t line = raw & 0xfffffu;
    position->line = (line + 1) % 800;
    return position->before && position->after >= position->before &&
           position->after - position->before <= HSW_COPY_READ_US &&
           frame_after == position->frame && line && line < 800;
}

static uint64_t hsw_copy_irq_save(void) {
#ifdef SRVROS_PLATFORM_HOST_TEST
    extern uint64_t platform_test_hsw_copy_irq_save(void);
    return platform_test_hsw_copy_irq_save();
#else
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
    return flags;
#endif
}

static void hsw_copy_irq_restore(uint64_t flags) {
#ifdef SRVROS_PLATFORM_HOST_TEST
    extern void platform_test_hsw_copy_irq_restore(uint64_t);
    platform_test_hsw_copy_irq_restore(flags);
#else
    if (flags & (1u << 9)) __asm__ volatile("sti" ::: "memory");
#endif
}

static struct {
    uint64_t pid, first_end, deadline, observed;
    struct scheduler_wait_queue wait;
} hsw_copy_load;

void platform_haswell_vblank_blit(uint64_t pid) {
    if (!hsw_copy_load.pid || pid != hsw_copy_load.pid || hsw_copy_load.observed ||
        !console_framebuffer_muted_by(pid)) return;
    uint64_t now = timer_monotonic_us();
    if (now <= hsw_copy_load.first_end || now >= hsw_copy_load.deadline) return;
    hsw_copy_load.observed = now;
    scheduler_wake_all(&hsw_copy_load.wait);
}

static bool hsw_copy_load_seen(void *arg) {
    (void)arg;
    return hsw_copy_load.observed != 0;
}

/* Run between bursts with interrupts enabled. Cap the renderer wait at four
 * ticks and keep it within the original pass deadline. The scanner reacquires
 * a fresh active-to-blank bracket on resume. */
static uint64_t hsw_copy_wait_load(uint64_t pid, uint64_t first_end, uint64_t deadline) {
    uint64_t tick = timer_ticks();
    uint64_t now = timer_monotonic_us();
    if (now < first_end || now >= deadline || deadline - now < 10000) return 0;
    uint64_t ticks = (deadline - now) / 10000;
    if (ticks > 4) ticks = 4;
    uint64_t flags = hsw_copy_irq_save();
    hsw_copy_load.pid = pid;
    hsw_copy_load.first_end = first_end;
    hsw_copy_load.deadline = deadline;
    hsw_copy_load.observed = 0;
    hsw_copy_irq_restore(flags);
    bool waited = scheduler_wait_timeout(&hsw_copy_load.wait, hsw_copy_load_seen, NULL, tick + ticks);
    flags = hsw_copy_irq_save();
    uint64_t observed = hsw_copy_load.observed;
    hsw_copy_load.pid = 0;
    hsw_copy_irq_restore(flags);
    return waited ? observed : 0;
}

static inline void hsw_copy_row_string(volatile uint32_t *dest, const uint32_t *source, uint64_t words) {
    __asm__ volatile("cld; rep movsl" : "+D"(dest), "+S"(source), "+c"(words) :: "memory", "cc");
}

static void hsw_copy_row(volatile uint32_t *dest, const uint32_t *source, unsigned words, bool fast) {
#ifdef SRVROS_PLATFORM_HOST_TEST
    extern void platform_test_hsw_copy_row(volatile uint32_t *, const uint32_t *, unsigned, bool);
    platform_test_hsw_copy_row(dest, source, words, fast);
#else
    if (fast) hsw_copy_row_string(dest, source, words);
    else for (unsigned x = 0; x < words; x++) dest[x] = source[x];
    /* Drain/order the aperture stores before reading the post-copy position. */
    __asm__ volatile("mfence; lfence" ::: "memory");
#endif
}

static bool hsw_copy_blank(struct hsw_copy_position position, uint64_t edge, unsigned budget) {
    return position.line >= 770 && position.line < 792 &&
           position.before >= edge && position.after - edge <= budget;
}

static bool hsw_copy_guarded_row(uint64_t pid, struct hsw_copy_position active,
                                 struct hsw_copy_sample *sample, uintptr_t dest,
                                 const uint32_t *source, unsigned words, enum hsw_vblank_trial trial) {
    /* Only one 1 KiB row can be in flight. Reopen scheduling and obtain
     * fresh position/owner evidence before attempting any further row. */
    uint64_t flags = hsw_copy_irq_save();
    struct hsw_copy_position start, finish;
    /* The previous upper timestamp is a lower bound on this fresh
     * pre-write triplet. Its 32 us check includes any intervening IRQ
     * or scheduling gap. With no previous row, take a new lower sample. */
    bool irq_clock = trial >= HSW_VBLANK_ROW_TIMING;
    uint64_t before_start = trial >= HSW_VBLANK_SHARED_CLOCK ? sample->last.after : 0;
    bool ready = (flags & (1u << 9)) && console_framebuffer_muted_by(pid) &&
                 resource_read(0x7f008) == 0xc0000018 &&
                 resource_read(0x70180) == 0x98004400 && !resource_read(0x701ac) &&
                 hsw_copy_position(&start, irq_clock, before_start);
    bool room = ready && hsw_copy_blank(start, sample->edge, HSW_COPY_START_LIMIT_US);
    if (ready && sample->rows) {
        ready = start.frame == sample->first.frame && start.line >= sample->last.line &&
                start.before >= sample->last.after;
        /* An observed budget stop before a store is distinct from a
         * failed position/ownership check or a late store completion. */
        if (ready && start.line >= 770 && start.line < hsw_vblank_mode.blank_end &&
            !room)
            sample->limit = start;
    }
    ready = ready && room;
    if (ready && !sample->rows) {
        ready = start.frame - active.frame <= 1 && start.line <= 772 &&
                start.before >= active.after && start.after - sample->edge <= HSW_COPY_EDGE_US &&
                (!sample->exclude_frame || start.frame != sample->excluded_frame);
        sample->first = start;
    }
    if (ready) {
        hsw_copy_row((volatile uint32_t *)dest, source, words, trial == HSW_VBLANK_RETRY || irq_clock);
        sample->rows++;
        /* With IRQs still held, the pre-store timestamp is a conservative
         * lower bound on the fresh post-fence register triplet. The same
         * read-duration check now covers the store and fence as well. */
        uint64_t lower_bound = irq_clock ? start.after : 0;
        ready = hsw_copy_position(&finish, irq_clock, lower_bound) &&
                hsw_copy_blank(finish, sample->edge, HSW_COPY_DEADLINE_US) &&
                finish.frame == start.frame && finish.line >= start.line && finish.before >= start.after;
        sample->last = finish;
    }
    hsw_copy_irq_restore(flags);
    return ready;
}

static bool hsw_copy_burst(uint64_t pid, struct hsw_copy_position active,
                           struct hsw_copy_sample *sample, const uint32_t *pixels,
                           unsigned height, enum hsw_vblank_trial trial) {
    sample->edge = active.before;
    uintptr_t dest = hsw_vblank_mode.fb_va + (HSW_COPY_BOTTOM - height) * HSW_COPY_PITCH;
    for (unsigned row = 0; row < height; row++, dest += HSW_COPY_PITCH, pixels += HSW_COPY_WIDTH) {
        if (!hsw_copy_guarded_row(pid, active, sample, dest, pixels, HSW_COPY_WIDTH, trial)) return false;
    }
    return true;
}

enum hsw_vblank_copy_result platform_haswell_vblank_copy(unsigned phase, uint64_t pid, enum hsw_vblank_trial trial) {
    bool series = trial >= HSW_VBLANK_SERIES;
    unsigned phases = platform_haswell_vblank_passes(trial);
    if (trial == HSW_VBLANK_TIMING || !phase || phase > phases) return HSW_VBLANK_COPY_FAILED;
    unsigned first = trial == HSW_VBLANK_COPY_LARGE ? HSW_COPY_LARGE_FIRST_ROWS :
        trial >= HSW_VBLANK_ROW_TIMING ? HSW_COPY_MAX_ROWS :
        trial == HSW_VBLANK_RETRY ? HSW_COPY_MAX_ROWS - HSW_COPY_STEP_ROWS : HSW_COPY_STEP_ROWS;
    unsigned height = first + (series ? (phase - 1) / 2 * HSW_COPY_STEP_ROWS : 0);
    static uint32_t pixels[HSW_COPY_LARGE_MAX_ROWS * HSW_COPY_WIDTH];
    struct hsw_copy_sample samples[HSW_COPY_REPEATS] = {0};
    struct hsw_copy_position active = {0};
    unsigned polls = 0, copies = 0, attempts = 0;
    bool limited = false, bounded = false;
    bool route = false;
    const char *reason = "mode-or-owner";
    for (unsigned i = 0; i < height * HSW_COPY_WIDTH; i++)
        pixels[i] = ((i / 16 + phase) & 1u) ? 0x217d98 : 0x15233d;
    uint64_t begin = timer_monotonic_us(), end = begin;
    uint64_t blit = 0;
    if (!begin || begin > UINT64_MAX - HSW_VBLANK_LIMIT_US || !hsw_copy_target_valid(&hsw_vblank_mode) ||
        !console_framebuffer_muted_by(pid) || !hsw_vblank_mode_matches(&hsw_vblank_mode)) goto report;

    reason = "load-timeout";
    /* The first large copy can exhaust its row budget, so require a real
     * upload before the first burst in the size series. */
    if (series) blit = hsw_copy_wait_load(pid, begin, begin + HSW_VBLANK_LIMIT_US);
    if (series && !blit) goto check_end;
    reason = "coverage";
    for (; polls < HSW_VBLANK_POLLS && copies < HSW_COPY_REPEATS; polls++) {
        struct hsw_copy_position position;
        bool valid = hsw_copy_position(&position, false, 0);
        end = position.after;
        if (end < begin || end - begin >= HSW_VBLANK_LIMIT_US) break;
        if (!valid) {
            active = (struct hsw_copy_position){0};
            continue;
        }
        if (position.line < 768) {
            active = position;
            continue;
        }
        if (!active.before || position.line < 770) continue;
        if (position.line <= 772 && position.frame - active.frame <= 1 &&
            position.before >= active.after && end - active.before <= HSW_COPY_EDGE_US &&
            end - begin <= HSW_VBLANK_LIMIT_US - HSW_COPY_DEADLINE_US) {
            struct hsw_copy_sample *slot = &samples[copies];
            *slot = (struct hsw_copy_sample){0};
            attempts++;
            if (hsw_copy_burst(pid, active, slot, pixels, height, trial)) {
                copies++;
                if (!series && copies == 1) {
                    blit = hsw_copy_wait_load(pid, slot->last.after, begin + HSW_VBLANK_LIMIT_US);
                    if (!blit) {
                        reason = "load-timeout";
                        break;
                    }
                }
            } else if (slot->rows) {
                limited = series && slot->limit.after;
                reason = limited ? "row-budget" : "partial-or-late";
                end = timer_monotonic_us();
                break;
            }
        }
        active = (struct hsw_copy_position){0};
    }
check_end:
    route = hsw_vblank_mode_matches(&hsw_vblank_mode) && console_framebuffer_muted_by(pid);
    end = timer_monotonic_us();
    if (!route) reason = "mode-or-owner";
    else if (end < begin || end - begin > HSW_VBLANK_LIMIT_US) reason = "deadline";
    else if (copies == HSW_COPY_REPEATS) reason = "none";
report:
    bounded = blit && route && end >= begin && end - begin <= HSW_VBLANK_LIMIT_US;
    console_printf("hsw-copy-pass: phase=%u reason=%s begin=%u end=%u polls=%u attempts=%u copies=%u\n",
                   (uint64_t)phase, reason, begin, end, (uint64_t)polls, (uint64_t)attempts, (uint64_t)copies);
    console_printf("hsw-copy-overlap: phase=%u blit_us=%u\n", (uint64_t)phase, blit);
    for (unsigned i = 0; i < HSW_COPY_REPEATS && samples[i].rows; i++) {
        const struct hsw_copy_sample *s = &samples[i];
        console_printf("hsw-copy-burst: phase=%u index=%u rows=%u edge=%u start=%u end=%u frames=%u,%u lines=%u,%u\n",
                       (uint64_t)phase, (uint64_t)i, (uint64_t)s->rows, s->edge, s->first.before, s->last.after,
                       (uint64_t)s->first.frame, (uint64_t)s->last.frame, (uint64_t)s->first.line, (uint64_t)s->last.line);
    }
    if (bounded && limited) {
        const struct hsw_copy_sample *s = &samples[copies];
        console_printf("hsw-copy-limit: phase=%u burst=%u rows=%u at=%u frame=%u line=%u\n",
                       (uint64_t)phase, (uint64_t)copies, (uint64_t)s->rows, s->limit.after,
                       (uint64_t)s->limit.frame, (uint64_t)s->limit.line);
        return HSW_VBLANK_COPY_LIMITED;
    }
    return bounded && copies == HSW_COPY_REPEATS ? HSW_VBLANK_COPY_COMPLETE : HSW_VBLANK_COPY_FAILED;
}

struct hsw_present_state {
    bool active, busy, frame_valid;
    uint32_t frame;
    uint64_t pid, calls, refreshes, deferred, misses, rows, bytes, peak_bytes, peak_us, late, lost;
};
static struct hsw_present_state hsw_present;

bool platform_haswell_present_arm(void) {
    if (hsw_present.active) return false;
    bool ready = hsw_bind() && hsw_vblank_mode_read(&hsw_vblank_mode) &&
                 hsw_copy_target_valid(&hsw_vblank_mode);
    console_printf("hsw-present: v=1 state=%s limit_bytes=%u display_stores=0 ggtt_reads=0 ggtt_stores=0\n",
                   ready ? "ready" : "refused", (uint64_t)HSW_PRESENT_LIMIT_BYTES);
    if (ready) {
        hsw_present = (struct hsw_present_state){.active=true};
    }
    return ready;
}

void platform_haswell_present_bind(uint64_t pid) {
    hsw_present.pid = pid;
}

bool platform_haswell_present_active(void) {
    return hsw_present.active;
}

int platform_haswell_present_claim(uint64_t pid) {
    uint64_t flags = hsw_copy_irq_save();
    int result = -1;
    if (hsw_present.active && console_framebuffer_muted_by(pid)) {
        if (!hsw_present.pid) result = 0; /* The launcher has not published its child PID yet. */
        else if (hsw_present.pid == pid && !hsw_present.busy) {
            hsw_present.busy = true;
            result = 1;
        }
    }
    hsw_copy_irq_restore(flags);
    return result;
}

void platform_haswell_present_release(void) {
    hsw_present.busy = false;
}

int platform_haswell_present_copy(uint64_t pid, const uint16_t *spans, unsigned count, const uint32_t *pixels) {
    if (!hsw_present.active || !hsw_present.busy || hsw_present.pid != pid ||
        !count || count > HSW_PRESENT_BATCH) return -1;
    for (unsigned i = 0; i < count; i++) if (spans[i] >= HSW_PRESENT_SPAN_COUNT) return -1;
    hsw_present.calls++;
    uint64_t begin = timer_monotonic_us();
    if (!begin || !hsw_vblank_mode_matches(&hsw_vblank_mode) ||
        !console_framebuffer_muted_by(pid)) {
        hsw_present.lost++;
        return -1;
    }
    struct hsw_copy_position active = {0};
    struct hsw_copy_sample sample = {.exclude_frame=hsw_present.frame_valid, .excluded_frame=hsw_present.frame};
    unsigned committed = 0;
    uint64_t bytes = 0;
    for (unsigned poll = 0; poll < HSW_VBLANK_POLLS; poll++) {
        struct hsw_copy_position position;
        bool valid = hsw_copy_position(&position, false, 0);
        if (position.after < begin || position.after - begin >= HSW_VBLANK_LIMIT_US) break;
        if (!valid) active = (struct hsw_copy_position){0};
        else if (position.line < HSW_COPY_BOTTOM) active = position;
        else if (active.before && position.line >= 770) {
            if (position.line <= 772 && position.frame - active.frame <= 1 &&
                (!hsw_present.frame_valid || position.frame != hsw_present.frame) &&
                position.before >= active.after && position.after - active.before <= HSW_COPY_EDGE_US &&
                position.after - begin <= HSW_VBLANK_LIMIT_US - HSW_COPY_DEADLINE_US) {
                sample.edge = active.before;
                for (; committed < count; committed++) {
                    unsigned id = spans[committed], words = hsw_present_words(id);
                    uintptr_t dest = hsw_vblank_mode.fb_va + hsw_present_y(id) * HSW_COPY_PITCH +
                                     hsw_present_x(id) * sizeof(uint32_t);
                    if (!hsw_copy_guarded_row(pid, active, &sample, dest,
                            pixels + committed * HSW_PRESENT_SPAN_WORDS, words, HSW_VBLANK_SHARED_CLOCK)) break;
                    bytes += words * sizeof(uint32_t);
                }
                break;
            }
            active = (struct hsw_copy_position){0};
        }
    }
    if (sample.rows) {
        hsw_present.frame_valid = true;
        hsw_present.frame = sample.first.frame;
    }
    if (sample.rows > committed) {
        hsw_present.late++;
        return -1;
    }
    bool route = hsw_vblank_mode_matches(&hsw_vblank_mode) && console_framebuffer_muted_by(pid);
    uint64_t end = timer_monotonic_us();
    if (!route || end < begin || end - begin > HSW_VBLANK_LIMIT_US) {
        hsw_present.lost++;
        return -1;
    }
    if (committed) {
        hsw_present.refreshes++;
        hsw_present.rows += committed;
        hsw_present.bytes += bytes;
        if (bytes > hsw_present.peak_bytes) hsw_present.peak_bytes = bytes;
        uint64_t elapsed = sample.last.after - sample.edge;
        if (elapsed > hsw_present.peak_us) hsw_present.peak_us = elapsed;
    } else hsw_present.misses++;
    if (committed < count) hsw_present.deferred++;
    return (int)committed;
}

bool platform_haswell_present_finish(void) {
    bool route = hsw_present.active && hsw_vblank_mode_matches(&hsw_vblank_mode);
    bool retired = !hsw_present.busy;
    if (retired) hsw_present.active = false;
    console_printf("hsw-present-kernel: calls=%u refreshes=%u deferred=%u misses=%u spans=%u bytes=%u peak_bytes=%u peak_us=%u late=%u lost=%u route=%u retired=%u\n",
                   hsw_present.calls, hsw_present.refreshes, hsw_present.deferred, hsw_present.misses,
                   hsw_present.rows, hsw_present.bytes, hsw_present.peak_bytes, hsw_present.peak_us,
                   hsw_present.late, hsw_present.lost, (uint64_t)route, (uint64_t)retired);
    return route && retired && hsw_present.refreshes && !hsw_present.late && !hsw_present.lost;
}
