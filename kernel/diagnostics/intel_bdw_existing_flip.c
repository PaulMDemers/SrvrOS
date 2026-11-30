#include <srvros/intel_bdw_existing_flip.h>

#define BDW_EXISTING_IMAGE_WORDS (6144u * 904u / sizeof(uint32_t))

static bool overlaps(const volatile void *a, uint64_t an, const volatile void *b, uint64_t bn)
{
    uintptr_t x = (uintptr_t)a, y = (uintptr_t)b;
    return x > UINTPTR_MAX - an || y > UINTPTR_MAX - bn || (x < y + bn && y < x + an);
}

static bool vector(struct scanout_transfer *t, const struct scanout_transfer_token *token,
                   const struct bdw_existing_flip_io *io, const struct scanout_space_token *lease)
{
    if (t->state != TRANSFER_ACTIVE || !scanout_transfer_check(t, token)) return false;
    for (unsigned i = 0; i < BDW_EXISTING_PAGES; ++i) {
        uint64_t value;
        if (!io->read_pte(io->ctx, BDW_EXISTING_SLOT + i, &value) ||
            !scanout_space_verify_original(&t->space, lease, i, value) ||
            value != ((BDW_EXISTING_PHYSICAL + 4096ull * i) | 1)) return false;
    }
    return t->state == TRANSFER_ACTIVE && scanout_transfer_check(t, token);
}

static bool original_plane(const struct bdw_flip_io *plane)
{
    static const struct { uint32_t offset, mask, value; } checks[] = {
        {0x70180, UINT32_MAX, 0xd8000400}, {0x70188, UINT32_MAX, 6144},
        {0x6001c, UINT32_MAX, 0x059f0383}, {0x701a4, UINT32_MAX, 0},
        {0x7019c, ~8u, 0}, {0x701ac, UINT32_MAX, 0},
    };
    for (unsigned i = 0; i < sizeof(checks) / sizeof(checks[0]); ++i) {
        uint32_t word;
        if (!plane->read(plane->ctx, checks[i].offset, &word) ||
            (word & checks[i].mask) != checks[i].value) return false;
    }
    return true;
}

static bool finish_pixels(struct bdw_existing_flip *r, const struct bdw_existing_flip_io *io,
                          struct scanout_transfer *t, const struct scanout_transfer_token *token,
                          const uint32_t *backup, bool restoring)
{
    if (!scanout_transfer_check(t, token) || !io->visible(io->ctx, restoring) ||
        !scanout_transfer_check(t, token)) return false;
    for (unsigned i = 0; i < BDW_EXISTING_BYTES / sizeof(*backup); ++i) {
        uint32_t expected = restoring ? backup[i] : i < BDW_EXISTING_IMAGE_WORDS ? BDW_EXISTING_COLOR : 0;
        if (r->alias[i] != expected) return false;
    }
    if (!scanout_transfer_check(t, token) || !io->unmap(io->ctx, r->alias, BDW_EXISTING_BYTES)) return false;
    r->alias = 0;
    return true;
}

bool intel_bdw_existing_flip_run(struct bdw_existing_flip *r, struct scanout_transfer *t,
    const struct scanout_transfer_token *token, const struct bdw_existing_flip_io *io,
    const struct bdw_flip_trial_io *flip, uint32_t expected_crc, uint32_t *backup, uint32_t bytes)
{
    if (!r || r->stage || !t || t->state != TRANSFER_ACTIVE || !token || !io || !io->ctx ||
        !io->read_pte || !io->map || !io->unmap || !io->visible || !io->readers_retired ||
        !flip || !flip->admit || !flip->plane.read || flip->plane.ctx != io->ctx || flip->crc.context != io->ctx ||
        !expected_crc || expected_crc == UINT32_MAX || !backup || ((uintptr_t)backup & 3) ||
        bytes != BDW_EXISTING_BYTES || overlaps(backup, bytes, r, sizeof(*r)) ||
        overlaps(backup, bytes, t, sizeof(*t)) || overlaps(backup, bytes, io, sizeof(*io)) ||
        overlaps(backup, bytes, token, sizeof(*token)) || overlaps(backup, bytes, flip, sizeof(*flip)) ||
        t->manifest.first != BDW_EXISTING_SLOT || t->manifest.pages != BDW_EXISTING_PAGES ||
        t->manifest.aperture != 0xb0000000 || t->manifest.fence_end != 0x2200000 ||
        !scanout_transfer_check(t, token)) return false;

    r->stage = BDW_EXISTING_VALIDATE;
    if (!scanout_space_reserve(&t->space, t->owner, t->arena_epoch, BDW_EXISTING_PAGES, 64, &r->range))
        return false;
    if (r->range.first != BDW_EXISTING_SLOT || !vector(t, token, io, &r->range)) goto retain;
    if (!original_plane(&flip->plane) || !io->readers_retired(io->ctx)) {
        if (scanout_transfer_check(t, token) && scanout_space_release(&t->space, &r->range)) return false;
        goto retain;
    }
    if (!vector(t, token, io, &r->range) || !original_plane(&flip->plane)) goto retain;

    const uint64_t aperture = t->manifest.aperture + BDW_EXISTING_SLOT * 4096ull;
    r->stage = BDW_EXISTING_PAINT;
    r->alias = io->map(io->ctx, aperture, BDW_EXISTING_PHYSICAL, bytes);
    if (!r->alias && scanout_transfer_check(t, token) && scanout_space_release(&t->space, &r->range))
        return false;
    if (!r->alias || ((uintptr_t)r->alias & 3) || overlaps(backup, bytes, r->alias, bytes) ||
        !scanout_transfer_check(t, token) || !scanout_space_expose(&t->space, &r->range)) goto retain;
    for (unsigned i = 0; i < bytes / sizeof(*backup); ++i) backup[i] = r->alias[i];
    for (unsigned i = 0; i < bytes / sizeof(*backup); ++i)
        r->alias[i] = i < BDW_EXISTING_IMAGE_WORDS ? BDW_EXISTING_COLOR : 0;
    r->painted = true;
    if (!finish_pixels(r, io, t, token, backup, false) || !vector(t, token, io, &r->range)) goto retain;

    r->stage = BDW_EXISTING_FLIP;
    bool passed = intel_bdw_leased_flip_trial(&r->flip, flip, expected_crc, &r->range);
    if ((r->flip.forward.p.attempts && !r->flip.original_restored) || r->flip.original.retained ||
        r->flip.candidate.retained || r->flip.restored.retained) goto retain;

    r->stage = BDW_EXISTING_DRAIN;
    if (!io->readers_retired(io->ctx) || !vector(t, token, io, &r->range) ||
        !original_plane(&flip->plane)) goto retain;

    r->stage = BDW_EXISTING_RESTORE;
    r->alias = io->map(io->ctx, aperture, BDW_EXISTING_PHYSICAL, bytes);
    if (!r->alias || ((uintptr_t)r->alias & 3) || overlaps(backup, bytes, r->alias, bytes) ||
        !scanout_transfer_check(t, token)) goto retain;
    for (unsigned i = 0; i < bytes / sizeof(*backup); ++i) r->alias[i] = backup[i];
    if (!finish_pixels(r, io, t, token, backup, true) || !vector(t, token, io, &r->range)) goto retain;
    r->restored = true;
    if (!scanout_space_retire(&t->space, &r->range, SCANOUT_SPACE_RETIRE_ALL) ||
        !scanout_space_release(&t->space, &r->range)) goto retain;
    r->stage = BDW_EXISTING_DONE;
    return passed;

retain:
    (void)scanout_space_quarantine(&t->space, &r->range);
    r->retained = true;
    return false;
}
