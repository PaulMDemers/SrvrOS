#include <srvros/intel_bdw_ggtt.h>

const uint32_t intel_bdw_submission_ports[BDW_SUBMISSION_PORT_COUNT]={
 0x2000,0x12000,0x1c000,0x1a000,0x22000,0x14000,0x6e000,0x65000
};

/* The Air's Broadwell host addresses 39 bits. PTE attributes and ignored
 * high bits do not distinguish physical aliases. */
#define BDW_PTE_ADDRESS_MASK 0x0000007ffffff000ull

void intel_bdw_ggtt_observe_span(struct intel_bdw_ggtt_span *span, uint32_t index, uint64_t pte)
{
    const uint32_t offset = index - span->first;
    if (offset < span->pages) {
        span->matches += pte == ((span->physical + (uint64_t)offset * 4096) | 1);
        return;
    }
    const uint64_t target = pte & BDW_PTE_ADDRESS_MASK;
    if ((pte & 1) && target - span->physical < (uint64_t)span->pages * 4096)
        ++span->aliases;
}

/* Broadwell PRM Vol5 pp7,44-45; Linux v6.12 gen8_ggtt_pte_encode.
 * GTTMMADR+8MiB is the modification aperture. Gen8 entries are 64 bits.
 * Native callers always require low 32-bit backing. Physical limits and the
 * GPU address-space size are independent, even for a 4 GiB GGTT. */
static bool plan_entry(const struct scanout_transfer_manifest *m, uint32_t index,
                       uint64_t physical, uint64_t physical_limit, uint64_t address_bytes,
                       struct intel_bdw_ggtt_page *out)
{
    if (!m || !out || !m->original || !m->pages || m->pages > SCANOUT_TRANSFER_PAGES ||
        index < m->first || index - m->first >= m->pages ||
        !physical || (physical & 4095) || physical >= physical_limit ||
        !m->aperture_bytes || m->aperture_bytes > 0x100000000ull ||
        m->fence_begin >= m->fence_end || m->fence_end > m->aperture_bytes)
        return false;

    uint64_t begin = (uint64_t)m->first * 4096;
    uint64_t end = begin + (uint64_t)m->pages * 4096;
    if (end > address_bytes || (begin < m->fence_end && m->fence_begin < end))
        return false;
    uintptr_t vector = (uintptr_t)m->original, output = (uintptr_t)out;
    uintptr_t manifest = (uintptr_t)m;
    uintptr_t bytes = m->pages * sizeof(*m->original);
    if (vector > UINTPTR_MAX - bytes || output > UINTPTR_MAX - sizeof(*out) ||
        (output < vector + bytes && vector < output + sizeof(*out)) ||
        (output < manifest + sizeof(*m) && manifest < output + sizeof(*out)))
        return false;
    uint64_t original = m->original[index - m->first];
    if (original == UINT64_MAX)
        return false;

    *out = (struct intel_bdw_ggtt_page){
        .physical = physical, .gpu_address = (uint64_t)index * 4096,
        .original = original, .replacement = physical | 1,
        .index = index, .mmio_offset = 0x800000 + index * 8
    };
    return true;
}

bool intel_bdw_ggtt_plan_entry(const struct scanout_transfer_manifest *m,
                               uint32_t index, uint64_t physical,
                               struct intel_bdw_ggtt_page *out)
{
    return m && plan_entry(m, index, physical, 1ull<<32, m->aperture_bytes, out);
}

bool intel_bdw_ggtt_plan_gpu_entry(const struct scanout_transfer_manifest *m,
                                   uint32_t address_pages, uint32_t index,
                                   uint64_t physical, struct intel_bdw_ggtt_page *out)
{
    return m && address_pages <= 0x800000u / sizeof(uint64_t) &&
           (uint64_t)m->first * 4096 >= m->aperture_bytes &&
           plan_entry(m, index, physical, 1ull<<32, (uint64_t)address_pages * 4096, out);
}

static bool ggtt_clear(uint32_t slots, uint64_t physical_limit, uint64_t physical, uint32_t pages, void *ctx,
                       bool (*held)(void *), bool (*read)(void *, uint32_t, uint64_t *))
{
    if (!slots || !physical || physical % 4096 ||
        physical >= physical_limit || !pages ||
        (uint64_t)pages * 4096 > physical_limit - physical || !held || !read)
        return false;

    const uint64_t end = physical + (uint64_t)pages * 4096;
    for (uint32_t index = 0; index < slots; ++index) {
        if (!(index % (4096 / sizeof(uint64_t))) && !held(ctx)) return false;
        uint64_t pte;
        if (!read(ctx, index, &pte) || pte == UINT64_MAX) return false;
        /* Air Broadwell host width is 39 bits. Ignore attributes and bits
         * outside that width when checking for a possible alias. */
        const uint64_t target = pte & BDW_PTE_ADDRESS_MASK;
        if ((pte & 1) && target >= physical && target < end) return false;
    }
    return held(ctx);
}

bool intel_bdw_ggtt_aperture_clear(uint64_t aperture_bytes, uint64_t physical, uint32_t pages,
                                  void *ctx, bool (*held)(void *),
                                  bool (*read)(void *, uint32_t, uint64_t *))
{
    return aperture_bytes <= SCANOUT_SPACE_PAGES * 4096ull && !(aperture_bytes % 4096) &&
           ggtt_clear(aperture_bytes / 4096, 1ull<<32, physical, pages, ctx, held, read);
}

bool intel_bdw_ggtt_table_clear(uint64_t ggtt_bytes, uint64_t physical, uint32_t pages,
                               void *ctx, bool (*held)(void *),
                               bool (*read)(void *, uint32_t, uint64_t *))
{
    return ggtt_bytes == 0x800000 && ggtt_clear(ggtt_bytes / sizeof(uint64_t), 1ull<<32, physical, pages, ctx, held, read);
}

#ifdef SRVROS_PRO121_DESKTOP_MODEL
/* Model the address bits in the Pro private RAM rehearsal. The present
 * marker is synthetic. No change to the normal 32-bit entry points. */
bool intel_bdw_model_pro121_entry(const struct scanout_transfer_manifest *m,
                                  uint32_t index, uint64_t physical, struct intel_bdw_ggtt_page *out)
{
    return m && m->pages == 4160 && m->aperture_bytes == 0x10000000 &&
           m->first >= m->aperture_bytes / 4096 && !(m->first % 64) &&
           physical >= (1ull<<32) &&
           plan_entry(m, index, physical, 1ull<<39, (1ull<<32)-4096, out);
}

bool intel_bdw_model_pro121_clear(uint64_t ggtt_bytes, uint64_t physical, uint32_t pages,
                                  void *ctx, bool (*held)(void *),
                                  bool (*read)(void *, uint32_t, uint64_t *))
{
    return ggtt_bytes == 0x800000 && physical >= (1ull<<32) &&
           ggtt_clear(ggtt_bytes / sizeof(uint64_t), 1ull<<39, physical, pages, ctx, held, read);
}
#endif

bool intel_bdw_ggtt_page_plan(const struct scanout_transfer_manifest *m,
                            uint64_t physical,struct intel_bdw_ggtt_page *out) {
    return m && m->pages == 1 && intel_bdw_ggtt_plan_entry(m, m->first, physical, out);
}

enum intel_gt_write intel_bdw_ggtt_exchange(volatile uint64_t *pte,
                                            uint64_t expected, uint64_t replacement)
{
    if (!pte || ((uintptr_t)pte & 7) || expected == replacement ||
        expected == UINT64_MAX || replacement == UINT64_MAX || *pte != expected)
        return GT_WRITE_NONE;
    /* MMIO does not support a locked compare-exchange. Exclusion is held
     * by the caller and there is no callback between comparison and store. */
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    *pte = replacement;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    return *pte == replacement ? GT_WRITE_DONE : GT_WRITE_UNCERTAIN;
}
