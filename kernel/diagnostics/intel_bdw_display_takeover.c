#include <srvros/intel_bdw_display_takeover.h>
#include <srvros/intel_dma_observe.h>

#define BDW_TAKEOVER_GGTT_BYTES (BDW_BOOT_GGTT_ENTRIES * sizeof(uint64_t))

struct takeover_attempt {
    struct bdw_display_takeover *result;
    const struct bdw_display_takeover_io *io;
    struct display_access_token display;
    bool probe, gpu_only;
    uint32_t offset, index, address_pages;
    uint64_t original, parent_serial, loan_serial, root, epoch;
    uint64_t framebuffer, framebuffer_bytes;
    const void *driver, *backing;
};

static bool overlaps_backing(const struct bdw_edp_source_image *image, uint64_t frame)
{
    return frame >= image->backing_physical && frame - image->backing_physical < image->mapped_bytes;
}

static bool reservation_held(const struct takeover_attempt *a)
{
    const struct bdw_display_takeover *t = a->result;
    const struct bdw_boot_page_binding *b = &t->seed_source.binding;
    const struct scanout_interval *parent = &t->driver_range, *loan = &t->recovery_loan;
    const struct scanout_space_range slot = {a->index,1};
    return a->parent_serial && parent->serial == a->parent_serial && parent->driver == a->driver &&
        parent->address_pages == a->address_pages &&
        !parent->lender && !parent->firmware &&
        scanout_interval_held(parent,b->mmio,b->aperture,b->aperture_bytes,b->fence_end,slot) &&
        (!a->loan_serial || (loan->serial == a->loan_serial && loan->lender == parent &&
          loan->driver == a->driver && loan->address_pages == a->address_pages && !loan->firmware &&
          scanout_interval_held(loan,b->mmio,b->aperture,b->aperture_bytes,b->fence_end,slot)));
}

static bool range_owned(const struct takeover_attempt *a, const struct bdw_edp_source_image *image)
{
    const struct bdw_display_takeover *t = a->result;
    const struct bdw_boot_page_binding *b = &t->seed_source.binding;
    const struct bdw_edp_source_io *d = &a->io->display;

    return display_access_held(&a->display) && d->held(d->context,image) &&
        display_access_held(&a->display) && t->seed_source.object == &t->seed_source &&
        image->backing == a->backing && image->backing_physical == a->framebuffer &&
        image->mapped_bytes == a->framebuffer_bytes &&
        b->original == a->original && b->driver == a->driver && b->root == a->root &&
        b->index == a->index && b->epoch == a->epoch && b->display.owner == a->display.owner &&
        b->display.epoch == a->display.epoch &&
        (!t->driver_range.sealed || (!a->probe && t->driver_range.seed_verified &&
                                    t->seed.state == BDW_PAGE_SEEDED)) &&
        a->loan_serial && reservation_held(a) &&
        t->reset.stage == BDW_FLR_COMPLETE && t->reset.reset_issued && !t->reset.retained &&
        t->reset.engine_acks == 31 && t->reset.peer_completion && t->reset.l3_ack && t->reset.traffic_blocked;
}

static bool probe_scope(struct takeover_attempt *a, const struct bdw_edp_source_image *image, bool restored)
{
    struct bdw_display_takeover *t = a->result;
    if (!range_owned(a,image) ||
        (a->gpu_only && (a->io->ggtt_bytes(a->io->display.context,image,&t->reset) != BDW_TAKEOVER_GGTT_BYTES ||
                        !range_owned(a,image))) ||
        !a->io->observe_scope(a->io->display.context,image,&t->reset,&t->seed_source,&t->recovery_loan,restored))
        return false;
    t->probe[restored].scoped = true;
    return range_owned(a,image);
}

static bool probe_sample(struct takeover_attempt *a, const struct bdw_edp_source_image *image, bool restored)
{
    struct bdw_display_takeover_sample *s = &a->result->probe[restored];
    const struct bdw_boot_page_io *io = &a->io->page;
    s->begin = io->now(io->ctx);
    if (!s->begin || (restored && s->begin < a->result->probe[0].end) ||
        !probe_scope(a,image,restored)) return false;
    uint64_t at = io->now(io->ctx);
    if (at < s->begin || at - s->begin >= SCANOUT_PUBLISH_DEADLINE_US || !range_owned(a,image))
        return false;
    s->read = io->read_pte(io->ctx,a->offset,&s->pte);
    bool scoped = probe_scope(a,image,restored);
    s->end = io->now(io->ctx);
    s->complete = s->read && scoped && range_owned(a,image) && s->pte == a->original &&
        s->end > at && s->end - s->begin <= SCANOUT_PUBLISH_DEADLINE_US;
    return s->complete;
}

static bool reserve_range(struct takeover_attempt *a, const struct bdw_edp_source_image *image,
                          const struct bdw_flr_pci_image *pci, const struct intel_vtd_drain_binding *drain)
{
    struct bdw_display_takeover *t = a->result;
    const struct bdw_edp_source_io *d = &a->io->display;
    struct bdw_display_takeover_grant grant = {0};
    if (!a->io->range(d->context,image,&t->reset,&grant) || !display_access_held(&a->display) ||
        !d->held(d->context,image)) return false;
    const struct bdw_boot_page_binding *b = &grant.binding;
    if (b->driver != drain->owner || b->root != drain->root || b->epoch <= drain->epoch ||
        b->mmio != (pci->bar[0] & ~15u) || b->aperture != (pci->bar[2] & ~15u) ||
        b->display.owner != a->display.owner || b->display.epoch != a->display.epoch || b->surface ||
        (b->original && b->original != (image->backing_physical | 1)))
        return false;
    const bool gpu_only = b->index >= b->aperture_bytes / 4096;
    if (gpu_only && (!a->probe || b->index >= BDW_BOOT_GGTT_ENTRIES || !a->io->ggtt_bytes ||
                     a->io->ggtt_bytes(d->context,image,&t->reset) != BDW_TAKEOVER_GGTT_BYTES ||
                     !display_access_held(&a->display) || !d->held(d->context,image))) return false;
    if (!a->probe && (b->backing != grant.scratch || !intel_dma_ordinary_low_page(grant.scratch) ||
        !intel_dma_ordinary_low_page(grant.private_backing) || grant.private_backing == grant.scratch ||
        overlaps_backing(image,grant.scratch) || overlaps_backing(image,grant.private_backing) ||
        b->marker[0] == b->marker[1] || grant.private_marker[0] == grant.private_marker[1] ||
        (grant.private_marker[0] == b->marker[0] && grant.private_marker[1] == b->marker[1])))
        return false;

    struct scanout_interval *parent = &t->driver_range;
    struct scanout_space_range slot = {b->index, 1};
    struct scanout_transfer_manifest manifest = {.first=b->index,.pages=1,.original=&b->original,
        .aperture_bytes=b->aperture_bytes,.fence_end=b->fence_end};
    struct intel_bdw_ggtt_page page;
    if (!a->probe && !intel_bdw_ggtt_page_plan(&manifest,grant.scratch,&page)) return false;
    bool claimed = gpu_only ?
        scanout_interval_claim_driver_gpu_only(parent,b->driver,b->mmio,b->aperture,b->aperture_bytes,
                                               b->fence_end,BDW_TAKEOVER_GGTT_BYTES,slot) :
        scanout_interval_claim_driver(parent,b->driver,b->mmio,b->aperture,b->aperture_bytes,b->fence_end,slot);
    if (!claimed) return false;

    a->parent_serial = parent->serial;
    a->address_pages = parent->address_pages;
    a->gpu_only = gpu_only;
    a->index = b->index;
    a->driver = b->driver;
    t->seed_source = (struct bdw_boot_page_source){.binding=*b,.driver_range=parent,.scratch=grant.scratch};
    if (!scanout_interval_borrow_driver(&t->recovery_loan,parent,b->driver,slot)) return false;
    t->seed_source.object = &t->seed_source;
    if (b->original) {
        t->seed_source.inherited_backing = image->backing_physical;
        t->seed_source.inherited_bytes = image->mapped_bytes;
    }
    /* The parent reservation bounds the Gen8 index in either path. */
    a->offset = a->probe ? 0x800000u + 8u * b->index : page.mmio_offset;
    a->original = b->original;
    a->loan_serial = t->recovery_loan.serial;
    a->root = b->root;
    a->epoch = b->epoch;
    if (a->probe) return true;
    t->private_source = (struct bdw_boot_page_source){.object=&t->private_source,.binding=*b,
        .driver_range=parent,.scratch=grant.scratch};
    t->private_source.binding.original = grant.scratch | 1;
    t->private_source.binding.backing = grant.private_backing;
    t->private_source.binding.marker[0] = grant.private_marker[0];
    t->private_source.binding.marker[1] = grant.private_marker[1];
    return true;
}

static enum bdw_edp_dark_result take_while_dark(void *opaque, const struct bdw_edp_source_image *image)
{
    struct takeover_attempt *a = opaque;
    struct bdw_display_takeover *t = a->result;
    const struct bdw_edp_source_io *d = &a->io->display;
    struct bdw_display_takeover_reset reset = {0};
    if (!display_access_held(&a->display) || !d->held(d->context,image)) return BDW_EDP_DARK_REFUSED;
    bool prepared = a->io->prepare_reset(d->context,image,&t->reset,&reset);
    if (!display_access_held(&a->display) || !d->held(d->context,image)) return BDW_EDP_DARK_REFUSED;
    if (!prepared) return BDW_EDP_DARK_UNCHANGED;
    const struct bdw_flr_pci_image pci = reset.pci;
    reset.io.peer_writes_retired = a->io->peer_writes_retired;
    if (!intel_bdw_flr(&reset.io,&pci,reset.drain,&t->reset)) {
        const struct bdw_flr_report *r = &t->reset;
        return r->retained || r->block_issued || r->reset_issued || r->stores ?
            BDW_EDP_DARK_REFUSED : BDW_EDP_DARK_UNCHANGED;
    }
    const struct intel_vtd_drain_binding drained = reset.drain->result->binding;
    if (!display_access_held(&a->display) || !a->io->recover(d->context,image,&t->reset) ||
        !display_access_held(&a->display) || !d->held(d->context,image))
        return BDW_EDP_DARK_REFUSED;
    if (reserve_range(a,image,&pci,&drained))
        (void)probe_sample(a,image,false);
    return display_access_held(&a->display) && d->held(d->context,image) ?
        BDW_EDP_DARK_RESET_RECOVERED : BDW_EDP_DARK_REFUSED;
}

static bool finish(struct takeover_attempt *a, enum bdw_display_takeover_state state)
{
    if (state != BDW_TAKEOVER_RETAINED) {
        if ((a->parent_serial && !reservation_held(a)) || !display_access_unpin(&a->display))
            state = BDW_TAKEOVER_RETAINED;
        else if (a->parent_serial) {
            if (a->loan_serial) scanout_interval_release(&a->result->recovery_loan);
            scanout_interval_release(&a->result->driver_range);
        }
    }
    a->result->state = state;
    return state == BDW_TAKEOVER_READY || state == BDW_TAKEOVER_PROBED;
}

static bool run_takeover(struct bdw_display_takeover *t, const struct display_access_token *display,
                         const struct bdw_display_takeover_io *io, const struct bdw_edp_source_image *image,
                         const struct bdw_edp_baseline_report *reference, bool probe)
{
    if (!t || t->object || !image || !image->backing_physical || (image->backing_physical & 4095) ||
        image->mapped_bytes > UINT64_MAX - image->backing_physical ||
        !io || !io->prepare_reset || !io->peer_writes_retired || !io->recover || !io->range ||
        !io->display.held || !io->observe_scope ||
        !io->page.ctx || !io->page.now || !io->page.read_pte ||
        (!probe && (!io->page.prove || !io->page.exchange || !io->page.invalidate ||
                    !io->page.post_invalidate || !io->page.read_aperture || !io->page.peer_writes_retired)) ||
        !display_access_pin(display)) return false;
    t->object = t;
    t->state = BDW_TAKEOVER_RUNNING;
    struct takeover_attempt a = {.result=t,.io=io,.display=*display,.probe=probe,
        .framebuffer=image->backing_physical,.framebuffer_bytes=image->mapped_bytes,.backing=image->backing};
    if (!intel_bdw_edp_source_cycle(&io->display,image,reference,take_while_dark,&a,&t->cycle))
        return finish(&a,t->cycle.retained ? BDW_TAKEOVER_RETAINED : BDW_TAKEOVER_REFUSED);
    if (t->cycle.dark_result != BDW_EDP_DARK_RESET_RECOVERED || !t->seed_source.object)
        return finish(&a,BDW_TAKEOVER_REFUSED);
    if (!t->probe[0].complete)
        return finish(&a,t->probe[0].scoped ? BDW_TAKEOVER_RETAINED : BDW_TAKEOVER_REFUSED);
    if (!probe_sample(&a,image,true))
        return finish(&a,BDW_TAKEOVER_RETAINED);
    if (probe) return finish(&a,BDW_TAKEOVER_PROBED);
    /* Keep the same loan across both transactions and all provider callbacks. */
    if (!intel_bdw_boot_page_in_loan(&t->seed,&t->seed_source,&io->page,&t->recovery_loan,true))
        return finish(&a,t->seed.state == BDW_PAGE_RETAINED ? BDW_TAKEOVER_RETAINED : BDW_TAKEOVER_REFUSED);
    /* Scratch is already visible to the GPU. Even a refused second admission
     * must keep the outer page loan, backing and display pin attached. */
    if (!probe_scope(&a,image,true) ||
        !intel_bdw_boot_page_in_loan(&t->page,&t->private_source,&io->page,&t->recovery_loan,false) ||
        !probe_scope(&a,image,true))
        return finish(&a,BDW_TAKEOVER_RETAINED);
    return finish(&a,BDW_TAKEOVER_READY);
}

bool intel_bdw_display_takeover(struct bdw_display_takeover *t, const struct display_access_token *display,
                                const struct bdw_display_takeover_io *io,
                                const struct bdw_edp_source_image *image, const struct bdw_edp_baseline_report *reference)
{
    return run_takeover(t,display,io,image,reference,false);
}

bool intel_bdw_display_takeover_probe(struct bdw_display_takeover *t, const struct display_access_token *display,
                                      const struct bdw_display_takeover_io *io,
                                      const struct bdw_edp_source_image *image, const struct bdw_edp_baseline_report *reference)
{
    return run_takeover(t,display,io,image,reference,true);
}
