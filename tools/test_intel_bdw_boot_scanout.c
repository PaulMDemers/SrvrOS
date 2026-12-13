#include <srvros/intel_bdw_boot_scanout.h>
#include <srvros/intel_ggtt_invalidate.h>
#include <srvros/vmm.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

static struct bdw_boot_page trial, other;
static struct bdw_boot_page_source source;
const struct vmm_reserved_guard boot_page_test_guard;
static _Alignas(4096) volatile uint64_t boot_page_registers[512];
static _Alignas(4096) volatile uint32_t boot_page_invalidate_registers[1024];
static _Alignas(4096) volatile uint64_t boot_page_aperture[512];
static const uint64_t original = 0x8f005001, replacement = 0x02000001;
static const uint64_t baseline[2] = {0x0102030405060708ULL,0x1112131415161718ULL};
static const uint32_t index = 12292;
static const uint64_t mmio = 0xc0000000, aperture_base = 0xb0000000, aperture_bytes = 0x10000000;
static const uint64_t fence_end = 0x02200000, root = 0x9000;

struct fixture {
    const char *mode;
    struct scanout_interval *driver_range;
    uint64_t clock, cached, original, scratch, inherited, inherited_bytes;
    volatile uint64_t pte;
    uint32_t index;
    uint32_t lost_right;
    unsigned stores, invalidations, apertures;
    bool seeding, scoped_alias, peer_pending;
};

static bool is(const struct fixture *f, const char *mode)
{
    return !strcmp(f->mode,mode);
}

static void reissue_loan(struct bdw_boot_page *p)
{
    struct scanout_interval *loan = &p->interval;
    struct scanout_space_range pages = loan->pages;
    uint64_t serial = loan->serial;
    assert(serial && !loan->lender);
    scanout_interval_release(loan);
    assert(scanout_interval_claim(loan,mmio,aperture_base,aperture_bytes,fence_end,pages));
    assert(loan->serial != serial);
}

bool boot_page_test_writer_held(uint64_t held_root, uint64_t physical, uint64_t alias, const void *owner)
{
    const struct bdw_boot_page *p = owner;
    if (!p || p != source.consumer) return false;
    const struct fixture *f = p->io.ctx;
    uint64_t address = mmio + 0x800000 + (uint64_t)f->index * 8;
    if (held_root == root && physical == mmio + (INTEL_GGTT_INVALIDATE_REGISTER & ~4095u))
        return alias == (uintptr_t)boot_page_invalidate_registers;
    return held_root == root && physical == (address & ~4095ull) &&
           alias == (uintptr_t)boot_page_registers && !is(f,"boot-page-writer-pin-lost") &&
           !(p->store_pending && f->stores && is(f,"boot-page-rollback-pin-lost"));
}

bool boot_page_test_aperture_held(uint64_t held_root, uint64_t physical, uint64_t alias)
{
    if (!source.consumer) return false;
    const struct fixture *f = source.consumer->io.ctx;
    return held_root == root && physical == aperture_base + 4096ull * f->index &&
           alias == (uintptr_t)boot_page_aperture &&
           !(f->apertures == 1 && is(f,"boot-page-baseline-bar2-pin-lost")) &&
           !(f->apertures == 2 && is(f,"boot-page-forward-bar2-pin-lost")) &&
           !(f->apertures == 3 && is(f,"boot-page-restored-bar2-pin-lost"));
}

static uint64_t clock_now(void *context)
{
    struct fixture *f = context;
    if (f->stores == 1 && is(f,"boot-page-clock-expired"))
        f->clock += SCANOUT_PUBLISH_DEADLINE_US;
    return ++f->clock;
}

static bool proof(void *context, const struct bdw_boot_page_source *s, struct bdw_boot_page_proof *p)
{
    struct fixture *f = context;
    assert(s == &source && (s->consumer == &trial || s->consumer == &other) && !display_access_allowed());
    uint32_t rights = BDW_PAGE_REQUIRED;
    rights &= ~f->lost_right;
    if (f->scoped_alias) {
        if (is(f,"boot-alias-bind-permanent-proof"))
            rights |= BDW_PAGE_ALIAS_RELINQUISHED;
        else if (!is(f,"boot-alias-bind-no-scope") &&
                 !(f->stores && is(f,"boot-alias-bind-scope-lost")) &&
                 !(f->invalidations == 2 && is(f,"boot-alias-bind-restore-scope-lost")))
            rights |= BDW_PAGE_ALIAS_RANGE_EXCLUSIVE;
        if (is(f,"boot-alias-bind-active-reader")) rights &= ~BDW_PAGE_PRIOR_ACCESS_RETIRED;
        if (is(f,"boot-alias-bind-firmware-open")) rights &= ~BDW_PAGE_FIRMWARE_EXCLUDED;
    } else if (f->inherited_bytes && !is(f,"boot-seed-alias-no-yield") &&
        !(is(f,"boot-seed-alias-yield-lost") && f->driver_range->sealed))
        rights |= BDW_PAGE_ALIAS_RELINQUISHED;
    if (is(f,"boot-page-no-port")) rights &= ~BDW_PAGE_ENGINE_PORTS_SEALED;
    if (is(f,"boot-page-no-proxy")) rights &= ~BDW_PAGE_PROXY_EXCLUDED;
    if (is(f,"boot-page-no-firmware")) rights &= ~BDW_PAGE_FIRMWARE_EXCLUDED;
    if (is(f,"boot-page-no-prior")) rights &= ~BDW_PAGE_PRIOR_ACCESS_RETIRED;
    if (is(f,"boot-range-no-prior") || is(f,"boot-seed-no-authority")) rights &= ~BDW_PAGE_PRIOR_ACCESS_RETIRED;
    if (is(f,"boot-page-no-alias")) rights &= ~BDW_PAGE_ALIASES_PINNED;
    if (f->apertures == 3 && is(f,"boot-page-rollback-alias-lost")) rights &= ~BDW_PAGE_ALIASES_PINNED;
    if (is(f,"boot-page-cache-lost") && f->stores) rights &= ~BDW_PAGE_BACKING_VISIBLE;
    if (trial.apertures) {
        struct scanout_interval competing = {0};
        assert(!scanout_interval_claim(&competing,mmio,aperture_base,aperture_bytes,fence_end,
                                       (struct scanout_space_range){f->index,1}));
        assert(!display_access_release(&s->binding.display,true));
    }
    if (f->driver_range) {
        struct scanout_interval competing = {0};
        scanout_interval_release(f->driver_range);
        assert(scanout_interval_held(f->driver_range,mmio,aperture_base,aperture_bytes,fence_end,
                                     f->driver_range->pages));
        assert(!scanout_interval_borrow_driver(&competing,f->driver_range,f,
                                               (struct scanout_space_range){f->index,1}));
    }
    *p = (struct bdw_boot_page_proof){.source=s,.driver=f,.epoch=1,.root=root,.at=f->clock,
        .driver_range=f->driver_range,.scratch=f->scratch,.inherited_backing=f->inherited,
        .inherited_bytes=f->inherited_bytes,
        .index=f->index,.rights=rights,.plane=0xd8000400,.programmed=0,.live=0};
    if (is(f,"boot-seed-alias-short-proof")) p->inherited_bytes -= 4096;
    if (is(f,"boot-alias-bind-short-proof")) p->inherited_bytes -= 4096;
    if (is(f,"boot-range-foreign-proof")) p->driver_range = NULL;
    if (is(f,"boot-range-scratch-drift") && f->stores) p->scratch += 4096;
    if (f->stores && (is(f,"boot-page-front-drift") || is(f,"boot-range-front-drift") ||
                      is(f,"boot-seed-front-drift"))) p->live = 4096;
    if (f->stores && is(f,"boot-page-epoch-lost")) ++p->epoch;
    if (is(f,"boot-page-stale-proof")) --p->at;
    return true;
}

static bool peer_writes_retired(void *context, const struct bdw_boot_page_source *s,
                                const struct scanout_interval *loan)
{
    struct fixture *f = context;
    assert(s == &source && s->binding.driver == f && s->binding.root == root &&
           s->binding.epoch == 1 && display_access_pinned(&s->binding.display));
    assert(loan == &s->consumer->interval || loan == s->consumer->outer_loan);
    assert(scanout_interval_held(loan,mmio,aperture_base,aperture_bytes,fence_end,
                                 (struct scanout_space_range){f->index,1}));
    return !f->peer_pending;
}

static bool read_pte(void *context, uint32_t offset, uint64_t *word)
{
    struct fixture *f = context;
    assert(offset == 0x800000 + 8 * f->index);
    *word = f->pte;
    return true;
}

static enum intel_gt_write exchange(void *context, uint32_t offset, uint64_t expected, uint64_t word)
{
    struct fixture *f = context;
    struct bdw_boot_page *p = source.consumer;
    const struct bdw_boot_page_io io = p->io;
    assert(offset == 0x800000 + 8 * f->index && f->stores < 2 && f->stores == f->invalidations);
    assert(!intel_bdw_boot_page_run(&other,&source,&io));
    if (f->seeding) assert(expected == f->original && word == (f->scratch | 1) && f->driver_range->sealed);
    else assert(expected == (!f->stores ? f->original : replacement) && word == (!f->stores ? replacement : f->original));
    uint64_t alias = (uintptr_t)boot_page_registers;
    volatile uint64_t *entry = &boot_page_registers[(offset & 4095u) / 8];
    *entry = f->pte;
    assert(intel_bdw_boot_page_store(p,&boot_page_test_guard,alias,offset+8,expected,word) == GT_WRITE_NONE);
    assert(intel_bdw_boot_page_store(p,&boot_page_test_guard,alias,offset,expected,word^4096) == GT_WRITE_NONE);
    assert(intel_bdw_boot_page_store(p,&boot_page_test_guard,alias+4096,offset,expected,word) == GT_WRITE_NONE);
    assert(*entry == f->pte);
    if (!f->stores && is(f,"boot-page-reissued-before-store")) reissue_loan(p);
    if (!f->stores && is(f,"boot-page-store-requester-lost"))
        f->lost_right = BDW_PAGE_REQUESTERS_EXCLUDED;
    if (f->stores && is(f,"boot-page-rollback-completion-lost"))
        f->lost_right = BDW_PAGE_PRIOR_ACCESS_RETIRED;
    if (f->stores && is(f,"boot-page-rollback-peer-pending"))
        f->peer_pending = true;
    enum intel_gt_write result = intel_bdw_boot_page_store(p,&boot_page_test_guard,alias,offset,expected,word);
    assert(intel_bdw_boot_page_store(p,&boot_page_test_guard,alias,offset,expected,word) == GT_WRITE_NONE);
    f->pte = *entry;
    if (result != GT_WRITE_NONE) ++f->stores;
    return is(f,"boot-page-uncertain-store") || is(f,"boot-seed-uncertain") ? GT_WRITE_UNCERTAIN : result;
}

static enum intel_gt_write invalidate(void *context)
{
    struct fixture *f = context;
    struct bdw_boot_page *p = source.consumer;
    assert(f->stores == f->invalidations + 1);
    uint64_t pte_alias = (uintptr_t)boot_page_registers;
    uint64_t reg_alias = (uintptr_t)boot_page_invalidate_registers;
    volatile uint32_t *reg = &boot_page_invalidate_registers[(INTEL_GGTT_INVALIDATE_REGISTER & 4095u) / 4u];
    bool nonzero = is(f,"boot-page-invalidate-not-zero");
    *reg = nonzero ? 0x80000000u : 0;
    assert(!intel_bdw_boot_page_post_invalidate(p,&boot_page_test_guard,pte_alias,reg_alias));
    assert(intel_bdw_boot_page_invalidate(p,&boot_page_test_guard,pte_alias,reg_alias+4096) == GT_WRITE_NONE);
    if (is(f,"boot-page-invalidate-requester-lost"))
        f->lost_right = BDW_PAGE_REQUESTERS_EXCLUDED;
    enum intel_gt_write issued = intel_bdw_boot_page_invalidate(p,&boot_page_test_guard,pte_alias,reg_alias);
    assert(intel_bdw_boot_page_invalidate(p,&boot_page_test_guard,pte_alias,reg_alias) == GT_WRITE_NONE);
    uint32_t expected = nonzero ? 0x80000000u : (f->lost_right ? 0 : 1);
    assert(*reg == expected);
    /* The model of the write-only register returns zero on a later load. */
    if (!is(f,"boot-page-invalidate-not-posted")) *reg = 0;
    return is(f,"boot-page-invalidate-uncertain") ? GT_WRITE_UNCERTAIN : issued;
}

static bool post_invalidate(void *context)
{
    struct fixture *f = context;
    struct bdw_boot_page *p = source.consumer;
    uint64_t pte_alias = (uintptr_t)boot_page_registers;
    uint64_t reg_alias = (uintptr_t)boot_page_invalidate_registers;
    assert(intel_bdw_boot_page_invalidate(p,&boot_page_test_guard,pte_alias,reg_alias) == GT_WRITE_NONE);
    if (!f->invalidations && is(f,"boot-page-reissued-before-post")) reissue_loan(p);
    if (is(f,"boot-page-post-completion-lost"))
        f->lost_right = BDW_PAGE_PRIOR_ACCESS_RETIRED;
    if (!intel_bdw_boot_page_post_invalidate(p,&boot_page_test_guard,pte_alias,reg_alias)) return false;
    assert(!intel_bdw_boot_page_post_invalidate(p,&boot_page_test_guard,pte_alias,reg_alias));
    assert(f->stores == f->invalidations + 1);
    ++f->invalidations;
    if ((f->stores == 1 && (is(f,"boot-page-stale-forward") || is(f,"boot-seed-stale") ||
                            is(f,"boot-seed-alias-stale"))) ||
        (f->stores == 2 && (is(f,"boot-page-stale-rollback") || is(f,"boot-range-stale-rollback") ||
                            is(f,"boot-alias-bind-stale-rollback")))) return true;
    f->cached = f->pte;
    return true;
}

static bool read_aperture(void *context, uint64_t physical, uint64_t words[2])
{
    struct fixture *f = context;
    assert(physical == aperture_base + 4096ull * f->index && f->stores == f->invalidations);
    assert(f->apertures++ < 3);
    const uint64_t *pixels;
    if (f->cached == replacement) pixels = source.binding.marker;
    else if (f->cached == (f->seeding ? f->scratch | 1 : f->original)) pixels = baseline;
    else return false;
    boot_page_aperture[0] = pixels[0];
    boot_page_aperture[511] = pixels[1];
    uint64_t alias = (uintptr_t)boot_page_aperture;
    struct bdw_boot_page *p = source.consumer;
    assert(!intel_bdw_boot_page_read_aperture(p,&boot_page_test_guard,alias,physical+4096,words));
    assert(!intel_bdw_boot_page_read_aperture(p,&boot_page_test_guard,alias+4096,physical,words));
    if (!intel_bdw_boot_page_read_aperture(p,&boot_page_test_guard,alias,physical,words)) return false;
    assert(!intel_bdw_boot_page_read_aperture(p,&boot_page_test_guard,alias,physical,words));
    if (!f->stores && is(f,"boot-page-foreign-pte")) f->pte ^= 4096;
    if (is(f,"boot-seed-close-drift")) f->pte ^= 4096;
    return true;
}

int test_bdw_boot_page(const char *mode)
{
    struct fixture f = {.mode=mode,.clock=100,.index=index,.original=original,.pte=original,.cached=original};
    struct display_access_token token;
    assert(display_access_acquire(123,&token));
    assert(scanout_interval_protect_boot_framebuffer(mmio,aperture_base,aperture_bytes,fence_end));
    source = (struct bdw_boot_page_source){.object=&source,.binding={.driver=&f,.epoch=1,.root=root,
        .mmio=mmio,.aperture=aperture_base,.aperture_bytes=aperture_bytes,.fence_end=fence_end,.display=token,
        .index=index,.plane=0xd8000400,.original=original,.backing=replacement-1,
        .marker={0x9a8b7c6d5e4f3210ULL,0xfedcba9876543210ULL}}};
    const struct bdw_boot_page_io io = {&f,proof,clock_now,read_pte,exchange,invalidate,post_invalidate,
                                         read_aperture,peer_writes_retired,NULL};
    f.peer_pending = is(&f,"boot-page-no-peer-drain");

    struct scanout_interval conflict = {0};
    if (is(&f,"boot-page-overlap"))
        assert(scanout_interval_import_firmware(&conflict,mmio,aperture_base,aperture_bytes,fence_end,
                                                 (struct scanout_space_range){index-1,3}));
    bool ok = intel_bdw_boot_page_run(&trial,&source,&io);
    assert(!intel_bdw_boot_page_run(&other,&source,&io));
    assert(!trial.store_pending && intel_bdw_boot_page_store(&trial,&boot_page_test_guard,
           (uintptr_t)boot_page_registers,0x800000+8*index,original,replacement) == GT_WRITE_NONE);
    uint64_t words[2];
    assert(!trial.aperture_pending && !intel_bdw_boot_page_read_aperture(&trial,&boot_page_test_guard,
           (uintptr_t)boot_page_aperture,aperture_base+4096ull*index,words));
    bool claimed = scanout_interval_held(&trial.interval,mmio,aperture_base,aperture_bytes,fence_end,
                                        (struct scanout_space_range){index,1});
    if (is(&f,"boot-page-roundtrip")) {
        assert(ok && trial.state == BDW_PAGE_RETURNED && !claimed && !source.consumer &&
               f.pte == original && f.cached == original && f.stores == 2 && f.invalidations == 2 && f.apertures == 3 &&
               trial.stores == 2 && trial.invalidation_writes == 2 && trial.invalidations == 2 &&
               trial.space.state == SPACE_CLOSED);
        assert(display_access_release(&token,true));
    } else if (is(&f,"boot-page-overlap") || is(&f,"boot-page-stale-proof") || !strncmp(mode,"boot-page-no-",13)) {
        assert(!ok && trial.state == BDW_PAGE_REFUSED && !claimed && !source.consumer &&
               f.pte == original && f.cached == original && !f.stores && !f.invalidations && !f.apertures);
        assert(display_access_release(&token,true));
    } else {
        assert(!ok && trial.state == BDW_PAGE_RETAINED && claimed && source.consumer == &trial);
        assert(!display_access_release(&token,true));
        if (is(&f,"boot-page-writer-pin-lost") || is(&f,"boot-page-baseline-bar2-pin-lost") ||
            is(&f,"boot-page-reissued-before-store") || is(&f,"boot-page-store-requester-lost"))
            assert(!f.stores && !f.invalidations && f.pte == original && f.cached == original);
        else if (is(&f,"boot-page-rollback-pin-lost") || is(&f,"boot-page-rollback-completion-lost") ||
                 is(&f,"boot-page-rollback-peer-pending"))
            assert(f.stores == 1 && f.invalidations == 1 && f.pte == replacement && f.cached == replacement);
        else if (is(&f,"boot-page-forward-bar2-pin-lost"))
            assert(f.stores == 1 && f.invalidations == 1 && trial.apertures == 1 &&
                   f.pte == replacement && f.cached == replacement);
        else if (is(&f,"boot-page-foreign-pte")) assert(!f.stores && f.pte != original);
        else if (is(&f,"boot-page-stale-rollback") || is(&f,"boot-page-rollback-alias-lost") ||
                 is(&f,"boot-page-restored-bar2-pin-lost")) {
            uint64_t cached = is(&f,"boot-page-stale-rollback") ? replacement : original;
            assert(f.stores == 2 && f.invalidations == 2 && f.pte == original && f.cached == cached);
            assert(trial.publication.state == PUB_FAULT && trial.space.leases[trial.range.slot].use == SPACE_QUARANTINED);
            assert(!scanout_space_release(&trial.space,&trial.range));
        }
        else {
            assert(f.stores == 1 && f.pte == replacement && f.cached == original);
            assert(f.invalidations == (unsigned)is(&f,"boot-page-stale-forward"));
            if (is(&f,"boot-page-uncertain-store")) assert(!trial.stores && trial.publication.writes == 1);
            if (is(&f,"boot-page-invalidate-not-zero") || is(&f,"boot-page-invalidate-requester-lost"))
                assert(trial.invalidate_write == GT_WRITE_NONE && !trial.invalidation_writes && !trial.invalidations);
            if (is(&f,"boot-page-invalidate-not-posted"))
                assert(trial.invalidate_write == GT_WRITE_DONE && trial.invalidation_writes == 1 && !trial.invalidations);
            if (is(&f,"boot-page-reissued-before-post") || is(&f,"boot-page-post-completion-lost"))
                assert(trial.invalidation_writes == 1 && !trial.invalidations && f.apertures == 1);
            if (is(&f,"boot-page-invalidate-uncertain"))
                assert(trial.invalidate_write == GT_WRITE_UNCERTAIN && !trial.invalidation_writes && !trial.invalidations);
        }
    }
    printf("PASS %s\n",mode);
    return 0;
}

int test_bdw_boot_range(const char *mode)
{
    const struct scanout_space_range managed = {16384, 4};
    const uint64_t scratch = 0x2100000;
    struct scanout_interval driver_range = {0}, occupied = {0}, copied;
    struct fixture f = {.mode=mode,.clock=100,.index=managed.first+1,.scratch=scratch,
        .driver_range=&driver_range,.original=scratch|1,.pte=scratch|1,.cached=scratch|1};
    struct display_access_token token;
    assert(display_access_acquire(123,&token));
    assert(scanout_interval_protect_boot_framebuffer(mmio,aperture_base,aperture_bytes,fence_end));
    assert(scanout_interval_import_firmware(&occupied,mmio,aperture_base,aperture_bytes,fence_end,
                                            (struct scanout_space_range){index,1}));
    assert(!scanout_interval_claim_driver(&driver_range,&f,mmio,aperture_base,aperture_bytes,fence_end,
                                         (struct scanout_space_range){index,1}));
    assert(!scanout_interval_claim_driver(&driver_range,&f,mmio,aperture_base,aperture_bytes,fence_end,
                                         (struct scanout_space_range){fence_end/4096-1,2}));
    const void *owner = is(&f,"boot-range-foreign-driver") ? &driver_range : (const void *)&f;
    assert(scanout_interval_claim_driver(&driver_range,owner,mmio,aperture_base,aperture_bytes,fence_end,managed));
    copied = driver_range;
    if (is(&f,"boot-range-outside")) f.index = managed.first + managed.pages;
    source = (struct bdw_boot_page_source){.object=&source,.binding={.driver=&f,.epoch=1,.root=root,
        .mmio=mmio,.aperture=aperture_base,.aperture_bytes=aperture_bytes,.fence_end=fence_end,.display=token,
        .index=f.index,.plane=0xd8000400,.original=f.original,.backing=replacement-1,
        .marker={0x9a8b7c6d5e4f3210ULL,0xfedcba9876543210ULL}},.driver_range=&driver_range,.scratch=scratch};
    if (is(&f,"boot-range-copy")) source.driver_range = &copied;
    if (is(&f,"boot-range-firmware")) {
        f.index = source.binding.index = index;
        source.driver_range = &occupied;
    }
    if (is(&f,"boot-range-no-scratch")) source.scratch = 0;
    if (is(&f,"boot-range-unmapped")) source.binding.original = f.original = f.pte = f.cached = 0;
    if (is(&f,"boot-range-foreign-original")) source.binding.original = original;
    const struct bdw_boot_page_io io = {&f,proof,clock_now,read_pte,exchange,invalidate,post_invalidate,
                                         read_aperture,peer_writes_retired,NULL};
    bool ok = intel_bdw_boot_page_run(&trial,&source,&io);
    bool retained = is(&f,"boot-range-stale-rollback") || is(&f,"boot-range-scratch-drift") ||
                    is(&f,"boot-range-front-drift");
    struct scanout_space_range page = {f.index,1};
    assert(scanout_interval_held(&trial.interval,mmio,aperture_base,aperture_bytes,fence_end,page) == retained);
    assert(scanout_interval_held(&occupied,mmio,aperture_base,aperture_bytes,fence_end,occupied.pages));
    assert(scanout_interval_held(&driver_range,mmio,aperture_base,aperture_bytes,fence_end,managed));
    if (is(&f,"boot-range-roundtrip")) {
        assert(ok && trial.state == BDW_PAGE_RETURNED && !source.consumer &&
               f.pte == f.original && f.cached == f.original && f.stores == 2 &&
               f.invalidations == 2 && f.apertures == 3 && trial.space.state == SPACE_CLOSED);
        struct scanout_interval loan = {0};
        assert(scanout_interval_borrow_driver(&loan,&driver_range,&f,page));
        scanout_interval_release(&loan);
    } else if (retained) {
        assert(!ok && trial.state == BDW_PAGE_RETAINED && source.consumer == &trial);
        assert(!scanout_space_release(&trial.space,&trial.range));
        if (is(&f,"boot-range-stale-rollback"))
            assert(f.stores == 2 && f.invalidations == 2 && f.pte == f.original && f.cached == replacement);
        else assert(f.stores == 1 && !f.invalidations && f.pte == replacement && f.cached == f.original);
    } else {
        assert(!ok && !source.consumer && f.pte == f.original && f.cached == f.original &&
               !f.stores && !f.invalidations && !f.apertures);
    }
    assert(display_access_release(&token,true) == !retained);
    scanout_interval_release(&driver_range);
    assert(scanout_interval_held(&driver_range,mmio,aperture_base,aperture_bytes,fence_end,managed) == retained);
    printf("PASS %s\n",mode);
    return 0;
}

int test_bdw_boot_alias_bind(const char *mode)
{
    const uint64_t inherited = 0x8c001000, bytes = 1484u * 4096u;
    const struct scanout_space_range page = {16385,1};
    struct scanout_interval driver_range = {0};
    struct fixture f = {.mode=mode,.clock=100,.index=page.first,.driver_range=&driver_range,
        .inherited=inherited,.inherited_bytes=bytes,.original=inherited|1,.pte=inherited|1,
        .cached=inherited|1,.scoped_alias=true};
    struct display_access_token token;
    assert(display_access_acquire(123,&token));
    assert(scanout_interval_protect_boot_framebuffer(mmio,aperture_base,aperture_bytes,fence_end));
    assert(scanout_interval_claim_driver(&driver_range,&f,mmio,aperture_base,aperture_bytes,fence_end,page));
    source = (struct bdw_boot_page_source){.object=&source,.binding={.driver=&f,.epoch=1,.root=root,
        .mmio=mmio,.aperture=aperture_base,.aperture_bytes=aperture_bytes,.fence_end=fence_end,.display=token,
        .index=f.index,.plane=0xd8000400,.original=f.original,.backing=replacement-1,
        .marker={0x9a8b7c6d5e4f3210ULL,0xfedcba9876543210ULL}},.driver_range=&driver_range,
        .inherited_backing=inherited,.inherited_bytes=bytes};
    const struct bdw_boot_page_io io = {&f,proof,clock_now,read_pte,exchange,invalidate,post_invalidate,
                                         read_aperture,peer_writes_retired,NULL};
    const bool overlap = is(&f,"boot-alias-bind-overlap-tail");
    const bool missing_extent = is(&f,"boot-alias-bind-no-extent");
    if (overlap) source.binding.backing = inherited + bytes - 4096;
    if (missing_extent) source.inherited_bytes = 0;
    assert(!intel_bdw_boot_page_run(&trial,&source,&io));
    bool ok = intel_bdw_boot_page_bind_alias(&trial,&source,&io);
    bool admitted = !overlap && !missing_extent;
    if (admitted) assert(!intel_bdw_boot_page_bind_alias(&other,&source,&io));

    bool passed = is(&f,"boot-alias-bind-roundtrip"), lost = is(&f,"boot-alias-bind-scope-lost");
    bool stale = is(&f,"boot-alias-bind-stale-rollback"), late = is(&f,"boot-alias-bind-restore-scope-lost");
    bool retained = lost || stale || late;
    bool returned_pte = passed || stale || late;
    assert(ok == passed && !driver_range.sealed);
    assert(trial.state == (passed ? BDW_PAGE_RETURNED : retained ? BDW_PAGE_RETAINED :
                          admitted ? BDW_PAGE_REFUSED : BDW_PAGE_NEW));
    assert(f.pte == (lost ? replacement : f.original));
    assert(f.cached == (stale ? replacement : f.original));
    assert(f.stores == (returned_pte ? 2u : (unsigned)lost));
    assert(f.invalidations == (returned_pte ? 2u : 0u));
    assert(source.consumer == (retained ? &trial : NULL));
    assert(scanout_interval_held(&trial.interval,mmio,aperture_base,aperture_bytes,fence_end,page) == retained);
    assert(scanout_interval_held(&driver_range,mmio,aperture_base,aperture_bytes,fence_end,page));
    assert(display_access_release(&token,true) == !retained);
    if (passed)
        assert(f.apertures == 3 && trial.publication.state == PUB_RETIRED && trial.space.state == SPACE_CLOSED);
    if (stale || late) assert(trial.space.leases[trial.range.slot].use == SPACE_QUARANTINED);
    printf("PASS %s\n",mode);
    return 0;
}

int test_bdw_boot_seed(const char *mode)
{
    const struct scanout_space_range page = {16385, 1};
    const bool partial = !strcmp(mode,"boot-seed-partial-range") || !strcmp(mode,"boot-seed-alias-partial-range");
    const struct scanout_space_range managed = partial ? (struct scanout_space_range){16385, 4} : page;
    const bool alias = !strncmp(mode,"boot-seed-alias-",16);
    const uint64_t inherited = 0x8c001000;
    const uint64_t scratch = !strcmp(mode,"boot-seed-alias-overlap") ? inherited+4096 : 0x2100000;
    struct scanout_interval driver_range = {0};
    struct fixture f = {.mode=mode,.clock=100,.index=page.first,.scratch=scratch,
                        .driver_range=&driver_range,.seeding=true};
    struct display_access_token token;
    assert(display_access_acquire(123,&token));
    assert(scanout_interval_protect_boot_framebuffer(mmio,aperture_base,aperture_bytes,fence_end));
    assert(scanout_interval_claim_driver(&driver_range,&f,mmio,aperture_base,aperture_bytes,fence_end,managed));
    source = (struct bdw_boot_page_source){.object=&source,.binding={.driver=&f,.epoch=1,.root=root,
        .mmio=mmio,.aperture=aperture_base,.aperture_bytes=aperture_bytes,.fence_end=fence_end,.display=token,
        .index=page.first,.plane=0xd8000400,.backing=scratch,.marker={baseline[0],baseline[1]}},
        .driver_range=&driver_range,.scratch=scratch};
    if (is(&f,"boot-seed-no-range")) source.driver_range = NULL;
    if (is(&f,"boot-seed-occupied")) f.pte = f.cached = original;
    if (alias) {
        source.inherited_backing = f.inherited = inherited;
        source.inherited_bytes = f.inherited_bytes = 0x600000;
        source.binding.original = f.original = inherited | 1;
        f.pte = f.cached = f.original;
        if (is(&f,"boot-seed-alias-changed-pte")) f.pte += 4096;
    }
    const uint64_t entry = f.pte;
    const struct bdw_boot_page_io io = {&f,proof,clock_now,read_pte,exchange,invalidate,post_invalidate,
                                         read_aperture,peer_writes_retired,NULL};
    if (alias) assert(!intel_bdw_boot_page_seed(&other,&source,&io) && !source.consumed && !f.stores);
    bool ok = alias ? intel_bdw_boot_page_seed_alias(&trial,&source,&io) : intel_bdw_boot_page_seed(&trial,&source,&io);
    if (partial) assert(!trial.object && !source.consumed && f.clock == 100);
    const bool lost_yield = is(&f,"boot-seed-alias-yield-lost");
    bool retained = is(&f,"boot-seed-uncertain") || is(&f,"boot-seed-stale") ||
                    is(&f,"boot-seed-front-drift") || is(&f,"boot-seed-close-drift") ||
                    is(&f,"boot-seed-alias-stale") || lost_yield;
    assert(scanout_interval_held(&trial.interval,mmio,aperture_base,aperture_bytes,fence_end,page) == retained);
    assert(driver_range.sealed == (ok || retained));
    assert(driver_range.seed_verified == ok);
    if (is(&f,"boot-seed-roundtrip") || is(&f,"boot-seed-alias-roundtrip")) {
        assert(ok && trial.state == BDW_PAGE_SEEDED && trial.seed_write == GT_WRITE_DONE &&
               !source.consumer && f.pte == (scratch | 1) && f.cached == f.pte && f.stores == 1 &&
               f.invalidations == 1 && f.apertures == 1);
        assert(!intel_bdw_boot_page_seed(&other,&source,&io));
        scanout_interval_release(&driver_range);
        assert(scanout_interval_held(&driver_range,mmio,aperture_base,aperture_bytes,fence_end,managed));
        f.seeding = false;
        f.inherited = f.inherited_bytes = 0;
        f.original = f.pte;
        f.stores = f.invalidations = f.apertures = 0;
        source = (struct bdw_boot_page_source){.object=&source,.binding=trial.binding,
            .driver_range=&driver_range,.scratch=scratch};
        source.binding.original = f.original;
        source.binding.backing = replacement - 1;
        source.binding.marker[0] ^= UINT64_MAX;
        source.binding.marker[1] ^= UINT64_MAX;
        assert(intel_bdw_boot_page_run(&other,&source,&io));
        assert(other.state == BDW_PAGE_RETURNED && f.stores == 2 && f.invalidations == 2 &&
               f.apertures == 3 && f.pte == f.original && f.cached == f.original);
    } else if (retained) {
        assert(!ok && trial.state == BDW_PAGE_RETAINED && source.consumer == &trial && f.stores == (unsigned)!lost_yield);
        if (lost_yield) assert(!f.invalidations && !f.apertures && f.pte == entry);
        if (is(&f,"boot-seed-uncertain"))
            assert(trial.seed_write == GT_WRITE_UNCERTAIN && !trial.stores && !f.invalidations);
    } else {
        assert(!ok && !source.consumer && !f.stores && !f.invalidations && !f.apertures);
        assert(f.pte == entry);
    }
    assert(display_access_release(&token,true) == !retained);
    scanout_interval_release(&driver_range);
    assert(scanout_interval_held(&driver_range,mmio,aperture_base,aperture_bytes,fence_end,managed) == (ok || retained));
    printf("PASS %s\n",mode);
    return 0;
}
