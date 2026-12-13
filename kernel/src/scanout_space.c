#include <srvros/scanout_space.h>
#include <stddef.h>

static bool range_valid(struct scanout_space_range r, uint32_t pages) {
    return r.pages && r.first < pages && r.pages <= pages - r.first;
}
static bool same_extent(struct scanout_space_range a, struct scanout_space_range b) {
    return a.first == b.first && a.pages == b.pages;
}
static struct scanout_interval *intervals;
static struct scanout_interval boot_framebuffer;
static uint64_t interval_serial;

static bool compatible(const struct scanout_interval *a, const struct scanout_interval *b) {
    bool separate = a->aperture + a->aperture_bytes <= b->aperture ||
                    b->aperture + b->aperture_bytes <= a->aperture;
    if (a->mmio != b->mmio) return separate;
    return a->aperture == b->aperture && a->aperture_bytes == b->aperture_bytes &&
           a->fence_end == b->fence_end && (a->pages.first + a->pages.pages <= b->pages.first ||
                                             b->pages.first + b->pages.pages <= a->pages.first);
}

static bool register_interval(struct scanout_interval *node, uint64_t mmio, uint64_t aperture,
                              uint64_t bytes, uint64_t fence_end, struct scanout_space_range pages,
                              const struct scanout_interval *lender, bool firmware,
                              const void *driver, uint32_t address_pages) {
    if (!node || !mmio || !aperture || !bytes || bytes > SCANOUT_SPACE_PAGES * 4096ull ||
        ((mmio | aperture | bytes | fence_end) & 4095) || aperture > UINT64_MAX - bytes ||
        !fence_end || fence_end > bytes || interval_serial == UINT64_MAX ||
        !range_valid(pages, address_pages)) return false;
    struct scanout_interval candidate = {.mmio=mmio, .aperture=aperture, .aperture_bytes=bytes,
        .fence_end=fence_end, .pages=pages, .address_pages=address_pages,
        .firmware=firmware, .driver=driver, .lender=lender};
    if (boot_framebuffer.mmio && !compatible(&candidate, &boot_framebuffer)) return false;
    bool found = !lender;
    for (struct scanout_interval *held = intervals; held; held = held->next) {
        if (held == node) return false;
        if (held == lender) {
            bool owner = driver ? held->driver == driver && !held->firmware && !held->lender : held->firmware;
            if (!owner || held->mmio != mmio || held->aperture != aperture ||
                held->aperture_bytes != bytes || held->fence_end != fence_end ||
                held->address_pages != address_pages ||
                pages.first < held->pages.first ||
                pages.first + pages.pages > held->pages.first + held->pages.pages) return false;
            found = true;
        } else if (!compatible(&candidate, held)) return false;
    }
    if (!found) return false;
    candidate.serial = ++interval_serial;
    *node = candidate;
    /* Only child leases participate in the releasable list. */
    if (node != &boot_framebuffer) {
        node->next = intervals;
        intervals = node;
    }
    return true;
}

bool scanout_interval_boot_framebuffer_matches(uint64_t mmio, uint64_t aperture,
                                              uint64_t bytes, uint64_t fence_end) {
    return mmio && mmio == boot_framebuffer.mmio && aperture == boot_framebuffer.aperture &&
           bytes == boot_framebuffer.aperture_bytes && fence_end == boot_framebuffer.fence_end;
}

static const void *boot_owner;
static uint64_t boot_generation;

uint64_t scanout_boot_gate_enter(const void *owner, uint64_t mmio, uint64_t aperture,
                                 uint64_t bytes, uint64_t fence_end)
{
    if (!owner || boot_owner || boot_generation == UINT64_MAX ||
        !scanout_interval_boot_framebuffer_matches(mmio, aperture, bytes, fence_end)) return 0;
    boot_owner = owner;
    return ++boot_generation;
}

bool scanout_boot_gate_held(const void *owner, uint64_t serial)
{
    return owner && owner == boot_owner && serial == boot_generation;
}

bool scanout_boot_gate_leave(const void *owner, uint64_t serial)
{
    if (!scanout_boot_gate_held(owner, serial)) return false;
    boot_owner = NULL;
    return true;
}

bool scanout_interval_protect_boot_framebuffer(uint64_t mmio, uint64_t aperture,
                                              uint64_t bytes, uint64_t fence_end) {
    if (boot_framebuffer.mmio)
        return scanout_interval_boot_framebuffer_matches(mmio, aperture, bytes, fence_end);
    return register_interval(&boot_framebuffer, mmio, aperture, bytes, fence_end,
                             (struct scanout_space_range){0, (uint32_t)(fence_end / 4096)}, NULL,
                             false, NULL, (uint32_t)(bytes / 4096));
}

bool scanout_interval_claim(struct scanout_interval *node, uint64_t mmio, uint64_t aperture,
                            uint64_t bytes, uint64_t fence_end, struct scanout_space_range pages) {
    return pages.first >= fence_end / 4096 &&
           register_interval(node, mmio, aperture, bytes, fence_end, pages, NULL, false, NULL, (uint32_t)(bytes / 4096));
}

/* Keep the physical BAR identity unchanged so all clients share the same
 * registry even when a command address has no CPU aperture alias. */
static bool claim_gpu_only(struct scanout_interval *node, const void *driver, uint64_t mmio, uint64_t aperture,
                                     uint64_t bytes, uint64_t fence_end, uint64_t ggtt_bytes,
                                     struct scanout_space_range pages) {
    if (!scanout_interval_boot_framebuffer_matches(mmio, aperture, bytes, fence_end) ||
        !ggtt_bytes || ggtt_bytes > 0x800000 || (ggtt_bytes & 4095) || pages.first < bytes / 4096)
        return false;
    return register_interval(node, mmio, aperture, bytes, fence_end, pages, NULL, false, driver,
                             (uint32_t)(ggtt_bytes / sizeof(uint64_t)));
}

bool scanout_interval_claim_gpu_only(struct scanout_interval *node, uint64_t mmio, uint64_t aperture,
                                     uint64_t bytes, uint64_t fence_end, uint64_t ggtt_bytes,
                                     struct scanout_space_range pages) {
    return claim_gpu_only(node, NULL, mmio, aperture, bytes, fence_end, ggtt_bytes, pages);
}

bool scanout_interval_claim_driver_gpu_only(struct scanout_interval *node, const void *driver,
                                            uint64_t mmio, uint64_t aperture, uint64_t bytes,
                                            uint64_t fence_end, uint64_t ggtt_bytes,
                                            struct scanout_space_range pages) {
    return driver && claim_gpu_only(node, driver, mmio, aperture, bytes, fence_end, ggtt_bytes, pages);
}

bool scanout_interval_import_firmware(struct scanout_interval *node, uint64_t mmio, uint64_t aperture,
                                      uint64_t bytes, uint64_t fence_end, struct scanout_space_range pages) {
    return scanout_interval_boot_framebuffer_matches(mmio, aperture, bytes, fence_end) &&
           register_interval(node, mmio, aperture, bytes, fence_end, pages, NULL, true, NULL, (uint32_t)(bytes / 4096));
}

bool scanout_interval_borrow(struct scanout_interval *node, const struct scanout_interval *firmware,
                             uint64_t mmio, uint64_t aperture, uint64_t bytes, uint64_t fence_end,
                             struct scanout_space_range pages) {
    return firmware && register_interval(node, mmio, aperture, bytes, fence_end, pages, firmware,
                                         false, NULL, (uint32_t)(bytes / 4096));
}

bool scanout_interval_claim_driver(struct scanout_interval *node, const void *driver,
                                   uint64_t mmio, uint64_t aperture, uint64_t bytes, uint64_t fence_end,
                                   struct scanout_space_range pages) {
    return driver && scanout_interval_boot_framebuffer_matches(mmio, aperture, bytes, fence_end) &&
           register_interval(node, mmio, aperture, bytes, fence_end, pages, NULL,
                             false, driver, (uint32_t)(bytes / 4096));
}

static bool seed_verified(const struct scanout_interval *owner) {
    return owner->sealed && owner->seed_verified && same_extent(owner->pages, owner->seed_pages);
}

bool scanout_interval_borrow_driver(struct scanout_interval *node, const struct scanout_interval *owner,
                                    const void *driver, struct scanout_space_range pages) {
    return owner && driver && (!owner->sealed || seed_verified(owner)) &&
        register_interval(node, owner->mmio, owner->aperture, owner->aperture_bytes,
        owner->fence_end, pages, owner, false, driver, owner->address_pages);
}

bool scanout_interval_held(const struct scanout_interval *node,uint64_t mmio,uint64_t aperture,
                           uint64_t bytes,uint64_t fence_end,struct scanout_space_range pages) {
    for (const struct scanout_interval *held = intervals; held; held = held->next)
        if (held == node)
            return held->mmio == mmio && held->aperture == aperture && held->aperture_bytes == bytes &&
                   held->fence_end == fence_end && held->pages.first == pages.first && held->pages.pages == pages.pages;
    return false;
}

bool scanout_interval_driver_loan_held(const struct scanout_interval *loan, const void *driver,
                                       uint64_t serial) {
    if (!loan || !driver || !serial || loan->serial != serial || loan->driver != driver ||
        loan->firmware || !loan->lender || !range_valid(loan->pages, loan->address_pages) ||
        !scanout_interval_held(loan, loan->mmio, loan->aperture, loan->aperture_bytes,
                                 loan->fence_end, loan->pages)) return false;
    const struct scanout_interval *owner = loan->lender;
    for (const struct scanout_interval *held = intervals; held; held = held->next) {
        if (held != owner) continue;
        return !held->lender && !held->firmware && held->driver == driver && seed_verified(held) &&
               held->mmio == loan->mmio && held->aperture == loan->aperture &&
               held->aperture_bytes == loan->aperture_bytes && held->fence_end == loan->fence_end &&
               held->address_pages == loan->address_pages &&
               range_valid(held->pages, held->address_pages) &&
               held->pages.first <= loan->pages.first &&
               loan->pages.first + loan->pages.pages <= held->pages.first + held->pages.pages;
    }
    return false;
}

bool scanout_interval_driver_gpu_loan_held(const struct scanout_interval *loan, const void *driver,
                                           uint64_t serial) {
    return loan && loan->pages.first >= loan->aperture_bytes / 4096 &&
        scanout_interval_driver_loan_held(loan,driver,serial);
}

static bool seed_loan_held(const struct scanout_interval *loan, const struct scanout_interval *owner,
                           const void *driver) {
    return loan && owner && driver && loan->serial && loan->lender == owner &&
        loan->driver == driver && owner->driver == driver && !loan->firmware && !owner->firmware && !owner->lender &&
        loan->address_pages == owner->address_pages && range_valid(owner->pages,owner->address_pages) &&
        same_extent(loan->pages,owner->pages) &&
        scanout_interval_held(loan,owner->mmio,owner->aperture,owner->aperture_bytes,owner->fence_end,loan->pages) &&
        scanout_interval_held(owner,owner->mmio,owner->aperture,owner->aperture_bytes,owner->fence_end,owner->pages);
}

bool scanout_interval_seal_driver(const struct scanout_interval *loan,
                                  struct scanout_interval *owner, const void *driver) {
    if (!seed_loan_held(loan,owner,driver) || owner->sealed)
        return false;
    owner->sealed = true;
    owner->seed_loan_serial = loan->serial;
    owner->seed_pages = loan->pages;
    return true;
}

bool scanout_interval_confirm_driver_seed(const struct scanout_interval *loan,
                                          struct scanout_interval *owner, const void *driver) {
    if (!seed_loan_held(loan,owner,driver) || !owner->sealed || owner->seed_verified ||
        owner->seed_loan_serial != loan->serial || !same_extent(loan->pages, owner->seed_pages))
        return false;
    owner->seed_verified = true;
    return true;
}

void scanout_interval_release(struct scanout_interval *node) {
    struct scanout_interval **link = &intervals;
    while (*link && *link != node) link = &(*link)->next;
    if (*link && !node->firmware && !node->sealed) {
        if (node->driver && !node->lender) {
            for (const struct scanout_interval *held = intervals; held; held = held->next)
                if (held->lender == node) return;
        }
        *link = node->next;
        node->next = 0;
    }
}

static bool ranges_valid(const struct scanout_space_range *r, uint32_t count, uint32_t pages) {
    if (count > SCANOUT_SPACE_RANGES || (count && !r)) return false;
    for (uint32_t i = 0; i < count; i++) if (!range_valid(r[i], pages)) return false;
    return true;
}
static bool live(const struct scanout_space *s) {
    return s && s->object==s && s->epoch && s->owner && s->pages && s->pages <= SCANOUT_SPACE_PAGES &&
           s->base <= UINT32_MAX - s->pages &&
           (s->state == SPACE_ACTIVE || s->state == SPACE_CLOSING || s->state == SPACE_FAULT);
}
static void mark(struct scanout_space *s, uint32_t first, uint32_t pages, bool free) {
    for (uint32_t p = first; p < first + pages; p++) {
        uint64_t mask = 1ull << (p % 64);
        if (free) s->available[p / 64] |= mask;
        else s->available[p / 64] &= ~mask;
    }
}
static void finish_close(struct scanout_space *s) {
    if (s->state != SPACE_CLOSING) return;
    for (uint32_t i = 0; i < SCANOUT_SPACE_LEASES; i++) if (s->leases[i].use) return;
    s->state = SPACE_CLOSED;
}
bool scanout_space_open(struct scanout_space *s, struct scanout_space_pool *pool, uint64_t owner,
                        uint32_t pages, const struct scanout_space_range *managed, uint32_t managed_count,
                        const struct scanout_space_range *protected, uint32_t protected_count) {
    if (!s || (s->object && s->object!=s) || !pool || !owner || !pages || pages > SCANOUT_SPACE_PAGES ||
        (s->state != SPACE_EMPTY && s->state != SPACE_CLOSED) ||
        pool->epoch < s->epoch || pool->epoch == UINT64_MAX ||
        !ranges_valid(managed, managed_count, pages) || !ranges_valid(protected, protected_count, pages)) return false;
    /* Save the small range lists before changing the object, including when
     * a caller stores its import inside the previous object. */
    struct scanout_space_range grants[SCANOUT_SPACE_RANGES], guards[SCANOUT_SPACE_RANGES];
    for (uint32_t i = 0; i < managed_count; i++) grants[i] = managed[i];
    for (uint32_t i = 0; i < protected_count; i++) guards[i] = protected[i];
    *s = (struct scanout_space){.object=s, .epoch = ++pool->epoch, .owner = owner, .state = SPACE_ACTIVE, .pages = pages};
    for (uint32_t i = 0; i < managed_count; i++) mark(s, grants[i].first, grants[i].pages, true);
    for (uint32_t i = 0; i < protected_count; i++) mark(s, guards[i].first, guards[i].pages, false);
    return true;
}
static bool originals_disjoint(struct scanout_space *s, struct scanout_space_pool *pool,
                               uint32_t pages, const uint64_t *originals) {
    if (!s || !pool || !originals) return false;
    uintptr_t base = (uintptr_t)originals, space = (uintptr_t)s, epoch = (uintptr_t)pool;
    uint64_t bytes = (uint64_t)pages * sizeof(*originals);
    return !(base % _Alignof(uint64_t)) && bytes <= UINTPTR_MAX - base &&
        space <= UINTPTR_MAX - sizeof(*s) && epoch <= UINTPTR_MAX - sizeof(*pool) &&
        (base >= space + sizeof(*s) || space >= base + bytes) &&
        (base >= epoch + sizeof(*pool) || epoch >= base + bytes);
}
bool scanout_space_open_transferred(struct scanout_space *s, struct scanout_space_pool *pool, uint64_t owner,
                                    uint32_t pages, struct scanout_space_range managed,
                                    struct scanout_space_range protected, const uint64_t *originals) {
    if (!range_valid(managed, pages) || !range_valid(protected, pages) ||
        (managed.first < protected.first + protected.pages && protected.first < managed.first + managed.pages) ||
        !originals_disjoint(s, pool, managed.pages, originals)) return false;
    if (!scanout_space_open(s, pool, owner, pages, &managed, 1, &protected, 1)) return false;
    s->originals = originals;
    s->original_range = managed;
    return true;
}
bool scanout_space_open_gpu_transferred(struct scanout_space *s, struct scanout_space_pool *pool,
                                        uint64_t owner, struct scanout_space_range managed,
                                        const uint64_t *originals) {
    if (!managed.first || !managed.pages || managed.pages > UINT32_MAX - managed.first ||
        !originals_disjoint(s, pool, managed.pages, originals)) return false;
    const struct scanout_space_range local = {0, managed.pages};
    if (!scanout_space_open(s, pool, owner, managed.pages, &local, 1, NULL, 0)) return false;
    s->base = managed.first;
    s->originals = originals;
    s->original_range = managed;
    return true;
}
bool scanout_space_reserve(struct scanout_space *s, uint64_t owner, uint64_t epoch,
                           uint32_t pages, uint32_t align, struct scanout_space_token *out) {
    if (!live(s) || s->state != SPACE_ACTIVE || owner != s->owner || epoch != s->epoch || !out ||
        !pages || pages > s->pages || !align || align > s->pages || (align & (align - 1)) || s->serial == UINT64_MAX) return false;
    uint32_t slot = 0;
    while (slot < SCANOUT_SPACE_LEASES && s->leases[slot].use) slot++;
    if (slot == SCANOUT_SPACE_LEASES) return false;
    for (uint32_t first = (0u - s->base) & (align - 1); first <= s->pages - pages;) {
        uint32_t n = 0;
        while (n < pages && (s->available[(first + n) / 64] & (1ull << ((first + n) % 64)))) n++;
        if (n == pages) {
            mark(s, first, pages, false);
            first += s->base;
            s->leases[slot] = (struct scanout_space_entry){++s->serial, first, pages, SPACE_RESERVED};
            *out = (struct scanout_space_token){s, s->epoch, s->serial, slot, first, pages};
            return true;
        }
        /* Everything up to the first occupied page cannot fit this request. */
        first += n + align - ((s->base + first + n) & (align - 1));
    }
    return false;
}
static struct scanout_space_entry *entry(struct scanout_space *s, const struct scanout_space_token *t) {
    if (!live(s) || !t || t->object != s || t->epoch != s->epoch || !t->serial || t->slot >= SCANOUT_SPACE_LEASES) return 0;
    struct scanout_space_entry *e = &s->leases[t->slot];
    if (!e->use || e->serial != t->serial || e->first != t->first || e->pages != t->pages ||
        e->first < s->base || !range_valid((struct scanout_space_range){e->first-s->base,e->pages},s->pages)) return 0;
    return e;
}
bool scanout_space_verify_original(struct scanout_space *s, const struct scanout_space_token *t,
                                   uint32_t offset, uint64_t value) {
    const struct scanout_space_entry *e = entry(s, t);
    if (!e || s->state == SPACE_FAULT || offset >= e->pages ||
        (e->use != SPACE_RESERVED && e->use != SPACE_EXPOSED))
        return false;
    if (!s->originals && !s->original_range.pages) return true;
    uint32_t page = e->first + offset;
    if (s->originals && page >= s->original_range.first && page - s->original_range.first < s->original_range.pages &&
        s->originals[page - s->original_range.first] == value)
        return true;
    s->state = SPACE_FAULT;
    return false;
}
bool scanout_space_expose(struct scanout_space *s, const struct scanout_space_token *t) {
    struct scanout_space_entry *e = entry(s, t);
    if (!e || s->state != SPACE_ACTIVE || e->use != SPACE_RESERVED) return false;
    e->use = SPACE_EXPOSED;
    return true;
}
bool scanout_space_retire(struct scanout_space *s, const struct scanout_space_token *t, uint32_t proof) {
    struct scanout_space_entry *e = entry(s, t);
    if (!e || e->use != SPACE_EXPOSED || proof != SCANOUT_SPACE_RETIRE_ALL) return false;
    e->use = SPACE_RETIRED;
    return true;
}
bool scanout_space_quarantine(struct scanout_space *s, const struct scanout_space_token *t) {
    struct scanout_space_entry *e = entry(s, t);
    if (!e || e->use != SPACE_EXPOSED) return false;
    e->use = SPACE_QUARANTINED;
    s->state = SPACE_FAULT;
    return true;
}
bool scanout_space_release(struct scanout_space *s, const struct scanout_space_token *t) {
    struct scanout_space_entry *e = entry(s, t);
    if (!e || (e->use != SPACE_RESERVED && e->use != SPACE_RETIRED)) return false;
    mark(s, e->first - s->base, e->pages, true);
    e->use = SPACE_UNUSED;
    finish_close(s);
    return true;
}
bool scanout_space_close(struct scanout_space *s, uint64_t owner, uint64_t epoch) {
    if (!live(s) || s->state == SPACE_FAULT || owner != s->owner || epoch != s->epoch) return false;
    s->state = SPACE_CLOSING;
    finish_close(s);
    return true;
}
