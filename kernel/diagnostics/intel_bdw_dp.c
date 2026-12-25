#include "intel_bdw_dp.h"

#define DP_TIMEOUT_US 500000u
#define AUX_ATTEMPTS 7u
#define DPCD_READ 9u
#define DPCD_WRITE 8u
#define DDC_READ 1u
#define DDC_WRITE 0u
#define DDC_MOT 4u
#define DDC_ADDR 0x50u
#define LINK_BW 0x100u
#define PATTERN 0x102u
#define LANE0 0x103u
#define DOWNSPREAD 0x107u
#define LINK_STATUS 0x202u

static bool equal(const uint8_t *a, const uint8_t *b, unsigned size)
{
    for (unsigned i = 0; i < size; i++)
        if (a[i] != b[i]) return false;
    return true;
}

/* A digital EDID 1.3/1.4 with a preferred progressive, separate-sync
 * detailed timing. Never infer an activation mode from a name or a VIC. */
bool bdw_dp_decode(const uint8_t *e, unsigned size, struct bdw_dp_mode *mode)
{
    static const uint8_t header[] = {0,255,255,255,255,255,255,0};
    if (!mode || !e || (size != 128 && size != 256) || !equal(e, header, 8) ||
        e[126] != size / 128 - 1 || e[18] != 1 || (e[19] != 3 && e[19] != 4) ||
        !(e[20] & 0x80) || !(e[24] & 2)) return false;
    for (unsigned block = 0; block < size; block += 128) {
        uint8_t sum = 0;
        if (block && !e[block]) return false;
        for (unsigned i = 0; i < 128; i++) sum += e[block + i];
        if (sum) return false;
    }
    const uint8_t *d = e + 54;
    unsigned clock = (d[0] | (d[1] << 8)) * 10u;
    unsigned w = d[2] | ((d[4] & 0xf0) << 4), hb = d[3] | ((d[4] & 15) << 8);
    unsigned h = d[5] | ((d[7] & 0xf0) << 4), vb = d[6] | ((d[7] & 15) << 8);
    unsigned hf = d[8] | ((d[11] & 0xc0) << 2), hs = d[9] | ((d[11] & 0x30) << 4);
    unsigned vf = (d[10] >> 4) | ((d[11] & 12) << 2), vs = (d[10] & 15) | ((d[11] & 3) << 4);
    if (!clock || w < 64 || h < 64 || !hf || !hs || hf + hs >= hb ||
        !vf || !vs || vf + vs >= vb || d[15] || d[16] || (d[17] & 0xf9) != 0x18)
        return false;
    *mode = (struct bdw_dp_mode){
        clock, w, w + hf, w + hf + hs, w + hb, h, h + vf, h + vf + vs, h + vb,
        (d[17] & 2) != 0, (d[17] & 4) != 0
    };
    return true;
}

static bool fail(struct bdw_dp_session *s, enum bdw_dp_error reason)
{
    if (s->error == DP_OK) s->error = reason;
    return false;
}

static bool guard(struct bdw_dp_session *s)
{
    const struct bdw_dp_io *io = &s->io;
    if (!io->held(io->ctx, io->port)) return fail(s, DP_OWNERSHIP);
    if (!io->connected(io->ctx, io->epoch)) return fail(s, DP_DISCONNECTED);
    uint64_t now = io->now(io->ctx);
    if (!now || now < s->last || now - s->start >= DP_TIMEOUT_US)
        return fail(s, DP_CLOCK);
    s->last = now;
    return true;
}

static bool wait_us(struct bdw_dp_session *s, unsigned us)
{
    if (!guard(s)) return false;
    uint64_t before = s->last;
    s->io.delay(s->io.ctx, us);
    return guard(s) && (s->last - before >= us || fail(s, DP_CLOCK));
}

/* Native AUX and I2C-over-AUX use a common 20-bit address and 16-byte
 * payload limit. Size zero is the address-only I2C STOP. Never replay an
 * ambiguous write or treat a short reply as a complete transaction. */
static bool request(struct bdw_dp_session *s, unsigned cmd, unsigned addr,
                    const uint8_t *write, uint8_t *read, unsigned size)
{
    uint8_t tx[20] = {(cmd << 4) | (addr >> 16), addr >> 8, addr}, rx[20];
    unsigned len = 3;
    if (size) tx[len++] = size - 1;
    if (write)
        for (unsigned i = 0; i < size; i++) tx[len++] = write[i];
    for (unsigned i = 0; i < AUX_ATTEMPTS; i++) {
        unsigned received = 0;
        if (!guard(s)) return false;
        s->transactions++;
        if (!s->io.aux(s->io.ctx, tx, len, rx, &received)) {
            s->uncertain = true;
            return fail(s, DP_AUX);
        }
        if (!guard(s)) return false;
        if (!received || received > sizeof(rx)) break;
        if (rx[0] == 0 && received == 1 + (read ? size : 0)) {
            if (read)
                for (unsigned j = 0; j < size; j++) read[j] = rx[j + 1];
            return true;
        }
        if (received != 1 || (rx[0] != 0x20 && !(rx[0] == 0x80 && cmd == (DDC_READ | DDC_MOT))))
            break;
        if (i + 1 < AUX_ATTEMPTS && !wait_us(s, 500)) return false;
    }
    return fail(s, DP_AUX);
}

static bool block(struct bdw_dp_session *s, uint8_t offset, uint8_t *data)
{
    bool ok = request(s, DDC_WRITE | DDC_MOT, DDC_ADDR, &offset, 0, 1);
    for (unsigned n = 0; ok && n < 128; n += 16)
        ok = request(s, DDC_READ | DDC_MOT, DDC_ADDR, 0, data + n, 16);
    /* Also close a rejected read. Never send STOP to a replacement sink. */
    if (s->uncertain || !request(s, DDC_READ, DDC_ADDR, 0, 0, 0)) {
        s->uncertain = true;
        return false;
    }
    return ok;
}

static bool snapshot(struct bdw_dp_session *s, struct bdw_dp_sink *sink)
{
    if (!request(s, DPCD_READ, 0, 0, sink->caps, sizeof(sink->caps)) ||
        !block(s, 0, sink->edid)) return false;
    if (sink->edid[126] > 1) return fail(s, DP_EDID);
    sink->size = 128;
    if (sink->edid[126]) {
        if (!block(s, 128, sink->edid + 128)) return false;
        sink->size += 128;
    }
    return true;
}

static bool unchanged(struct bdw_dp_session *s)
{
    struct bdw_dp_sink other;
    if (!snapshot(s, &other)) return false;
    return (other.size == s->sink.size && equal(other.edid, s->sink.edid, other.size) &&
            equal(other.caps, s->sink.caps, sizeof(other.caps))) || fail(s, DP_CHANGED);
}

static bool plan_link(struct bdw_dp_session *s)
{
    const uint8_t *c = s->sink.caps;
    unsigned max = c[2] & 31u;
    const struct bdw_dp_mode *m = &s->plan.mode;
    uint64_t total = (uint64_t)m->htotal * m->vtotal;
    uint64_t hz = (uint64_t)m->clock_khz * 1000;
    if (m->width < 640 || m->height < 480 || m->width > 2560 || m->height > 1600 ||
        hz < 23 * total || hz > 121 * total) return fail(s, DP_CAPS);
    if (c[0] < 0x11 || c[0] > 0x14 || (c[1] != 6 && c[1] != 10 && c[1] != 20 && c[1] != 30) ||
        (max != 1 && max != 2 && max != 4) || (c[5] & 1) || !(c[6] & 1) || c[14] > 4)
        return fail(s, DP_CAPS);
    if (max > s->io.max_lanes) max = s->io.max_lanes;

    /* RGB888, 8b/10b. Try the lowest symbol clock first. Leave 3% of
     * payload bandwidth unused and keep the source within RBR/HBR. */
    struct bdw_dp_plan *p = &s->plan;
    uint64_t pixels = p->mode.clock_khz;
    for (unsigned rate = 6; rate <= 10 && rate <= c[1]; rate += 4) {
        unsigned symbols = 27000 * rate;
        for (unsigned lanes = 1; lanes <= max; lanes *= 2) {
            if (pixels * 24 * 100 > (uint64_t)symbols * lanes * 8 * 97) continue;
            p->lanes = lanes;
            p->rate = rate;
            p->enhanced = c[2] & 0x80;
            p->link_n = 0x80000;
            p->link_m = pixels * p->link_n / symbols;
            p->data_n = 0x800000;
            p->data_m = pixels * 24 * p->data_n / (symbols * lanes * 8);
            return true;
        }
    }
    return fail(s, DP_BANDWIDTH);
}

bool bdw_dp_discover(struct bdw_dp_session *s, const struct bdw_dp_io *io)
{
    if (!s || s->state != DP_NEW || !io) return false;
    if ((io->port != BDW_DP_B && io->port != BDW_DP_C) || !io->epoch ||
        (io->max_lanes != 1 && io->max_lanes != 2 && io->max_lanes != 4) ||
        !io->held || !io->connected || !io->now || !io->delay || !io->aux)
        return fail(s, DP_INVALID);
    *s = (struct bdw_dp_session){.io = *io};
    s->start = s->last = io->now(io->ctx);
    if (!s->start) return fail(s, DP_CLOCK);
    if (!snapshot(s, &s->sink)) {
        if (s->uncertain) s->state = DP_RETAINED;
        return false;
    }
    if (!bdw_dp_decode(s->sink.edid, s->sink.size, &s->plan.mode)) return fail(s, DP_EDID);
    if (!plan_link(s)) return false;
    s->state = DP_DISCOVERED;
    return true;
}

static bool source(struct bdw_dp_session *s, enum bdw_dp_step stage)
{
    if (!guard(s)) return false;
    enum intel_gt_write result = s->io.source(s->io.ctx, stage, &s->plan, s->drive);
    if (result != GT_WRITE_NONE) s->source_touched = true;
    if (result != GT_WRITE_DONE) {
        if (result != GT_WRITE_NONE) s->uncertain = true;
        return fail(s, DP_SOURCE);
    }
    return guard(s);
}

static unsigned nibble(const uint8_t *bytes, unsigned lane)
{
    return (bytes[lane / 2] >> (4 * (lane % 2))) & 15u;
}

static bool lanes_ready(const struct bdw_dp_session *s, bool equalize)
{
    unsigned mask = equalize ? 7 : 1;
    for (unsigned i = 0; i < s->plan.lanes; i++)
        if ((nibble(s->status, i) & mask) != mask) return false;
    return !equalize || (s->status[2] & 1);
}

static uint8_t adjustment(const struct bdw_dp_session *s)
{
    /* All lanes share one Broadwell drive setting. Bound the most
     * demanding requests to the available swing/pre-emphasis pairs. */
    unsigned swing = 0, pre = 0;
    for (unsigned i = 0; i < s->plan.lanes; i++) {
        unsigned req = nibble(s->status + 4, i);
        if ((req & 3) > swing) swing = req & 3;
        if ((req >> 2) > pre) pre = req >> 2;
    }
    if (swing > 2) swing = 2;
    if (pre > 3 - swing) pre = 3 - swing;
    return swing | (swing == 2 ? 4 : 0) | (pre << 3) | (pre == 3 ? 32 : 0);
}

static bool sample(struct bdw_dp_session *s, bool eq)
{
    unsigned interval = s->sink.caps[14];
    unsigned us = interval ? interval * 4000 : (eq ? 400 : 100);
    if (!eq && s->sink.caps[0] >= 0x14) us = 100;
    return wait_us(s, us) && request(s, DPCD_READ, LINK_STATUS, 0, s->status, 6);
}

static bool train(struct bdw_dp_session *s, bool eq)
{
    unsigned same_swing = 1;
    for (unsigned attempt = 0; attempt < (eq ? 5u : 10u); attempt++) {
        uint8_t bytes[5] = {eq ? 0x22 : 0x21};
        for (unsigned lane = 0; lane < s->plan.lanes; lane++) bytes[1 + lane] = s->drive;
        if (!source(s, eq ? DP_TPS2 : DP_TPS1)) return false;
        s->training = true;
        if (!request(s, DPCD_WRITE, attempt ? LANE0 : PATTERN, bytes + !!attempt, 0,
                     s->plan.lanes + !attempt)) return false;
        if (eq) s->equalization++;
        else s->recovery++;
        if (!sample(s, eq)) return false;
        if (lanes_ready(s, eq)) return true;
        if ((eq && !lanes_ready(s, false)) ||
            (!eq && (same_swing >= 5 || (s->drive & 4)))) break;
        uint8_t next = adjustment(s);
        same_swing = ((next ^ s->drive) & 3) ? 1 : same_swing + 1;
        s->drive = next;
    }
    return fail(s, DP_TRAINING);
}

static bool stop_pattern(struct bdw_dp_session *s)
{
    const uint8_t off = 0;
    if (!request(s, DPCD_WRITE, PATTERN, &off, 0, 1)) return false;
    s->training = false;
    return true;
}

static bool mode_matches(const struct bdw_dp_mode *a, const struct bdw_dp_mode *b)
{
    return a->clock_khz == b->clock_khz && a->width == b->width && a->height == b->height &&
           a->htotal == b->htotal && a->vtotal == b->vtotal &&
           a->hsync_start == b->hsync_start && a->hsync_end == b->hsync_end &&
           a->vsync_start == b->vsync_start && a->vsync_end == b->vsync_end &&
           a->hpositive == b->hpositive && a->vpositive == b->vpositive;
}

static bool advancing(struct bdw_dp_session *s)
{
    /* Allow one full 23 Hz frame plus margin. Check after every delay
     * and sample so a late disconnect cannot qualify a stale counter. */
    uint32_t first = 0;
    for (unsigned i = 0; i <= 50; i++) {
        struct bdw_dp_live live = {0};
        if (i && !wait_us(s, 1000)) return false;
        if (!guard(s) || !s->io.live(s->io.ctx, &live) || !guard(s) ||
            !live.panel_ok || live.underrun || !live.enabled || live.port != s->io.port ||
            !mode_matches(&s->plan.mode, &live.mode)) return fail(s, DP_SCANOUT);
        if (!i) first = live.frame;
        else if (live.frame != first)
            return live.frame - first <= 2 || fail(s, DP_SCANOUT);
    }
    return fail(s, DP_SCANOUT);
}

/* Loss of HPD still permits source retirement under an intact grant.
 * Unknown completion or ownership loss requires the enclosing owner to
 * retain the entire lifetime. Never send cleanup to a new sink epoch. */
static bool retire(struct bdw_dp_session *s)
{
    struct bdw_dp_io *io = &s->io;
    s->state = DP_RETAINED;
    if (s->uncertain) return false;
    if (s->training && io->connected(io->ctx, io->epoch) && !stop_pattern(s))
        return false;
    if (s->source_touched) {
        if (!io->held(io->ctx, io->port)) return fail(s, DP_OWNERSHIP);
        struct bdw_dp_live live = {0};
        if (io->source(io->ctx, DP_RESTORE, &s->plan, 0) != GT_WRITE_DONE ||
            !io->held(io->ctx, io->port) || !io->live(io->ctx, &live) ||
            !live.panel_ok || live.enabled || live.port != io->port ||
            !io->held(io->ctx, io->port)) return fail(s, DP_SOURCE);
    }
    s->state = DP_RETIRED;
    return true;
}

static bool activate(struct bdw_dp_session *s)
{
    struct bdw_dp_io *io = &s->io;
    if (!io->source || !io->live) return fail(s, DP_INVALID);
    uint64_t start = io->now(io->ctx);
    if (!start || start < s->last) return fail(s, DP_CLOCK);
    s->start = start;
    if (!unchanged(s)) return false;
    const uint8_t link[] = {s->plan.rate, s->plan.lanes | s->plan.enhanced};
    const uint8_t coding[] = {0, 1}; /* No SSC, ANSI 8b/10b. */
    const uint8_t d0 = 1;
    struct bdw_dp_live before = {0};
    if (!guard(s) || !io->live(io->ctx, &before) || !guard(s) ||
        !before.panel_ok || before.enabled || before.underrun || before.port != io->port)
        return fail(s, DP_SCANOUT);
    if (!source(s, DP_PREPARE) ||
        !request(s, DPCD_WRITE, 0x600, &d0, 0, 1) || !wait_us(s, 2000) ||
        !request(s, DPCD_WRITE, DOWNSPREAD, coding, 0, 2) ||
        !request(s, DPCD_WRITE, LINK_BW, link, 0, 2) ||
        !train(s, false) || !train(s, true) || !source(s, DP_IDLE) ||
        !stop_pattern(s) || !source(s, DP_NORMAL)) return false;

    uint8_t live[3];
    if (!request(s, DPCD_READ, LINK_BW, 0, live, 3) || !sample(s, true)) return false;
    if (!equal(live, link, 2) || live[2] || !lanes_ready(s, true)) return fail(s, DP_TRAINING);
    if (!source(s, DP_ENABLE)) return false;
    if (!advancing(s)) return false;
    if (!sample(s, true) || !lanes_ready(s, true)) return fail(s, DP_TRAINING);
    return guard(s);
}

bool bdw_dp_activate(struct bdw_dp_session *s)
{
    if (!s || s->state != DP_DISCOVERED) return false;
    if (!activate(s)) {
        retire(s);
        return false;
    }
    s->state = DP_ACTIVE;
    return true;
}

bool bdw_dp_disable(struct bdw_dp_session *s)
{
    return s && s->state == DP_ACTIVE && retire(s);
}
