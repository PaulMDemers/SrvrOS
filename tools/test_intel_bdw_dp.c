#include "../kernel/diagnostics/intel_bdw_dp.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum fault {
    OK, DEFER, NACK, SHORT, ALWAYS_DEFER, BAD_STOP, AUX_LOST, FROZEN, TIMEOUT,
    NO_CR, NO_ALIGN, LOST_CR, BAD_READBACK, UNPLUG, OWNER_LOST, LOST_WRITE,
    ENABLE_REFUSED, BAD_FRAME, LATE_LOSS, NO_FRAME, FRAME_RESET, BAD_TIMING, BAD_PORT,
    UNDERRUN, PANEL_LOSS, RETIRE_LIVE, RESTORE_FAILED
};
struct fixture {
    enum fault fault;
    enum bdw_dp_port port;
    struct bdw_dp_mode mode;
    uint8_t edid[256], caps[16], link[3], drive;
    uint64_t now, epoch;
    unsigned cursor, starts, stops, reads, lanes, writes, restores, stages, verifies;
    unsigned cr, eq;
    enum bdw_dp_step phase;
    bool held, mot, prepared, enabled;
};

static void checksum(uint8_t *block)
{
    block[127] = 0;
    for (unsigned i = 0; i < 127; i++) block[127] -= block[i];
}

static void init(struct fixture *f, enum fault fault)
{
    *f = (struct fixture){.fault=fault, .port=BDW_DP_B, .held=true, .now=1000, .epoch=7,
                          .caps={0x12,20,0x84,0,0,0,1}};
    /* Synthetic EDID with a 148.5 MHz, 1920x1080 progressive DTD. */
    static const uint8_t timing[] = {
        0x02,0x3a,0x80,0x18,0x71,0x38,0x2d,0x40,0x58,0x2c,0x45,0,0,0,0,0,0,0x1e
    };
    memset(f->edid + 1, 255, 6);
    f->edid[18] = 1;
    f->edid[19] = 4;
    f->edid[20] = 0xa5;
    f->edid[24] = 2;
    f->edid[126] = 1;
    memcpy(f->edid + 54, timing, sizeof(timing));
    f->edid[128] = 2;
    f->edid[129] = 3;
    checksum(f->edid);
    checksum(f->edid + 128);
}

static bool held(void *ctx, enum bdw_dp_port port)
{
    assert(port == BDW_DP_B || port == BDW_DP_C);
    return ((struct fixture *)ctx)->held;
}
static bool connected(void *ctx, uint64_t epoch) { return ((struct fixture *)ctx)->epoch == epoch; }
static uint64_t now(void *ctx) { return ((struct fixture *)ctx)->now; }
static void delay(void *ctx, unsigned us)
{
    struct fixture *f = ctx;
    if (f->fault != FROZEN) f->now += f->fault == TIMEOUT ? 510000 : us;
}

static void status(struct fixture *f, uint8_t *r)
{
    unsigned lanes = f->lanes;
    assert(lanes && f->held && f->prepared);
    if (f->link[2] == 0x21) f->cr++;
    else if (f->link[2] == 0x22) f->eq++;
    for (unsigned i = 0; i < lanes; i++) {
        unsigned shift = 4 * (i % 2);
        unsigned bits = f->link[2] == 0x21 ? 1 : 7;
        if (i + 1 == lanes) {
            if (f->cr == 1 || f->fault == NO_CR || (f->eq && f->fault == LOST_CR) ||
                (f->enabled && f->fault == LATE_LOSS))
                bits = 0;
            if (f->link[2] == 0x22 && f->eq == 1 && bits) bits = 1;
            r[4 + i / 2] |= (f->eq ? 5 : 1) << shift;
        }
        r[i / 2] |= bits << shift;
    }
    if (f->eq && f->fault != NO_ALIGN) r[2] = 1;
    if (f->fault == UNPLUG) f->epoch++;
    if (f->fault == OWNER_LOST) f->held = false;
}

static bool aux(void *ctx,const uint8_t *tx,unsigned len,uint8_t *rx,unsigned *received)
{
    struct fixture *f = ctx;
    assert(f->held && f->epoch == 7 && len >= 3 && len <= 20);
    unsigned op = tx[0] >> 4, addr = ((tx[0] & 15) << 16) | (tx[1] << 8) | tx[2];
    unsigned n = len == 3 ? 0 : tx[3] + 1;
    assert(n <= 16);
    memset(rx, 0, 20);
    *received = 1;
    if (op == 4) {
        assert(addr == 0x50 && len == 5 && n == 1 && !f->mot);
        assert(tx[4] == 0 || tx[4] == 128);
        f->starts++;
        f->cursor = tx[4];
        f->mot = true;
    } else if (op == 5) {
        assert(addr == 0x50 && len == 4 && n == 16 && f->mot && f->cursor <= 240);
        f->reads++;
        if (f->fault == AUX_LOST) return false;
        if (f->fault == NACK) rx[0] = 0x40;
        else if (f->fault == ALWAYS_DEFER || (f->fault == DEFER && f->reads < 3))
            rx[0] = f->reads == 1 ? 0x20 : 0x80;
        else {
            memcpy(rx + 1, f->edid + f->cursor, n);
            f->cursor += n;
            *received = f->fault == SHORT ? n : n + 1;
        }
    } else if (op == 1) {
        assert(addr == 0x50 && len == 3 && f->mot);
        f->mot = false;
        f->stops++;
        if (f->fault == BAD_STOP) rx[0] = 0x40;
    } else if (op == 9) {
        assert(len == 4 && !f->mot);
        *received += n;
        if (!addr && n == 16) memcpy(rx + 1, f->caps, n);
        else if (addr == 0x202 && n == 6) status(f, rx + 1);
        else {
            assert(addr == 0x100 && n == 3);
            memcpy(rx + 1, f->link, n);
            if (f->fault == BAD_READBACK) rx[1]++;
        }
    } else {
        assert(op == 8 && len == 4 + n && !f->mot && f->prepared);
        f->writes++;
        if (addr == 0x600) assert(n == 1 && tx[4] == 1);
        else if (addr == 0x107) assert(n == 2 && !tx[4] && tx[5] == 1);
        else if (addr == 0x100) {
            assert(n == 2 && (tx[5] & 31) == f->lanes && tx[4] <= f->caps[1]);
            memcpy(f->link, tx + 4, 2);
        } else {
            assert(addr == 0x102 || addr == 0x103);
            if (addr == 0x102) {
                f->link[2] = tx[4];
                if (!tx[4]) { assert(n == 1); return true; }
                assert(tx[4] == (f->phase == DP_TPS1 ? 0x21 : 0x22));
            }
            assert(n == f->lanes + (addr == 0x102));
            for (unsigned i = len - f->lanes; i < len; i++) assert(tx[i] == f->drive);
        }
    }
    return true;
}

static enum intel_gt_write apply(void *ctx, enum bdw_dp_step phase,
                                 const struct bdw_dp_plan *p, uint8_t drive)
{
    struct fixture *f = ctx;
    assert(f->held && !f->mot);
    if (phase == DP_RESTORE) {
        assert(f->prepared);
        f->restores++;
        if (f->fault == RESTORE_FAILED) return GT_WRITE_UNCERTAIN;
        f->prepared = f->enabled = false;
        return GT_WRITE_DONE;
    }
    assert(f->epoch == 7 && phase >= f->phase && phase <= f->phase + 1);
    if (phase == DP_PREPARE) {
        assert(!f->prepared && !f->writes && f->starts == f->stops);
        f->prepared = true;
        f->lanes = p->lanes;
        f->mode = p->mode;
    } else if (phase == DP_ENABLE) {
        assert(f->phase == DP_NORMAL && !f->link[2] && f->eq >= 2);
        if (f->fault == ENABLE_REFUSED) return GT_WRITE_NONE;
        f->enabled = true;
    } else if (phase == DP_TPS2 && f->fault == LOST_WRITE) return GT_WRITE_UNCERTAIN;
    f->drive = drive;
    f->phase = phase;
    f->stages++;
    return GT_WRITE_DONE;
}

static bool live(void *ctx, struct bdw_dp_live *v)
{
    struct fixture *f = ctx;
    assert(f->held);
    v->port = f->port;
    v->panel_ok = true;
    v->enabled = f->enabled;
    if (!f->enabled) {
        if (f->fault == RETIRE_LIVE && f->restores) v->enabled = true;
        return true;
    }
    f->verifies++;
    v->mode = f->mode;
    v->frame = f->verifies < 4 ? UINT32_MAX : 0;
    if (f->fault == NO_FRAME) v->frame = 1;
    if (f->fault == FRAME_RESET) v->frame = 100 - f->verifies;
    if (f->fault == BAD_PORT) v->port = BDW_DP_C;
    if (f->fault == BAD_TIMING) v->mode.vsync_start++;
    if (f->fault == PANEL_LOSS) v->panel_ok = false;
    v->underrun = f->fault == UNDERRUN;
    return f->fault != BAD_FRAME;
}

static struct bdw_dp_io provider(struct fixture *f)
{
    return (struct bdw_dp_io){f, BDW_DP_B, 7, 4, held, connected, now, delay, aux, apply, live};
}

static void decode_tests(void)
{
    struct fixture f;
    init(&f, OK);
    struct bdw_dp_mode mode;
    assert(bdw_dp_decode(f.edid, 256, &mode));
    assert(mode.width == 1920 && mode.height == 1080 && mode.clock_khz == 148500);
    assert(mode.hsync_start == 2008 && mode.hsync_end == 2052 && mode.htotal == 2200);
    assert(mode.vsync_start == 1084 && mode.vsync_end == 1089 && mode.vtotal == 1125);
    assert(mode.hpositive && mode.vpositive);
    for (unsigned n = 0; n < 256; n++) {
        assert(!bdw_dp_decode(f.edid, n, &mode));
        f.edid[n] ^= 1;
        assert(!bdw_dp_decode(f.edid, 256, &mode));
        f.edid[n] ^= 1;
    }
    const unsigned invalid[] = {1,18,20,24,54+8,54+9,54+17};
    for (unsigned i = 0; i < sizeof(invalid)/sizeof(*invalid); i++) {
        init(&f, OK);
        f.edid[invalid[i]] = 0;
        checksum(f.edid);
        assert(!bdw_dp_decode(f.edid, 256, &mode));
    }
}

static void discovery_tests(void)
{
    for (unsigned test = 0; test < 12; test++) {
        struct fixture f;
        init(&f, OK);
        struct bdw_dp_io io = provider(&f);
        struct bdw_dp_session s = {0};
        switch (test) {
        case 0: io.port = 0; break;
        case 1: f.held = false; break;
        case 2: f.epoch++; break;
        case 3: f.edid[126] = 2; break;
        case 4: f.caps[2] = 3; break;
        case 5: f.caps[5] = 1; break;
        case 6: f.caps[6] = 0; break;
        case 7: f.caps[14] = 5; break;
        case 8: io.max_lanes = 1; break;
        case 9: f.edid[191]++; break;
        case 10: f.caps[1] = 6; io.max_lanes = 2; break;
        case 11: f.caps[0] = 0xff; break;
        }
        assert(!bdw_dp_discover(&s, &io) && !bdw_dp_activate(&s));
        assert(!f.stages && !f.writes && !f.mot);
        if (test <= 2) assert(!s.transactions);
        if (test == 8 || test == 10) assert(s.error == DP_BANDWIDTH);
    }
    for (unsigned test = 0; test < 4; test++) {
        struct fixture f;
        init(&f, OK);
        struct bdw_dp_io io = provider(&f);
        struct bdw_dp_session s = {0};
        io.port = f.port = BDW_DP_C;
        io.max_lanes = 2;
        f.edid[126] = 0;
        checksum(f.edid);
        assert(bdw_dp_discover(&s, &io) && s.sink.size == 128);
        assert(s.plan.lanes == 2 && s.plan.rate == 10 && s.plan.enhanced);
        if (!test) {
            assert(bdw_dp_activate(&s));
            f.epoch++;
            assert(bdw_dp_disable(&s) && f.restores == 1);
        } else {
            if (test == 1) { f.edid[10]++; checksum(f.edid); }
            if (test == 2) f.caps[2] = 2;
            if (test == 3) f.epoch++;
            assert(!bdw_dp_activate(&s) && !f.stages && !f.writes);
            assert(s.error == (test == 3 ? DP_DISCONNECTED : DP_CHANGED));
        }
    }
}

static void single_lane(void)
{
    static const uint8_t dtd[18] = {
        0x8c,0x0a,0xd0,138,0x20,0xe0,45,0x10,16,62,0x96,0,0,0,0,0,0,0x18
    };
    struct fixture f;
    init(&f, OK);
    memcpy(f.edid + 54, dtd, sizeof(dtd));
    checksum(f.edid);
    f.caps[0] = 0x11;
    f.caps[1] = 6;
    f.caps[2] = 1;
    f.caps[14] = 1;
    struct bdw_dp_io io = provider(&f);
    struct bdw_dp_session s = {0};
    assert(bdw_dp_discover(&s, &io) && s.plan.rate == 6 && s.plan.lanes == 1);
    assert(!s.plan.enhanced && s.plan.mode.width == 720 && s.plan.mode.height == 480);
    assert(bdw_dp_activate(&s) && f.now >= 26000);
    assert(bdw_dp_disable(&s) && s.state == DP_RETIRED);
}

static void lifecycle(enum fault fault)
{
    struct fixture f;
    init(&f, fault);
    struct bdw_dp_io io = provider(&f);
    struct bdw_dp_session s = {0};
    if (!bdw_dp_discover(&s, &io)) {
        assert(fault >= NACK && fault <= AUX_LOST && !f.stages && !f.writes && s.error == DP_AUX);
        assert((s.state == DP_RETAINED) == (fault == AUX_LOST || fault == BAD_STOP));
        if (fault != AUX_LOST) assert(!f.mot && f.stops == 1);
        if (fault == ALWAYS_DEFER) assert(f.reads == 7);
        return;
    }
    assert(s.plan.rate == 6 && s.plan.lanes == 4 && s.plan.data_m < s.plan.data_n);
    assert(!f.writes && !f.stages && !f.mot && f.stops == 2);
    bool bad_restore = fault == RESTORE_FAILED || fault == RETIRE_LIVE;
    bool active = bdw_dp_activate(&s);
    assert(active == (fault == OK || fault == DEFER || bad_restore));
    if (active) {
        assert(s.state == DP_ACTIVE && s.error == DP_OK && f.enabled && f.verifies == 4);
        assert(f.cr == 2 && f.eq == 2 && f.drive == 9 && !f.link[2]);
        assert(!bdw_dp_activate(&s) && !bdw_dp_discover(&s, &io));
        assert(bdw_dp_disable(&s) == !bad_restore);
    }
    assert(!bdw_dp_disable(&s));
    if (fault == LOST_WRITE || fault == OWNER_LOST || bad_restore) {
        assert(s.state == DP_RETAINED && s.error != DP_OK);
        assert(f.restores == bad_restore);
    } else {
        assert(s.state == DP_RETIRED && !f.enabled && !f.prepared && f.restores == 1);
        if (fault != UNPLUG) assert(!f.link[2]);
        if (!active) assert(s.error != DP_OK);
    }
    assert(s.recovery <= 10 && s.equalization <= 5);
}

void test_bdw_dp_provider(const uint8_t *edid);

int main(int argc, char **argv)
{
#if __STDC_HOSTED__
    if (argc == 2) {
        uint8_t image[257];
        struct bdw_dp_mode mode;
        FILE *file = fopen(argv[1], "rb");
        if (!file) return 1;
        unsigned size = fread(image, 1, sizeof(image), file);
        int error = ferror(file);
        fclose(file);
        if (error || !bdw_dp_decode(image, size, &mode)) return 1;
        printf("EDID %u bytes: %ux%u clock=%u kHz totals=%ux%u\n",
               size, mode.width, mode.height, mode.clock_khz, mode.htotal, mode.vtotal);
        return 0;
    }
#else
    (void)argc;
    (void)argv;
#endif
    struct fixture monitor;
    init(&monitor, OK);
    test_bdw_dp_provider(monitor.edid);
    decode_tests();
    discovery_tests();
    single_lane();
    for (enum fault fault = OK; fault <= RESTORE_FAILED; fault++) lifecycle(fault);
    puts("PASS Broadwell external DisplayPort model");
    return 0;
}
