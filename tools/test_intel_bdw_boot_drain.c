#include <srvros/intel_bdw_boot_window.h>
#include <srvros/intel_bdw_boot_drain.h>
#include <srvros/intel_bdw_edp_baseline.h>
#include <srvros/intel_bdw_existing_flip.h>
#include <srvros/intel_bdw_traffic.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const uint64_t mmio = 0xc0000000, aperture = 0xb0000000, bytes = 0x10000000;
static const uint64_t fence = 0x02200000, original = 0x8f005001;
static const uint64_t first_framebuffer = 0x8c001000;
static uint64_t framebuffer_bytes = 0x600000;
static const uint32_t original_selector = 0x47001122;
enum { SLOT = 12292, DRIVER_SLOT = 16385, UPPER_SLOT = 0xffa00000u / 4096, TICKET = 127 };
static struct bdw_boot_drain trial;
static struct bdw_boot_bind bind;
enum { SCRATCH = 0x2100000, PRIVATE = 0x2200000 };
static const uint64_t private_marker[] = {9,10};

struct fixture {
    const char *mode;
    uint64_t now, active;
    uint64_t pte, translation;
    unsigned index, requests, releases, waits, return_waits;
    unsigned stores, invalidation_writes, invalidates;
    unsigned final_guard_reads, final_guard_owners, final_guard_clocks;
    unsigned peer_checks, gpu_reads, store_clocks;
    uint32_t selector;
    unsigned banks[2], surface_passes[3];
    struct scanout_interval range;
    struct bdw_boot_drain *drain;
    bool binding, occupied, inherited, no_store, permanent, surface, upper, fenced;
    uint64_t writer_root;
    bool parent_lost, expire_before_store, expire_before_invalidate;
    bool expire_before_request, expire_before_release;
};

static bool is(const struct fixture *f, const char *mode)
{
    return !strcmp(f->mode, mode);
}

/* Real aligned volatile loads/stores. Only the device's response to the
 * trigger, access pins and traffic providers are modeled here. */
const struct vmm_reserved_guard window_guard={&window_guard,19};
static _Alignas(4096) volatile uint64_t window_table[512], window_view[512];
static _Alignas(4096) volatile uint32_t window_reg[1024];
static struct bdw_boot_window window;
static bool lost_pin;
bool test_window_alias(uint64_t root,uint64_t page,uint64_t alias,const void *owner)
{
    if (lost_pin || root!=0x4000) return false;
    if (!owner) return page==0xb4001000 && alias==(uintptr_t)window_view;
    return owner==&bind.page && ((page==0xc0820000 && alias==(uintptr_t)window_table) ||
        (page==0xc0101000 && alias==(uintptr_t)window_reg));
}

static void window_step(struct fixture *f)
{
    if (f->pte!=window_table[1]) {
        assert(f->active==TICKET && f->stores==f->invalidates && f->stores<2);
        f->pte=window_table[1];
        ++f->stores;
        if (is(f,"inherited-window-lost")) lost_pin=true;
    }
    if (!window_reg[2]) return;
    assert(window_reg[2]==1 && f->active==TICKET && f->invalidates+1==f->stores);
    if (is(f,"inherited-window-post")) return;
    window_reg[2]=0;
    ++f->invalidates;
    if ((f->stores==1 && is(f,"inherited-window-stale")) ||
        (f->stores==2 && is(f,"inherited-window-rollback"))) return;
    f->translation=f->pte;
    window_view[0]=f->stores==1 ? 9 : 7;
    window_view[511]=f->stores==1 ? 10 : 8;
}

static uint64_t clock_now(void *opaque)
{
    struct fixture *f = opaque;
    if (window.attempted) window_step(f);
    if (f->final_guard_reads == 2 && is(f,"surface-final-peer-at-clock"))
        ++f->final_guard_clocks;
    if (bind.page.store_pending && is(f,"inherited-owner-at-clock") && ++f->store_clocks == 3)
        f->parent_lost = true;
    if (f->active && is(f, "driver-frozen")) return f->drain->requested_at;
    if (f->active && is(f,"driver-range-drift")) f->range.pages.first = DRIVER_SLOT + 1;
    if (f->active && is(f, "expired")) f->now += BDW_TRAFFIC_BLOCK_US;
    if (f->active && f->drain->polls == 2 && is(f, "late-parent-loss")) f->parent_lost = true;
    return ++f->now;
}

static bool parent(void *opaque, const struct bdw_boot_page_binding *b)
{
    struct fixture *f = opaque;
    assert(b->driver == f && b->epoch == 3 && b->root == (f->writer_root ? f->writer_root : 0x4000) && b->index == f->index);
    struct scanout_interval conflict = {0};
    const struct scanout_space_range page = {f->index, 1};
    assert(!scanout_interval_claim(&conflict, mmio, aperture, bytes, fence,
                                    page));
    if (f->index == DRIVER_SLOT || f->upper) {
        assert(f->drain->interval.lender == &f->range);
        scanout_interval_release(&f->range);
        assert(scanout_interval_held(&f->range,mmio,aperture,bytes,fence,f->range.pages));
        assert(!scanout_interval_borrow_driver(&conflict,&f->range,f,page));
    }
    if (f->occupied && !f->inherited) {
        assert(f->drain->interval.lender == &f->range);
        scanout_interval_release(&f->range);
        assert(scanout_interval_held(&f->range,mmio,aperture,bytes,fence,page));
        assert(!scanout_interval_borrow(&conflict,&f->range,mmio,aperture,bytes,fence,page));
    }
    assert(!display_access_release(&b->display, true));
    return !f->parent_lost && !is(f, "no-parent") &&
           !(f->invalidation_writes == 1 && is(f,"inherited-firmware-returned")) &&
           !(f->invalidation_writes == 2 && is(f,"inherited-proxy-returned"));
}

static bool alias_owned(void *opaque, const struct bdw_boot_page_binding *binding,
                        const struct scanout_interval *range, uint64_t extent, bool permanent)
{
    struct fixture *f = opaque;
    assert(f->inherited && permanent == f->permanent && binding->driver == f &&
           binding->epoch == 3 && binding->root == 0x4000 &&
           binding->index == (f->upper ? UPPER_SLOT : DRIVER_SLOT) && binding->original == (first_framebuffer | 1) &&
           range == &f->range && extent == (f->upper ? BDW_EDP_BACKING_PAGES * 4096ull : framebuffer_bytes) &&
           !display_access_release(&binding->display,true));
    return !is(f,"relinquished-no-yield") && !is(f,"inherited-no-alias-hold") &&
           !(f->active && is(f,"inherited-drain-alias-lost")) &&
           !(f->stores && (is(f,"relinquished-yield-lost") || is(f,"inherited-alias-lost"))) &&
           !(f->releases && (is(f,"relinquished-reopen-loss") || is(f,"inherited-drain-reopen-loss")));
}

static uint64_t held(void *opaque)
{
    struct fixture *f = opaque;
    if (f->final_guard_owners && !--f->final_guard_owners) {
        if (is(f,"surface-final-ticket-replaced")) return f->active++;
        f->now = f->drain->begin + BDW_TRAFFIC_BLOCK_US + 1;
    }
    return f->active && (is(f,"lost-ticket") || (is(f,"driver-bind-lost") && f->stores == 2) ||
                         ((is(f,"occupied-lost") || is(f,"inherited-lost")) && f->stores == 1)) ?
           f->active + 1 : f->active;
}

static bool surface_owned(void *opaque, const struct bdw_boot_page_binding *b,
                          const struct scanout_interval *loan, uint64_t backing)
{
    struct fixture *f = opaque;
    assert(f->surface && b->driver == f && backing == first_framebuffer);
    assert(loan->lender == (f->fenced ? NULL : &f->range) && loan->pages.first == f->index &&
           loan->pages.pages == (f->fenced ? BDW_EDP_BACKING_PAGES : BDW_EXISTING_PAGES) &&
           !display_access_release(&b->display,true));
    if (f->fenced)
        assert(!loan->serial && !scanout_interval_held(loan,mmio,aperture,bytes,fence,loan->pages));
    return !is(f,"surface-no-owner") &&
           !(f->active && is(f,"surface-owner-lost")) &&
           !(f->releases && is(f,"surface-reopen-owner-lost"));
}

static void pause_poll(void *opaque)
{
    struct fixture *f = opaque;
    f->now += is(f, "separate-windows") ? 6000 : 100;
    if (f->active) ++f->waits;
    else ++f->return_waits;
}

static bool read_register(void *opaque, uint32_t reg, uint32_t *word)
{
    struct fixture *f = opaque;
    assert(!is(f,"inherited-owner-at-clock") || !f->parent_lost);
    bool closed = f->active || (f->releases && (is(f, "stuck-return") ||
                                               ((is(f, "delayed-return") || is(f, "separate-windows")) && !f->return_waits)));
    if (f->fenced && reg >= 0x100000 && reg < 0x100100) {
        *word = reg == 0x100000 ? 1 : reg == 0x100004 ? 0x021ff02f : 0;
        if (reg == 0x1000f8 && f->active && is(f,"surface-fence-drift")) *word = 1;
        return true;
    }
    switch (reg) {
    case 0x9120: *word = 3u << 25; break;
    case 0x138064:
        *word = f->active && is(f,"inherited-drain-l3-slice-off") ? 1 : 3;
        break;
    case 0xfdc: *word = f->selector; break;
    case 0xb11c: {
        unsigned bank = (f->selector >> 24) & 7u;
        f->banks[!!f->active] |= 1u << bank;
        *word = bank == 5 && (f->active ? is(f,"inherited-drain-l3-narrow-held") :
                                             is(f,"inherited-drain-l3-narrow-open")) ? 16 : 0;
        break;
    }
    case 0x40d0:
        *word = is(f,"air-capture") || is(f,"occupied-air") || is(f,"inherited-air") ||
            is(f,"inherited-drain-air") || is(f,"relinquished-air") || is(f,"surface-air") ?
            0x7fff : (closed ? 0 : BDW_GAM_CLIENTS);
        if (f->active && (is(f,"inherited-drain-reset") ||
            (f->drain->l3_ack && is(f,"inherited-drain-late-reset")))) *word |= 1u << 13;
        break;
    case 0x8028: *word = closed ? 0 : 0x7f; break;
    case 0x8014:
        if ((f->invalidation_writes == 1 && is(f,"inherited-forward-invalidate-lost")) ||
            (f->invalidation_writes == 2 && is(f,"inherited-rollback-invalidate-lost")) ||
            (f->peer_checks && (is(f,"inherited-drain-peer-proxy-reopened") ||
                                is(f,"surface-peer-proxy-reopened")))) {
            *word = 0x1f;
            break;
        }
        *word = closed && !is(f,"widi-open") && !is(f,"occupied-widi") &&
            !is(f,"inherited-drain-widi") ? 0 : 0x1f;
        break;
    case 0x8038:
        *word = closed && f->active && (is(f,"stale-l3") ||
                ((is(f,"surface-peer-l3-after-retirement") || is(f,"surface-peer-media-restart") ||
                  is(f,"surface-peer-gam-restart") || is(f,"upper-fresh-l3")) && f->waits == 3) ||
                (is(f,"inherited-drain-l3-after-prefetch") && f->waits == 3) ||
                (is(f,"inherited-l3-after-engine") && f->waits == 3) ||
                (f->waits == 1 && !is(f,"no-l3") && !is(f,"driver-bind-no-l3") && !is(f,"widi-open") &&
                 !is(f,"occupied-no-l3") && !is(f,"occupied-widi") && !is(f,"inherited-no-l3") &&
                 !is(f,"inherited-drain-no-l3") && !is(f,"relinquished-no-l3") && !is(f,"surface-no-l3") &&
                 !is(f,"upper-no-l3")));
        break;
    case 0x8000: case 0x8004: case 0x8008: case 0x800c: case 0x8010:
        *word = closed ? (reg == 0x8010 && (is(f,"inherited-no-engine") ||
                (!f->waits && (is(f,"inherited-l3-before-engine") || is(f,"inherited-l3-after-engine")))) ? 0 : 0x20) : 0x10;
        break;
    case 0x8108:
        *word = 0;
        /* Expire inside the last ownership callback of the closing packet. */
        if (((f->expire_before_store && bind.page.store_pending) ||
             (f->expire_before_invalidate && bind.page.invalidate_step == BDW_BOOT_INVALIDATE_ISSUE)) &&
             ++f->final_guard_reads == 2)
            f->final_guard_owners = 2;
        if (f->expire_before_request && f->drain->state == BDW_DRAIN_ADMITTING && ++f->final_guard_reads == 4)
            f->final_guard_owners = 2;
        if (f->expire_before_release && f->active && f->drain->l3_policy_checks == 2 && ++f->final_guard_reads == 2)
            f->final_guard_owners = 2;
        if (f->surface_passes[1] && f->active && is(f,"surface-final-peer-at-clock"))
            ++f->final_guard_reads;
        /* Two guard checks after the last register and two at the final
         * proof boundary. Fail while the fourth one is still returning. */
        if (f->surface_passes[1] && f->active &&
            (is(f,"surface-final-clock-expired") || is(f,"surface-final-ticket-replaced")) &&
            ++f->final_guard_reads == 2)
            f->final_guard_owners = 4;
        if (f->active && is(f,"inherited-drain-render-reset-ack"))
            *word = 1u << 5;
        if (f->active && f->drain->l3_ack && is(f,"inherited-drain-late-media-reset-ack"))
            *word = 1u << 11;
        break;
    case 0x8040:
        *word = !(closed && f->waits == 1 && (is(f,"inherited-drain-l3-before-gam-idle") ||
            (f->peer_checks && (is(f,"surface-peer-gam-restart") || is(f,"upper-gam-restart")))));
        break;
    case 0x12870: case 0x12878: case 0x1c870: case 0x1c878:
        *word = closed && !f->waits && reg == 0x1c878 &&
            (is(f,"inherited-drain-l3-before-prefetch") || is(f,"inherited-drain-l3-after-prefetch")) ?
            1u << 16 : 0;
        if (closed && f->peer_checks && f->waits == 1 && reg == 0x12870 && is(f,"surface-peer-media-restart"))
            *word |= 1u << 16;
        break;
    case 0x70180:
        if (is(f,"reissued-before-request")) {
            struct scanout_interval *loan = &f->drain->interval;
            struct scanout_space_range extent = loan->pages;
            assert(!f->requests && loan->serial == f->drain->loan_serial);
            scanout_interval_release(loan);
            assert(scanout_interval_claim(loan,mmio,aperture,bytes,fence,extent));
            assert(loan->serial != f->drain->loan_serial);
        }
        *word = 0xd8000400;
        break;
    case 0x70188: *word = is(f,"surface-wrong-stride") ? 5760 : 6144; break;
    case 0x6001c: *word = 0x059f0383; break;
    case 0x701a4: *word = 0; break;
    case 0x7019c: *word = 0; break;
    case 0x701ac: *word = f->active && is(f, "plane-drift") ? 4096 : 0; break;
    default: assert(false); return false;
    }
    return true;
}

static enum intel_gt_write select_l3(void *opaque, uint32_t expected, uint32_t target)
{
    struct fixture *f = opaque;
    assert(f->selector == expected && !((expected ^ target) & ~(15u << 24)));
    assert(!display_access_release(&f->drain->binding.display, true));
    if (!f->active && is(f,"inherited-drain-l3-unposted"))
        return GT_WRITE_DONE;
    f->selector = target;
    if (f->active && is(f,"inherited-drain-l3-steering-lost"))
        return GT_WRITE_UNCERTAIN;
    return GT_WRITE_DONE;
}

static bool read_pte(void *opaque, uint32_t index, uint64_t *word)
{
    struct fixture *f = opaque;
    if (f->surface) {
        unsigned phase = f->releases ? 2 : f->active ? 1 : 0;
        if (index < BDW_EDP_BACKING_PAGES) {
            *word = (first_framebuffer + 4096ull * index) | 1;
            if (phase == 1 && index == BDW_EDP_BACKING_PAGES - 1 && is(f,"surface-front-tail"))
                *word = 0;
        } else {
            unsigned pages = f->fenced ? BDW_EDP_BACKING_PAGES : BDW_EXISTING_PAGES;
            uint64_t physical = f->fenced ? first_framebuffer + BDW_EDP_FENCED_BASE : BDW_EXISTING_PHYSICAL;
            assert(index >= f->index && index < f->index + pages);
            *word = (physical + 4096ull * (index - f->index)) | 1;
            if (index == f->index + pages - 1) {
                ++f->surface_passes[phase];
                if (phase == 1 && is(f,"surface-held-clock")) f->now += BDW_TRAFFIC_BLOCK_US;
                if (phase == 1 && is(f,"surface-replaced-loan")) {
                    struct scanout_interval *loan = &f->drain->interval;
                    struct scanout_space_range extent = loan->pages;
                    scanout_interval_release(loan);
                    assert(scanout_interval_borrow(loan,&f->range,mmio,aperture,bytes,fence,extent));
                    assert(loan->serial != f->drain->loan_serial);
                }
                if ((f->peer_checks && is(f,"surface-peer-tail-moved")) ||
                    (phase == 0 && is(f,"surface-admit-tail")) ||
                    (phase == 1 && is(f,"surface-held-tail")) ||
                    (phase == 2 && is(f,"surface-return-tail"))) *word = 0;
            }
        }
        return true;
    }
    assert(index == f->index);
    if (f->binding || f->inherited)
        *word = f->pte;
    else if (f->index == DRIVER_SLOT)
        *word = is(f, "driver-occupied") || (f->active && is(f, "driver-target-drift")) ? original : 0;
    else
        *word = f->active && is(f, "target-drift") ? original + 4096 : original;
    return true;
}

static enum intel_gt_write request(void *opaque, uint64_t *ticket)
{
    struct fixture *f = opaque;
    assert(!f->active && !f->requests++ && !*ticket);
    if (is(f,"no-effect") || is(f,"occupied-no-provider") ||
        is(f,"inherited-no-provider") || is(f,"inherited-drain-no-provider")) return GT_WRITE_NONE;
    *ticket = f->active = TICKET;
    return is(f, "ambiguous-request") ? GT_WRITE_UNCERTAIN : GT_WRITE_DONE;
}

static enum intel_gt_write release(void *opaque, uint64_t ticket)
{
    struct fixture *f = opaque;
    assert(ticket == TICKET && ticket == f->active && !f->releases++);
    if (f->binding) assert(f->peer_checks == 1 && f->drain->peer_completion_seen);
    if (f->surface) assert(f->surface_passes[0] == 1 && f->surface_passes[1] == 1);
    if (f->no_store) assert(f->stores == 0 && f->invalidates == 0);
    else if (f->occupied) assert(f->stores == 2 && f->invalidates == 2 && f->translation == f->drain->binding.original);
    else if (f->binding) assert(f->stores == 3 && f->invalidates == 3 && f->translation == (SCRATCH | 1));
    f->active = 0;
    return is(f, "ambiguous-return") ? GT_WRITE_UNCERTAIN : GT_WRITE_DONE;
}

static bool proof(void *opaque, const struct bdw_boot_page_source *source, struct bdw_boot_page_proof *out)
{
    struct fixture *f = opaque;
    assert(f->active == TICKET && f->drain->engine_acks == 31u && f->drain->l3_ack);
    assert(f->peer_checks == 1);
    bool alias_seed = f->permanent && source == &bind.scratch_source;
    bool inherited_alias = f->inherited && !f->permanent;
    *out = (struct bdw_boot_page_proof){.source=source,.driver=f,
        .driver_range=f->occupied && !f->inherited ? NULL : &f->range,.scratch=f->occupied ? 0 : SCRATCH,
        .firmware_range=f->occupied && !f->inherited ? &f->range : NULL,
        .inherited_backing=alias_seed || inherited_alias ? first_framebuffer : 0,
        .inherited_bytes=f->upper ? BDW_EDP_BACKING_PAGES * 4096ull :
            alias_seed || inherited_alias ? framebuffer_bytes : 0,
        .epoch=3,.root=0x4000,.at=f->now,.index=f->index,.rights=BDW_PAGE_REQUIRED,.plane=0xd8000400};
    if (alias_seed) out->rights |= BDW_PAGE_ALIAS_RELINQUISHED;
    if (inherited_alias) out->rights |= BDW_PAGE_ALIAS_RANGE_EXCLUSIVE;
    if (is(f,"occupied-no-firmware") || is(f,"inherited-no-firmware")) out->rights &= ~BDW_PAGE_FIRMWARE_EXCLUDED;
    if (is(f,"inherited-wrong-proof")) out->inherited_backing += 4096;
    if (is(f,"inherited-short-proof")) out->inherited_bytes -= 4096;
    return true;
}

static bool page_pte(void *opaque, uint32_t offset, uint64_t *word)
{
    struct fixture *f = opaque;
    assert(offset == 0x800000 + f->index * 8);
    return read_pte(opaque,f->index,word);
}

static bool peer_writes_retired(void *opaque, const struct bdw_boot_page_source *source,
                                const struct scanout_interval *loan)
{
    struct fixture *f = opaque;
    assert(source->binding.driver == f && source->binding.index == f->index &&
           source->binding.root == 0x4000 && source->binding.epoch == 3 &&
           loan == &f->drain->interval && loan->serial == f->drain->loan_serial &&
           display_access_pinned(&source->binding.display));
    if (!f->active) {
        assert(f->drain->state == BDW_DRAIN_ADMITTING);
        return !is(f,"inherited-window-peer") && !is(f,"inherited-peer-write-pending") && !is(f,"upper-peer-pending");
    }
    assert(f->active == TICKET && f->drain->engine_acks == 31 && f->drain->l3_ack);
    return !is(f,"inherited-peer-proof-lost");
}

static bool bar_observe(void *opaque,const struct bdw_boot_drain *d,struct bdw_bar_completion *r)
{
    struct fixture *f=opaque;
    assert(f->drain==d && f->peer_checks==1 && f->active==TICKET && !d->l3_ack && !f->stores);
    *r=(struct bdw_bar_completion){&d->interval,d->loan_serial,TICKET,3,0x4000,30,f->now,
                                   0x03fffffc,0x03fffffc};
    if (is(f,"inherited-window-bar-ram")) r->gttmmadr=r->gmadr=0;
    if (is(f,"inherited-window-bar-integrated")) r->gttmmadr^=1u<<3;
    if (is(f,"inherited-window-bar-external")) r->gmadr^=1u<<25;
    if (is(f,"inherited-window-bar-old")) r->observed_at=d->requested_at;
    if (is(f,"inherited-window-bar-future")) r->observed_at=UINT64_MAX;
    if (is(f,"inherited-window-bar-ticket")) ++r->ticket;
    if (is(f,"inherited-window-bar-epoch")) ++r->epoch;
    if (is(f,"inherited-window-bar-root")) ++r->root;
    if (is(f,"inherited-window-bar-loan")) ++r->serial;
    if (is(f,"inherited-window-bar-generation")) ++r->peer_generation;
    if (is(f,"inherited-window-bar-pin")) lost_pin=true;
    if (is(f,"inherited-window-bar-early-l3")) f->waits=1;
    return true;
}

static bool ticket_peer_completion(void *opaque, const struct bdw_boot_page_binding *b,
                                   const struct scanout_interval *loan, uint64_t ticket)
{
    struct fixture *f = opaque;
    assert(b == &f->drain->binding && b->driver == f && b->index == f->index && display_access_pinned(&b->display));
    assert(loan == &f->drain->interval && loan->serial == f->drain->loan_serial &&
           loan->lender == (f->fenced ? NULL : &f->range));
    assert(ticket == TICKET && ticket == f->active && !f->releases && !f->peer_checks++);
    assert(f->drain->engine_acks == 31 && !f->drain->l3_ack && f->drain->l3_policy_checks == 1);
    if (f->binding) {
        assert(!f->stores && !f->invalidates && !bind.page.object && !bind.seed.object);
        if (is(f,"upper-early-l3") || is(f,"upper-fresh-l3")) f->waits = 1;
        return !is(f,"upper-late-pending") && !is(f,"inherited-late-pending") &&
               !is(f,"occupied-late-pending") && !is(f,"relinquished-late-pending") &&
               !is(f,"driver-bind-late-pending");
    }
    if (f->surface) {
        assert(loan->pages.first == f->index && loan->pages.pages ==
               (f->fenced ? BDW_EDP_BACKING_PAGES : BDW_EXISTING_PAGES));
        if (is(f,"surface-peer-firmware-returned")) f->parent_lost = true;
        /* An L3 pulse occurred before the last peer write reached the destination. */
        if (is(f,"surface-peer-l3-too-early") || is(f,"surface-peer-l3-after-retirement") ||
            is(f,"surface-peer-media-restart") || is(f,"surface-peer-gam-restart"))
            f->waits = 1;
        return !is(f,"surface-peer-pending");
    }
    if (is(f,"inherited-drain-peer-expired")) f->now = f->drain->begin + BDW_TRAFFIC_BLOCK_US;
    if (is(f,"inherited-drain-peer-firmware-returned")) f->parent_lost = true;
    return !is(f,"inherited-drain-peer-pending");
}

static void check_outer_hold_binding(const struct fixture *f, const struct bdw_boot_page_binding *binding,
                                     const struct scanout_interval *loan)
{
    assert(binding == &f->drain->binding && binding->driver == f && binding->root == (f->writer_root ? f->writer_root : 0x4000) &&
           binding->epoch == 3 && display_access_pinned(&binding->display));
    assert(loan == &f->drain->interval && loan->serial == f->drain->loan_serial &&
           loan->lender == (f->fenced ? NULL : &f->range));
}

static uint64_t firmware_generation(void *opaque, const struct bdw_boot_page_binding *binding,
                                    const struct scanout_interval *loan)
{
    struct fixture *f = opaque;
    check_outer_hold_binding(f,binding,loan);
    if (is(f,"surface-hold-no-firmware") ||
        (is(f,"surface-hold-firmware-lost-during-l3") && f->active && f->waits))
        return 0;
    return (is(f,"surface-hold-firmware-replaced") || is(f,"upper-owner-changed")) && f->peer_checks ? 11 : 10;
}

static uint64_t proxy_generation(void *opaque, const struct bdw_boot_page_binding *binding,
                                 const struct scanout_interval *loan)
{
    struct fixture *f = opaque;
    check_outer_hold_binding(f,binding,loan);
    if (is(f,"surface-hold-no-proxy")) return 0;
    return is(f,"surface-hold-proxy-replaced-on-return") && f->releases ? 21 : 20;
}

static uint64_t peer_generation(void *opaque, const struct bdw_boot_page_binding *binding,
                                const struct scanout_interval *loan)
{
    struct fixture *f = opaque;
    check_outer_hold_binding(f,binding,loan);
    if (is(f,"surface-hold-no-peer") ||
        (is(f,"surface-hold-peer-lost-during-l3") && f->active && f->waits)) return 0;
    /* Two checks after the last read, two at the proof boundary, then the release clock. */
    if (f->final_guard_clocks >= 5) return 31;
    if ((is(f,"surface-hold-peer-replaced") && f->surface_passes[1]) ||
        (is(f,"surface-hold-peer-replaced-on-return") && f->releases) ||
        (is(f,"upper-peer-replaced") && f->gpu_reads == 2) ||
        (is(f,"upper-peer-replaced-on-return") && f->releases)) return 31;
    return 30;
}

static uint64_t peer_root(void *opaque, uint64_t unit, const struct bdw_boot_page_binding *binding,
                          const struct scanout_interval *loan)
{
    const struct fixture *f = opaque;
    assert(f->fenced && unit == 0xfed91000);
    check_outer_hold_binding(f,binding,loan);
    if (is(f,"surface-root-before-request") || (f->releases && is(f,"surface-root-after-return"))) return 0;
    if (is(f,"peer-before-arm") && f->drain->writer->flip.stage == BDW_TRIAL_FORWARD) return 0;
    if (is(f,"peer-before-return") && f->drain->writer->flip.stage == BDW_TRIAL_RETURN) return 0;
    if (is(f,"late-root-loss") && f->drain->writer && f->drain->writer->alias) return 0;
    return f->peer_checks && is(f,"surface-peer-root-replaced") ? 0x612000 : 0x610000;
}

static enum intel_gt_write exchange(void *opaque, uint32_t offset, uint64_t before, uint64_t after)
{
    struct fixture *f = opaque;
    const uint64_t paths[] = {f->permanent ? f->drain->binding.original : 0,SCRATCH | 1,PRIVATE | 1,SCRATCH | 1};
    const uint64_t occupied[] = {f->drain->binding.original,PRIVATE | 1,f->drain->binding.original};
    const uint64_t *expected = f->occupied ? occupied : paths;
    assert(offset == 0x800000 + f->index * 8 && f->active == TICKET && f->stores < (f->occupied ? 2u : 3u) &&
           before == expected[f->stores] && after == expected[f->stores+1] && f->pte == before);
    f->pte = after;
    ++f->stores;
    return GT_WRITE_DONE;
}

static enum intel_gt_write invalidate(void *opaque)
{
    struct fixture *f = opaque;
    assert(f->active == TICKET && ++f->invalidation_writes == f->stores &&
           f->invalidation_writes == f->invalidates + 1);
    return GT_WRITE_DONE;
}

static bool post_invalidate(void *opaque)
{
    struct fixture *f = opaque;
    assert(f->active == TICKET && ++f->invalidates == f->stores && f->invalidates == f->invalidation_writes);
    if (!(f->stores == 3 && is(f,"driver-bind-stale")) &&
        !(f->stores == 1 && is(f,"upper-stale-forward")) &&
        !(f->stores == 2 && (is(f,"occupied-stale") || is(f,"inherited-stale") || is(f,"upper-stale-rollback"))))
        f->translation = f->pte;
    return true;
}

static bool aperture_read(void *opaque, uint64_t address, uint64_t words[2])
{
    struct fixture *f = opaque;
    assert(!f->upper && f->active == TICKET && address == aperture + 4096ull * f->index);
    bool baseline = f->translation == (f->occupied ? f->drain->binding.original : SCRATCH | 1);
    words[0] = baseline ? 7 : private_marker[0];
    words[1] = baseline ? 8 : private_marker[1];
    return true;
}

static bool gpu_read(void *opaque, uint64_t address, uint64_t words[2])
{
    struct fixture *f = opaque;
    assert(f->upper && address == 0xffa00000u && f->active == TICKET && bind.page.aperture_pending &&
           intel_bdw_boot_page_loan_held(&bind.page) && f->invalidates == f->stores);
    assert(f->gpu_reads++ == f->stores);
    bool original_visible = f->translation == f->drain->binding.original;
    words[0] = original_visible ? 7 : private_marker[0];
    words[1] = original_visible ? 8 : private_marker[1];
    return true;
}

static int upper_case(const char *mode, struct fixture *f)
{
    f->upper = f->binding = f->occupied = f->inherited = true;
    f->drain = &bind.hold;
    f->index = UPPER_SLOT;
    f->pte = f->translation = first_framebuffer | 1;
    struct display_access_token token;
    assert(display_access_acquire(123, &token));
    assert(scanout_interval_protect_boot_framebuffer(mmio,aperture,bytes,fence));
    const struct scanout_space_range range = {UPPER_SLOT,BDW_EDP_BACKING_PAGES}, one = {UPPER_SLOT,1};
    assert(scanout_interval_claim_driver_gpu_only(&f->range,f,mmio,aperture,bytes,fence,0x800000,range));
    const struct bdw_boot_page_binding binding = {.driver=f,.epoch=3,.root=0x4000,.mmio=mmio,
        .aperture=aperture,.aperture_bytes=bytes,.fence_end=fence,.display=token,.index=UPPER_SLOT,
        .plane=0xd8000400,.original=f->pte,.backing=PRIVATE,.marker={9,10}};
    bool missing_read = is(f,"upper-missing-gpu-reader"), missing_hold = is(f,"upper-missing-peer-hold");
    const struct bdw_boot_page_io page = {f,proof,clock_now,page_pte,exchange,invalidate,post_invalidate,
        missing_read ? aperture_read : NULL,peer_writes_retired,missing_read ? NULL : gpu_read};
    const struct bdw_boot_drain_io io = {f,parent,clock_now,pause_poll,read_register,read_pte,select_l3,
        request,held,release,alias_owned,NULL,
        is(f,"upper-missing-completion") ? NULL : ticket_peer_completion,firmware_generation,proxy_generation,
        missing_hold ? NULL : peer_generation,NULL};
    bool pass = is(f,"upper-roundtrip") || is(f,"upper-fresh-l3"), return_lost = is(f,"upper-peer-replaced-on-return");
    bool peer_pending = is(f,"upper-peer-pending"), declined = missing_read || missing_hold || is(f,"upper-missing-completion");
    bool retain = !pass && !declined && !peer_pending;
    bool forward_fault = is(f,"upper-peer-replaced") || is(f,"upper-stale-forward");
    bool restored_pte = pass || return_lost || is(f,"upper-stale-rollback");
    assert(intel_bdw_boot_bind_inherited(&bind,&binding,&f->range,first_framebuffer,
                                        BDW_EDP_BACKING_PAGES * 4096ull,&io,&page) == pass);
    assert(bind.hold.state == (pass ? BDW_DRAIN_RETURNED : retain ? BDW_DRAIN_RETAINED :
                               declined ? BDW_DRAIN_NEW : BDW_DRAIN_REFUSED));
    assert(f->requests == (unsigned)(pass || retain) && f->releases == (unsigned)(pass || return_lost));
    assert(f->peer_checks == f->requests);
    if (is(f,"upper-fresh-l3")) assert(f->waits == 3);
    if (is(f,"upper-early-l3") || is(f,"upper-gam-restart") || is(f,"upper-late-pending") ||
        is(f,"upper-owner-changed")) {
        assert(!bind.page.object && !bind.hold.l3_ack && !bind.hold.peer_completion_seen);
        assert(f->active == TICKET && !f->releases);
    }
    assert(f->stores == (restored_pte ? 2u : (unsigned)forward_fault));
    assert(f->invalidates == f->stores && f->gpu_reads == (f->stores ? f->stores + 1 : 0));
    assert(f->pte == (forward_fault ? PRIVATE | 1 : binding.original));
    bool private_visible = is(f,"upper-stale-rollback") || is(f,"upper-peer-replaced");
    assert(f->translation == (private_visible ? PRIVATE | 1 : binding.original));
    assert(scanout_interval_held(&bind.hold.interval,mmio,aperture,bytes,fence,one) == retain);
    assert(scanout_interval_held(&f->range,mmio,aperture,bytes,fence,range));
    assert(display_access_release(&token,true) == !retain);
    printf("PASS %s\n",mode);
    return 0;
}

/* Run the same ticket and bank model through the actual pixel writer. */
void test_fenced_drain_provider(struct bdw_fenced_flip_io *io, struct bdw_fenced_flip *r,
                                struct display_access_token display, const char *mode)
{
    static struct fixture f;
    f = (struct fixture){.mode=mode,.now=100,.selector=original_selector,.drain=&r->drain,
        .surface=true,.no_store=true,.fenced=true,.index=BDW_EDP_FENCED_SLOT};
    f.writer_root = is(&f,"foreign-plane-root") ? 0x4000 : 0x1000;
    io->binding = (struct bdw_boot_page_binding){.driver=&f,.epoch=3,.root=f.writer_root,.mmio=mmio,
        .aperture=aperture,.aperture_bytes=bytes,.fence_end=fence,.display=display,.index=f.index,
        .plane=0xd8000400,.original=BDW_FENCED_PHYSICAL | 1};
    io->peer = (struct bdw_boot_peer_handoff){0xfed91000,0x610000,30};
    io->traffic = (struct bdw_boot_drain_io){&f,parent,clock_now,pause_poll,read_register,read_pte,
        select_l3,request,held,release,NULL,surface_owned,ticket_peer_completion,
        firmware_generation,proxy_generation,peer_generation,peer_root};
}

static int surface_case(const char *mode, struct fixture *f)
{
    f->surface = f->no_store = true;
    f->index = f->fenced ? BDW_EDP_FENCED_SLOT : BDW_EXISTING_SLOT;
    f->drain = &trial;
    struct display_access_token token;
    assert(display_access_acquire(123, &token));
    assert(scanout_interval_protect_boot_framebuffer(mmio,aperture,bytes,fence));
    const struct scanout_space_range target = {f->index, f->fenced ? BDW_EDP_BACKING_PAGES : BDW_EXISTING_PAGES};
    struct scanout_space_range reserved = target;
    if (is(f,"surface-short-loan")) --reserved.pages;
    assert(scanout_interval_import_firmware(&f->range,mmio,aperture,bytes,fence,reserved) == !f->fenced);
    uint64_t physical = f->fenced ? first_framebuffer + BDW_EDP_FENCED_BASE : BDW_EXISTING_PHYSICAL;
    const struct bdw_boot_page_binding binding = {.driver=f,.epoch=3,.root=0x4000,.mmio=mmio,
        .aperture=aperture,.aperture_bytes=bytes,.fence_end=fence,.display=token,.index=target.first,
        .plane=0xd8000400,.original=physical | 1};
    bool missing_peer = is(f,"surface-missing-peer");
    bool missing_proxy = is(f,"surface-hold-missing-proxy");
    bool missing_peer_hold = is(f,"surface-hold-missing-peer");
    bool missing_root = is(f,"surface-root-missing"), wrong_unit = is(f,"surface-root-wrong-unit");
    const struct bdw_boot_peer_handoff peer = {.unit=wrong_unit ? 0xfed90000 : 0xfed91000,
        .root=0x610000,.generation=is(f,"surface-root-old-generation") ? 29 : 30};
    const struct bdw_boot_drain_io io = {f,parent,clock_now,pause_poll,read_register,read_pte,
        select_l3,request,held,release,NULL,surface_owned,missing_peer ? NULL : ticket_peer_completion,
        firmware_generation,missing_proxy ? NULL : proxy_generation,missing_peer_hold ? NULL : peer_generation,
        missing_root ? NULL : peer_root};
    bool later_l3 = is(f,"surface-peer-l3-after-retirement");
    bool pass = is(f,"surface-roundtrip") || later_l3;
    bool peer_fault = !pass && !strncmp(f->mode,"surface-peer-",13);
    bool return_fault = is(f,"surface-return-tail") || is(f,"surface-reopen-owner-lost") ||
                        is(f,"surface-root-after-return") ||
                        is(f,"surface-hold-proxy-replaced-on-return") || is(f,"surface-hold-peer-replaced-on-return");
    bool final_fault = is(f,"surface-final-peer-at-clock") || is(f,"surface-final-clock-expired") || is(f,"surface-final-ticket-replaced");
    bool retain = return_fault || peer_fault || final_fault || is(f,"surface-fence-drift") ||
                  is(f,"surface-held-tail") || is(f,"surface-front-tail") ||
                  is(f,"surface-owner-lost") || is(f,"surface-no-l3") || is(f,"surface-held-clock") ||
                  is(f,"surface-replaced-loan") || is(f,"surface-hold-firmware-lost-during-l3") ||
                  is(f,"surface-hold-firmware-replaced") || is(f,"surface-hold-peer-lost-during-l3") ||
                  is(f,"surface-hold-peer-replaced");
    if (f->fenced) {
        uint64_t gate = scanout_boot_gate_enter(f,mmio,aperture,bytes,fence);
        assert(gate && !intel_bdw_boot_drain_run_fenced(&trial,&binding,first_framebuffer,&peer,&io));
        assert(!trial.object && !f->requests && scanout_boot_gate_leave(f,gate));
    }
    bool completed = f->fenced ? intel_bdw_boot_drain_run_fenced(&trial,&binding,first_framebuffer,&peer,&io) :
                                 intel_bdw_boot_drain_run_surface(&trial,&binding,&f->range,first_framebuffer,&io);
    assert(completed == pass);
    assert(trial.state == (pass ? BDW_DRAIN_RETURNED : retain ? BDW_DRAIN_RETAINED :
                           missing_peer || missing_proxy || missing_peer_hold || missing_root || wrong_unit ?
                           BDW_DRAIN_NEW : BDW_DRAIN_REFUSED));
    assert(f->requests == (unsigned)(pass || retain) && f->releases == (unsigned)(pass || return_fault));
    assert(trial.peer_completion_seen == (pass || return_fault));
    if (is(f,"surface-peer-l3-too-early")) assert(!trial.l3_ack);
    if (is(f,"surface-peer-media-restart") || is(f,"surface-peer-gam-restart"))
        assert(f->waits == 1 && !trial.l3_ack && f->active && !f->releases);
    if (later_l3) assert(f->waits == 3);
    if (pass || peer_fault) assert(f->peer_checks == 1);
    if (final_fault) {
        if (is(f,"surface-final-peer-at-clock")) assert(f->final_guard_clocks == 5);
        assert(f->final_guard_reads == 2 && !f->final_guard_owners);
        assert(f->peer_checks == 1 && trial.engine_acks == 31 && trial.l3_ack);
        assert(f->active && !f->releases && !trial.peer_completion_seen);
    }
    if (is(f,"surface-hold-firmware-lost-during-l3") || is(f,"surface-hold-peer-lost-during-l3"))
        assert(f->peer_checks == 1 && !trial.l3_ack);
    if (is(f,"surface-hold-firmware-replaced")) assert(f->peer_checks == 1 && !trial.l3_ack);
    if (is(f,"surface-hold-peer-replaced"))
        assert(f->peer_checks == 1 && trial.l3_ack);
    if (missing_peer || missing_peer_hold || is(f,"surface-hold-no-peer"))
        assert(!f->peer_checks && !f->surface_passes[0] && !trial.l3_selector_writes);
    assert(!f->stores && !f->invalidates && f->selector == original_selector);
    assert(scanout_interval_held(&f->range,mmio,aperture,bytes,fence,reserved) == !f->fenced);
    assert(scanout_interval_held(&trial.interval,mmio,aperture,bytes,fence,target) == (retain && !f->fenced));
    if (f->fenced) {
        assert(scanout_boot_gate_held(&trial,trial.boot_gate) == retain);
        uint64_t gate = scanout_boot_gate_enter(f,mmio,aperture,bytes,fence);
        assert(!!gate == !retain);
        if (gate) assert(scanout_boot_gate_leave(f,gate));
    }
    if (f->fenced && retain) {
        static struct bdw_boot_drain retry;
        assert(!intel_bdw_boot_drain_run_fenced(&retry,&binding,first_framebuffer,&peer,&io) && !retry.object);
    }
    assert(display_access_release(&token,true) == !retain);
    if (pass) {
        assert(trial.engine_acks == 31 && trial.l3_ack && trial.l3_policy_checks == 2);
        assert(trial.firmware_generation == 10 && trial.proxy_generation == 20 && trial.peer_generation == 30);
        assert(f->surface_passes[0] == 1 && f->surface_passes[1] == 1 && f->surface_passes[2] == 1);
    }
    printf("PASS %s\n",mode);
    return 0;
}

int test_bdw_boot_drain(const char *mode)
{
    struct fixture f = {.mode=mode + strlen("boot-drain-"), .now=100,.selector=original_selector};
    f.fenced = !strncmp(f.mode,"fenced-",7);
    if (f.fenced) f.mode += 7;
    f.expire_before_store = is(&f,"inherited-store-clock-expired");
    f.expire_before_invalidate = is(&f,"inherited-invalidate-clock-expired");
    f.expire_before_request = is(&f,"request-clock-expired");
    f.expire_before_release = is(&f,"release-clock-expired");
    if (!strncmp(f.mode,"upper-",6)) return upper_case(mode,&f);
    if (!strncmp(f.mode,"surface-",8)) return surface_case(mode,&f);
    f.permanent = !strncmp(f.mode,"relinquished-",13);
    f.inherited = f.permanent || !strncmp(f.mode,"inherited-",10);
    bool driver = f.inherited || !strncmp(f.mode,"driver-",7);
    bool partial = is(&f,"driver-bind-partial-range") || is(&f,"relinquished-partial-range");
    f.occupied = (f.inherited && !f.permanent) || !strncmp(f.mode,"occupied-",9);
    f.no_store = is(&f,"occupied-drain") || is(&f,"occupied-air") || !strncmp(f.mode,"inherited-drain",15);
    f.binding = f.permanent || (f.occupied && !f.no_store) || !strncmp(f.mode,"driver-bind-",12);
    f.drain = f.binding ? &bind.hold : &trial;
    f.index = driver ? DRIVER_SLOT : SLOT;
    struct scanout_interval inherited = {0};
    struct display_access_token token;
    assert(display_access_acquire(123, &token));
    assert(scanout_interval_protect_boot_framebuffer(mmio, aperture, bytes, fence));
    if (f.occupied && !f.inherited) {
        const struct scanout_space_range page = {is(&f,"occupied-foreign") ? SLOT + 1 : SLOT,1};
        assert(scanout_interval_import_firmware(&f.range,mmio,aperture,bytes,fence,page));
        f.pte = f.translation = original;
    }
    if (driver) {
        assert(scanout_interval_import_firmware(&inherited,mmio,aperture,bytes,fence,
                                                (struct scanout_space_range){SLOT,1}));
        const struct scanout_space_range page = {DRIVER_SLOT,partial ? 4u : 1u};
        if (is(&f,"driver-firmware"))
            assert(scanout_interval_import_firmware(&f.range,mmio,aperture,bytes,fence,page));
        else if (!is(&f,"driver-unowned"))
            assert(scanout_interval_claim_driver(&f.range,&f,mmio,aperture,bytes,fence,page));
    }
    if (f.inherited) f.pte = f.translation = first_framebuffer | 1;
    const struct bdw_boot_page_binding binding = {.driver=&f, .epoch=3, .root=0x4000, .mmio=mmio,
        .aperture=aperture, .aperture_bytes=bytes, .fence_end=fence, .display=token, .index=f.index,
        .plane=0xd8000400, .original=f.inherited ? f.pte : driver ? 0 : original,.backing=SCRATCH,.marker={7,8}};
    bool missing_hold = is(&f,"inherited-drain-missing-hold");
    bool missing_peer = is(&f,"inherited-drain-missing-peer");
    const struct bdw_boot_drain_io io = {&f, parent, clock_now, pause_poll, read_register, read_pte,
                                        select_l3, request, held, release, missing_hold ? NULL : alias_owned, NULL,
                                        missing_peer ? NULL : ticket_peer_completion, firmware_generation,
                                        proxy_generation, peer_generation, NULL};
    bool ok;
    if (f.no_store && f.inherited) {
        bool fresh_after_prefetch = is(&f,"inherited-drain-l3-after-prefetch");
        bool passed = is(&f,"inherited-drain") || fresh_after_prefetch;
        bool wrong_backing = is(&f,"inherited-drain-wrong-backing");
        bool air_capture = is(&f,"inherited-drain-air");
        bool no_provider = is(&f,"inherited-drain-no-provider");
        bool open_narrow = is(&f,"inherited-drain-l3-narrow-open");
        bool unposted = is(&f,"inherited-drain-l3-unposted");
        bool steering_lost = is(&f,"inherited-drain-l3-steering-lost");
        bool reopen_lost = is(&f,"inherited-drain-reopen-loss");
        bool never_started = wrong_backing || missing_hold || missing_peer;
        bool peer_failed = !strncmp(f.mode,"inherited-drain-peer-",21);
        bool peer_checked = passed || reopen_lost || peer_failed ||
            is(&f,"inherited-drain-no-l3") || is(&f,"inherited-drain-late-reset") ||
            is(&f,"inherited-drain-late-media-reset-ack") || is(&f,"inherited-drain-l3-narrow-held") ||
            is(&f,"inherited-drain-l3-slice-off") || steering_lost ||
            is(&f,"inherited-drain-l3-before-prefetch") || is(&f,"inherited-drain-l3-before-gam-idle");
        bool retained = !passed && !never_started && !air_capture && !no_provider && !open_narrow;
        uint64_t first = first_framebuffer + (wrong_backing ? 4096 : 0);
        assert(intel_bdw_boot_drain_run_inherited(&trial,&binding,&f.range,first,framebuffer_bytes,&io) == passed);
        assert(trial.state == (passed ? BDW_DRAIN_RETURNED : never_started ? BDW_DRAIN_NEW :
                               retained ? BDW_DRAIN_RETAINED : BDW_DRAIN_REFUSED));
        assert(f.requests == (unsigned)(!never_started && !air_capture && !open_narrow && !unposted) &&
               f.releases == (unsigned)(passed || reopen_lost));
        assert(f.peer_checks == (unsigned)peer_checked);
        assert(trial.peer_completion_seen == (passed || reopen_lost));
        assert(!f.stores && !f.invalidates && f.pte == binding.original && f.translation == binding.original);
        assert(scanout_interval_held(&trial.interval,mmio,aperture,bytes,fence,f.range.pages) == retained);
        assert(scanout_interval_held(&f.range,mmio,aperture,bytes,fence,f.range.pages));
        assert(scanout_interval_held(&inherited,mmio,aperture,bytes,fence,inherited.pages));
        assert(display_access_release(&token,true) == !retained);
        if (passed || is(&f,"inherited-drain-late-reset") || is(&f,"inherited-drain-late-media-reset-ack"))
            assert(trial.engine_acks == 31 && trial.l3_ack);
        assert(trial.l3_selector_retained == (unposted || steering_lost));
        assert((f.selector == original_selector) == !steering_lost);
        if (passed) assert(trial.l3_policy_checks == 2 && f.banks[0] == 255 && f.banks[1] == 255);
        if (fresh_after_prefetch) assert(trial.polls == 5 && trial.engine_acks == 31 && trial.l3_ack);
        if (is(&f,"inherited-drain-l3-before-prefetch") || is(&f,"inherited-drain-l3-before-gam-idle"))
            assert(trial.engine_acks == 31 && !trial.l3_ack && trial.l3_policy_checks == 1);
        if (open_narrow) assert(!trial.l3_policy_checks && f.banks[0] == 63);
        if (is(&f,"inherited-drain-l3-narrow-held")) {
            assert(trial.engine_acks == 31 && trial.l3_ack && trial.l3_policy_checks == 1);
            assert(f.banks[0] == 255 && f.banks[1] == 63);
        }
        if (is(&f,"inherited-drain-l3-slice-off")) assert(trial.l3_policy_checks == 1 && !f.banks[1]);
        printf("PASS %s\n",mode);
        return 0;
    }
    if (f.no_store) {
        bool passed = is(&f,"occupied-drain");
        assert(intel_bdw_boot_drain_run_occupied(&trial,&binding,&f.range,&io) == passed);
        assert(trial.state == (passed ? BDW_DRAIN_RETURNED : BDW_DRAIN_REFUSED));
        assert(f.requests == (unsigned)passed && f.releases == (unsigned)passed && !f.stores && !f.invalidates);
        assert(!scanout_interval_held(&trial.interval,mmio,aperture,bytes,fence,f.range.pages));
        assert(scanout_interval_held(&f.range,mmio,aperture,bytes,fence,f.range.pages));
        assert(display_access_release(&token,true));
        printf("PASS %s\n",mode);
        return 0;
    }
    if (f.binding) {
        const struct bdw_boot_page_io page = {&f,proof,clock_now,page_pte,exchange,invalidate,post_invalidate,
                                               aperture_read,peer_writes_retired,NULL};
        if (partial) {
            ok = f.permanent ?
                 intel_bdw_boot_bind_relinquished(&bind,&binding,&f.range,first_framebuffer,framebuffer_bytes,
                                                PRIVATE,private_marker,&io,&page) :
                 intel_bdw_boot_bind(&bind,&binding,&f.range,PRIVATE,private_marker,&io,&page);
            assert(!ok && !bind.hold.object && !bind.seed.object && !f.range.sealed);
            assert(!f.requests && !f.releases && !f.stores && !f.invalidates && f.selector == original_selector);
            assert(f.pte == binding.original && f.translation == binding.original);
            assert(scanout_interval_held(&inherited,mmio,aperture,bytes,fence,inherited.pages));
            assert(display_access_release(&token,true));
            printf("PASS %s\n",mode);
            return 0;
        }
        if (f.permanent) {
            bool passed = is(&f,"relinquished-roundtrip"), reopened_lost = is(&f,"relinquished-reopen-loss");
            bool refused = is(&f,"relinquished-air") || is(&f,"relinquished-no-yield");
            bool lost = is(&f,"relinquished-yield-lost"), missing_l3 = is(&f,"relinquished-no-l3") || is(&f,"relinquished-late-pending");
            uint64_t new_pte = passed || reopened_lost || lost ? SCRATCH | 1 : binding.original;
            ok = intel_bdw_boot_bind_relinquished(&bind,&binding,&f.range,first_framebuffer,framebuffer_bytes,
                                                   PRIVATE,private_marker,&io,&page);
            assert(ok == passed && bind.hold.state == (passed ? BDW_DRAIN_RETURNED : refused ? BDW_DRAIN_REFUSED : BDW_DRAIN_RETAINED));
            assert(f.requests == (unsigned)!refused && f.releases == (unsigned)(passed || reopened_lost));
            assert(f.stores == (passed || reopened_lost ? 3u : (unsigned)lost) && f.pte == new_pte);
            assert(f.invalidates == (passed || reopened_lost ? 3u : 0u) && f.translation == (lost ? binding.original : new_pte));
            assert(bind.hold.l3_ack == (!refused && !missing_l3));
            assert(f.range.sealed == (passed || reopened_lost || lost));
            assert(display_access_release(&token,true) == (passed || refused));
            assert(scanout_interval_held(&inherited,mmio,aperture,bytes,fence,inherited.pages));
            printf("PASS %s\n",mode);
            return 0;
        }
        if (f.inherited) {
            struct bdw_boot_page_binding occupied = binding;
            bool overlap = is(&f,"inherited-overlap-tail");
            occupied.backing = overlap ? first_framebuffer + framebuffer_bytes - 4096 : PRIVATE;
            occupied.marker[0] = private_marker[0];
            occupied.marker[1] = private_marker[1];
            uint64_t first = first_framebuffer + (is(&f,"inherited-wrong-backing") ? 4096 : 0);
            if (!strncmp(f.mode,"inherited-window-",17)) {
                framebuffer_bytes=BDW_EDP_BACKING_PAGES*4096ull;
                uint64_t baseline[2]={7,8};
                window_table[1]=f.pte;
                window_view[0]=7;
                window_view[511]=is(&f,"inherited-window-baseline") ? 11 : 8;
                assert(display_access_pin(&token));
                assert(intel_bdw_boot_window_open(&window,&bind,&f.range,&window_guard,
                    0x4000,3,(uintptr_t)window_view,(uintptr_t)window_table,(uintptr_t)window_reg,baseline));
                struct bdw_boot_page_binding stale=occupied;
                stale.epoch++;
                assert(!intel_bdw_boot_window_bind(&window,&stale,&io,&page,bar_observe) && !window.attempted);
                assert(!intel_bdw_boot_window_bind(&window,&occupied,&io,&page,NULL) && !window.attempted);
                ok=intel_bdw_boot_window_bind(&window,&occupied,&io,&page,bar_observe);
                bool pass=is(&f,"inherited-window-ok"), peer=is(&f,"inherited-window-peer");
                bool initial=is(&f,"inherited-window-baseline");
                bool bar_fault=!strncmp(f.mode,"inherited-window-bar-",21);
                if (bar_fault) assert(!bind.hold.l3_ack && !f.invalidates && !bind.page.object);
                unsigned stores=peer || initial || bar_fault ? 0 : pass || is(&f,"inherited-window-rollback") ? 2 : 1;
                assert(ok==pass && f.stores==stores && f.releases==(unsigned)pass);
                assert(window_table[1]==(stores==1 ? (PRIVATE|1) : occupied.original));
                assert(!intel_bdw_boot_window_bind(&window,&occupied,&io,&page,bar_observe));
                assert(intel_bdw_boot_window_close(&window)==(pass||peer));
                assert(bind.hold.state==(pass ? BDW_DRAIN_RETURNED : peer ? BDW_DRAIN_REFUSED : BDW_DRAIN_RETAINED));
                if (pass || peer) {
                    assert(display_access_unpin(&token) && display_access_release(&token,true));
                    assert(f.translation==occupied.original && !f.active);
                } else assert(f.active==TICKET && !display_access_release(&token,true));
                printf("PASS %s\n",mode);
                return 0;
            }
            ok = intel_bdw_boot_bind_inherited(&bind,&occupied,&f.range,first,framebuffer_bytes,&io,&page);
            assert(!intel_bdw_boot_bind_inherited(&bind,&occupied,&f.range,first,framebuffer_bytes,&io,&page));
            bool passed = is(&f,"inherited-roundtrip") || is(&f,"inherited-l3-after-engine");
            bool wrong_backing = is(&f,"inherited-wrong-backing");
            bool air = is(&f,"inherited-air");
            bool never_started = wrong_backing || overlap;
            bool no_hold = is(&f,"inherited-no-alias-hold");
            bool peer_pending = is(&f,"inherited-peer-write-pending");
            bool retained = !passed && !never_started && !air && !no_hold && !peer_pending &&
                !is(&f,"inherited-no-provider");
            bool stale = is(&f,"inherited-stale"), lost = is(&f,"inherited-lost") || is(&f,"inherited-alias-lost");
            bool forward_lost = is(&f,"inherited-forward-invalidate-lost") || is(&f,"inherited-firmware-returned");
            bool rollback_lost = is(&f,"inherited-rollback-invalidate-lost") || is(&f,"inherited-proxy-returned");
            assert(ok == passed && !bind.seed.object && !f.range.sealed && f.releases == (unsigned)passed);
            assert(f.requests == (unsigned)(!never_started && !air && !no_hold && !peer_pending));
            assert(bind.hold.state == (passed ? BDW_DRAIN_RETURNED : retained ? BDW_DRAIN_RETAINED :
                                       never_started ? BDW_DRAIN_NEW : BDW_DRAIN_REFUSED));
            assert(display_access_release(&token,true) == !retained);
            assert(scanout_interval_held(&f.range,mmio,aperture,bytes,fence,f.range.pages));
            assert(scanout_interval_held(&inherited,mmio,aperture,bytes,fence,inherited.pages));
            assert(scanout_interval_held(&bind.hold.interval,mmio,aperture,bytes,fence,f.range.pages) == retained);
            bool changed = lost || forward_lost || f.expire_before_invalidate;
            assert(f.stores == (passed || stale || rollback_lost ? 2u : (unsigned)changed));
            assert(f.pte == (changed ? PRIVATE | 1 : binding.original));
            if (is(&f,"inherited-owner-at-clock")) {
                assert(f.parent_lost && f.store_clocks == 3 && f.active == TICKET);
                assert(!f.stores && !f.invalidation_writes && !f.releases);
            }
            if (f.expire_before_store || f.expire_before_invalidate) {
                assert(f.final_guard_reads == 2 && !f.final_guard_owners);
                assert(f.active == TICKET && !f.invalidation_writes && !f.invalidates);
                assert(f.translation == binding.original && bind.page.state == BDW_PAGE_RETAINED);
            }
            if (forward_lost || rollback_lost) {
                assert(f.active == TICKET && f.invalidation_writes == (rollback_lost ? 2u : 1u) &&
                       f.invalidates == (unsigned)rollback_lost && bind.page.state == BDW_PAGE_RETAINED);
                assert(bind.page.invalidation_writes == f.invalidation_writes && bind.page.invalidations == f.invalidates);
                assert(f.translation == (rollback_lost ? PRIVATE | 1 : binding.original));
            }
            if (passed) assert(f.translation == binding.original && bind.page.state == BDW_PAGE_RETURNED);
            if (is(&f,"inherited-l3-before-engine"))
                assert(bind.hold.engine_acks == 31 && !bind.hold.l3_ack && !bind.page.object);
            if (is(&f,"inherited-l3-after-engine"))
                assert(bind.hold.polls == 5 && bind.hold.l3_ack);
            if (peer_pending)
                assert(!bind.hold.engine_acks && !bind.hold.l3_ack && !bind.page.object && !f.invalidates);
            if (is(&f,"inherited-peer-proof-lost"))
                assert(bind.hold.engine_acks == 31 && bind.hold.l3_ack &&
                       bind.page.state == BDW_PAGE_REFUSED && !f.invalidates);
            printf("PASS %s\n",mode);
            return 0;
        }
        if (f.occupied) {
            struct bdw_boot_page_binding occupied = binding;
            occupied.backing = PRIVATE;
            occupied.marker[0] = private_marker[0];
            occupied.marker[1] = private_marker[1];
            ok = intel_bdw_boot_bind_occupied(&bind,&occupied,&f.range,&io,&page);
            assert(!intel_bdw_boot_bind_occupied(&bind,&occupied,&f.range,&io,&page));
            bool passed = is(&f,"occupied-roundtrip");
            bool refused = is(&f,"occupied-foreign") || is(&f,"occupied-no-provider");
            assert(ok == passed && !bind.seed.object && f.requests == (unsigned)!is(&f,"occupied-foreign"));
            assert(f.releases == (unsigned)passed && display_access_release(&token,true) == (passed || refused));
            assert(bind.hold.state == (passed ? BDW_DRAIN_RETURNED : refused ? BDW_DRAIN_REFUSED : BDW_DRAIN_RETAINED));
            assert(scanout_interval_held(&f.range,mmio,aperture,bytes,fence,f.range.pages));
            assert(scanout_interval_held(&bind.hold.interval,mmio,aperture,bytes,fence,
                                         (struct scanout_space_range){SLOT,1}) == (!passed && !refused));
            assert(f.stores == (passed || is(&f,"occupied-stale") ? 2u : (unsigned)is(&f,"occupied-lost")));
            if (passed) assert(f.pte == original && f.translation == original && bind.page.state == BDW_PAGE_RETURNED);
            printf("PASS %s\n",mode);
            return 0;
        }
        ok = intel_bdw_boot_bind(&bind,&binding,&f.range,PRIVATE,private_marker,&io,&page);
        assert(!intel_bdw_boot_bind(&bind,&binding,&f.range,PRIVATE,private_marker,&io,&page));
        bool missing_l3 = is(&f,"driver-bind-no-l3") || is(&f,"driver-bind-late-pending");
        assert(f.range.sealed == !missing_l3 && f.requests == 1);
        bool passed = is(&f,"driver-bind-roundtrip");
        assert(ok == passed && display_access_release(&token,true) == passed);
        assert(f.releases == (unsigned)passed && bind.hold.state == (passed ? BDW_DRAIN_RETURNED : BDW_DRAIN_RETAINED));
        assert(scanout_interval_held(&bind.hold.interval,mmio,aperture,bytes,fence,
                                     (struct scanout_space_range){DRIVER_SLOT,1}) == !passed);
        if (missing_l3)
            assert(!bind.page.object && !bind.seed.object && !bind.hold.l3_ack && !f.stores);
        else {
            assert(bind.seed.state == BDW_PAGE_SEEDED && bind.page.state == (passed ? BDW_PAGE_RETURNED : BDW_PAGE_RETAINED));
            assert(f.stores == (is(&f,"driver-bind-lost") ? 2u : 3u));
        }
        assert(scanout_interval_held(&inherited,mmio,aperture,bytes,fence,inherited.pages));
        printf("PASS %s\n",mode);
        return 0;
    }
    ok = driver ? intel_bdw_boot_drain_run_driver(&trial,&binding,&f.range,&io) : intel_bdw_boot_drain_run(&trial,&binding,&io);
    assert(!intel_bdw_boot_drain_run_driver(&trial,&binding,&f.range,&io) && !intel_bdw_boot_drain_run(&trial,&binding,&io));
    bool pinned = scanout_interval_held(&trial.interval, mmio, aperture, bytes, fence,
                                       (struct scanout_space_range){f.index, 1});
    bool driver_refused = is(&f,"driver-unowned") || is(&f,"driver-firmware") || is(&f,"driver-occupied");
    if (f.expire_before_request || f.expire_before_release) {
        assert(!ok && !f.releases && !f.stores && !f.invalidation_writes && !f.final_guard_owners);
        assert(f.final_guard_reads == (f.expire_before_request ? 4u : 2u));
        assert(f.requests == (unsigned)f.expire_before_release && f.active == (f.expire_before_release ? TICKET : 0));
        assert(trial.state == (f.expire_before_release ? BDW_DRAIN_RETAINED : BDW_DRAIN_REFUSED));
        assert(pinned == f.expire_before_release && display_access_release(&token,true) == !pinned);
        assert(f.selector == original_selector);
    } else if (is(&f, "roundtrip") || is(&f, "driver-roundtrip") || is(&f, "delayed-return") || is(&f, "separate-windows")) {
        assert(ok && trial.state == BDW_DRAIN_RETURNED && trial.polls == 2 && f.requests == 1 && f.releases == 1);
        assert(trial.engine_acks == 31u && trial.l3_ack && trial.requested_at < trial.release_begin);
        assert(trial.return_polls == (is(&f, "roundtrip") || driver ? 1u : 2u));
        if (is(&f, "separate-windows")) assert(trial.last - trial.begin > BDW_TRAFFIC_BLOCK_US);
        assert(!f.active && !pinned && display_access_release(&token, true));
    } else if (is(&f,"reissued-before-request")) {
        assert(!ok && trial.state == BDW_DRAIN_RETAINED && pinned && !f.active);
        assert(!trial.polls && !f.requests && !f.releases && !f.stores && !f.invalidates);
        assert(!display_access_release(&token,true));
    } else if (driver_refused || is(&f, "air-capture") || is(&f, "no-parent") || is(&f, "no-effect")) {
        assert(!ok && trial.state == BDW_DRAIN_REFUSED && !trial.polls && !f.releases);
        assert(f.requests == (unsigned)is(&f, "no-effect"));
        assert(!f.active && !pinned && display_access_release(&token, true));
    } else {
        assert(!ok && trial.state == BDW_DRAIN_RETAINED && f.requests == 1 && pinned);
        assert(f.releases == (unsigned)(is(&f, "ambiguous-return") || is(&f, "stuck-return")));
        assert(!display_access_release(&token, true));
    }
    if (driver)
        assert(!f.range.sealed && scanout_interval_held(&inherited,mmio,aperture,bytes,fence,inherited.pages));
    printf("PASS %s\n", mode);
    return 0;
}
