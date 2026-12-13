/* Air7,2 only. All mutations are to a private simulation vector. No MMIO
 * writer, transfer token, or address from this rehearsal is exported. */
#include <srvros/intel_bdw_ggtt.h>
_Static_assert(PEER_UPPER_FIRST == 1047040 && BDW_PRIVATE_PAGES == 1484 &&
    PEER_UPPER_FIRST + BDW_PRIVATE_PAGES <= PEER_ROUTE_COUNT, "Air upper image");

static struct {
    bool selected;
    unsigned samples, fault, planned, restored;
    uint64_t base, mask, remap, limit, image, hash;
    uint64_t original[BDW_PRIVATE_PAGES];
    volatile uint64_t simulation[BDW_PRIVATE_PAGES];
} peer_plan;

static bool peer_plan_pair(const struct pci_device *host, unsigned offset, uint64_t *value)
{
    uint32_t high = pci_read_config32(host, offset + 4);
    uint32_t low = pci_read_config32(host, offset);
    *value = ((uint64_t)high << 32) | low;
    return high == pci_read_config32(host, offset + 4);
}

/* Intel 330835-003 sections 2.14, 3.1.19-20 and 3.1.30-31.
 * VCm bypasses translation. Require both ME lock/enable bits and both
 * remap locks. The remap limit encodes the last inclusive MiB. */
static bool peer_plan_sample(unsigned phase)
{
    const struct pci_device *host = pci_device_at(0);
    if (phase >= 6 || phase != peer_plan.samples || peer_plan.fault) return false;
    peer_plan.fault = phase + 1;
    if (!host || host->bus || host->device || host->function ||
        pci_read_config32(host, 0) != 0x16048086 ||
        !peer_plan_pair(host, 0x70, &peer_plan.base) ||
        !peer_plan_pair(host, 0x78, &peer_plan.mask) ||
        !peer_plan_pair(host, 0x90, &peer_plan.remap) ||
        !peer_plan_pair(host, 0x98, &peer_plan.limit) ||
        peer_plan.base != 0x1ff000000ull || peer_plan.mask != 0x7fff000c00ull ||
        peer_plan.remap != 0x1ff000001ull || peer_plan.limit != 0x26ef00001ull)
        return false;
    peer_plan.fault = 0;
    ++peer_plan.samples;
    return true;
}

static bool peer_plan_run(void *ctx, uint64_t image, bool (*held)(void *))
{
    if (!image || image % 4096 || image > 0x8b800000ull - BDW_PRIVATE_PAGES * 4096ull ||
        peer_plan.image || peer_plan.samples != 5 || peer_plan.fault || !held(ctx)) return false;
    peer_plan.image = image;
    const struct scanout_transfer_manifest m = {
        .mmio = 0xc0000000, .aperture = 0xb0000000, .aperture_bytes = 0x10000000,
        .fence_end = 0x2200000, .first = PEER_UPPER_FIRST, .pages = BDW_PRIVATE_PAGES,
        .original = peer_plan.original,
    };
    for (unsigned i = 0; i < m.pages; ++i) {
        if (m.original[i] != PEER_ROUTE_FIRST) return false;
        peer_plan.simulation[i] = m.original[i];
    }
    for (unsigned i = 0; i < m.pages; ++i) {
        struct intel_bdw_ggtt_page page;
        const uint64_t address = image + i * 4096ull;
        if ((!(i % 64) && !held(ctx)) ||
            !intel_bdw_ggtt_plan_gpu_entry(&m, PEER_ROUTE_COUNT, m.first+i, address, &page) ||
            page.original != PEER_ROUTE_FIRST || page.original != peer_plan.simulation[i] ||
            page.index != m.first+i || page.physical != address || page.replacement != address+1 ||
            page.mmio_offset != 0xffd000u+i*8 || page.gpu_address != 0xffa00000ull+i*4096ull)
            return false;
        peer_plan.simulation[i] = page.replacement;
        ++peer_plan.planned;
    }
    uint64_t hash = 14695981039346656037ull;
    for (unsigned i = 0; i < m.pages; ++i) {
        if (!(i % 64) && !held(ctx)) return false;
        const uint64_t word = peer_plan.simulation[i];
        if (word != image + i * 4096ull + 1) return false;
        hash = (hash ^ word) * 1099511628211ull;
    }
    for (unsigned n = m.pages; n; --n) {
        unsigned i = n-1;
        if ((!(i % 64) && !held(ctx)) || m.original[i] != PEER_ROUTE_FIRST ||
            peer_plan.simulation[i] != image + i * 4096ull + 1) return false;
        peer_plan.simulation[i] = m.original[i];
        ++peer_plan.restored;
    }
    for (unsigned i = 0; i < m.pages; ++i)
        if (peer_plan.simulation[i] != PEER_ROUTE_FIRST) return false;
    if (!held(ctx)) return false;
    peer_plan.hash = hash;
    return true;
}

static void peer_plan_report(void)
{
    console_printf("intel-peer-plan: v=1 samples=%u fault=%u base=%x mask=%x remap=%x limit=%x image=%x planned=%u restored=%u hash=%x stores=0 authority=none\n",
        (uint64_t)peer_plan.samples, (uint64_t)peer_plan.fault, peer_plan.base, peer_plan.mask,
        peer_plan.remap, peer_plan.limit, peer_plan.image, (uint64_t)peer_plan.planned,
        (uint64_t)peer_plan.restored, peer_plan.hash);
}
