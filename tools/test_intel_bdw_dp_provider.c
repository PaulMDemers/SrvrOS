#include "../kernel/diagnostics/intel_bdw_dp_provider.h"
#include <srvros/vmm.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum injection {
    NORMAL, MAPPED, MISALIGNED, REVOKED, DEFER_READ, NACK_READ, BAD_STOP, BAD_GRANT, BAD_CAPTURE, BAD_BAR,
    PANEL_PORT, WRONG_HPD, OFF, CLOCK_MISMATCH, ACTIVE, TRAINING, STALE, BUSY,
    REFUSED, UNCERTAIN, IO_ERROR, LOST, UNPLUG, CHANGED, WELL_LOSS, BAD_FINAL_ID,
    STUCK, FROZEN, BACKWARD, HW_TIMEOUT, RX_ERROR, TOO_LONG, EMPTY, STICKY,
    LINK, LINK_PAGES, NO_RESERVATION, BAD_TIMING, BAD_PHY, PANEL_LOST, NO_RECOVERY, NO_ALIGN,
    IDLE_TIMEOUT, PIPE_TIMEOUT, BAD_FRAME, UNDERRUN, LATE_UNDERRUN, LINK_DROP, OWNER_LOSS, LOST_STORE
};
struct registers {
    struct intel_capture_result capture;
    struct bdw_dp_grant grant;
    enum injection inject;
    const uint8_t *edid;
    uint32_t ctl, ddi, hpd, status, data[5], ack;
    uint64_t time, epoch;
    unsigned offset, commands, acks, reads, writes, data_words, waits, fail_at;
    bool busy, mot, blocked;
    uint32_t buffer, transport, function, pipe, plane, frame;
    unsigned stores, pattern, samples;
    bool armed;
    uint32_t pending;
};

/* Substitute only the kernel page-table inspection in the resolver test. */
static bool mapping_ok;
bool vmm_kernel_mmio_pat3_matches(uint64_t root, uint64_t va, uint64_t pa,
                                  unsigned bits, bool writable)
{
    assert(root == 0x3000 && bits == 39 && va == 0xffff900000000000ull + pa - 0xc0000000);
    assert(writable == (pa == 0xc00e4000 || pa == 0xc0061000 || pa == 0xc0071000));
    return mapping_ok;
}

static void window_test(void)
{
    struct bdw_dp_window w = {0x3000, 0xffff900000000000ull, 39, false};
    mapping_ok = true;
    assert(bdw_dp_resolve_uc(&w, 0xc00e4000, true));
    assert(bdw_dp_resolve_uc(&w, 0xc0064000, false));
    assert(!bdw_dp_resolve_uc(&w, 0xc0064000, true));
    assert(!bdw_dp_resolve_uc(&w, 0xc0061000, false));
    w.link = true;
    assert(bdw_dp_resolve_uc(&w, 0xc0061000, true));
    assert(bdw_dp_resolve_uc(&w, 0xc0071000, true));
    assert(!bdw_dp_resolve_uc(&w, 0xc0070000, true));
    assert(!bdw_dp_resolve_uc(&w, 0xc006f000, true));
    assert(!bdw_dp_resolve_uc(&w, 0xc0062000, true));
    assert(!bdw_dp_resolve_uc(&w, 0xc00e4110, false));
    mapping_ok = false;
    assert(!bdw_dp_resolve_uc(&w, 0xc0071000, true));
}

static bool reserved(void *ctx, const struct bdw_dp_route *route)
{
    struct registers *r = ctx;
    return r->inject != NO_RESERVATION && route->surface == 0x1000000;
}

static const struct bdw_dp_route route = {
    .surface = 0x1000000, .stride = 7680, .watermark = 0x140000,
    .panel_surface = 0x200000, .reserved = reserved,
    .phy = {[0] = {0x2001, 1}, [5] = {0x3002, 2}}
};

static uint32_t link_read(struct registers *r, uint32_t reg)
{
    unsigned port = r->grant.port;
    uint32_t phy = port == BDW_DP_B ? 0x64e60 : 0x64ec0;
    if (reg == phy) return r->inject == BAD_PHY ? 0 : 0x2001;
    if (reg == phy + 4) return 1;
    if (reg == phy + 40) return 0x3002;
    if (reg == phy + 44) return 2;
    if (reg == r->ddi + 0x44) return r->inject == IDLE_TIMEOUT ? 0 : 1u << 25;
    if (reg == 0x46100 + port * 4) return 0x40000000;
    switch (reg) {
    case 0x46144: return port == BDW_DP_B ? 0x40000000 : 0x60000000;
    case 0x130040: return 0x40000000;
    case 0x6f400: return 0x82200000;
    case 0x7f008: return 0xc0000000;
    case 0x701ac: return r->inject == PANEL_LOST ? 0 : 0x200000;
    case 0x61000: case 0x61004: return (2199u << 16) | 1919;
    case 0x61008: return (2051u << 16) | 2007;
    case 0x6100c: case 0x61010: return (1124u << 16) | 1079;
    case 0x61014: return (1088u << 16) | 1083;
    case 0x6101c: return (1919u << 16) | 1079;
    case 0x61030: return 0x7e580000;
    case 0x61034: return 0x800000;
    case 0x61040: return r->inject == BAD_TIMING ? 1 : 0x75555;
    case 0x61044: return 0x80000;
    case 0x61410: return 0x21;
    case 0x45104: return 0x140000;
    case 0x71188: return 7680;
    case 0x7119c: return 0x1000000;
    case 0x711ac: return r->armed ? 0x1000000 : 0;
    case 0x61400: return r->function;
    case 0x71008: return r->pipe;
    case 0x71180: return r->plane;
    case 0x71040: return r->frame;
    case 0x44418:
        return ((r->inject == UNDERRUN && r->armed) ||
                (r->inject == LATE_UNDERRUN && r->samples == 5)) ? 0x80000000 : 0;
    case 0x44414: case 0x4441c: case 0x71030: case 0x711a4: return 0;
    default: assert(0); return 0;
    }
}

static enum intel_gt_write link_write(struct registers *r, uint32_t reg, uint32_t v)
{
    r->stores++;
    if (r->inject == LOST_STORE && r->stores == r->fail_at) return GT_WRITE_UNCERTAIN;
    if (reg == r->ddi) {
        assert(!v || v == 0x80000006 || v == 0x85000006);
        r->buffer = v ? v : 0x80;
        if (r->inject == OWNER_LOSS) r->blocked = true;
    } else if (reg == r->ddi + 0x40) {
        assert(!v || (v & ~0x300u) == 0x80040000);
        r->transport = v;
    } else if (reg == 0x61400) {
        assert(!v || (r->transport == 0x80040300 && r->samples >= 4 &&
               v == (r->grant.port == BDW_DP_B ? 0x92030006 : 0xa2030006)));
        r->function = v;
    } else if (reg == 0x71008) {
        assert(r->function && !r->armed);
        r->pipe = v && r->inject != PIPE_TIMEOUT ? 0xc0000000 : v;
    } else if (reg == 0x71180) {
        assert(r->pipe == 0xc0000000);
        r->plane = v;
    } else {
        assert(reg == 0x7119c && v == 0x1000000);
        r->armed = r->plane == 0x98000000;
    }
    return GT_WRITE_DONE;
}

static bool held(void *ctx, enum bdw_dp_port port, uint64_t epoch)
{
    struct registers *r = ctx;
    assert(port == r->grant.port && epoch == 7);
    return !r->blocked && r->epoch == epoch;
}

static bool identity(void *ctx, struct intel_capture_identity *id)
{
    struct registers *r = ctx;
    *id = r->capture.after;
    if (r->inject == BAD_BAR || (r->inject == BAD_FINAL_ID && r->commands))
        id->bar[0] ^= 0x1000000;
    return true;
}

static uint64_t now(void *ctx)
{
    return ((struct registers *)ctx)->time;
}

static void delay(void *ctx, unsigned us)
{
    struct registers *r = ctx;
    assert(r->inject >= LINK || us == 10 || us == 500);
    if (r->pipe && us == 1000 && !(r->inject == BAD_FRAME && r->armed)) r->frame++;
    assert(++r->waits <= 1000);
    if (r->inject == BACKWARD) r->time--;
    else if (r->inject != FROZEN) r->time += us;
}

static bool read_reg(void *ctx, uint32_t reg, uint32_t *v)
{
    struct registers *r = ctx;
    assert(held(r, r->grant.port, 7) && display_access_pinned(&r->grant.exclusion));
    r->reads++;
    if (r->inject == IO_ERROR && r->reads == r->fail_at) return false;
    if (reg == 0xc4000) *v = r->hpd;
    else if (reg == 0x45404)
        *v = r->inject == OFF || (r->inject == WELL_LOSS && r->writes) ? 0 : 0x40000000;
    else if (reg == 0xc6204) *v = r->inject == CLOCK_MISMATCH ? 24 : 125;
    else if (reg == r->ddi) *v = r->inject == ACTIVE ? 0x80000080 : r->buffer;
    else if (reg == r->ddi + 0x40) *v = r->inject == TRAINING ? 0x80000000 : r->transport;
    else if (r->inject >= LINK && reg < r->ctl) *v = link_read(r, reg);
    else if (r->inject >= LINK && reg == 0x130040) *v = link_read(r, reg);
    else if (reg == r->ctl) {
        *v = r->busy ? 0x80000000 : r->status;
        if (r->inject != STUCK && r->inject != FROZEN) r->busy = false;
    } else {
        assert(reg > r->ctl && reg <= r->ctl + 20 && !(reg & 3));
        assert(!r->busy && (r->status & 0x40000000));
        *v = r->data[(reg - r->ctl - 4) / 4];
    }
    return true;
}

/* Check the exact wire bytes independently of the model's AUX callback. */
static void send(struct registers *r, unsigned size)
{
    static const uint8_t caps[16] = {0x12, 20, 0x84, 0, 0, 0, 1};
    uint8_t reply[20] = {0};
    unsigned n = 1;
    assert(r->data_words == (size + 3) / 4);
    r->data_words = 0;
    switch (r->data[0]) {
    case 0x80060000: assert(size == 5 && r->data[1] == 0x01000000); break;
    case 0x80010701: assert(size == 6 && r->data[1] == 0x00010000); break;
    case 0x80010001: assert(size == 6 && r->data[1] == 0x06840000); break;
    case 0x80010204:
        assert(size == 9);
        r->pattern = r->data[1] >> 24;
        if (r->pattern == 0x21) {
            assert(r->data[1] == 0x21000000 && !r->data[2] && r->transport == 0x80040000);
        } else {
            assert(r->data[1] == 0x22090909 && r->data[2] == 0x09000000 &&
                   r->transport == 0x80040100);
        }
        break;
    case 0x80010303:
        assert(size == 8 && r->data[1] == 0x09090909 && r->buffer == 0x85000006);
        break;
    case 0x80010200: assert(size == 5 && !r->data[1]); r->pattern = 0; break;
    case 0x90010002: reply[1] = 6; reply[2] = 0x84; n = 4; break;
    case 0x90020205:
        n = 7;
        r->samples++;
        reply[5] = reply[6] = 0x55;
        if (r->samples > 1 && r->inject != NO_RECOVERY) {
            reply[1] = reply[2] = r->pattern == 0x21 ? 0x11 : 0x77;
            if (r->inject != NO_ALIGN && !(r->inject == LINK_DROP && r->armed)) reply[3] = 1;
        }
        break;
    case 0x9000000f:
        assert((!r->commands || (r->inject >= LINK && r->commands == 21)) && size == 4);
        memcpy(reply + 1, caps, 16);
        n += 16;
        break;
    case 0x40005000:
        assert(!r->mot && size == 5 && (r->data[1] == 0 || r->data[1] == 0x80000000));
        r->offset = r->data[1] >> 24;
        r->mot = true;
        break;
    case 0x5000500f:
        assert(r->mot && size == 4 && r->offset <= 240);
        if (r->inject == DEFER_READ && r->commands == 2) reply[0] = 0x80;
        else if (r->inject == NACK_READ) reply[0] = 0x40;
        else {
            memcpy(reply + 1, r->edid + r->offset, 16);
            r->offset += 16;
            n += 16;
        }
        break;
    case 0x10005000:
        assert(r->mot && size == 3);
        if (r->inject == BAD_STOP) reply[0] = 0x40;
        else r->mot = false;
        break;
    default:
        assert(0);
    }
    r->commands++;
    r->busy = true;
    memset(r->data, 0, sizeof(r->data));
    for (unsigned i = 0; i < n; i++)
        r->data[i / 4] |= (uint32_t)reply[i] << (24 - 8 * (i % 4));
    r->status = 0x40000000 | (n << 20);
    switch (r->inject) {
    case LOST: r->blocked = true; break;
    case UNPLUG: r->hpd = 0; break;
    case CHANGED: r->epoch++; break;
    case HW_TIMEOUT: r->status = 0x10000000; break;
    case RX_ERROR: r->status |= 0x02000000; break;
    case TOO_LONG: r->status = 0x41500000; break;
    case EMPTY: r->status = 0x40000000; break;
    default: break;
    }
}

static enum intel_gt_write write_reg(void *ctx, uint32_t reg, uint32_t value)
{
    struct registers *r = ctx;
    assert(!r->busy && held(r, r->grant.port, 7) && r->hpd);
    assert(display_access_pinned(&r->grant.exclusion));
    r->writes++;
    if (r->inject == REFUSED) return GT_WRITE_NONE;
    if (r->inject == UNCERTAIN && r->writes == r->fail_at) return GT_WRITE_UNCERTAIN;
    if (r->inject >= LINK && reg < r->ctl) return link_write(r, reg, value);
    if (reg == r->ctl) {
        if (value & 0x80000000) {
            unsigned size = (value >> 20) & 31;
            assert(!r->status && value == (0xf603003fu | (size << 20)));
            r->ack = value & 0x7fffffff;
            send(r, size);
        } else {
            assert(r->status && value == r->ack);
            if (r->inject != STICKY) r->status = 0;
            r->acks++;
        }
    } else {
        assert(!r->status && reg == r->ctl + 4 + 4 * r->data_words && r->data_words < (r->inject >= LINK ? 3u : 2u));
        r->data[r->data_words++] = value;
    }
    return GT_WRITE_DONE;
}

/* Simulated UC pages. On the next register access after a control
 * store, emulate the engine completing the request or accepting W1C. */
static _Alignas(4096) uint32_t pages[12][1024];

static uint32_t *link_page(uint32_t reg)
{
    static const uint32_t bases[] = {
        0x45000, 0x64000, 0xc4000, 0xc6000, 0xe4000, 0x44000,
        0x46000, 0x61000, 0x6f000, 0x70000, 0x71000, 0x7f000
    };
    static _Alignas(4096) uint32_t pll[1024];
    if ((reg & ~4095u) == 0x130000) return pll;
    for (unsigned i = 0; i < sizeof(bases) / sizeof(bases[0]); i++)
        if (bases[i] == (reg & ~4095u)) return pages[i];
    assert(0);
    return NULL;
}

static uint32_t *link_word(uint32_t reg)
{
    return link_page(reg) + (reg & 4095) / 4;
}

static void source_pages(struct registers *r, uint32_t page, bool store)
{
    /* Verify the destination of every volatile DWORD store, including
     * repeated writes of the same surface address to arm plane updates. */
    if (r->pending) {
        uint32_t value = *link_word(r->pending);
        assert(value != UINT32_MAX && link_write(r, r->pending, value) == GT_WRITE_DONE);
        r->pending = 0;
    }
    if (store && page != 0xe4000) {
        uint32_t buf = r->ddi, tp = buf + 0x40;
        const uint32_t order[] = {tp,buf,tp,buf,tp,buf,tp,tp,0x61400,0x71008,0x71180,
                                  0x7119c,0x71180,0x7119c,0x71008,0x61400,buf,tp};
        assert(r->stores < sizeof(order) / sizeof(order[0]));
        r->pending = order[r->stores];
        assert(page == (r->pending & ~4095u));
        *link_word(r->pending) = UINT32_MAX;
    } else if (!store) {
        *link_word(r->ddi) = r->buffer;
        *link_word(r->ddi + 0x40) = r->transport;
        *link_word(0x71008) = r->pipe;
        *link_word(0x71040) = r->frame;
        *link_word(0x711ac) = r->armed ? route.surface : 0;
    }
}

static void init_source_pages(struct registers *r)
{
    uint32_t phy = r->grant.port == BDW_DP_B ? 0x64e60 : 0x64ec0;
    const uint32_t regs[] = {
        phy, phy+4, phy+40, phy+44, r->ddi+0x44, 0x46100+4u*r->grant.port,
        0x46144, 0x130040, 0x6f400, 0x7f008, 0x701ac, 0x61000, 0x61004,
        0x61008, 0x6100c, 0x61010, 0x61014, 0x6101c, 0x61030, 0x61034,
        0x61040, 0x61044, 0x61410, 0x45104, 0x71188, 0x7119c, 0x71180
    };
    for (unsigned i = 0; i < sizeof(regs) / sizeof(regs[0]); i++)
        *link_word(regs[i]) = link_read(r, regs[i]);
}

static volatile uint32_t *resolve(void *ctx, uint64_t physical, bool store)
{
    struct registers *r = ctx;
    assert(held(r, r->grant.port, 7) && display_access_pinned(&r->grant.exclusion));
    if (r->inject == LINK_PAGES) {
        uint32_t page = physical - 0xc0000000;
        source_pages(r, page, store);
        if (page != 0xe4000) return link_page(page);
    }
    if (store) {
        assert(physical == 0xc00e4000);
        r->writes++;
        if (r->inject == REVOKED && r->writes == 2) return NULL;
    }
    if (r->inject == MISALIGNED) return pages[0] + 1;
    switch (physical) {
    case 0xc0045000: return pages[0];
    case 0xc0064000: return pages[1];
    case 0xc00c4000: return pages[2];
    case 0xc00c6000: return pages[3];
    case 0xc00e4000: break;
    default: assert(0);
    }
    uint32_t *ctl = pages[4] + (r->ctl & 4095) / 4;
    if (*ctl & 0x80000000) {
        unsigned size = (*ctl >> 20) & 31;
        assert(!store && *ctl == (0xf603003fu | (size << 20)));
        r->ack = *ctl & 0x7fffffff;
        r->data_words = (size + 3) / 4;
        memcpy(r->data, ctl + 1, sizeof(r->data));
        send(r, size);
        r->busy = false;
        *ctl = r->status;
        memcpy(ctl + 1, r->data, sizeof(r->data));
    } else if (*ctl && *ctl == r->ack) {
        assert(!store && r->status);
        *ctl = r->status = 0;
        r->acks++;
    }
    return pages[4];
}

static void run(const uint8_t *edid, enum bdw_dp_port port, enum injection inject,
                unsigned at, unsigned *reads)
{
    static struct registers r;
    r = (struct registers){
        .buffer = 0x80, .plane = 0x18000000, .inject = inject, .edid = edid, .time = 1000, .epoch = 7, .fail_at = at,
        .ctl = port == BDW_DP_B ? 0xe4110 : 0xe4210,
        .ddi = port == BDW_DP_B ? 0x64100 : 0x64200,
        .hpd = port == BDW_DP_B ? 0x200000 : 0x400000,
        .grant = {.ctx = &r, .port = port, .epoch = 7, .rawclk_mhz = 125, .max_lanes = 4,
                  .held = held, .identity = identity, .read = read_reg, .write = write_reg,
                  .now = now, .delay = delay},
        .capture = {.status = INTEL_CAPTURE_OBSERVED, .air71_recipe = AIR71_HPD,
            .mapped = INTEL_CAPTURE_PAGES, .active_planes = 1, .mmio_base = 0xc0000000,
            .fb = {0xb0000000,1366,768,5632,32,1,8,16,8,8,8,0},
            .before = {.id = 0x16268086, .class_rev = 0x03000009, .subsystem = 0x011a106b,
                .pch = 0x9cc38086, .command = 2, .power_valid = 1, .firmware_match = 1,
                .mmio_safe = 1, .bar = {0xc0000004,0,0xb000000c,0}}}
    };
    r.capture.after = r.capture.before;
    switch (inject) {
    case LINK_PAGES:
    case MAPPED:
    case MISALIGNED:
    case REVOKED:
        memset(pages, 0, sizeof(pages));
        pages[0][0x404 / 4] = 0x40000000;
        pages[1][(r.ddi & 4095) / 4] = 0x80;
        pages[2][0] = r.hpd;
        pages[3][0x204 / 4] = 125;
        if (inject == LINK_PAGES) init_source_pages(&r);
        r.grant.resolve_uc = resolve;
        r.grant.read = NULL;
        r.grant.write = NULL;
        break;
    case BAD_CAPTURE: r.capture.retained = 1; break;
    case BAD_GRANT: r.blocked = true; break;
    case PANEL_PORT: r.grant.port = 0; break;
    case WRONG_HPD: r.hpd ^= 0x600000; break;
    case STALE: r.status = 0x40000000; break;
    case BUSY: r.busy = true; break;
    default: break;
    }
    assert(display_access_acquire(71, &r.grant.exclusion));
    struct bdw_dp_probe result;
    if (inject >= LINK) {
        bool passed = bdw_dp_trial_external(&result, &r.capture, &r.grant, &route);
        assert(passed == (inject == LINK || inject == LINK_PAGES));
        assert(result.source_writes == r.stores);
        if (passed) {
            assert(result.activated && result.restored && !result.error && !result.fault);
            assert(result.recovery == 2 && result.equalization == 1 && r.samples == 5);
            assert(result.plan.mode.width == 1920 && r.stores == 18 && r.frame >= 3);
            if (reads) *reads = r.stores;
        } else if (inject == NO_RESERVATION || inject == BAD_PHY ||
                   inject == BAD_TIMING || inject == PANEL_LOST) {
            assert(!r.stores && !result.activated);
        } else if (inject == LOST_STORE || inject == OWNER_LOSS ||
                   inject == IDLE_TIMEOUT || inject == PIPE_TIMEOUT || inject == LATE_UNDERRUN) {
            assert(result.retained && !result.restored && display_access_pinned(&r.grant.exclusion));
            if (inject == LOST_STORE) assert(r.stores == at);
            if (inject == LATE_UNDERRUN)
                assert(!result.activated && result.error == DP_SCANOUT && !r.pipe && !r.armed);
            assert(!display_access_release(&r.grant.exclusion, true));
            assert(display_access_unpin(&r.grant.exclusion)); /* fixture reset */
        } else {
            assert(!result.activated && result.restored && result.error);
        }
        if (!result.retained)
            assert(!r.function && !r.pipe && !r.armed && !r.transport && r.buffer == 0x80);
        assert(display_access_release(&r.grant.exclusion, true));
        return;
    }
    bool ok = bdw_dp_probe_external(&result, &r.capture, &r.grant);
    if (reads) *reads = r.reads;
    assert(ok == (inject == NORMAL || inject == MAPPED || inject == DEFER_READ));
    assert(result.retained == display_access_pinned(&r.grant.exclusion));
    if (ok) {
        assert(!result.retained && !result.fault && !result.error && !r.mot);
        assert(result.transactions == 21u + (inject == DEFER_READ));
        assert(result.transactions == r.commands && r.commands == r.acks);
        assert(result.writes == r.writes && r.writes == r.commands * 3 + 2);
        assert(result.sink.size == 256 && !memcmp(result.sink.edid, edid, 256));
        assert(result.plan.mode.width == 1920 && result.plan.mode.height == 1080);
    } else {
        assert(!result.sink.size && !result.plan.mode.width && (result.fault || result.error));
        if (inject == NACK_READ) assert(!result.retained && !r.mot && r.commands == 4);
        else if (inject == BAD_STOP) assert(result.retained && r.mot);
        else if (inject == REFUSED) assert(!result.retained && !result.writes && r.writes == 1);
        else if (inject == REVOKED) assert(result.retained && result.writes == 1 && !r.commands);
        else if (inject >= UNCERTAIN) assert(result.retained == !!r.writes);
        else assert(!r.writes && !result.retained);
        if (inject == UNCERTAIN) assert(r.writes == at && result.fault == BDW_AUX_IO);
        if (inject == IO_ERROR) assert(r.reads == at && result.fault == BDW_AUX_IO);
        if (inject == CHANGED || inject == LOST || inject == UNPLUG) assert(!r.acks);
        if (inject == BAD_BAR || inject == BAD_CAPTURE || inject == PANEL_PORT) assert(!r.reads);
        if (inject == FROZEN || inject == STUCK) assert(result.fault == BDW_AUX_TIMEOUT);
    }
    if (result.retained) {
        assert(!display_access_release(&r.grant.exclusion, true));
        unsigned writes = r.writes;
        assert(!bdw_dp_probe_external(&result, &r.capture, &r.grant) && writes == r.writes);
        /* Simulate a machine reset between independent fixtures only. */
        assert(display_access_unpin(&r.grant.exclusion));
    }
    assert(display_access_release(&r.grant.exclusion, true));
}

void test_bdw_dp_provider(const uint8_t *edid)
{
    unsigned reads;
    run(edid, BDW_DP_B, NORMAL, 0, &reads);
    run(edid, BDW_DP_B, MAPPED, 0, NULL);
    for (unsigned i = 1; i <= reads; i++) run(edid, BDW_DP_B, IO_ERROR, i, NULL);
    for (unsigned i = 1; i <= 65; i++) run(edid, BDW_DP_C, UNCERTAIN, i, NULL);
    for (enum injection i = NORMAL; i <= STICKY; i++)
        if (i != IO_ERROR && i != UNCERTAIN) run(edid, BDW_DP_C, i, 0, NULL);
    window_test();
    unsigned stores = 0;
    run(edid, BDW_DP_B, LINK, 0, &stores);
    run(edid, BDW_DP_B, LINK_PAGES, 0, NULL);
    for (enum injection i = LINK; i < LOST_STORE; i++) run(edid, BDW_DP_C, i, 0, NULL);
    for (unsigned i = 1; i <= stores; i++) run(edid, BDW_DP_B, LOST_STORE, i, NULL);
    puts("PASS Broadwell pipe B training and activation trial");
    puts("PASS Broadwell PCH AUX provider");
}
