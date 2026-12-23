#include <srvros/intel_bdw_edp_baseline.h>
#include <srvros/intel_bdw_edp_platform.h>
#include <assert.h>
#include <stdio.h>

enum fault {
    NO_FAULT, COMPARE_MISMATCH, IRQ_LIVE, STALE_DONE, BUSY, WRONG_PHY, LOST_HOLD, NO_CRC,
    OLD_FRAME, BAD_CRC, CRC_ERROR, UNCERTAIN_MASK, BAD_RESTORE, LOST_BACKING,
    LOST_PHY, CLOCK_STOP, PIPE_UNDERRUN
};

struct fixture {
    uint64_t time, capture_start;
    uint32_t imr, ier, iir, ctl, frame, crc;
    unsigned samples, reads, writes, ack, edges;
    enum fault fault;
    bool after_close;
};

static bool held(void *context)
{
    struct fixture *f = context;
    return f->fault != LOST_HOLD || f->writes == 0;
}

static bool capture(void *context, struct bdw_edp_baseline_sample *sample)
{
    struct fixture *f = context;
    ++f->samples;
    *sample = (struct bdw_edp_baseline_sample){
        .port = 0x20000000, .buffer = 0x80000010, .transport = 0x80040300,
        .lcpll = 0x40000000, .cdclk = 449, .backing_hash = 0x74617274,
    };
    for (unsigned i = 0; i < BDW_EDP_PHY_ENTRIES; ++i) {
        sample->phy[i][0] = 0x3FFFFF + i;
        sample->phy[i][1] = 0x7000e;
    }
    if (f->fault == WRONG_PHY)
        sample->phy[3][0] |= 1u << 24;
    if (f->samples > 1 && f->fault == LOST_BACKING)
        ++sample->backing_hash;
    if (f->samples > 1 && f->fault == LOST_PHY)
        ++sample->phy[7][1];
    return true;
}

static bool read(void *context, uint32_t reg, uint32_t *word)
{
    struct fixture *f = context;
    ++f->reads;
    switch (reg) {
    case BDW_EDP_PIPE_IMR: *word = f->imr; break;
    case BDW_EDP_PIPE_IER: *word = f->ier; break;
    case BDW_EDP_PIPE_IIR: *word = f->iir; break;
    case BDW_EDP_CRC_CTL: *word = f->ctl; break;
    case BDW_EDP_FRAME: *word = f->frame; break;
    case BDW_EDP_CRC_RES:
        assert(f->iir & BDW_EDP_CRC_DONE);
        *word = f->crc + (f->fault == BAD_CRC ? f->edges : 0);
        break;
    default: assert(0); return false;
    }
    return true;
}

static enum intel_gt_write write(void *context, uint32_t reg, uint32_t word)
{
    struct fixture *f = context;
    ++f->writes;
    switch (reg) {
    case BDW_EDP_CRC_CTL:
        assert((f->imr & BDW_EDP_CRC_IRQS) == BDW_EDP_CRC_ERROR && !(f->ier & BDW_EDP_CRC_IRQS));
        assert(word == 0 || word == BDW_EDP_CRC_ENABLE);
        f->ctl = word;
        if (!word) {
            f->after_close = true;
            if (f->fault == BAD_RESTORE)
                f->ctl = BDW_EDP_CRC_ENABLE;
        }
        break;
    case BDW_EDP_PIPE_IIR:
        assert(word == BDW_EDP_CRC_DONE);
        assert((f->iir & word) == word);
        f->iir &= ~word;
        ++f->ack;
        break;
    case BDW_EDP_PIPE_IMR:
        assert(!f->ctl && ((f->imr ^ word) & ~BDW_EDP_CRC_DONE) == 0);
        f->imr = word;
        if (f->fault == UNCERTAIN_MASK && f->writes == 1)
            return GT_WRITE_UNCERTAIN;
        break;
    default: assert(0);
    }
    return GT_WRITE_DONE;
}

static uint64_t now(void *context)
{
    return ((struct fixture *)context)->time;
}

static void wait(void *context, uint32_t us)
{
    struct fixture *f = context;
    if (f->fault == CLOCK_STOP)
        return;
    f->time += us;
    if (f->time / 16667 == (f->time - us) / 16667)
        return;
    if (f->fault != OLD_FRAME || f->after_close)
        ++f->frame;
    if (f->ctl == BDW_EDP_CRC_ENABLE && f->fault != NO_CRC) {
        ++f->edges;
        f->iir |= BDW_EDP_CRC_DONE & ~f->imr;
        if (f->fault == COMPARE_MISMATCH)
            f->iir |= BDW_EDP_CRC_ERROR & ~f->imr;
        if (f->fault == CRC_ERROR)
            f->iir |= BDW_EDP_CRC_ERROR;
        if (f->fault == PIPE_UNDERRUN)
            f->iir |= 0x80000000u;
    }
}

static bool exercise(struct fixture *f, struct bdw_edp_baseline_report *report)
{
    f->time = 701;
    f->frame = UINT32_MAX - 2;
    f->imr = 0xfffffffdu;
    f->iir = 2u;
    if (f->fault == IRQ_LIVE)
        f->ier = BDW_EDP_CRC_DONE;
    if (f->fault == STALE_DONE)
        f->iir |= BDW_EDP_CRC_DONE;
    if (f->fault == BUSY)
        f->ctl = BDW_EDP_CRC_ENABLE;
    if (!f->crc)
        f->crc = 0x441234ab;
    const struct bdw_edp_baseline_io io = {f, held, capture, read, write, now, wait};
    return intel_bdw_edp_baseline(&io, report);
}

struct platform_fixture {
    uint64_t time;
    unsigned reads, writes, captures, stop_read, bad_write;
    bool requested, bad_profile, changed, overdue, child_uncertain, no_crc;
};

static bool platform_held(void *context)
{
    return context != NULL;
}

static bool platform_read(void *context, uint32_t reg, uint32_t *word)
{
    struct platform_fixture *f = context;
    ++f->time;
    if (++f->reads == f->stop_read)
        return false;
    switch (reg) {
    case 0x45400: *word = 0xc0000000u; break;
    case 0x45404: *word = f->requested ? 0xc0000000u : 0x40000000u; break;
    case 0x45408: case 0x4540c: *word = 0x40000000u; break;
    case 0x42014: *word = 0; break;
    case 0x130040: *word = 0x4c000000u; break;
    case 0x46200: *word = f->bad_profile ? 449u : 674u; break;
    case 0xc2020: *word = 0x1000u; break;
    case 0xc2004: *word = 0; break;
    case 0xc7200: *word = 0xc0000008u; break;
    case 0xc7204: *word = 7u; break;
    case 0xc7208: *word = 0x07d00001u; break;
    case 0xc720c: *word = 0x02e40001u; break;
    case 0xc7210: *word = 0x0004af06u; break;
    case 0x48250: case 0x48254: *word = 0; break;
    case 0xc8250: *word = 0x80000000u; break;
    case 0xc8254: *word = f->changed && f->captures ? 0x0ad90183u : 0x0ad90184u; break;
    default: assert(0); return false;
    }
    return true;
}

static enum intel_gt_write platform_request(void *context, bool enable)
{
    struct platform_fixture *f = context;
    assert(f->requested != enable);
    f->requested = enable;
    return ++f->writes == f->bad_write ? GT_WRITE_UNCERTAIN : GT_WRITE_DONE;
}

static uint64_t platform_now(void *context)
{
    return ((struct platform_fixture *)context)->time;
}

static bool platform_capture(void *context, bool *retained)
{
    struct platform_fixture *f = context;
    assert(f->requested && f->writes == 1 && !f->captures);
    ++f->captures;
    struct fixture crc = {.fault = f->child_uncertain ? LOST_HOLD : f->no_crc ? NO_CRC : NO_FAULT};
    struct bdw_edp_baseline_report report;
    bool ok = exercise(&crc, &report);
    f->time += f->overdue ? 600000u : crc.time;
    *retained = report.retained;
    return ok;
}

static bool platform_run(struct platform_fixture *f, struct bdw_edp_platform_report *r)
{
    f->time = 1000;
    const struct bdw_edp_platform_io io = {
        f, platform_held, platform_read, platform_request, platform_now, platform_capture
    };
    return intel_bdw_edp_platform_trial(&io, r);
}

static void test_platform(void)
{
    struct bdw_edp_platform_report r;
    struct platform_fixture f = {0};
    assert(platform_run(&f, &r));
    assert(r.acquired && r.released && !r.retained && r.samples == 4 && r.writes == 2 && !f.requested);
    unsigned reads = f.reads;
    for (unsigned i = 1; i <= reads; ++i) {
        f = (struct platform_fixture){.stop_read = i};
        assert(!platform_run(&f, &r));
        assert(r.retained == (i > BDW_EDP_PLAT_WORDS));
        assert(!r.released);
    }
    for (unsigned i = 1; i <= 2; ++i) {
        f = (struct platform_fixture){.bad_write = i};
        assert(!platform_run(&f, &r) && r.retained && !r.released && r.writes == i);
    }
    f = (struct platform_fixture){.bad_profile = true};
    assert(!platform_run(&f, &r) && r.samples == 1 && !r.retained && !r.writes && !f.captures);
    f = (struct platform_fixture){.no_crc = true};
    assert(!platform_run(&f, &r) && r.released && !r.retained && !f.requested);
    f = (struct platform_fixture){.child_uncertain = true};
    assert(!platform_run(&f, &r) && r.retained && f.requested && r.writes == 1);
    f = (struct platform_fixture){.changed = true};
    assert(!platform_run(&f, &r) && r.retained && f.requested && r.writes == 1);
    f = (struct platform_fixture){.overdue = true};
    assert(!platform_run(&f, &r) && r.retained && f.requested && r.writes == 1);
}

struct pwm_fixture {
    struct bdw_edp_pwm_image pwm;
    uint64_t time;
    unsigned writes, uncertain, failed_readback;
    uint32_t clock;
    bool drift, control_changed, skip_clock;
    bool lit, unsafe_route, frozen, rehearse, expired, lost;
};

static bool pwm_held(void *context)
{
    return !((struct pwm_fixture *)context)->lost;
}

static uint64_t pwm_now(void *context)
{
    struct pwm_fixture *f = context;
    return f->frozen ? 0 : ++f->time;
}

static bool pwm_read(void *context, uint32_t offset, uint32_t *value)
{
    struct pwm_fixture *f = context;
    switch (offset) {
    case 0xc7204: *value = f->lit ? 7 : 0; break;
    case 0xc7200: *value = f->lit ? 0x80000008u : 0x08000001u; break;
    case 0x48250: *value = f->unsafe_route ? 0x80000000u : 0; break;
    case BDW_EDP_SOUTH_CHICKEN2:
        *value = f->clock;
        if (f->drift) f->clock ^= 1;
        if (f->control_changed) f->pwm.control |= 1u << 31;
        break;
    case BDW_EDP_PWM_CONTROL: *value = f->pwm.control; break;
    case BDW_EDP_PWM_DATA: *value = f->pwm.data; break;
    default: assert(false);
    }
    return true;
}

static enum intel_gt_write pwm_write(void *context, uint32_t offset, uint32_t value)
{
    struct pwm_fixture *f = context;
    const uint32_t rehearsal[] = {BDW_EDP_PWM_DATA, BDW_EDP_PWM_CONTROL, BDW_EDP_PWM_DATA,
                                  BDW_EDP_PWM_CONTROL, BDW_EDP_PWM_DATA};
    const uint32_t resume[] = {BDW_EDP_SOUTH_CHICKEN2, BDW_EDP_PWM_DATA, BDW_EDP_PWM_CONTROL,
                               BDW_EDP_PWM_CONTROL, BDW_EDP_PWM_DATA};
    const uint32_t rehearsal_values[] = {0x0ad90000, 0x40000000, 0x0ad90000, 0xc0000000, 0x0ad90184};
    const uint32_t resume_values[] = {0x24, 0x0ad90000, 0x40000000, 0xc0000000, 0x0ad90184};
    unsigned n = f->writes;
    if (!f->rehearse && f->clock == 0x24 && !f->writes) f->skip_clock = true;
    if (f->skip_clock) ++n;
    assert(!f->lit && !f->unsafe_route && n < 5);
    assert((f->rehearse ? rehearsal : resume)[n] == offset);
    assert((f->rehearse ? rehearsal_values : resume_values)[n] == value);
    if (offset == BDW_EDP_SOUTH_CHICKEN2)
        assert(f->clock == 4 && !(f->pwm.control & (1u << 31)));
    else
        assert(f->clock == 0x24);
    ++f->writes;
    uint32_t *word = offset == BDW_EDP_SOUTH_CHICKEN2 ? &f->clock :
                     offset == BDW_EDP_PWM_CONTROL ? &f->pwm.control : &f->pwm.data;
    *word = value ^ (f->writes == f->failed_readback ? 1u : 0);
    if (f->expired)
        f->time += 25000;
    return f->writes == f->uncertain ? GT_WRITE_UNCERTAIN : GT_WRITE_DONE;
}

static void test_pwm(void)
{
    const struct bdw_edp_pwm_image target = {0xc0000000u, 0x0ad90184u};
    struct bdw_edp_pwm_report report;
    struct pwm_fixture f = {.time = 1, .clock = 0x24};
    const struct bdw_edp_pwm_io io = {&f, pwm_held, pwm_read, pwm_write, pwm_now};
    assert(intel_bdw_edp_pwm_restore(&io, target, false, &report) && report.writes == 4);
    f = (struct pwm_fixture){.time = 1, .clock = 4};
    assert(intel_bdw_edp_pwm_restore(&io, target, false, &report) && report.writes == 5);
    assert(report.clock_before == 4 && report.clock_after == 0x24 && report.complete && !report.retained);
    assert(report.before.control == 0 && report.before.data == 0);
    f = (struct pwm_fixture){.pwm = target, .time = 1, .clock = 0x24, .rehearse = true};
    assert(intel_bdw_edp_pwm_restore(&io, target, true, &report) && report.writes == 5);
    assert(report.complete && !report.retained &&
           report.after.control == target.control && report.after.data == target.data);
    for (unsigned i = 1; i <= 5; ++i) {
        f = (struct pwm_fixture){.time = 1, .clock = 4, .uncertain = i};
        assert(!intel_bdw_edp_pwm_restore(&io, target, false, &report));
        assert(report.retained && report.writes == i && !report.complete);
        f = (struct pwm_fixture){.time = 1, .clock = 4, .failed_readback = i};
        assert(!intel_bdw_edp_pwm_restore(&io, target, false, &report));
        assert(report.retained && report.writes == i && !report.complete);
        f = (struct pwm_fixture){.pwm = target, .time = 1, .clock = 0x24, .rehearse = true, .uncertain = i};
        assert(!intel_bdw_edp_pwm_restore(&io, target, true, &report));
        assert(report.retained && report.writes == i && !report.complete);
        f = (struct pwm_fixture){.pwm = target, .time = 1, .clock = 0x24, .rehearse = true, .failed_readback = i};
        assert(!intel_bdw_edp_pwm_restore(&io, target, true, &report));
        assert(report.retained && report.writes == i && !report.complete);
    }
    const struct pwm_fixture refused[] = {
        {.time = 1, .clock = 4, .lit = true}, {.time = 1, .clock = 4, .unsafe_route = true},
        {.time = 1, .clock = 4, .pwm = {0xc0000000, 0}},
        {.time = 1, .clock = 4, .drift = true}, {.time = 1, .clock = 4, .control_changed = true},
        {.time = 1, .clock = 5}, {.time = 1, .clock = 0x25},
        {.time = 1, .frozen = true}, {.time = 1, .lost = true},
        {.time = 1, .pwm = {0x40000000, 0x0ad80001}},
    };
    for (unsigned i = 0; i < sizeof(refused) / sizeof(refused[0]); ++i) {
        f = refused[i];
        assert(!intel_bdw_edp_pwm_restore(&io, target, false, &report));
        assert(!report.retained && !report.writes);
    }
    f = (struct pwm_fixture){.time = 1, .clock = 4, .expired = true};
    assert(!intel_bdw_edp_pwm_restore(&io, target, false, &report));
    assert(report.retained && report.writes == 1 && report.elapsed_us >= 25000);
}

struct pps_fixture {
    struct bdw_edp_pps_image image;
    uint64_t time, cycle_ends;
    unsigned writes, uncertain, bad_readback, lose_after;
    bool rehearse, panel_on, missing_gate, stalled_delay, late_write;
};

static bool pps_held(void *context)
{
    const struct pps_fixture *f = context;
    return !f->lose_after || f->writes < f->lose_after;
}

static uint64_t pps_now(void *context)
{
    return ++((struct pps_fixture *)context)->time;
}

static void pps_delay(void *context, uint32_t us)
{
    struct pps_fixture *f = context;
    if (!f->stalled_delay)
        f->time += us;
}

static bool pps_read(void *context, uint32_t offset, uint32_t *value)
{
    const struct pps_fixture *f = context;
    switch (offset) {
    case 0xc7204: *value = f->panel_on ? 7 : 0; break;
    case 0xc7200: *value = f->time < f->cycle_ends ? 0x08000001u : 0; break;
    case 0xc2020: *value = f->missing_gate ? 0 : 0x1000; break;
    case BDW_EDP_PPS_ON_DELAYS: *value = f->image.on; break;
    case BDW_EDP_PPS_OFF_DELAYS: *value = f->image.off; break;
    case BDW_EDP_PPS_DIVISOR: *value = f->image.divisor; break;
    default: assert(false);
    }
    return true;
}

static enum intel_gt_write pps_write(void *context, uint32_t offset, uint32_t value)
{
    struct pps_fixture *f = context;
    const uint32_t regs[] = {BDW_EDP_PPS_ON_DELAYS, BDW_EDP_PPS_OFF_DELAYS,
                             BDW_EDP_PPS_ON_DELAYS, BDW_EDP_PPS_OFF_DELAYS, BDW_EDP_PPS_DIVISOR};
    const uint32_t values[] = {0, 0, 0x007d0834, 0x02e409c4, 0x0004af06};
    unsigned step = f->writes + (f->rehearse ? 0 : 2);
    assert(!f->panel_on && f->time >= f->cycle_ends && step < 5 &&
           offset == regs[step] && value == values[step]);
    uint32_t *words[] = {&f->image.on, &f->image.off, &f->image.on, &f->image.off, &f->image.divisor};
    ++f->writes;
    *words[step] = value ^ (f->writes == f->bad_readback ? 1u : 0);
    if (f->late_write)
        f->time += 25000;
    return f->writes == f->uncertain ? GT_WRITE_UNCERTAIN : GT_WRITE_DONE;
}

static void test_pps(void)
{
    const struct bdw_edp_pps_image saved = {0x007d0834, 0x02e409c4, 0x0004af06};
    const struct pps_fixture reset = {.image.divisor = saved.divisor, .cycle_ends = 500000};
    const struct pps_fixture rehearsal = {.image = saved, .cycle_ends = 500000, .rehearse = true};
    struct pps_fixture f = reset;
    struct bdw_edp_pps_report r;
    const struct bdw_edp_dark_io io = {&f, pps_held, pps_read, pps_write, pps_now, pps_delay};
    assert(intel_bdw_edp_pps_restore(&io, saved, false, &r) && r.writes == 3);
    assert(r.initial_status == 0x08000001u && !r.idle_status && r.wait_us >= 499999 && r.samples == 3);
    f = rehearsal;
    assert(intel_bdw_edp_pps_restore(&io, saved, true, &r) && r.complete && !r.retained && r.writes == 5);
    assert(!r.reset.on && !r.reset.off && r.reset.divisor == saved.divisor);
    assert(r.after.on == saved.on && r.after.off == saved.off && r.after.divisor == saved.divisor);
    for (unsigned i = 1; i <= 5; ++i) {
        f = rehearsal;
        f.uncertain = i;
        assert(!intel_bdw_edp_pps_restore(&io, saved, true, &r) && r.retained && r.writes == i);
        f = rehearsal;
        f.bad_readback = i;
        assert(!intel_bdw_edp_pps_restore(&io, saved, true, &r) && r.retained && r.writes == i);
        f = rehearsal;
        f.lose_after = i;
        assert(!intel_bdw_edp_pps_restore(&io, saved, true, &r) && r.retained && r.writes == i);
    }
    const struct pps_fixture refused[] = {
        {.panel_on = true}, {.missing_gate = true}, {.cycle_ends = 600000},
        {.cycle_ends = 500000, .stalled_delay = true}, {.image.divisor = 0x00186906},
    };
    for (unsigned i = 0; i < sizeof(refused) / sizeof(refused[0]); ++i) {
        f = refused[i];
        assert(!intel_bdw_edp_pps_restore(&io, saved, false, &r) && !r.retained && !r.writes);
    }
    f = reset;
    f.late_write = true;
    assert(!intel_bdw_edp_pps_restore(&io, saved, false, &r));
    assert(r.retained && r.writes == 1 && r.program_us >= 25000);
}

static void test_live_span_counts(void)
{
    const unsigned first = 12352, pages = 1536, second = first + pages;
    const uint64_t pte = 0x8c001001, second_pte = pte + second * 4096ull;
    struct bdw_edp_span_counts counts = {0};
    for (unsigned slot = 0; slot < 1048576; ++slot) {
        uint64_t word = slot < 16383 ? pte + slot * 4096ull : pte;
        intel_bdw_edp_observe_span_pte(&counts, pte, first, pages, slot, word);
    }
    assert(counts.matches[0] == pages && counts.matches[1] == pages);
    assert(!counts.outside_aliases[0] && !counts.outside_aliases[1]);

    counts = (struct bdw_edp_span_counts){0};
    intel_bdw_edp_observe_span_pte(&counts, pte, first, pages, first, second_pte);
    intel_bdw_edp_observe_span_pte(&counts, pte, first, pages, second, second_pte | 2u);
    intel_bdw_edp_observe_span_pte(&counts, pte, first, pages, 0, second_pte & ~1ull);
    intel_bdw_edp_observe_span_pte(&counts, pte, first, pages, 16385, second_pte + (1ull << 32));
    intel_bdw_edp_observe_span_pte(&counts, pte, first, pages, second + pages, second_pte + pages * 4096ull);
    assert(!counts.matches[0] && !counts.matches[1]);
    assert(!counts.outside_aliases[0] && counts.outside_aliases[1] == 2);
}

static void test_live_readers(void)
{
    const uint32_t primary = 0xd8000400, ddi = 0x82200000, trans = 0xc0000000;
    const struct bdw_edp_readers original = {
        .pipe = {{primary, 0, 0, 0, 0}},
        .aux = {0x80002900, 0, 0, ddi, 0x00100001, 0x04000000, trans},
    };
    assert(!intel_bdw_edp_reader_blockers(&original,primary,ddi,trans));
    for (unsigned p = 0; p < 3; ++p)
        for (unsigned i = 0; i < 5; ++i) {
            struct bdw_edp_readers changed = original;
            changed.pipe[p][i] ^= 1u;
            assert(intel_bdw_edp_reader_blockers(&changed,primary,ddi,trans) == 1);
        }
    const unsigned bits[] = {31, 31, 0, 0, 31, 29, 0};
    const unsigned blocked[] = {2, 4, 4, 16, 8, 8, 16};
    for (unsigned i = 0; i < 7; ++i) {
        struct bdw_edp_readers changed = original;
        changed.aux[i] ^= 1u << bits[i];
        assert(intel_bdw_edp_reader_blockers(&changed,primary,ddi,trans) == blocked[i]);
    }
}

int main(void)
{
    struct fixture f = {0};
    struct bdw_edp_baseline_report a, b;
    assert(exercise(&f, &a));
    assert(a.restored && !a.retained && a.status == BDW_EDP_BASELINE_OK);
    assert(f.writes == 8 && f.ack == 4 && f.samples == 2 && f.iir == 2 && f.imr == 0xfffffffdu);
    assert(a.events == 4 && a.frame[2] == 0 && a.crc[2] == f.crc);
    f = (struct fixture){.crc = 0x33ce971d};
    assert(exercise(&f, &b) && intel_bdw_edp_baseline_same(&a, &b));
    assert(a.crc[2] != b.crc[2]);
    ++b.sample.phy[1][1];
    assert(!intel_bdw_edp_baseline_same(&a, &b));

    f = (struct fixture){.fault = COMPARE_MISMATCH};
    assert(exercise(&f, &a));
    assert(a.poll_iir == (BDW_EDP_CRC_DONE | 2u));
    assert(f.ack == 4 && f.imr == 0xfffffffdu);

    for (enum fault i = IRQ_LIVE; i <= PIPE_UNDERRUN; ++i) {
        f = (struct fixture){.fault = i};
        assert(!exercise(&f, &a));
        assert(a.status != BDW_EDP_BASELINE_OK);
        if (i <= WRONG_PHY)
            assert(!a.writes && !a.retained);
        if (i == LOST_HOLD || i == BAD_RESTORE || i == LOST_BACKING ||
            i == LOST_PHY || i == CLOCK_STOP)
            assert(a.retained);
        if (i == NO_CRC || i == BAD_CRC || i == OLD_FRAME ||
            i == UNCERTAIN_MASK || i == PIPE_UNDERRUN)
            assert(!a.retained && a.restored && !f.ctl && f.imr == 0xfffffffdu);
        if (i == CRC_ERROR) {
            assert(a.retained && !a.restored && !f.ctl && f.imr == 0xfffffffdu);
            assert(a.poll_iir & BDW_EDP_CRC_ERROR);
            assert(f.iir & BDW_EDP_CRC_ERROR);
        }
        assert(f.iir & 2u);
    }
    test_platform();
    test_pwm();
    test_pps();
    test_live_span_counts();
    test_live_readers();
    puts("Broadwell eDP baseline: CRC, PHY, display well, rollback and scanout census passed");
    return 0;
}
