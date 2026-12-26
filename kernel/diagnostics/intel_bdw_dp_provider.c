#include "intel_bdw_dp_provider.h"

/* Broadwell ULT uses the split PCH AUX engine for B/C. DDI buffer and
 * transport status still live on the CPU side. See display-presentation.md. */
#define AUX_B 0xe4110u
#define AUX_C 0xe4210u
#define RAWCLK 0xc6204u
#define WELL 0x45404u
#define BUSY (1u << 31)
#define DONE (1u << 30)
#define INTERRUPT_DISABLE (1u << 29)
#define TIMEOUT (1u << 28)
#define TIMEOUT_600 (1u << 26)
#define RECEIVE_ERROR (1u << 25)
#define EVENTS (DONE | TIMEOUT | RECEIVE_ERROR)
#define PRECHARGE_6 (3u << 16)
#define AUX_LIMIT_US 10000u

struct channel {
    struct bdw_dp_grant grant;
    struct bdw_dp_probe *result;
    uint32_t ctl, ddi, hpd;
    uint64_t base, last, start;
    bool dirty;
    const struct bdw_dp_route *route;
    const struct bdw_dp_plan *plan;
    uint32_t transport, buffer, original, function;
    uint8_t drive;
    bool enabled, prepared;
};

static bool fault(struct channel *c, enum bdw_aux_fault reason)
{
    if (!c->result->fault) c->result->fault = reason;
    return false;
}

static bool held(void *ctx, enum bdw_dp_port port)
{
    struct channel *c = ctx;
    const struct bdw_dp_grant *g = &c->grant;
    return (port == g->port && display_access_pinned(&g->exclusion) &&
            g->held(g->ctx, port, g->epoch) &&
            (!c->route || c->route->reserved(g->ctx, c->route))) || fault(c, BDW_AUX_GRANT);
}

static uint64_t now(void *ctx)
{
    struct channel *c = ctx;
    uint64_t t = c->grant.now(c->grant.ctx);
    if (!t || t < c->last || t == UINT64_MAX) {
        fault(c, BDW_AUX_CLOCK);
        return 0;
    }
    c->last = t;
    return t;
}

static void delay(void *ctx, unsigned us)
{
    struct channel *c = ctx;
    c->grant.delay(c->grant.ctx, us);
}

static bool access_ok(struct channel *c)
{
    if (c->result->fault || !held(c, c->grant.port) || !now(c)) return false;
    return !c->start || c->last - c->start < AUX_LIMIT_US || fault(c, BDW_AUX_TIMEOUT);
}

/* The grant pins the pages across the access. Both AUX engines share
 * one page, so the page check alone cannot isolate the selected port. */
static volatile uint32_t *mapped_word(struct channel *c, uint32_t reg, bool store)
{
    volatile uint32_t *page = c->grant.resolve_uc(c->grant.ctx,
        c->base + (reg & ~4095u), store);
    if (!page || ((uintptr_t)page & 4095) || !access_ok(c)) {
        fault(c, BDW_AUX_IO);
        return 0;
    }
    return page + (reg & 4095u) / 4;
}

static bool link_register(const struct channel *, uint32_t, bool);

static bool read_reg(struct channel *c, uint32_t reg, uint32_t *v)
{
    if ((reg & 3) || (reg != INTEL_HPD_SDEISR && reg != WELL && reg != RAWCLK &&
        reg != c->ddi && reg != c->ddi + 0x40 && (reg < c->ctl || reg > c->ctl + 20) &&
        !link_register(c, reg, false)))
        return fault(c, BDW_AUX_PROTOCOL);
    if (!access_ok(c)) return false;
    if (c->grant.resolve_uc) {
        volatile uint32_t *word = mapped_word(c, reg, false);
        if (!word) return false;
        *v = *word;
    } else if (!c->grant.read(c->grant.ctx, reg, v)) {
        return fault(c, BDW_AUX_IO);
    }
    return access_ok(c);
}

static bool connected(void *ctx, uint64_t epoch)
{
    struct channel *c = ctx;
    uint32_t v;
    return (epoch == c->grant.epoch && read_reg(c, INTEL_HPD_SDEISR, &v) &&
            v != UINT32_MAX && (v & c->hpd)) || fault(c, BDW_AUX_HPD);
}

static bool ready(struct channel *c)
{
    uint32_t v;
    if (!connected(c, c->grant.epoch)) return false;
    if (!read_reg(c, WELL, &v) || v == UINT32_MAX || !(v & (1u << 30)))
        return fault(c, BDW_AUX_POWER);
    if (!read_reg(c, RAWCLK, &v) || v == UINT32_MAX || (v & 0x3ff) != c->grant.rawclk_mhz)
        return fault(c, BDW_AUX_CLOCK);
    if (c->transport)
        return (read_reg(c, c->ddi, &v) && v == c->buffer &&
                read_reg(c, c->ddi + 0x40, &v) && v == c->transport) ||
               fault(c, BDW_AUX_ROUTE);
    if (!read_reg(c, c->ddi, &v) || (v & ((1u << 31) | 0x80)) != 0x80 ||
        !read_reg(c, c->ddi + 0x40, &v) || (v & (1u << 31)))
        return fault(c, BDW_AUX_ROUTE);
    return true;
}

static bool idle(struct channel *c)
{
    uint32_t status;
    if (!ready(c) || !read_reg(c, c->ctl, &status)) return false;
    /* Do not acknowledge events left by an earlier owner. */
    if (!(status & (BUSY | EVENTS))) return true;
    c->result->status = status;
    return fault(c, BDW_AUX_BUSY);
}

static bool store(struct channel *c, uint32_t reg, uint32_t value, bool source)
{
    if (source ? !link_register(c, reg, true) :
        (reg != c->ctl && reg != c->ctl + 4 && reg != c->ctl + 8 &&
         (reg != c->ctl + 12 || !c->prepared)))
        return fault(c, BDW_AUX_PROTOCOL);
    if (!connected(c, c->grant.epoch)) return false;
    enum intel_gt_write w;
    if (c->grant.resolve_uc) {
        volatile uint32_t *word = mapped_word(c, reg, true);
        if (!word) return false;
        *word = value;
        w = GT_WRITE_DONE;
    } else {
        w = c->grant.write(c->grant.ctx, reg, value);
    }
    if (w != GT_WRITE_NONE) {
        if (source) c->result->source_writes++;
        else c->dirty = true;
        c->result->writes++;
    }
    if (w != GT_WRITE_DONE) return fault(c, BDW_AUX_IO);
    return access_ok(c);
}

static bool write_reg(struct channel *c, uint32_t reg, uint32_t value)
{
    return store(c, reg, value, false);
}

#include "intel_bdw_dp_link.inc"

/* Only DPCD 0..15, EDID offset 0/128, a 16-byte MOT read or a STOP. */
static bool allowed(const uint8_t *tx, unsigned size)
{
    if (size < 3 || tx[1]) return false;
    if (tx[0] == 0x90) return size == 4 && !tx[2] && tx[3] == 15;
    if (tx[2] != 0x50) return false;
    if (tx[0] == 0x40) return size == 5 && !tx[3] && !(tx[4] & 0x7f);
    if (tx[0] == 0x50) return size == 4 && tx[3] == 15;
    return tx[0] == 0x10 && size == 3;
}

static bool aux(void *ctx, const uint8_t *tx, unsigned size, uint8_t *rx, unsigned *received)
{
    struct channel *c = ctx;
    *received = 0;
    if (!allowed(tx, size) && !link_request(c, tx, size)) return fault(c, BDW_AUX_PROTOCOL);
    c->start = now(c);
    if (!c->start || !idle(c)) return false;
    for (unsigned i = 0; i < size; i += 4) {
        uint32_t word = 0;
        for (unsigned j = 0; j < 4 && i + j < size; j++)
            word |= (uint32_t)tx[i + j] << (24 - j * 8);
        if (!write_reg(c, c->ctl + 4 + i, word)) return false;
    }
    uint32_t control = INTERRUPT_DISABLE | TIMEOUT_600 | PRECHARGE_6 |
                       (size << 20) | ((c->grant.rawclk_mhz + 1) / 2);
    if (!idle(c) || !write_reg(c, c->ctl, control | BUSY | EVENTS)) return false;

    uint32_t status;
    for (unsigned polls = 0; ; polls++) {
        if (!connected(c, c->grant.epoch) || !read_reg(c, c->ctl, &status)) return false;
        c->result->status = status;
        if (!(status & BUSY)) break;
        if (polls == 999) return fault(c, BDW_AUX_TIMEOUT);
        delay(c, 10);
    }
    unsigned count = (status >> 20) & 31;
    uint8_t data[20];
    bool valid = (status & EVENTS) == DONE && count && count <= sizeof(data);
    if (valid) {
        for (unsigned i = 0; i < count; i += 4) {
            uint32_t word;
            if (!read_reg(c, c->ctl + 4 + i, &word)) return false;
            for (unsigned j = 0; j < 4 && i + j < count; j++)
                data[i + j] = word >> (24 - j * 8);
        }
    }
    uint32_t cleared;
    if (!ready(c) || !write_reg(c, c->ctl, control | EVENTS) ||
        !read_reg(c, c->ctl, &cleared) || (cleared & (BUSY | EVENTS)))
        return fault(c, BDW_AUX_CLEAR);
    if (!valid) return fault(c, status & TIMEOUT ? BDW_AUX_TIMEOUT : BDW_AUX_REPLY);
    if (!connected(c, c->grant.epoch)) return false;
    for (unsigned i = 0; i < count; i++) rx[i] = data[i];
    *received = count;
    c->dirty = false;
    c->start = 0;
    return true;
}

static bool profile(struct channel *c, const struct intel_capture_result *capture)
{
    struct intel_capture_identity id;
    return (held(c, c->grant.port) && c->grant.identity(c->grant.ctx, &id) &&
            intel_hpd_capture_matches(capture, &id)) || fault(c, BDW_AUX_PROFILE);
}

static bool probe(struct bdw_dp_probe *out, const struct intel_capture_result *capture,
                  const struct bdw_dp_grant *g, const struct bdw_dp_route *route)
{
    if (!out) return false;
    *out = (struct bdw_dp_probe){.fault = BDW_AUX_INPUT};
    if ((route && !route->reserved) || !capture || !g || (g->port != BDW_DP_B && g->port != BDW_DP_C) ||
        !g->epoch || !g->rawclk_mhz || g->rawclk_mhz >= 0x3ff ||
        (g->max_lanes != 1 && g->max_lanes != 2 && g->max_lanes != 4) ||
        !g->held || !g->identity || !g->now || !g->delay ||
        (g->resolve_uc ? (g->read || g->write) : (!g->read || !g->write)))
        return false;
    out->fault = BDW_AUX_GRANT;
    if (display_access_pinned(&g->exclusion) || !display_access_pin(&g->exclusion)) return false;
    struct channel c = {
        .route = route, .grant = *g, .result = out, .base = capture->mmio_base,
        .ctl = g->port == BDW_DP_B ? AUX_B : AUX_C,
        .ddi = 0x64000u + 0x100u * g->port, .hpd = 1u << (20 + g->port)
    };
    const struct bdw_dp_io io = {
        .ctx = &c, .port = g->port, .epoch = g->epoch, .max_lanes = g->max_lanes,
        .held = held, .connected = connected, .now = now, .delay = delay, .aux = aux,
        .source = route ? link_source : 0, .live = route ? link_live : 0
    };
    struct bdw_dp_session session = {0};
    out->fault = BDW_AUX_OK;
    bool ok = profile(&c, capture) && idle(&c) && bdw_dp_discover(&session, &io);
    if (ok && route) {
        c.plan = &session.plan;
        ok = bdw_dp_activate(&session);
        if (ok) {
            /* Sample again after the final AUX exchange. Even a rejected
             * last frame must run the normal retirement path. */
            struct bdw_dp_live last = {0};
            out->activated = link_live(&c, &last) && last.enabled && !last.underrun;
            if (!out->activated) session.error = DP_SCANOUT;
            ok = bdw_dp_disable(&session) && out->activated;
        }
        out->recovery = session.recovery;
        out->equalization = session.equalization;
        out->restored = session.source_touched && session.state == DP_RETIRED;
    }
    out->transactions = session.transactions;
    out->error = session.error;
    if (out->writes && (c.dirty || session.state == DP_RETAINED ||
                        !profile(&c, capture) || !idle(&c))) {
        out->retained = true;
        return false;
    }
    if (!display_access_unpin(&c.grant.exclusion)) {
        out->retained = true;
        return fault(&c, BDW_AUX_GRANT);
    }
    if (!ok || out->fault) return false;
    out->sink = session.sink;
    out->plan = session.plan;
    return true;
}

bool bdw_dp_probe_external(struct bdw_dp_probe *out, const struct intel_capture_result *capture,
                           const struct bdw_dp_grant *g)
{
    return probe(out, capture, g, 0);
}

bool bdw_dp_trial_external(struct bdw_dp_probe *out, const struct intel_capture_result *capture,
                           const struct bdw_dp_grant *g, const struct bdw_dp_route *route)
{
    if (!route) {
        if (out) *out = (struct bdw_dp_probe){.fault = BDW_AUX_INPUT};
        return false;
    }
    return probe(out, capture, g, route);
}
