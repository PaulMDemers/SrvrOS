#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/intel_bdw_private_frame.h>

#define PEER_UPPER_FIRST 1047040u
#define PEER_ROUTE_COUNT 1048576u
#define PEER_ROUTE_FIRST 0x8c001001ull
struct pci_device { unsigned bus, device, function; };
static struct pci_device host;
static const struct pci_device *pci_device_at(unsigned index) { assert(!index); return &host; }
static unsigned reads, bad_read;
static uint32_t pci_read_config32(const struct pci_device *h, unsigned offset)
{
    assert(h == &host);
    const uint32_t regs[40] = {[0]=0x16048086, [28]=0xff000000, [29]=1,
        [30]=0xff000c00, [31]=0x7f, [36]=0xff000001, [37]=1, [38]=0x6ef00001, [39]=2};
    assert(offset < sizeof regs && !(offset % 4));
    return regs[offset/4] ^ (++reads == bad_read ? (offset == 0x78 ? 0x400u : 1u) : 0u);
}
#define console_printf(...) ((void)0)
#include "../kernel/src/drivers/intel_peer_plan.inc"

static unsigned checks, loss, drift;
static bool held(void *ctx)
{
    assert(!ctx);
    ++checks;
    if (drift && peer_plan.planned == BDW_PRIVATE_PAGES && !peer_plan.restored) {
        peer_plan.simulation[drift-1] ^= 4096;
        drift = 0;
    }
    return checks != loss;
}

static void prepare(void)
{
    memset(&peer_plan, 0, sizeof peer_plan);
    reads = checks = 0;
    for (unsigned i = 0; i < 5; ++i) assert(peer_plan_sample(i));
    for (unsigned i = 0; i < BDW_PRIVATE_PAGES; ++i) peer_plan.original[i] = PEER_ROUTE_FIRST;
}

int main(void)
{
    prepare();
    assert(peer_plan_run(NULL, 0x411000, held));
    unsigned total = checks;
    assert(peer_plan_sample(5) && !peer_plan_sample(6));
    assert(peer_plan.hash == 0x587901ced03ce401ull && peer_plan.restored == BDW_PRIVATE_PAGES);
    assert(!peer_plan_run(NULL, 0x411000, held));
    peer_plan_report();
    for (bad_read = 1; bad_read <= 78; ++bad_read) {
        memset(&peer_plan, 0, sizeof peer_plan);
        reads = 0;
        for (unsigned i = 0; i < 6; ++i)
            if (!peer_plan_sample(i)) break;
        assert(peer_plan.fault == (bad_read-1)/13+1);
    }
    bad_read = 0;
    for (loss = 1; loss <= total; ++loss) {
        prepare();
        assert(!peer_plan_run(NULL, 0x411000, held) && !peer_plan.hash);
    }
    loss = 0;
    for (unsigned i = 0; i < BDW_PRIVATE_PAGES; ++i) {
        prepare();
        peer_plan.original[i] ^= 1;
        assert(!peer_plan_run(NULL, 0x411000, held));
        prepare();
        drift = i+1;
        assert(!peer_plan_run(NULL, 0x411000, held));
    }
    prepare();
    assert(!peer_plan_run(NULL, 0, held) && !peer_plan_run(NULL, 1, held) &&
           !peer_plan_run(NULL, 0x8b7ff000, held) && !peer_plan_run(NULL, UINT64_MAX-4095, held));
    printf("PASS Air upper plan, 78 register faults, %u hold losses and 2968 mapping faults\n", total);
}
