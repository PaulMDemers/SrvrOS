#include <srvros/intel_bdw_boot_scanout.h>
#include <stddef.h>

enum boot_page_operation { BOOT_PAGE_LOAN, BOOT_PAGE_SEED_VACANT, BOOT_PAGE_SEED_ALIAS, BOOT_PAGE_BIND_ALIAS };

static bool same_binding(const struct bdw_boot_page_binding *a, const struct bdw_boot_page_binding *b)
{
    return a->driver == b->driver && a->epoch == b->epoch && a->root == b->root &&
           a->mmio == b->mmio && a->aperture == b->aperture && a->aperture_bytes == b->aperture_bytes &&
           a->fence_end == b->fence_end && a->display.owner == b->display.owner &&
           a->display.epoch == b->display.epoch && a->index == b->index && a->plane == b->plane &&
           a->surface == b->surface && a->original == b->original && a->backing == b->backing &&
           a->marker[0] == b->marker[0] && a->marker[1] == b->marker[1];
}

static bool live(const struct bdw_boot_page *p)
{
    return p && p->object == p && p->state == BDW_PAGE_RUNNING && p->source && p->source->object == p->source &&
           p->source->consumer == p && p->source->consumed && same_binding(&p->binding,&p->source->binding) &&
           p->source->driver_range == p->driver_range && p->source->firmware_range == p->firmware_range &&
           p->source->scratch == p->scratch && p->source->inherited_backing == p->inherited_backing &&
           p->source->inherited_bytes == p->inherited_bytes &&
           display_access_held(&p->binding.display);
}

bool intel_bdw_boot_page_loan_held(const struct bdw_boot_page *p)
{
    if (!live(p) || !p->loan_serial || !display_access_pinned(&p->binding.display)) return false;
    const struct bdw_boot_page_binding *b = &p->binding;
    const struct scanout_interval *loan = p->outer_loan ? p->outer_loan : &p->interval;
    const struct scanout_interval *lender = p->driver_range ? p->driver_range : p->firmware_range;
    const void *driver = p->driver_range ? b->driver : NULL;
    return loan->serial == p->loan_serial && loan->lender == lender && loan->driver == driver && !loan->firmware &&
           (p->entry.gpu_address < b->aperture_bytes ||
            (p->driver_range && loan->address_pages == BDW_BOOT_GGTT_ENTRIES &&
             p->driver_range->address_pages == BDW_BOOT_GGTT_ENTRIES)) &&
           (!lender || (lender->serial == p->lender_serial && !lender->lender && lender->driver == driver &&
             lender->firmware == (lender == p->firmware_range) && scanout_interval_held(lender,b->mmio,b->aperture,
                 b->aperture_bytes,b->fence_end,p->lender_pages))) &&
           scanout_interval_held(loan,b->mmio,b->aperture,b->aperture_bytes,
                                 b->fence_end,(struct scanout_space_range){b->index,1});
}

static uint64_t page_clock(void *context)
{
    struct bdw_boot_page *p = context;
    if (!live(p)) return 0;
    uint64_t at = p->io.now(p->io.ctx);
    if (!at || at < p->last || (p->begin && at - p->begin > SCANOUT_PUBLISH_DEADLINE_US) ||
        !live(p)) return 0;
    if (!p->begin) p->begin = at;
    p->last = at;
    return at;
}

static bool prove(struct bdw_boot_page *p, const struct scanout_interval *loan)
{
    struct bdw_boot_page_proof proof = {0};
    const struct bdw_boot_page_binding *b = &p->binding;
    uint64_t before = page_clock(p);
    if (!before || (loan && (!p->io.peer_writes_retired(p->io.ctx,p->source,loan) ||
                            !intel_bdw_boot_page_loan_held(p))) ||
        !p->io.prove(p->io.ctx,p->source,&proof)) return false;
    uint64_t after = page_clock(p);
    return after && proof.at >= before && proof.at <= after && proof.source == p->source &&
           proof.driver == b->driver && proof.epoch == b->epoch && proof.root == b->root &&
           proof.driver_range == p->driver_range && proof.firmware_range == p->firmware_range &&
           proof.scratch == p->scratch && proof.inherited_backing == p->inherited_backing &&
           proof.inherited_bytes == p->inherited_bytes &&
           proof.index == b->index && proof.rights == p->required_rights && proof.plane == b->plane &&
           (proof.programmed & ~8u) == b->surface && proof.live == b->surface;
}

bool intel_bdw_boot_page_access_live(struct bdw_boot_page *p)
{
    if (!intel_bdw_boot_page_loan_held(p)) return false;
    const struct scanout_interval *loan = p->outer_loan ? p->outer_loan : &p->interval;
    return prove(p,loan) && intel_bdw_boot_page_loan_held(p);
}

static bool guard(void *context)
{
    return intel_bdw_boot_page_access_live(context);
}

static bool readers_retired(void *context, const struct scanout_publication *publication)
{
    struct bdw_boot_page *page = context;
    return publication == &page->publication && guard(page);
}

static bool read_pte(void *context, uint32_t index, uint64_t *word)
{
    struct bdw_boot_page *p = context;
    return index == p->binding.index && guard(p) && p->io.read_pte(p->io.ctx,p->entry.mmio_offset,word) &&
           *word != UINT64_MAX && guard(p);
}

static enum intel_gt_write exchange_pte(struct bdw_boot_page *p, uint64_t expected, uint64_t replacement)
{
    if (p->store_pending || !guard(p)) return GT_WRITE_NONE;
    p->store_expected = expected;
    p->store_replacement = replacement;
    p->store_pending = true;
    enum intel_gt_write result = p->io.exchange(p->io.ctx,p->entry.mmio_offset,expected,replacement);
    p->store_pending = false;
    return result;
}

static bool write_pte(void *context, uint32_t index, uint64_t word)
{
    struct bdw_boot_page *p = context;
    if (index != p->binding.index) return false;
    uint64_t expected;
    if (!p->stores && p->publication.state == PUB_WRITING && word == p->entry.replacement)
        expected = p->entry.original;
    else if (p->stores == 1 && p->publication.state == PUB_RESTORING && word == p->entry.original)
        expected = p->entry.replacement;
    else return false;
    if (exchange_pte(p,expected,word) != GT_WRITE_DONE) return false;
    ++p->stores;
    return guard(p);
}

static bool read_translated(struct bdw_boot_page *p, uint64_t words[2])
{
    if (p->aperture_pending || !guard(p)) return false;
    p->aperture_pending = true;
    const uint64_t address = p->entry.gpu_address;
    bool sampled = address >= p->binding.aperture_bytes ? p->io.read_gpu(p->io.ctx,address,words) :
        p->io.read_aperture(p->io.ctx,p->binding.aperture + address,words);
    p->aperture_pending = false;
    if (!sampled) return false;
    ++p->apertures;
    return guard(p);
}

static bool pair_equal(const uint64_t a[2], const uint64_t b[2])
{
    return a[0] == b[0] && a[1] == b[1];
}

static bool invalidate_translation(struct bdw_boot_page *p)
{
    if (p->invalidate_step || p->stores != p->invalidations + 1 ||
        p->invalidation_writes != p->invalidations || !guard(p)) return false;
    p->invalidate_step = BDW_BOOT_INVALIDATE_ISSUE;
    p->invalidate_write = p->io.invalidate(p->io.ctx);
    p->invalidate_step = BDW_BOOT_INVALIDATE_IDLE;
    if (p->invalidate_write != GT_WRITE_DONE) return false;
    ++p->invalidation_writes;

    if (!guard(p)) return false;
    p->invalidate_step = BDW_BOOT_INVALIDATE_POST;
    bool posted = p->io.post_invalidate(p->io.ctx);
    p->invalidate_step = BDW_BOOT_INVALIDATE_IDLE;
    if (!posted) return false;
    ++p->invalidations;
    return guard(p);
}

static bool invalidate(void *context)
{
    struct bdw_boot_page *p = context;
    if (!invalidate_translation(p)) return false;
    /* Publication must see the actual translation change before it can
     * report success or retire the restored range. */
    uint64_t words[2];
    const uint64_t *expected = p->stores == 1 ? p->binding.marker : p->baseline;
    return read_translated(p,words) && pair_equal(words,expected);
}

static bool retained(struct bdw_boot_page *p)
{
    (void)scanout_space_quarantine(&p->space,&p->range);
    p->state = BDW_PAGE_RETAINED;
    return false;
}

static bool low_frame(uint64_t frame)
{
    return frame && !(frame & 4095) && frame < 0x100000000ull;
}

static bool begin_page(struct bdw_boot_page *p, struct bdw_boot_page_source *source,
                       const struct bdw_boot_page_io *io, const struct scanout_interval *loan,
                       enum boot_page_operation operation)
{
    if (!p || p->object || !source || source->object != source || source->consumer || source->consumed || !io ||
        !io->ctx || !io->prove || !io->now || !io->read_pte || !io->exchange || !io->invalidate ||
        !io->post_invalidate || !io->peer_writes_retired) return false;
    const struct bdw_boot_page_binding *b = &source->binding;
    if (!b->driver || !b->epoch || !b->root || (b->root & 4095) || b->aperture_bytes != 4096ull * SCANOUT_SPACE_PAGES ||
        !b->aperture || (b->aperture & (b->aperture_bytes - 1)) || b->aperture > UINT64_MAX - b->aperture_bytes ||
        !b->mmio || (b->mmio & 0xffffff) || !b->fence_end || (b->fence_end & 4095) ||
        !(b->plane & (1u << 31)) || (b->plane & (1u << 9)) || b->surface >= b->fence_end || (b->surface & 4095) ||
        b->marker[0] == b->marker[1] ||
        !scanout_interval_boot_framebuffer_matches(b->mmio,b->aperture,b->aperture_bytes,b->fence_end)) return false;
    const struct scanout_interval *owner = source->driver_range;
    const struct scanout_interval *firmware = source->firmware_range;
    bool gpu_only = b->index >= b->aperture_bytes / 4096;
    if (gpu_only ? operation != BOOT_PAGE_BIND_ALIAS || !owner || !loan || !io->read_gpu ||
                   owner->address_pages != BDW_BOOT_GGTT_ENTRIES || loan->address_pages != BDW_BOOT_GGTT_ENTRIES :
                   !io->read_aperture) return false;
    uint64_t scratch = source->scratch, inherited = source->inherited_backing;
    uint64_t inherited_bytes = source->inherited_bytes;
    uint64_t original_frame = scratch ? scratch : inherited;
    bool seed = operation == BOOT_PAGE_SEED_VACANT || operation == BOOT_PAGE_SEED_ALIAS;
    bool full_alias = operation == BOOT_PAGE_SEED_ALIAS || operation == BOOT_PAGE_BIND_ALIAS;
    if ((firmware && (owner || !loan || seed || full_alias)) ||
        ((inherited || inherited_bytes) && !full_alias)) return false;
    if (owner) {
        if ((owner->sealed && !owner->seed_verified) || !low_frame(original_frame) ||
            !scanout_interval_held(owner,b->mmio,b->aperture,b->aperture_bytes,b->fence_end,owner->pages)) return false;
    } else if (scratch || inherited) return false;
    if (loan && ((!owner && !firmware) || loan == &p->interval || loan->lender != (owner ? owner : firmware) ||
        loan->firmware || loan->driver != (owner ? b->driver : NULL) ||
        !scanout_interval_held(loan,b->mmio,b->aperture,b->aperture_bytes,b->fence_end,
                               (struct scanout_space_range){b->index,1}))) return false;
    if (full_alias &&
        (!owner || !low_frame(inherited) || !inherited_bytes || (inherited_bytes & 4095) ||
         inherited_bytes > 0x100000000ull-inherited ||
         (b->backing >= inherited && b->backing-inherited < inherited_bytes) ||
         b->original != (inherited | 1))) return false;
    if (seed) {
        if (!owner || owner->sealed || owner->pages.first != b->index || owner->pages.pages != 1 ||
            !scratch || b->backing != scratch) return false;
        if (!full_alias && (inherited || b->original)) return false;
    } else if (operation == BOOT_PAGE_BIND_ALIAS) {
        if (scratch) return false;
    } else if (!(b->original & 1) || (owner && b->original != (original_frame | 1))) return false;
    struct scanout_transfer_manifest m = {.first=b->index,.pages=1,.original=&b->original,
        .aperture_bytes=b->aperture_bytes,.fence_end=b->fence_end};
    struct intel_bdw_ggtt_page entry;
    bool planned = gpu_only ? intel_bdw_ggtt_plan_gpu_entry(&m,owner->address_pages,b->index,b->backing,&entry) :
        intel_bdw_ggtt_page_plan(&m,b->backing,&entry);
    if (!planned || entry.original == entry.replacement) return false;

    p->object = p;
    p->source = source;
    p->binding = *b;
    p->driver_range = owner;
    p->firmware_range = firmware;
    p->scratch = scratch;
    p->inherited_backing = inherited;
    p->inherited_bytes = inherited_bytes;
    p->io = *io;
    p->entry = entry;
    p->outer_loan = loan;
    p->required_rights = BDW_PAGE_REQUIRED;
    if (operation == BOOT_PAGE_SEED_ALIAS) p->required_rights |= BDW_PAGE_ALIAS_RELINQUISHED;
    if (operation == BOOT_PAGE_BIND_ALIAS) p->required_rights |= BDW_PAGE_ALIAS_RANGE_EXCLUSIVE;
    p->state = BDW_PAGE_RUNNING;
    source->consumed = true;
    source->consumer = p;
    b = &p->binding;
    if ((!owner && !firmware && !prove(p,NULL)) || !display_access_pin(&b->display)) goto refuse;
    struct scanout_space_range managed = {b->index,1};
    bool claimed = loan || (owner ? scanout_interval_borrow_driver(&p->interval,owner,b->driver,managed) :
        scanout_interval_claim(&p->interval,b->mmio,b->aperture,b->aperture_bytes,b->fence_end,managed));
    if (!claimed) {
        if (!display_access_unpin(&b->display)) return retained(p);
        goto refuse;
    }
    const struct scanout_interval *child = loan ? loan : &p->interval;
    p->loan_serial = child->serial;
    if (child->lender) {
        p->lender_serial = child->lender->serial;
        p->lender_pages = child->lender->pages;
    }
    /* Establish the first proof after holding the exact child, so a provider
     * cannot release the parent between admission and reservation. */
    if (!guard(p)) {
        if (!intel_bdw_boot_page_loan_held(p) || !display_access_unpin(&b->display)) return retained(p);
        if (!loan) scanout_interval_release(&p->interval);
        goto refuse;
    }
    return true;

refuse:
    if (source->consumer == p) source->consumer = NULL;
    p->state = BDW_PAGE_REFUSED;
    return false;
}

static bool return_page(struct bdw_boot_page *p, enum bdw_boot_page_state state)
{
    if (!intel_bdw_boot_page_loan_held(p) || !display_access_unpin(&p->binding.display)) return retained(p);
    if (!p->outer_loan) scanout_interval_release(&p->interval);
    p->source->consumer = NULL;
    p->state = state;
    return state != BDW_PAGE_REFUSED;
}

static bool run_page(struct bdw_boot_page *p, struct bdw_boot_page_source *source,
                     const struct bdw_boot_page_io *io, const struct scanout_interval *loan,
                     enum boot_page_operation operation)
{
    if (!begin_page(p,source,io,loan,operation)) return false;
    const struct bdw_boot_page_binding *b = &p->binding;
    struct scanout_space_range managed = {b->index,1}, protected = {0,b->fence_end/4096};

    struct scanout_space_pool spaces = {0};
    struct scanout_publish_pool publications = {0};
    struct scanout_publish_token publication;
    struct scanout_publish_io writer = {p,guard,read_pte,write_pte,invalidate,readers_retired,page_clock};
    bool space_open = p->entry.gpu_address >= b->aperture_bytes ?
        scanout_space_open_gpu_transferred(&p->space,&spaces,b->display.owner,managed,&b->original) :
        scanout_space_open_transferred(&p->space,&spaces,b->display.owner,SCANOUT_SPACE_PAGES,
                                       managed,protected,&b->original);
    if (!space_open ||
        !scanout_space_reserve(&p->space,b->display.owner,p->space.epoch,1,1,&p->range) ||
        !scanout_publish_prepare(&p->publication,&publications,b->display.owner,&p->space,&p->range,
                                 &p->entry.replacement,1,&writer,&publication) ||
        !read_translated(p,p->baseline) || pair_equal(p->baseline,b->marker) ||
        !scanout_publish_apply(&p->publication,&publication) || !scanout_publish_restore(&p->publication,&publication) ||
        !scanout_space_release(&p->space,&p->range) || !scanout_space_close(&p->space,b->display.owner,p->space.epoch))
        return retained(p);
    return return_page(p,BDW_PAGE_RETURNED);
}

static bool seed_page(struct bdw_boot_page *p, struct bdw_boot_page_source *source,
                      const struct bdw_boot_page_io *io, const struct scanout_interval *loan,
                      enum boot_page_operation operation)
{
    if (!begin_page(p,source,io,loan,operation)) return false;
    const struct bdw_boot_page_binding *b = &p->binding;
    uint64_t pte, words[2];
    if (!read_pte(p,b->index,&pte)) return retained(p);
    if (pte != p->entry.original) return return_page(p,BDW_PAGE_REFUSED);
    if (!scanout_interval_seal_driver(loan ? loan : &p->interval,source->driver_range,b->driver)) return retained(p);
    p->seed_write = exchange_pte(p,p->entry.original,p->entry.replacement);
    if (p->seed_write != GT_WRITE_DONE) return retained(p);
    ++p->stores;
    if (!invalidate_translation(p)) return retained(p);
    if (!read_translated(p,words) || !pair_equal(words,b->marker) ||
        !read_pte(p,b->index,&pte) || pte != p->entry.replacement ||
        !scanout_interval_confirm_driver_seed(loan ? loan : &p->interval,source->driver_range,b->driver))
        return retained(p);
    return return_page(p,BDW_PAGE_SEEDED);
}

bool intel_bdw_boot_page_run(struct bdw_boot_page *p, struct bdw_boot_page_source *source,
                            const struct bdw_boot_page_io *io)
{
    return run_page(p,source,io,NULL,BOOT_PAGE_LOAN);
}

bool intel_bdw_boot_page_bind_alias(struct bdw_boot_page *p, struct bdw_boot_page_source *source,
                                    const struct bdw_boot_page_io *io)
{
    return run_page(p,source,io,NULL,BOOT_PAGE_BIND_ALIAS);
}

bool intel_bdw_boot_page_seed(struct bdw_boot_page *p, struct bdw_boot_page_source *source,
                             const struct bdw_boot_page_io *io)
{
    return seed_page(p,source,io,NULL,BOOT_PAGE_SEED_VACANT);
}

bool intel_bdw_boot_page_seed_alias(struct bdw_boot_page *p, struct bdw_boot_page_source *source,
                                    const struct bdw_boot_page_io *io)
{
    return seed_page(p,source,io,NULL,BOOT_PAGE_SEED_ALIAS);
}

bool intel_bdw_boot_page_in_loan(struct bdw_boot_page *p, struct bdw_boot_page_source *source,
                                const struct bdw_boot_page_io *io, const struct scanout_interval *loan, bool seed)
{
    if (!loan || !source) return false;
    if (!seed) return run_page(p,source,io,loan,source->inherited_bytes ? BOOT_PAGE_BIND_ALIAS : BOOT_PAGE_LOAN);
    return seed_page(p,source,io,loan,source->inherited_bytes ? BOOT_PAGE_SEED_ALIAS : BOOT_PAGE_SEED_VACANT);
}
