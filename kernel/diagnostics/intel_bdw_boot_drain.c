#include <srvros/intel_bdw_boot_drain.h>
#include <srvros/intel_bdw_edp_baseline.h>
#include <srvros/intel_bdw_existing_flip.h>
#include <srvros/intel_bdw_traffic.h>
#include <srvros/intel_dma_observe.h>
#include <stddef.h>

/* A failed in-fence observation keeps its pin and denies a second attempt.
 * Its descriptor never enters the scanout interval registry. */
static bool interval_held(const struct bdw_boot_drain *d)
{
    const struct bdw_boot_page_binding *b = &d->binding;
    if (d->object != d || !display_access_pinned(&b->display)) return false;
    if (d->fenced) {
        const struct scanout_interval *i = &d->interval;
        const void *owner = d->writer ? (const void *)d->writer : (const void *)d;
        return (!d->writer || (&d->writer->drain == d && d->writer->boot_gate == d->boot_gate)) &&
            scanout_boot_gate_held(owner, d->boot_gate) && !i->serial && !i->driver && !i->lender && !i->firmware &&
            i->mmio == b->mmio && i->aperture == b->aperture && i->aperture_bytes == b->aperture_bytes &&
            i->fence_end == b->fence_end && i->address_pages == b->aperture_bytes / 4096 &&
            i->pages.first == BDW_EDP_FENCED_SLOT && i->pages.pages == BDW_EDP_BACKING_PAGES &&
            i->pages.first == d->target_pages.first && i->pages.pages == d->target_pages.pages &&
            scanout_interval_boot_framebuffer_matches(b->mmio, b->aperture, b->aperture_bytes, b->fence_end);
    }
    const struct scanout_interval *lender = d->driver_range ? d->driver_range : d->firmware_range;
    return d->interval.serial == d->loan_serial && d->interval.lender == lender && !d->interval.firmware &&
           d->interval.driver == (d->driver_range ? b->driver : NULL) &&
           (b->index < b->aperture_bytes / 4096 ||
            (d->driver_range && d->driver_range->address_pages == BDW_BOOT_GGTT_ENTRIES &&
             d->interval.address_pages == BDW_BOOT_GGTT_ENTRIES)) &&
           scanout_interval_held(&d->interval, b->mmio, b->aperture, b->aperture_bytes,
                                 b->fence_end, d->target_pages) &&
           (!lender || (lender->serial == d->lender_serial && !lender->lender &&
             lender->firmware == (lender == d->firmware_range) &&
             lender->driver == (d->driver_range ? b->driver : NULL) &&
             scanout_interval_held(lender, b->mmio, b->aperture, b->aperture_bytes, b->fence_end, d->lender_pages)));
}

static bool tick(struct bdw_boot_drain *d)
{
    if (!interval_held(d)) return false;
    uint64_t at = d->io.now(d->io.ctx);
    uint64_t phase = d->state == BDW_DRAIN_RELEASING ? d->release_begin : d->begin;
    if (!at || at < d->last || (phase && at - phase > BDW_TRAFFIC_BLOCK_US) || !interval_held(d)) return false;
    if (!d->begin) d->begin = at;
    d->last = at;
    return true;
}

static bool authorized(struct bdw_boot_drain *d)
{
    if (!d->io.parent(d->io.ctx, &d->binding) ||
        (d->framebuffer_bytes && !d->io.alias_owned(d->io.ctx,&d->binding,d->driver_range,
                                                   d->framebuffer_bytes,d->permanent_alias)) ||
        (d->original_backing && !d->io.surface_owned(d->io.ctx,&d->binding,&d->interval,d->original_backing)))
        return false;
    uint64_t active = d->io.held(d->io.ctx);
    return active == (d->state == BDW_DRAIN_WAITING ? d->ticket : 0) && interval_held(d) &&
        (!d->firmware_generation ||
         (d->io.firmware_generation(d->io.ctx,&d->binding,&d->interval) == d->firmware_generation &&
          d->io.proxy_generation(d->io.ctx,&d->binding,&d->interval) == d->proxy_generation &&
          d->io.peer_generation(d->io.ctx,&d->binding,&d->interval) == d->peer_generation &&
          (!d->fenced || d->io.peer_root(d->io.ctx,INTEL_DMA_AIR_PEER_UNIT,&d->binding,&d->interval) == d->peer_root) &&
          interval_held(d)));
}

static bool sample_guard(struct bdw_boot_drain *d)
{
    return tick(d) && authorized(d) && tick(d) && authorized(d);
}

static bool guarded_read(struct bdw_boot_drain *d, uint32_t reg, uint32_t *word)
{
    /* This lifetime issues no reset. A foreign reset may produce the same
     * engine acknowledgements or leave the WiDi reply temporarily closed. */
    return d->io.read(d->io.ctx, reg, word) && *word != UINT32_MAX &&
           (reg != 0x40d0 || !(*word & 0xff00u)) && sample_guard(d);
}

static bool sample(void *ctx, uint32_t reg, uint32_t *word)
{
    return sample_guard(ctx) && guarded_read(ctx, reg, word);
}

static bool originals_live(struct bdw_boot_drain *d, uint64_t expected)
{
    const struct bdw_boot_page_binding *b = &d->binding;
    uint32_t control, programmed, live;
    uint64_t pte;
    return sample(d, 0x70180, &control) && sample(d, 0x7019c, &programmed) && sample(d, 0x701ac, &live) &&
           control == b->plane && (programmed & ~8u) == b->surface && live == b->surface &&
           d->io.read_pte(d->io.ctx, b->index, &pte) && pte == expected && sample_guard(d);
}

static bool surface_vector(struct bdw_boot_drain *d, uint32_t first, uint32_t pages, uint64_t backing)
{
    for (uint32_t page = 0; page < pages; ++page) {
        if (page % 64 == 0 && !sample_guard(d)) return false;
        uint64_t pte;
        if (!d->io.read_pte(d->io.ctx, first + page, &pte) || pte != ((backing + 4096ull * page) | 1))
            return false;
    }
    return sample_guard(d);
}

static bool surface_geometry(struct bdw_boot_drain *d)
{
    uint32_t stride, size, tile;
    return sample(d, 0x70188, &stride) && stride == 6144 &&
           sample(d, 0x6001c, &size) && size == 0x059f0383 &&
           sample(d, 0x701a4, &tile) && !tile;
}

static bool surface_fence(struct bdw_boot_drain *d)
{
    if (!d->fenced) return true;
    for (unsigned i = 0; i < 32; ++i) {
        uint32_t low, high;
        const uint32_t reg = 0x100000 + 8 * i;
        if (!sample(d, reg, &low) || !sample(d, reg + 4, &high) ||
            low != (i ? 0u : 1u) || high != (i ? 0u : 0x021ff02fu)) return false;
    }
    return true;
}

static bool surface_live(struct bdw_boot_drain *d)
{
    if (!d->original_backing) return true;
    return surface_geometry(d) && surface_fence(d) &&
           surface_vector(d, 0, BDW_EDP_BACKING_PAGES, d->original_backing) &&
           surface_vector(d, d->target_pages.first, d->target_pages.pages, d->binding.original & ~4095ull) &&
           surface_fence(d) && surface_geometry(d) && originals_live(d, d->binding.original);
}

static bool select_bank(void *ctx, uint32_t from, uint32_t to)
{
    struct bdw_boot_drain *d = ctx;
    if (!sample_guard(d)) return false;
    enum intel_gt_write result = d->io.select_l3(d->io.ctx, from, to);
    if (result == GT_WRITE_NONE) return false;
    ++d->l3_selector_writes;
    uint32_t observed;
    if (result != GT_WRITE_DONE || !sample(d, 0xfdc, &observed) || observed != to) {
        d->l3_selector_retained = true;
        return false;
    }
    return true;
}

static bool check_l3_policy(struct bdw_boot_drain *d, struct bdw_traffic_sample *traffic)
{
    uint32_t original, current;
    if (!sample(d, 0xfdc, &original)) return false;
    unsigned writes = d->l3_selector_writes;
    bool covered = intel_bdw_traffic_l3_policy(traffic, select_bank);
    bool restored = !d->l3_selector_retained && sample(d, 0xfdc, &current) && current == original;
    if (!restored && d->l3_selector_writes != writes) d->l3_selector_retained = true;
    if (!covered || !restored) return false;
    ++d->l3_policy_checks;
    return true;
}

static bool wait_for_drain(struct bdw_boot_drain *d, bool peer_pending, struct bdw_boot_bind *bind)
{
    struct bdw_traffic_sample traffic = {.ctx=d, .read=sample, .l3_after_engines=true};
    for (unsigned n = 0; n < GT_ACCESS_POLL_CAP; ++n) {
        bool drained;
        ++d->polls;
        if (!intel_bdw_traffic_poll(&traffic, &drained)) return false;
        d->engine_acks = traffic.engine_ack;
        d->l3_ack = traffic.l3_ack;
        if (peer_pending && traffic.l3_closed_low) {
            if (!d->io.peer_writes_retired(d->io.ctx, &d->binding, &d->interval, d->ticket) ||
                (bind && bind->confirm_destinations &&
                 (!sample_guard(d) || !bind->confirm_destinations(bind->page_io.ctx,d))) ||
                !sample_guard(d) || !intel_bdw_traffic_peer_completed(&traffic)) return false;
            peer_pending = false;
            continue;
        }
        if (drained)
            return !peer_pending && intel_bdw_traffic_still_blocked(d, sample) && check_l3_policy(d, &traffic) &&
                   originals_live(d,d->binding.original) &&
                   intel_bdw_traffic_still_blocked(d, sample) &&
                   d->last > d->requested_at;
        d->io.pause(d->io.ctx);
    }
    return false;
}

static bool wait_for_return(struct bdw_boot_drain *d, uint64_t expected)
{
    struct bdw_traffic_sample traffic = {.ctx=d, .read=sample};
    for (unsigned n = 0; n < GT_ACCESS_POLL_CAP; ++n) {
        bool reopened;
        ++d->return_polls;
        if (!bdw_traffic_reopened(&traffic, &reopened)) return false;
        if (reopened) return originals_live(d,expected) && surface_live(d) && intel_bdw_traffic_open(&traffic) &&
                             d->last > d->release_begin;
        d->io.pause(d->io.ctx);
    }
    return false;
}

static bool finish(struct bdw_boot_drain *d, unsigned state)
{
    if (state != BDW_DRAIN_RETAINED) {
        if (((d->loan_serial || d->fenced) && !interval_held(d)) || !display_access_unpin(&d->binding.display))
            state = BDW_DRAIN_RETAINED;
        else if (d->fenced) {
            if (!d->writer && !scanout_boot_gate_leave(d, d->boot_gate)) state = BDW_DRAIN_RETAINED;
        }
        else if (d->loan_serial)
            scanout_interval_release(&d->interval);
    }
    d->state = state;
    return state == BDW_DRAIN_RETURNED;
}

/* Only for consecutive reads within one still-blocked packet. The
 * opening guard or previous read already completed a double check.
 * Refresh the clock and ownership once more before each access. */
static bool packet_read(void *ctx, uint32_t reg, uint32_t *word)
{
    return tick(ctx) && authorized(ctx) && guarded_read(ctx, reg, word);
}

static bool held_for_page(struct bdw_boot_bind *b)
{
    struct bdw_boot_drain *d = &b->hold;
    return d->state == BDW_DRAIN_WAITING && d->engine_acks == 31u && d->l3_ack &&
           d->l3_policy_checks == 2 && !d->l3_selector_retained &&
           sample_guard(d) && intel_bdw_traffic_still_blocked(d,packet_read);
}

static bool page_proof(void *context, const struct bdw_boot_page_source *source, struct bdw_boot_page_proof *proof)
{
    struct bdw_boot_bind *b = context;
    return held_for_page(b) && b->page_io.prove(b->page_io.ctx,source,proof) && held_for_page(b);
}

static uint64_t page_now(void *context)
{
    struct bdw_boot_bind *b = context;
    return sample_guard(&b->hold) ? b->hold.last : 0;
}

static bool page_pte(void *context, uint32_t offset, uint64_t *word)
{
    struct bdw_boot_bind *b = context;
    return b->page_io.read_pte(b->page_io.ctx,offset,word);
}

static bool page_write_ready(struct bdw_boot_bind *b)
{
    /* The final powered read checks the owner after its clock. Check the
     * original deadline again before accessing the write or posting path. */
    return held_for_page(b) && tick(&b->hold);
}

static enum intel_gt_write page_exchange(void *context, uint32_t offset, uint64_t before, uint64_t after)
{
    struct bdw_boot_bind *b = context;
    return page_write_ready(b) ? b->page_io.exchange(b->page_io.ctx,offset,before,after) : GT_WRITE_NONE;
}

static enum intel_gt_write page_invalidate(void *context)
{
    struct bdw_boot_bind *b = context;
    return page_write_ready(b) ? b->page_io.invalidate(b->page_io.ctx) : GT_WRITE_NONE;
}

static bool page_post_invalidate(void *context)
{
    struct bdw_boot_bind *b = context;
    return page_write_ready(b) && b->page_io.post_invalidate(b->page_io.ctx);
}

static bool page_aperture(void *context, uint64_t address, uint64_t words[2])
{
    struct bdw_boot_bind *b = context;
    return b->page_io.read_aperture(b->page_io.ctx,address,words);
}

static bool page_gpu(void *context, uint64_t address, uint64_t words[2])
{
    struct bdw_boot_bind *b = context;
    return page_write_ready(b) && b->page_io.read_gpu(b->page_io.ctx,address,words) && page_write_ready(b);
}

static bool page_peers_retired(void *context, const struct bdw_boot_page_source *source,
                              const struct scanout_interval *loan)
{
    struct bdw_boot_bind *b = context;
    return loan == &b->hold.interval && b->page_io.peer_writes_retired(b->page_io.ctx,source,loan);
}

static bool bind_pages(struct bdw_boot_bind *b)
{
    const struct bdw_boot_page_io io = {
        b,page_proof,page_now,page_pte,page_exchange,page_invalidate,page_post_invalidate,page_aperture,
        page_peers_retired,b->page_io.read_gpu ? page_gpu : NULL,
    };
    const struct scanout_interval *loan = &b->hold.interval;
    bool needs_seed = b->hold.driver_range && !b->private_source.inherited_backing;
    return (!needs_seed || intel_bdw_boot_page_in_loan(&b->seed,&b->scratch_source,&io,loan,true)) &&
           intel_bdw_boot_page_in_loan(&b->page,&b->private_source,&io,loan,false);
}

static bool run(struct bdw_boot_drain *d, const struct bdw_boot_page_binding *b,
                const struct scanout_interval *driver_range, uint64_t framebuffer_bytes,
                const struct bdw_boot_drain_io *io,
                struct bdw_boot_bind *bind, const struct scanout_interval *firmware_range,
                uint64_t original_backing, const struct bdw_boot_peer_handoff *peer,
                const struct bdw_fenced_flip *writer)
{
    bool needs_empty = driver_range && !framebuffer_bytes;
    /* The page provider's admission and per-access checks cannot order an
     * earlier peer write ahead of this ticket's L3 flush. */
    bool needs_peer_completion = bind || framebuffer_bytes || original_backing;
    const bool fenced = peer != NULL;
    const uint64_t early_peer_generation = fenced ? peer->generation : 0;
    bool upper = b && b->index >= b->aperture_bytes / 4096;
    if (!d || d->object || !b || !b->driver || !b->epoch || !b->root || (b->root & 4095u) ||
        !(b->plane & (1u << 31)) || (b->plane & (1u << 9)) || (b->surface & 4095u) || b->surface >= b->fence_end ||
        (needs_empty ? b->original != 0 : !(b->original & 1u) || b->original == UINT64_MAX) ||
        !io || !io->ctx || !io->parent || !io->now ||
        !io->pause || !io->read || !io->read_pte || !io->select_l3 || !io->request || !io->held || !io->release ||
        (framebuffer_bytes && !io->alias_owned) ||
        (upper && (!driver_range || !framebuffer_bytes || driver_range->address_pages != BDW_BOOT_GGTT_ENTRIES)) ||
        (needs_peer_completion && (!io->peer_writes_retired || !io->firmware_generation ||
                                   !io->proxy_generation || !io->peer_generation)) ||
        (fenced && (!io->peer_root || peer->unit != INTEL_DMA_AIR_PEER_UNIT ||
                    !intel_dma_ordinary_low_page(peer->root) || !early_peer_generation)) ||
        !scanout_interval_boot_framebuffer_matches(b->mmio, b->aperture, b->aperture_bytes, b->fence_end)) return false;
    if (writer) {
        if (!fenced || d != &writer->drain || !writer->generation ||
            writer->stage != BDW_EXISTING_VALIDATE || !display_access_pinned(&writer->display) ||
            writer->display.owner != b->display.owner || writer->display.epoch != b->display.epoch ||
            !scanout_boot_gate_held(writer,writer->boot_gate)) return false;
        d->writer = writer;
        d->boot_gate = writer->boot_gate;
    } else if (fenced) {
        d->boot_gate = scanout_boot_gate_enter(d, b->mmio, b->aperture, b->aperture_bytes, b->fence_end);
        if (!d->boot_gate) return false;
    }
    d->object = d;
    d->binding = *b;
    d->io = *io;
    d->state = BDW_DRAIN_ADMITTING;
    if (!display_access_pin(&b->display)) {
        if (fenced && !writer) scanout_boot_gate_leave(d, d->boot_gate);
        d->state = BDW_DRAIN_REFUSED;
        return false;
    }
    const struct scanout_space_range target = {b->index,
        fenced ? BDW_EDP_BACKING_PAGES : original_backing ? BDW_EXISTING_PAGES : 1};
    if (fenced) {
        d->interval = (struct scanout_interval){.mmio=b->mmio,.aperture=b->aperture,
            .aperture_bytes=b->aperture_bytes,.fence_end=b->fence_end,.pages=target,
            .address_pages=b->aperture_bytes / 4096};
        d->fenced = true;
        d->peer_root = peer->root;
    } else {
        bool claimed = driver_range ?
            scanout_interval_borrow_driver(&d->interval,driver_range,b->driver,target) :
            firmware_range ? scanout_interval_borrow(&d->interval,firmware_range,b->mmio,b->aperture,
                                                     b->aperture_bytes,b->fence_end,target) :
            scanout_interval_claim(&d->interval,b->mmio,b->aperture,b->aperture_bytes,b->fence_end,target);
        if (!claimed) return finish(d, BDW_DRAIN_REFUSED);
    }
    d->target_pages = target;
    d->loan_serial = d->interval.serial;
    d->driver_range = driver_range;
    d->firmware_range = firmware_range;
    d->framebuffer_bytes = framebuffer_bytes;
    d->original_backing = original_backing;
    d->permanent_alias = bind && bind->scratch_source.inherited_bytes;
    if (d->interval.lender) {
        d->lender_pages = d->interval.lender->pages;
        d->lender_serial = d->interval.lender->serial;
    }
    if (needs_peer_completion) {
        if (!tick(d)) return finish(d, BDW_DRAIN_REFUSED);
        d->firmware_generation = d->io.firmware_generation(d->io.ctx,&d->binding,&d->interval);
        d->proxy_generation = d->io.proxy_generation(d->io.ctx,&d->binding,&d->interval);
        d->peer_generation = d->io.peer_generation(d->io.ctx,&d->binding,&d->interval);
        if (!d->firmware_generation || !d->proxy_generation || !d->peer_generation ||
            (fenced && d->peer_generation != early_peer_generation) || !tick(d))
            return finish(d, BDW_DRAIN_REFUSED);
    }

    /* Refuse an undrained peer path before requesting the GPU traffic hold. */
    if (bind) {
        const struct bdw_boot_page_source *source = bind->scratch_source.object ?
            &bind->scratch_source : &bind->private_source;
        if (!tick(d) || !page_peers_retired(bind,source,&d->interval) || !tick(d))
            return finish(d, BDW_DRAIN_REFUSED);
    }

    struct bdw_traffic_sample traffic = {.ctx=d, .read=sample};
    uint64_t expected = d->binding.original;
    if (!originals_live(d,expected) || !intel_bdw_traffic_open(&traffic)) return finish(d, BDW_DRAIN_REFUSED);
    if (!surface_live(d) || !check_l3_policy(d, &traffic) ||
        !originals_live(d, expected) || !intel_bdw_traffic_open(&traffic))
        return finish(d, d->l3_selector_retained ? BDW_DRAIN_RETAINED : BDW_DRAIN_REFUSED);
    if (!(needs_peer_completion ? sample_guard(d) : tick(d))) return finish(d, BDW_DRAIN_REFUSED);
    d->requested_at = d->last;
    enum intel_gt_write result = d->io.request(d->io.ctx, &d->ticket);
    if (result == GT_WRITE_NONE && !d->ticket && originals_live(d,expected) &&
        surface_live(d) && intel_bdw_traffic_open(&traffic))
        return finish(d, BDW_DRAIN_REFUSED);
    if (result != GT_WRITE_DONE || !d->ticket) return finish(d, BDW_DRAIN_RETAINED);
    d->state = BDW_DRAIN_WAITING;
    if (!wait_for_drain(d, needs_peer_completion, bind)) return finish(d, BDW_DRAIN_RETAINED);
    if (bind) {
        if (!bind_pages(bind)) return finish(d, BDW_DRAIN_RETAINED);
        if (bind->seed.state == BDW_PAGE_SEEDED) expected = bind->seed.entry.replacement;
    }
    if (needs_peer_completion) {
        /* Verify the final mapping (including a newly seeded scratch PTE)
         * or both surface vectors under the same hold after L3 completes.
         * Recheck the ticket and clock after the final provider callbacks
         * before crediting completion or releasing the hardware hold. */
        if (!originals_live(d, expected) || !surface_live(d) ||
            !(bind ? held_for_page(bind) : intel_bdw_traffic_still_blocked(d, sample)) ||
            !sample_guard(d) ||
            !tick(d) || !authorized(d))
            return finish(d, BDW_DRAIN_RETAINED);
        d->peer_completion_seen = true;
    } else if (!tick(d)) return finish(d, BDW_DRAIN_RETAINED);
    d->release_begin = d->last;
    if (d->io.release(d->io.ctx, d->ticket) != GT_WRITE_DONE) return finish(d, BDW_DRAIN_RETAINED);
    d->state = BDW_DRAIN_RELEASING;
    return finish(d, wait_for_return(d,expected) ? BDW_DRAIN_RETURNED : BDW_DRAIN_RETAINED);
}

bool intel_bdw_boot_drain_run(struct bdw_boot_drain *d, const struct bdw_boot_page_binding *b,
                             const struct bdw_boot_drain_io *io)
{
    return run(d,b,NULL,0,io,NULL,NULL,0,NULL,NULL);
}

bool intel_bdw_boot_drain_run_driver(struct bdw_boot_drain *d, const struct bdw_boot_page_binding *b,
                                    const struct scanout_interval *driver_range, const struct bdw_boot_drain_io *io)
{
    return driver_range && run(d,b,driver_range,0,io,NULL,NULL,0,NULL,NULL);
}

static bool inherited_pte(const struct bdw_boot_page_binding *b, uint64_t first, uint64_t bytes)
{
    return b && first && !(first & 4095u) && first < 0x100000000ull &&
           bytes && !(bytes & 4095u) && bytes <= 0x100000000ull - first &&
           b->original == (first | 1u);
}

bool intel_bdw_boot_drain_run_inherited(struct bdw_boot_drain *d, const struct bdw_boot_page_binding *b,
                                       const struct scanout_interval *driver_range,
                                       uint64_t framebuffer_first, uint64_t framebuffer_bytes,
                                       const struct bdw_boot_drain_io *io)
{
    return driver_range && inherited_pte(b,framebuffer_first,framebuffer_bytes) &&
           run(d,b,driver_range,framebuffer_bytes,io,NULL,NULL,0,NULL,NULL);
}

bool intel_bdw_boot_drain_run_occupied(struct bdw_boot_drain *d, const struct bdw_boot_page_binding *b,
                                      const struct scanout_interval *firmware_range, const struct bdw_boot_drain_io *io)
{
    return firmware_range && run(d,b,NULL,0,io,NULL,firmware_range,0,NULL,NULL);
}

bool intel_bdw_boot_drain_run_surface(struct bdw_boot_drain *d, const struct bdw_boot_page_binding *b,
                                     const struct scanout_interval *firmware_range, uint64_t original_backing,
                                     const struct bdw_boot_drain_io *io)
{
    return firmware_range && b && io && io->surface_owned &&
           b->index == BDW_EXISTING_SLOT && b->original == (BDW_EXISTING_PHYSICAL | 1) &&
           b->plane == 0xd8000400 && !b->surface &&
           b->aperture == 0xb0000000 && b->fence_end == 0x2200000 &&
           original_backing && !(original_backing & 4095) &&
           original_backing <= BDW_EXISTING_PHYSICAL - BDW_EDP_BACKING_PAGES * 4096ull &&
           run(d,b,NULL,0,io,NULL,firmware_range,original_backing,NULL,NULL);
}

static bool run_fenced(const struct bdw_fenced_flip *writer, struct bdw_boot_drain *d, const struct bdw_boot_page_binding *b,
                                    uint64_t original_backing, const struct bdw_boot_peer_handoff *peer,
                                    const struct bdw_boot_drain_io *io)
{
    return b && peer && io && io->surface_owned && b->index == BDW_EDP_FENCED_SLOT &&
           b->plane == 0xd8000400 && !b->surface && b->mmio == 0xc0000000 &&
           b->aperture == 0xb0000000 && b->aperture_bytes == 0x10000000 && b->fence_end == BDW_EDP_FENCE_END &&
           original_backing == 0x8c001000ull && b->original == ((original_backing + BDW_EDP_FENCED_BASE) | 1) &&
           run(d,b,NULL,0,io,NULL,NULL,original_backing,peer,writer);
}

bool intel_bdw_boot_drain_run_fenced(struct bdw_boot_drain *d, const struct bdw_boot_page_binding *b,
                                    uint64_t original_backing, const struct bdw_boot_peer_handoff *peer,
                                    const struct bdw_boot_drain_io *io)
{
    return run_fenced(NULL,d,b,original_backing,peer,io);
}

bool intel_bdw_fenced_flip_drain(struct bdw_fenced_flip *r, const struct bdw_fenced_flip_io *io)
{
    return r && io && run_fenced(r,&r->drain,&io->binding,0x8c001000ull,&io->peer,&io->traffic);
}

/* The short traffic ticket has ended. The writer owns the longer display
 * lifetime and enforces its own clock and PCI state. Recheck the original
 * providers, never a second handoff or the stopped traffic ticket. */
bool intel_bdw_fenced_flip_drained(const struct bdw_fenced_flip *r)
{
    if (!r || r->retained) return false;
    const struct bdw_boot_drain *d = &r->drain;
    const struct bdw_boot_page_binding *b = &d->binding;
    const struct scanout_interval *i = &d->interval;
    return d->writer == r && d->fenced && d->state == BDW_DRAIN_RETURNED &&
        d->ticket && d->engine_acks == 31 && d->peer_completion_seen && d->l3_ack &&
        d->l3_policy_checks == 2 && !d->l3_selector_retained &&
        d->firmware_generation && d->proxy_generation && d->peer_generation && d->peer_root &&
        interval_held(d) &&
        d->io.firmware_generation(d->io.ctx,b,i) == d->firmware_generation &&
        d->io.proxy_generation(d->io.ctx,b,i) == d->proxy_generation &&
        d->io.peer_generation(d->io.ctx,b,i) == d->peer_generation &&
        d->io.peer_root(d->io.ctx,INTEL_DMA_AIR_PEER_UNIT,b,i) == d->peer_root &&
        interval_held(d);
}

static bool bind_scratch(struct bdw_boot_bind *t, const struct bdw_boot_page_binding *b,
                          struct scanout_interval *range, uint64_t framebuffer_first,
                          uint64_t framebuffer_bytes, uint64_t private_frame, const uint64_t private_marker[2],
                          const struct bdw_boot_drain_io *io, const struct bdw_boot_page_io *page_io)
{
    if (!t || t->hold.object || t->seed.object || t->page.object || !b || !range ||
        b->index >= b->aperture_bytes / 4096 ||
        range->sealed || range->pages.first != b->index || range->pages.pages != 1 ||
        !intel_dma_ordinary_low_page(b->backing) || !intel_dma_ordinary_low_page(private_frame) ||
        private_frame == b->backing ||
        !private_marker || private_marker[0] == private_marker[1] || b->marker[0] == b->marker[1] ||
        (private_marker[0] == b->marker[0] && private_marker[1] == b->marker[1]) ||
        !page_io || !page_io->ctx || !page_io->prove || !page_io->read_pte || !page_io->exchange ||
        !page_io->invalidate || !page_io->post_invalidate || !page_io->read_aperture ||
        !page_io->peer_writes_retired ||
        (framebuffer_bytes && (!io || !io->alias_owned))) return false;
    t->page_io = *page_io;
    t->scratch_source = (struct bdw_boot_page_source){.object=&t->scratch_source,.binding=*b,
        .driver_range=range,.scratch=b->backing,.inherited_backing=framebuffer_first,.inherited_bytes=framebuffer_bytes};
    t->private_source = (struct bdw_boot_page_source){.object=&t->private_source,.binding=*b,
        .driver_range=range,.scratch=b->backing};
    t->private_source.binding.original = b->backing | 1u;
    t->private_source.binding.backing = private_frame;
    t->private_source.binding.marker[0] = private_marker[0];
    t->private_source.binding.marker[1] = private_marker[1];
    return run(&t->hold,b,range,framebuffer_bytes,io,t,NULL,0,NULL,NULL);
}

bool intel_bdw_boot_bind(struct bdw_boot_bind *t, const struct bdw_boot_page_binding *b,
                         struct scanout_interval *range, uint64_t private_frame, const uint64_t private_marker[2],
                         const struct bdw_boot_drain_io *io, const struct bdw_boot_page_io *page_io)
{
    return b && !b->original && bind_scratch(t,b,range,0,0,private_frame,private_marker,io,page_io);
}

bool intel_bdw_boot_bind_relinquished(struct bdw_boot_bind *t, const struct bdw_boot_page_binding *b,
                                      struct scanout_interval *range, uint64_t framebuffer_first,
                                      uint64_t framebuffer_bytes, uint64_t private_frame,
                                      const uint64_t private_marker[2], const struct bdw_boot_drain_io *io,
                                      const struct bdw_boot_page_io *page_io)
{
    if (!inherited_pte(b,framebuffer_first,framebuffer_bytes)) return false;
    uint64_t end = framebuffer_first + framebuffer_bytes;
    if ((b->backing >= framebuffer_first && b->backing < end) ||
        (private_frame >= framebuffer_first && private_frame < end)) return false;
    return bind_scratch(t,b,range,framebuffer_first,framebuffer_bytes,private_frame,private_marker,io,page_io);
}

static bool bind_occupied(struct bdw_boot_bind *t, const struct bdw_boot_page_binding *b,
                          struct scanout_interval *driver_range,
                          uint64_t framebuffer_first, uint64_t framebuffer_bytes,
                          const struct scanout_interval *firmware_range,
                          const struct bdw_boot_drain_io *io, const struct bdw_boot_page_io *page_io)
{
    if (!t || t->hold.object || t->seed.object || t->page.object || !b || (!driver_range && !firmware_range) ||
        !intel_dma_ordinary_low_page(b->backing) || !(b->original & 1u) ||
        b->original < 4096 || b->original >= 0x100000000ull ||
        b->backing == (b->original & ~4095ull) ||
        (driver_range && (!inherited_pte(b,framebuffer_first,framebuffer_bytes) ||
         (b->backing >= framebuffer_first && b->backing - framebuffer_first < framebuffer_bytes) ||
         !io || !io->alias_owned)) ||
        b->marker[0] == b->marker[1] || !page_io || !page_io->ctx || !page_io->prove ||
        !page_io->read_pte || !page_io->exchange || !page_io->invalidate || !page_io->post_invalidate ||
        !page_io->peer_writes_retired ||
        (b->index >= b->aperture_bytes / 4096 ? !page_io->read_gpu : !page_io->read_aperture))
        return false;
    t->page_io = *page_io;
    t->private_source = (struct bdw_boot_page_source){.object=&t->private_source,.binding=*b,
        .driver_range=driver_range,.firmware_range=firmware_range,
        .inherited_backing=framebuffer_first,.inherited_bytes=framebuffer_bytes};
    return run(&t->hold,b,driver_range,framebuffer_bytes,io,t,firmware_range,0,NULL,NULL);
}

bool intel_bdw_boot_bind_inherited(struct bdw_boot_bind *t, const struct bdw_boot_page_binding *b,
                                   struct scanout_interval *driver_range,
                                   uint64_t framebuffer_first, uint64_t framebuffer_bytes,
                                   const struct bdw_boot_drain_io *io, const struct bdw_boot_page_io *page_io)
{
    return driver_range && bind_occupied(t,b,driver_range,framebuffer_first,framebuffer_bytes,NULL,io,page_io);
}

bool intel_bdw_boot_bind_occupied(struct bdw_boot_bind *t, const struct bdw_boot_page_binding *b,
                                  const struct scanout_interval *firmware_range,
                                  const struct bdw_boot_drain_io *io, const struct bdw_boot_page_io *page_io)
{
    return bind_occupied(t,b,NULL,0,0,firmware_range,io,page_io);
}
