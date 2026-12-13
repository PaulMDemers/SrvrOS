/* Driver-local address reservation. Original GGTT entries are untouched. */
#include <srvros/intel_bdw_vm.h>
#include <srvros/intel_bdw_private_frame.h>
_Static_assert(BDW_VM_FRAME_PAGES==BDW_PRIVATE_PAGES,"Air frame and fetch tail");
#include <srvros/intel_bdw_ggtt.h>
#include <srvros/scanout_space.h>
#define PEER_RENDER_PTE (0x800000u + BDW_RENDER_FIRST*8u)
_Static_assert(PEER_RENDER_PTE==0x880000 && BDW_RENDER_PAGES==32,"Air RCS leaf");
static struct {
    bool selected, drained, started, verified, closing, scrubbed, released;
    uint64_t begin, end, serial, descriptor;
    unsigned checks, captured, planned, inspections, pairs, fault;
    uint64_t originals[BDW_RENDER_PAGES];
    struct intel_bdw_ggtt_page entries[24];
    struct scanout_interval range;
    struct bdw_render_config config;
    struct bdw_vm vm;
    struct bdw_vm_pin pin;
    uint64_t page_serial, frame_serial, upper_serial;
    const struct scanout_interval *upper;
    const uint64_t *front_aliases;
    uint64_t display_ptes[BDW_PRIVATE_PAGES];
    unsigned display_pages;
    bool vm_started, table_pinned;
    void *base;
} peer_rcs;

static const struct scanout_space_range render_space = {BDW_RENDER_FIRST,BDW_RENDER_PAGES};

/* This global reservation is a software exclusion, never a transfer of
 * firmware's translations. The parent owns it through final panel checks. */
static bool peer_rcs_upper(const struct scanout_interval *r,uint64_t serial)
{
    return r && serial && r->serial==serial && !r->firmware && !r->lender &&
        !r->sealed && r->address_pages==1048576 &&
        scanout_interval_held(r,0xc0000000,0xb0000000,0x10000000,0x2200000,
            (struct scanout_space_range){0xffa00000u/4096,BDW_PRIVATE_PAGES});
}

static bool peer_rcs_held(void)
{
    const struct scanout_interval *r=&peer_rcs.range;
    return peer_rcs.selected && peer_rcs.serial && !peer_rcs.released &&
        peer_rcs_upper(peer_rcs.upper,peer_rcs.upper_serial) &&
        r->serial == peer_rcs.serial && r->driver == &peer_rcs && !r->firmware &&
        !r->lender && !r->sealed && r->address_pages == 1048576 &&
        scanout_interval_held(r,0xc0000000,0xb0000000,0x10000000,0x2200000,render_space);
}

static bool peer_rcs_claim(const struct scanout_interval *upper,const uint64_t *originals)
{
    if (!peer_rcs.selected || peer_rcs.serial || !originals || !upper ||
        !peer_rcs_upper(upper,upper->serial) ||
        !scanout_interval_claim_driver_gpu_only(&peer_rcs.range,&peer_rcs,
            0xc0000000,0xb0000000,0x10000000,0x2200000,0x800000,render_space)) return false;
    peer_rcs.upper=upper;
    peer_rcs.upper_serial=upper->serial;
    peer_rcs.front_aliases=originals;
    peer_rcs.serial = peer_rcs.range.serial;
    return peer_rcs_held();
}

static bool peer_rcs_release(void)
{
    if (!peer_rcs_held() || peer_rcs.fault || (peer_rcs.vm_started && (!peer_rcs.scrubbed ||
        peer_rcs.vm.state!=BDW_VM_CLOSED))) return false;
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
        /* Preserve all page tables and the private result outside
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

/* Audit the sparse reservation at admission, after preparation, after
 * drawing and after scrub. Keep the eight holes in the comparison.
 * Observing the firmware aliases cannot transfer them to a writer. */
static bool peer_rcs_inspect(unsigned pass,void *ctx,bool (*held)(void *),
                             bool (*match)(void *,uint32_t,uint64_t))
{
    if (!ctx || !held || !match || pass>=4 || peer_rcs.fault ||
        pass!=peer_rcs.inspections || peer_rcs.pairs!=pass*BDW_RENDER_PAGES ||
        !peer_rcs.table_pinned || !peer_rcs_held()) return false;
    peer_rcs.fault=1;
    if (peer_rcs.captured!=BDW_RENDER_PAGES ||
        (pass==0 ? peer_rcs.started : !peer_rcs.verified || !peer_rcs_bindings(true)) ||
        (pass==3 ? !peer_rcs.scrubbed || peer_rcs.vm.state!=BDW_VM_CLOSED :
                   peer_rcs.closing || peer_rcs.vm_started)) return false;
    for (unsigned i=0;i<BDW_RENDER_PAGES;++i) {
        peer_rcs.fault=i+2;
        if (!(i%8) && (!held(ctx) || !peer_rcs_held())) return false;
        if (peer_rcs.originals[i]!=0x8c001001ull ||
            !match(ctx,PEER_RENDER_PTE+8*i,peer_rcs.originals[i])) return false;
        ++peer_rcs.pairs;
    }
    peer_rcs.fault=34;
    if (!held(ctx) || !peer_rcs_held() || !peer_rcs.table_pinned) return false;
    ++peer_rcs.inspections;
    peer_rcs.fault=0;
    return true;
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

/* Share the pinned, verified contiguous frame with the display planner.
 * Neither a placement nor a private GPU VA is a live scanout mapping. */
static bool peer_rcs_place(uint64_t first)
{
    struct bdw_vm *v=&peer_rcs.vm;
    if (!peer_rcs_held() || peer_rcs.display_pages || v->mapping.pages!=BDW_PRIVATE_PAGES ||
        v->state!=BDW_VM_BOUND || v->mapping.serial!=peer_rcs.frame_serial ||
        peer_rcs.pin.vm!=v || peer_rcs.pin.serial!=peer_rcs.frame_serial) return false;
    const struct scanout_transfer_manifest m={
        .mmio=peer_rcs.upper->mmio,.aperture=peer_rcs.upper->aperture,
        .aperture_bytes=peer_rcs.upper->aperture_bytes,.fence_end=peer_rcs.upper->fence_end,
        .first=peer_rcs.upper->pages.first,.pages=BDW_PRIVATE_PAGES,.original=peer_rcs.front_aliases,
    };
    for (unsigned i=0;i<BDW_PRIVATE_PAGES;++i) {
        struct intel_bdw_ggtt_page p;
        if (!(i%64) && (!v->held(v->ctx) || !peer_rcs_held())) return false;
        if (!intel_bdw_ggtt_plan_gpu_entry(&m,1048576,m.first+i,first+i*4096ull,&p) ||
            p.original!=0x8c001001ull || p.replacement!=(v->frame+i*4096ull+1) ||
            p.mmio_offset!=0xffd000u+i*8 || p.gpu_address!=0xffa00000ull+i*4096ull) return false;
        peer_rcs.display_ptes[i]=p.replacement;
    }
    uint64_t pa;
    if (!intel_bdw_vm_translate(v,&peer_rcs.pin,BDW_VM_FRAME,&pa) || pa!=first ||
        !peer_rcs_held()) return false;
    peer_rcs.display_pages=BDW_PRIVATE_PAGES;
    return true;
}

/* One private address space per boot owner. The descriptor is never
 * submitted. The draw lease has ended and CPU verification already includes
 * the complete padded frame. No permission to touch the display GGTT follows. */
static bool peer_rcs_mapping(unsigned pages,uint64_t *serial)
{
    struct bdw_vm *vm=&peer_rcs.vm;
    struct bdw_vm_pin *p=&peer_rcs.pin;
    uint64_t first,last;
    unsigned tail=pages*4096-1;
    return peer_rcs_held() && intel_bdw_vm_bind(vm,pages,serial) &&
        intel_bdw_vm_pin(vm,*serial,p) &&
        intel_bdw_vm_translate(vm,p,BDW_VM_FRAME,&first) && first==vm->frame &&
        intel_bdw_vm_translate(vm,p,BDW_VM_FRAME+tail,&last) && last==first+tail &&
        (pages==1 || peer_rcs_place(first)) &&
        intel_bdw_vm_unpin(vm,p) && intel_bdw_vm_unbind(vm,*serial) && peer_rcs_held();
}

static bool peer_rcs_private_vm(void *ctx,void *base,uint64_t frame,bool (*held)(void *),
                                bool (*flush)(void *,uint32_t))
{
    if (peer_rcs.vm_started || !peer_rcs.verified || !peer_rcs.closing || !peer_rcs_held() ||
        peer_rcs.base!=base || peer_rcs.config.marker!=peer_rcs.serial) return false;
    peer_rcs.vm_started=true;
    return intel_bdw_vm_open(&peer_rcs.vm,&peer_rcs.config,peer_rcs.descriptor,base,
               frame,ctx,held,flush) &&
        peer_rcs_mapping(1,&peer_rcs.page_serial) &&
        peer_rcs_mapping(BDW_PRIVATE_PAGES,&peer_rcs.frame_serial) &&
        peer_rcs.page_serial!=peer_rcs.frame_serial && intel_bdw_vm_close(&peer_rcs.vm) &&
        peer_rcs.vm.stores==2*(BDW_PRIVATE_PAGES+1) && peer_rcs_held();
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
    if (!peer_rcs_private_vm(ctx,base,dma-BDW_PRIVATE_PAGES*4096ull,held,flush)) return false;
    volatile uint32_t *words = base;
    for (unsigned i=0; i<BDW_RENDER_BYTES/4; ++i) words[i]=0;
    if (!peer_rcs_sync(ctx,base,held,flush)) return false;
    for (unsigned i=0; i<BDW_RENDER_BYTES/4; ++i) if (words[i]) return false;
    if (!held(ctx) || !peer_rcs_held()) return false;
    peer_rcs.scrubbed = true;
    return true;
}
