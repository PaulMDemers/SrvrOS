/* RAM-only differential replay. Include the actual Pro layout and shared Air
 * predicates. Only the Air alias reader and its surrounding guard are fake. */
#include "../kernel/diagnostics/pro121_readers.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/intel_bdw_edp_baseline.h>
#include "../kernel/src/drivers/intel_display_backing.c"

static struct intel_capture_result result;
struct gt_display_access { uint64_t mapped; unsigned reads, maps, retired; };
static struct { struct gt_display_access access; } gt_primary;
static struct { uint64_t last; } gt_bootstrap_native;
static bool gt_primary_guard(void) { return true; }
static bool gt_primary_alias(struct gt_display_access *, const uint32_t *, uint32_t *, unsigned);
static void console_printf(const char *fmt, ...) { (void)fmt; }
#include "../kernel/src/drivers/intel_gt_aux_trial.inc"

enum { AIR_DDI = 0x82200000u, PRO_DDI = 0x82010006u, PANEL = 0xc0000000u };
struct packet {
    uint32_t words[AUX_WORDS];
    unsigned missing;
};
static struct packet pair_data[2];

static bool gt_primary_alias(struct gt_display_access *a, const uint32_t *regs,
                             uint32_t *out, unsigned count)
{
    assert(gt_aux.active && gt_aux.samples < 2 && !a->mapped);
    const struct packet *p = &pair_data[gt_aux.samples];
    ++a->maps;
    for (unsigned i = 0; i < count; ++i) {
        unsigned k = a->reads % AUX_WORDS;
        assert(gt_aux_offset_allowed(regs[i]) && regs[i] == gt_aux_registers[k]);
        if ((p->missing & (1u << k)) || p->words[k] == UINT32_MAX) return false;
        out[i] = p->words[k];
        ++a->reads;
    }
    ++a->retired;
    ++gt_bootstrap_native.last;
    return true;
}

static bool stable(uint32_t ddi)
{
    memset(&gt_aux, 0, sizeof(gt_aux));
    result.sample[1].trans[3][3] = ddi;
    result.sample[1].trans[3][4] = PANEL;
    return gt_aux_sample(0) && gt_aux_sample(1) && gt_aux_stable();
}

/* Check the Pro route independently of the shared Air predicates. */
static bool retina_route(void)
{
    struct intel_capture_result c = {
        .mapped = INTEL_CAPTURE_PAGES, .mmio_base = 0xc0000000,
        .fb = {.physical = 0xb0000000, .width = 2560, .height = 1600, .pitch = 10240}
    };
    c.before.bar[0] = 0xc0000004;
    c.before.bar[2] = 0xb000000c;
    c.after = c.before;
    for (unsigned n = 0; n < 2; ++n) {
        struct intel_capture_sample *s = &c.sample[n];
        s->source[0] = 0x09ff063f;
        s->pipe[0][2] = 0x98000400;
        s->pipe[0][3] = 10240;
        const uint32_t edp[] = {0x0a9f09ff, 0x066d063f, 0x066d063f,
                                gt_aux.raw[n][AUX_EDP_DDI], gt_aux.raw[n][AUX_EDP_CONFIG]};
        memcpy(s->trans[3], edp, sizeof(edp));
    }
    return pro121_route(&c);
}

static struct pro121_aux guarded_pair(void)
{
    struct pro121_aux a = {
        .begin = {10, 12}, .end = {11, 13}, .samples = 2, .guards = 3,
        .wells = {0xc0000000, 0xc0000000, 0xc0000000, 0xc0000000}
    };
    for (unsigned n = 0; n < 2; ++n)
        memcpy(a.raw[n], pair_data[n].words, sizeof(a.raw[n]));
    return a;
}

static unsigned verdict(const struct pro121_aux *a)
{
    return pro121_reader_blockers(a, 9, 53, 53, true, false);
}

static bool pro_evidence(void)
{
    if (!stable(PRO_DDI)) return false;
    struct pro121_aux a = guarded_pair();
    return !verdict(&a) && retina_route();
}

static void check_guards(void)
{
    struct pro121_aux good = guarded_pair();
    assert(!verdict(&good) && verdict(NULL) == PRO121_READER_INVALID);
    assert(!pro121_reader_blockers(&good, 9, 0, 0, true, true));
    assert(pro121_reader_blockers(&good, 9, 0, 0, true, false));
    assert(pro121_reader_blockers(&good, 9, 53, 53, true, true));
    assert(pro121_reader_blockers(&good, 9, 53, 52, true, false));
    assert(pro121_reader_blockers(&good, 9, 52, 52, true, false));
    assert(pro121_reader_blockers(&good, 9, 53, 53, false, false));
    assert(pro121_reader_blockers(&good, 0, 53, 53, true, false));
    assert(pro121_reader_blockers(&good, 10, 53, 53, true, false));
#define INVALID(field,value) do { struct pro121_aux a = good; a.field = (value); \
    assert(verdict(&a) == PRO121_READER_INVALID); } while (0)
    INVALID(samples, 1);
    INVALID(samples, 3);
    INVALID(guards, 2);
    INVALID(guards, 4);
    INVALID(end[0], 10);
    INVALID(begin[1], 11);
    INVALID(end[1], 12);
    for (unsigned i = 0; i < 4; ++i) {
        INVALID(wells[i], 0);
        INVALID(wells[i], UINT32_MAX);
    }
    for (unsigned n = 0; n < 2; ++n)
        for (unsigned i = 0; i < 7; ++i) INVALID(raw[n][i], UINT32_MAX);
#undef INVALID
}

static struct pro121_layout pro_layout(const uint32_t *w, unsigned changed_reader)
{
    /* Valid synthetic reserved range. Skip the numerical span search. */
    static struct pro121_scan s;
    struct intel_backing_result b = {
        .stolen_base = 0x90000000, .stolen_end = 0x94000000, .ggtt_bytes = 0x800000
    };
    b.sample[0].endpoint = (struct intel_backing_endpoint){
        .stolen_entry_type = 1, .stolen_entry_base = b.stolen_base,
        .stolen_entry_length = 0x4000000,
        .config = {0, 1, 0x90000001, 0x8f800001, 0x94000001}
    };
    struct pro121_layout out = {.windows = {{.end = P121_APERTURE}}};
    s.state[0] = 0x98000400;
    s.state[39] = 0x93f00001;
    s.state[40] = w[AUX_FBC_CONTROL];
    s.state[41] = w[AUX_PSR_CONTROL];
    s.state[42] = w[AUX_PSR_STATUS];
    if (changed_reader < 39) s.state[changed_reader] ^= 1;
    find_span(&out, &s, &b);
    if (changed_reader < 39) s.state[changed_reader] ^= 1;
    assert(!out.first);
    return out;
}

static void compare(struct packet p, unsigned gt, unsigned edp, unsigned pro)
{
    pair_data[0] = pair_data[1] = p;
    assert(stable(AIR_DDI));
    assert(gt_aux.blockers[0] == gt && gt_aux.blockers[1] == gt);
    const uint32_t primary[] = {0x98000400, 0xd8000400};
    for (unsigned i = 0; i < 2; ++i) {
        struct bdw_edp_readers r = {0};
        r.pipe[0][0] = primary[i];
        memcpy(r.aux, p.words, sizeof(r.aux));
        assert(intel_bdw_edp_reader_blockers(&r, primary[i], AIR_DDI, PANEL) == edp);
        assert(intel_bdw_edp_reader_blockers(&r, primary[1-i], AIR_DDI, PANEL) == (edp | 1));
        for (unsigned j = 0; j < 15; ++j) {
            r.pipe[j/5][j%5] ^= 1;
            assert(intel_bdw_edp_reader_blockers(&r, primary[i], AIR_DDI, PANEL) == (edp | 1));
            r.pipe[j/5][j%5] ^= 1;
        }
    }
    struct pro121_layout out = pro_layout(p.words, 39);
    assert(out.aux == pro && out.reason == (pro ? 6u : 7u));
}

int main(void)
{
    const uint32_t expected[] = {0x41000,0x43208,0x43214,0x6f400,0x6f800,0x6f840,0x7f008};
    assert(sizeof(expected) == sizeof(gt_aux_registers));
    assert(!memcmp(expected, gt_aux_registers, sizeof(expected)));
    assert(extra[1] == expected[AUX_FBC_CONTROL] && extra[2] == expected[AUX_PSR_CONTROL] &&
           extra[3] == expected[AUX_PSR_STATUS]);
    /* Air 19e263fec39500ce and Pro 707adea4bb41f7e1 differ here only in DDI. */
    const struct packet air = {{0x80002900,0,0,AIR_DDI,0x00100001,0x04000000,PANEL},0};
    compare(air, 0, 0, 4);
    assert(!retina_route() && !pro_evidence());
    /* With the PSR word zero, neither active VGA nor FBC segments
     * contribute to the Pro veto. No span exists in this fixture. */
    struct packet gap = air;
    gap.words[AUX_PSR_STATUS] = 0;
    gap.words[AUX_FBC_STATUS2] = 1;
    compare(gap, 4, 4, 0);
    gap.words[AUX_VGA_CONTROL] = 0;
    compare(gap, 5, 6, 0);
    struct packet retina = air;
    retina.words[AUX_EDP_DDI] = PRO_DDI;
    compare(retina, 32, 16, 4);
    check_guards();
    assert(pro_evidence());
    pair_data[0].missing = pair_data[1].missing =
        (1u << AUX_VGA_CONTROL) | (1u << AUX_FBC_STATUS2);
    assert(!pro_evidence());
    pair_data[0] = pair_data[1] = retina;
    assert(pro_evidence());
    gt_aux_report();
    assert(!gt_aux_offset_allowed(0x43210));
    for (unsigned j = 0; j < 39; ++j)
        assert(pro_layout(retina.words, j).readers == 1);

    /* Exercise every bit in every word with stable, conflicting and
     * missing observations. The expected masks are independent of the DUT. */
    for (unsigned i = 0; i < AUX_WORDS; ++i) {
        for (unsigned n = 0; n < 2; ++n) {
            pair_data[0] = pair_data[1] = retina;
            pair_data[n].missing = 1u << i;
            assert(!pro_evidence() && !gt_aux_stable());
            pair_data[n].missing = 0;
            pair_data[n].words[i] = UINT32_MAX;
            assert(!pro_evidence() && !gt_aux_stable());
        }
        for (unsigned bit = 0; bit < 32; ++bit) {
            uint32_t mask = 1u << bit;
            unsigned gt = 0, edp = 0, pro = 4;
            if (i == AUX_VGA_CONTROL && bit == 31) { gt = 1; edp = 2; }
            if (i == AUX_FBC_CONTROL && bit == 31) { gt = 2; edp = 4; pro |= 1; }
            if (i == AUX_FBC_STATUS2 && bit < 12) { gt = 4; edp = 4; }
            if (i == AUX_PSR_CONTROL && bit == 31) { gt = 8; edp = 8; pro |= 2; }
            if (i == AUX_PSR_STATUS && bit >= 29) { gt = 16; edp = 8; }
            if (i == AUX_PSR_STATUS && bit == 26) pro = 0;
            if (i == AUX_EDP_DDI || i == AUX_EDP_CONFIG) { gt = 32; edp = 16; }
            struct packet p = air;
            p.words[i] ^= mask;
            compare(p, gt, edp, pro);
            pair_data[0] = pair_data[1] = retina;
            pair_data[1].words[i] ^= mask;
            assert(!pro_evidence() && gt_aux.samples == 2 && !gt_aux_stable());
            struct pro121_aux a = guarded_pair();
            unsigned drift = (1u << i) | PRO121_READER_DRIFT;
            assert(verdict(&a) == drift);
            a.raw[0][i] ^= mask;
            assert(verdict(&a) == (1u << i));
            a.raw[1][i] ^= mask;
            assert(verdict(&a) == drift);
            pair_data[0] = pair_data[1];
            assert(!pro_evidence());
        }
    }
    /* Simultaneous blockers must accumulate even if the route is wrong. */
    struct packet bad = retina;
    bad.words[AUX_VGA_CONTROL] = 0;
    bad.words[AUX_FBC_CONTROL] = bad.words[AUX_PSR_CONTROL] = 1u << 31;
    bad.words[AUX_FBC_STATUS2] = 0xfff;
    bad.words[AUX_PSR_STATUS] = 7u << 29;
    compare(bad, 63, 30, 7);
    struct pro121_aux blocked = guarded_pair();
    assert(verdict(&blocked) == 0x37);
    assert(!pro_evidence());
    puts("PASS Air7,1/Air7,2 and Pro12,1 readers, 224 stable bit changes, 448 one-sided changes, 28 missing/floating reads");
}
