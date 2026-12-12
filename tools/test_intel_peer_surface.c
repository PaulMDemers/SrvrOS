#include <assert.h>
#include <stdio.h>
#include <srvros/intel_bdw_edp_baseline.h>
#include <srvros/intel_bdw_ggtt.h>
#include <srvros/vmm.h>

struct edp_adapter { struct { struct { uint64_t cr3; } common; } backing; };
struct edp_live_census {
    struct vmm_reserved_guard cpu_guard;
    unsigned guard_stage;
    bool guard_alternate;
};
static struct {
    struct edp_live_census live;
    unsigned pinned_ptes, routes, blockers;
    uint32_t strap;
    uint64_t guard_epoch;
} peer_graphics;
static struct {
    uint64_t mmio_base;
    struct { uint32_t pipe[3][3], trans[4][5]; } sample[2];
} result;
static struct bdw_edp_readers packet;
static unsigned pin_checks, fail_pin, fuse;
static bool drift;

bool vmm_reserved_guard_readonly_registers_held(const struct vmm_reserved_guard *guard,
                                               uint64_t root, const uint64_t *pages, unsigned count)
{
    assert(guard == &peer_graphics.live.cpu_guard && root == 4096 && count == 4);
    for (unsigned i=0; i<count; ++i) assert(pages[i] == 0xc0808000u + i * 4096u);
    return ++pin_checks != fail_pin;
}
static bool edp_live_reader_wells(struct edp_adapter *a) { return a != NULL; }
static bool peer_fenced_held(uint16_t command) { return command == 2; }
static bool edp_read(struct edp_adapter *a, uint32_t offset, uint32_t *word)
{
    assert(a && offset == 0x42014);
    *word = fuse;
    return true;
}
static bool edp_reader_registers(struct edp_adapter *a, struct bdw_edp_readers *out)
{
    if (drift) ++peer_graphics.live.cpu_guard.epoch;
    *out = packet;
    return a != NULL;
}
static unsigned reopen_checks, lose_owner;
static bool peer_reopened_owner(struct edp_adapter *a) { return a && ++reopen_checks != lose_owner; }
#include "../kernel/src/drivers/intel_peer_surface.inc"

int main(void)
{
    struct edp_adapter a = {0};
    a.backing.common.cr3 = 4096;
    result.mmio_base = 0xc0000000;
    result.sample[1].pipe[0][2] = packet.pipe[0][0] = 0xd8000400;
    result.sample[1].trans[3][3] = packet.aux[3] = 0x82200000;
    result.sample[1].trans[3][4] = packet.aux[6] = 0xc0000000;
    packet.aux[0] = 1u << 31;
    fuse = 0x20100042;
    assert(peer_surface_readers(&a, 2) && !pin_checks);
    peer_graphics.live.guard_alternate = true;
    peer_graphics.live.guard_stage = 1;
    peer_graphics.guard_epoch = peer_graphics.live.cpu_guard.epoch = 5;
    peer_graphics.pinned_ptes = 3;
    assert(!peer_surface_readers(&a, 2));
    peer_graphics.pinned_ptes = 4;
    assert(!peer_surface_readers(&a, 7));
    drift = true;
    assert(!peer_surface_readers(&a, 2) && !peer_graphics.routes);
    drift = false;
    peer_graphics.live.cpu_guard.epoch = 5;
    for (unsigned i = 1; i <= 12; ++i) {
        fail_pin = i;
        pin_checks = peer_graphics.routes = 0;
        for (unsigned j = 0; j < 6; ++j)
            if (!peer_surface_readers(&a, 2)) break;
        assert(peer_graphics.routes == (i-1)/2);
    }
    fail_pin = peer_graphics.routes = 0;
    for (unsigned i = 0; i < 6; ++i) assert(peer_surface_readers(&a, 2));
    assert(!peer_surface_readers(&a, 2));
    assert(peer_surface_reopened(&a));
    lose_owner = reopen_checks + 2;
    assert(!peer_surface_reopened(&a));
    drift = true;
    assert(!peer_surface_reopened(&a));
    drift = false;
    peer_graphics.live.cpu_guard.epoch = 5;
    packet.pipe[2][2] = 1;
    assert(!peer_surface_reopened(&a));
    packet.pipe[2][2] = 0;
    assert(peer_surface_reopened(&a));
    peer_graphics.routes = 1;
    assert(!peer_surface_reopened(&a));
    fuse ^= 1;
    assert(!peer_surface_readers(&a, 2) && peer_graphics.blockers == 32);
    fuse ^= 1;
    peer_graphics.blockers = 0;
    packet.pipe[2][2] = 1;
    assert(!peer_surface_readers(&a, 2) && peer_graphics.blockers == 1);
    puts("PASS surface guard epoch, four PTE pins, six route samples, fuse drift and competing sprite");
}
