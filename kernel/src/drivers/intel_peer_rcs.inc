/* Driver-local address reservation. Original GGTT entries are untouched. */
#include <srvros/intel_bdw_render.h>
#include <srvros/intel_bdw_ggtt.h>
#include <srvros/scanout_space.h>
static struct {
    bool selected, drained, started, verified, closing, scrubbed, released;
    uint64_t begin, end, serial, descriptor;
    unsigned checks, captured, planned;
    uint64_t originals[BDW_RENDER_PAGES];
    struct intel_bdw_ggtt_page entries[24];
    struct scanout_interval range;
    struct bdw_render_config config;
    void *base;
} peer_rcs;

static const struct scanout_space_range render_space = {BDW_RENDER_FIRST,BDW_RENDER_PAGES};

static bool peer_rcs_held(void)
{
    const struct scanout_interval *r=&peer_rcs.range;
    return peer_rcs.selected && peer_rcs.serial && !peer_rcs.released &&
        r->serial == peer_rcs.serial && r->driver == &peer_rcs && !r->firmware &&
        !r->lender && !r->sealed && r->address_pages == 1048576 &&
        scanout_interval_held(r,0xc0000000,0xb0000000,0x10000000,0x2200000,render_space);
}

static bool peer_rcs_claim(void)
{
    if (!peer_rcs.selected || peer_rcs.serial ||
        !scanout_interval_claim_driver_gpu_only(&peer_rcs.range,&peer_rcs,
            0xc0000000,0xb0000000,0x10000000,0x2200000,0x800000,render_space)) return false;
    peer_rcs.serial = peer_rcs.range.serial;
    return peer_rcs_held();
}

static bool peer_rcs_release(void)
{
    if (!peer_rcs_held()) return false;
    scanout_interval_release(&peer_rcs.range);
    peer_rcs.released = !peer_rcs_held();
    return peer_rcs.released;
}

/* Save exact inherited words during the full GGTT census. A reservation
 * never grants permission to replace the original front-buffer aliases. */
static bool peer_rcs_capture(uint32_t index, uint64_t pte)
{
    unsigned offset = index-BDW_RENDER_FIRST;
    if (offset >= BDW_RENDER_PAGES) return true;
    if (!peer_rcs_held() || offset != peer_rcs.captured || pte != 0x8c001001ull) return false;
    peer_rcs.originals[peer_rcs.captured++] = pte;
    return true;
}

static bool peer_rcs_bindings(bool verify)
{
    const struct scanout_transfer_manifest m = {
        .mmio=0xc0000000, .aperture=0xb0000000, .aperture_bytes=0x10000000,
        .fence_end=0x2200000, .first=BDW_RENDER_FIRST, .pages=BDW_RENDER_PAGES,
        .original=peer_rcs.originals,
    };
    if (!peer_rcs_held() || peer_rcs.captured != m.pages ||
        peer_rcs.planned != (verify ? 24u : 0u)) return false;
    unsigned count=0;
    for (unsigned i=0; i<m.pages; ++i) {
        if (m.original[i] != 0x8c001001ull) return false;
        /* Preserve the padding, page tables and private result outside
         * the set of global mappings. */
        if (i==2 || i==3 || i>=26) continue;
        struct intel_bdw_ggtt_page page;
        if (count>=24 || !intel_bdw_ggtt_plan_gpu_entry(&m,1048576,m.first+i,
            peer_rcs.config.physical+4096ull*i,&page)) return false;
        struct intel_bdw_ggtt_page *saved=&peer_rcs.entries[count++];
        if (!verify) *saved=page;
        if (saved->index!=page.index || saved->physical!=page.physical ||
            saved->original!=page.original || saved->replacement!=page.replacement ||
            saved->gpu_address!=page.gpu_address || saved->mmio_offset!=page.mmio_offset)
            return false;
    }
    peer_rcs.planned=count;
    return count==24;
}

static bool peer_rcs_sync(void *ctx, void *base, bool (*held)(void *),
                          bool (*flush)(void *, uint32_t))
{
    return peer_rcs_held() && held(ctx) && flush(base,BDW_RENDER_BYTES) &&
        held(ctx) && peer_rcs_held();
}

static bool peer_rcs_stage(void *ctx, void *base, uint64_t dma, bool (*held)(void *),
                           bool (*flush)(void *, uint32_t))
{
    if (!peer_rcs.drained || peer_rcs.started || !held || !flush || !peer_rcs_held() ||
        !held(ctx) || !peer_rcs_held()) return false;
    peer_rcs.started = true;
    peer_rcs.base = base;
    peer_rcs.config = (struct bdw_render_config){.physical=dma,.marker=peer_rcs.serial,
        .first=peer_rcs.range.pages.first,.context_id=1};
    if (!peer_rcs_bindings(false) || !intel_bdw_render_build(&peer_rcs.config,base,&peer_rcs.descriptor) ||
        !peer_rcs_sync(ctx,base,held,flush) ||
        !intel_bdw_render_verify(&peer_rcs.config,base,peer_rcs.descriptor) ||
        !held(ctx) || !peer_rcs_held()) return false;
    peer_rcs.verified = true;
    return true;
}

/* Check again after CPU drawing. No engine has seen these addresses.
 * An interrupted trial leaves the DMA allocation pinned for this boot. */
static bool peer_rcs_finish(void *ctx, void *base, uint64_t dma, bool (*held)(void *),
                            bool (*flush)(void *, uint32_t))
{
    if (!peer_rcs.verified || peer_rcs.closing || !held || !flush ||
        peer_rcs.base != base || peer_rcs.config.physical != dma ||
        peer_rcs.config.marker != peer_rcs.serial || !peer_rcs_held()) return false;
    peer_rcs.closing = true;
    if (!peer_rcs_bindings(true) || !peer_rcs_sync(ctx,base,held,flush) ||
        !intel_bdw_render_verify(&peer_rcs.config,base,peer_rcs.descriptor) ||
        !held(ctx) || !peer_rcs_held()) return false;
    volatile uint32_t *words = base;
    for (unsigned i=0; i<BDW_RENDER_BYTES/4; ++i) words[i]=0;
    if (!peer_rcs_sync(ctx,base,held,flush)) return false;
    for (unsigned i=0; i<BDW_RENDER_BYTES/4; ++i) if (words[i]) return false;
    if (!held(ctx) || !peer_rcs_held()) return false;
    peer_rcs.scrubbed = true;
    return true;
}
