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
};

struct hsw_timing_bracket { uint64_t low, high; };
struct hsw_timing_span { uint64_t low, high; unsigned count; };
struct hsw_vblank_observation {
    struct hsw_timing_bracket time;
    uint32_t frame;
    bool blank;
};

static struct hsw_vblank_mode hsw_vblank_mode;

static bool hsw_vblank_mode_read(struct hsw_vblank_mode *mode) {
    struct hwb_endpoint endpoint;
    if (!hsw_endpoint(NULL, &endpoint) || endpoint.v[HW_CONTROL] != 0x98004400 ||
        endpoint.v[HW_CONTROL2] != endpoint.v[HW_CONTROL] ||
        endpoint.v[HW_STRIDE] != 5632 || endpoint.v[HW_SOURCE] != ((1365u << 16) | 767u) ||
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
    return (mode->total_word & 0xffffu) == 767 && mode->total <= 1024 &&
           mode->blank_start >= 768 && mode->blank_start < mode->blank_end &&
           mode->blank_end <= mode->total;
}

static bool hsw_vblank_mode_matches(const struct hsw_vblank_mode *mode) {
    struct hsw_vblank_mode current;
    return hsw_vblank_mode_read(&current) && current.total_word == mode->total_word &&
           current.blank_word == mode->blank_word && current.ddi == mode->ddi;
}

bool platform_haswell_vblank_prepare(void) {
    bool ready = hsw_bind() && hsw_vblank_mode_read(&hsw_vblank_mode);
    console_printf("hsw-vblank: v=1 state=%s total_word=%x blank_word=%x ddi=%x stores=0 ggtt_reads=0\n",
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
    uint64_t begin = timer_monotonic_us(), end = begin, max_gap = 0;
    unsigned polls = 0, discarded = 0;
    bool complete = false;
    if (!mode->total || !begin || !hsw_vblank_mode_matches(mode)) goto report;

    for (; polls < HSW_VBLANK_POLLS; ) {
        uint64_t before = timer_monotonic_us();
        if (before < end || before - begin >= HSW_VBLANK_LIMIT_US) break;
        uint32_t frame = resource_read(HSW_PIPEA_FRAME);
        uint32_t dsl = resource_read(HSW_PIPEADSL);
        uint32_t stable = resource_read(HSW_PIPEA_FRAME);
        end = timer_monotonic_us();
        polls++;
        if (end < before || end - begin >= HSW_VBLANK_LIMIT_US ||
            dsl == UINT32_MAX) break;
        uint32_t line = dsl & 0xfffffu;
        /* Haswell can report a transient zero before vblank. A frame change
         * during the read also leaves its scanline association ambiguous. */
        if (frame != stable || !line || line >= mode->total || end - before > HSW_VBLANK_GAP_US) {
            discarded++;
            continue;
        }
        line = (line + 1) % mode->total; /* i915's Haswell DP/eDP adjustment. */
        struct hsw_vblank_observation sample = {
            .time = {before, end}, .frame = frame,
            .blank = line >= mode->blank_start && line < mode->blank_end,
        };
        if (previous.time.high) {
            uint64_t gap = end - previous.time.low;
            if (gap > max_gap) max_gap = gap;
            uint32_t advance = frame - previous.frame;
            if (gap > HSW_VBLANK_GAP_US || advance > 1) {
                frame_start = blank_start = (struct hsw_timing_bracket){0};
            } else {
                struct hsw_timing_bracket edge = {previous.time.low, end};
                if (advance) {
                    hsw_span_record(&period, frame_start, edge);
                    frame_start = edge;
                }
                if (sample.blank && !previous.blank) {
                    blank_start = edge;
                } else if (!sample.blank && previous.blank) {
                    hsw_span_record(&blank, blank_start, edge);
                    blank_start = (struct hsw_timing_bracket){0};
                }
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
    console_printf("hsw-vblank-pass: phase=%u state=%s begin=%u end=%u polls=%u discarded=%u gap_us=%u period=%u,%u,%u blank=%u,%u,%u\n",
                   (uint64_t)phase, complete ? "observed" : "incomplete", begin, end,
                   (uint64_t)polls, (uint64_t)discarded, max_gap,
                   (uint64_t)period.count, period.low, period.high,
                   (uint64_t)blank.count, blank.low, blank.high);
    return complete;
}
