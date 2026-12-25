#include "../kernel/diagnostics/intel_bdw_dp_provider.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum injection {
    NORMAL, MAPPED, MISALIGNED, REVOKED, DEFER_READ, NACK_READ, BAD_STOP, BAD_GRANT, BAD_CAPTURE, BAD_BAR,
    PANEL_PORT, WRONG_HPD, OFF, CLOCK_MISMATCH, ACTIVE, TRAINING, STALE, BUSY,
    REFUSED, UNCERTAIN, IO_ERROR, LOST, UNPLUG, CHANGED, WELL_LOSS, BAD_FINAL_ID,
    STUCK, FROZEN, BACKWARD, HW_TIMEOUT, RX_ERROR, TOO_LONG, EMPTY, STICKY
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
};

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
    assert(us == 10 || us == 500);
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
    else if (reg == r->ddi) *v = r->inject == ACTIVE ? 0x80000080 : 0x80;
    else if (reg == r->ddi + 0x40) *v = r->inject == TRAINING ? 0x80000000 : 0;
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
    case 0x9000000f:
        assert(!r->commands && size == 4);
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
        assert(!r->status && reg == r->ctl + 4 + 4 * r->data_words && r->data_words < 2);
        r->data[r->data_words++] = value;
    }
    return GT_WRITE_DONE;
}

/* Five simulated UC pages. On the next register access after a control
 * store, emulate the engine completing the request or accepting W1C. */
static _Alignas(4096) uint32_t pages[5][1024];

static volatile uint32_t *resolve(void *ctx, uint64_t physical, bool store)
{
    struct registers *r = ctx;
    assert(held(r, r->grant.port, 7) && display_access_pinned(&r->grant.exclusion));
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
        .inject = inject, .edid = edid, .time = 1000, .epoch = 7, .fail_at = at,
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
    case MAPPED:
    case MISALIGNED:
    case REVOKED:
        memset(pages, 0, sizeof(pages));
        pages[0][0x404 / 4] = 0x40000000;
        pages[1][(r.ddi & 4095) / 4] = 0x80;
        pages[2][0] = r.hpd;
        pages[3][0x204 / 4] = 125;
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
    puts("PASS Broadwell PCH AUX provider");
}
