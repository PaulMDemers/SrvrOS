#include <assert.h>
#include <stdio.h>
#include <srvros/intel_bdw_edp_baseline.h>
#include <srvros/intel_bdw_ggtt.h>

#define INTEL_BACKING_FENCES 32u
#define EDP_SPAN_PCI_LIMIT_US 100000u
struct edp_adapter { unsigned reads, fail, changed, holds, lose; };
static struct edp_adapter fixture;
static struct { struct intel_bdw_ggtt_span tiled; bool tiled_verified; } peer_trial;
static struct { uint64_t pte[1]; struct { uint64_t fence[32]; } sample[2]; } backing;
static struct drain { uint64_t begin, frame_deadline; } edp_span_drain = {100, 200000};
static uint64_t clock_us = 101;

static uint64_t now(void *unused) { (void)unused; return clock_us; }
static bool edp_span_pci_owner(struct drain *d, uint16_t command)
{
    assert(d == &edp_span_drain && command == 2);
    return ++fixture.holds != fixture.lose;
}

static bool edp_read(void *context, uint32_t reg, uint32_t *out)
{
    struct edp_adapter *a = context;
    unsigned pos = a->reads++, pair = pos / 3;
    unsigned high = pos % 3 != 1;
    bool tile = pair >= 32 && pair < 1516;
    unsigned slot = tile ? pair - 32 : pair < 32 ? pair : pair - 1516;
    assert(reg == (tile ? 0x808400u : 0x100000u) + slot * 8 + high * 4);
    uint64_t value = tile ? 0x8d081001ull + 4096ull * slot : slot ? 0 : 0x021ff02f00000001ull;
    *out = (uint32_t)(value >> (high * 32)) ^ (a->reads == a->changed);
    return a->reads != a->fail;
}

#include "../kernel/src/drivers/intel_peer_fenced.inc"

int main(void)
{
    backing.pte[0] = 0x8c001001;
    backing.sample[1].fence[0] = 0x021ff02f00000001ull;
    peer_trial.tiled = (struct intel_bdw_ggtt_span){0x8d081000,4224,1484,1484,0};
    peer_trial.tiled_verified = true;
    assert(peer_fenced_sample(&fixture,2));
    unsigned reads = fixture.reads, holds = fixture.holds;
    assert(reads == 3 * (1484 + 64) && holds == 14);
    for (unsigned i = 1; i <= reads; ++i) {
        fixture = (struct edp_adapter){.changed=i};
        assert(!peer_fenced_sample(&fixture,2));
        fixture = (struct edp_adapter){.fail=i};
        assert(!peer_fenced_sample(&fixture,2));
    }
    for (unsigned i = 1; i <= holds; ++i) {
        fixture = (struct edp_adapter){.lose=i};
        assert(!peer_fenced_sample(&fixture,2));
    }
    fixture = (struct edp_adapter){0};
    assert(!peer_fenced_sample(&fixture,3));
    clock_us = 100100;
    assert(!peer_fenced_sample(&fixture,2));
    clock_us = edp_span_drain.frame_deadline = 102;
    assert(!peer_fenced_sample(&fixture,2));
    clock_us = 101;
    peer_trial.tiled.aliases = 1;
    assert(!peer_fenced_sample(&fixture,2) && !fixture.reads);
    puts("PASS all 4644 register faults, hold loss, bounds and aliases");
}
