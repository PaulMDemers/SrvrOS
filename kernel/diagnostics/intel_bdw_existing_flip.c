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
    if (intel_bdw_flip_trial_retained(&r->flip)) goto retain;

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

/* The boot fence is intentionally outside the allocatable space. Do not
 * manufacture a transfer or relax the generic range checks to use it. */
static bool fenced_held(const struct bdw_fenced_flip *r, const struct bdw_fenced_flip_io *io)
{
    return scanout_boot_gate_held(r, r->boot_gate) && display_access_pinned(&r->display) && r->generation &&
        intel_bdw_fenced_flip_drained(r) &&
        io->generation(io->pixels.ctx, &r->display) == r->generation &&
        intel_bdw_fenced_flip_drained(r) && display_access_pinned(&r->display) &&
        scanout_interval_boot_framebuffer_matches(0xc0000000, 0xb0000000, 0x10000000, BDW_EDP_FENCE_END);
}

struct fenced_panel {
    struct bdw_fenced_flip *writer;
    const struct bdw_fenced_flip_io *io;
};

static bool panel_held(void *context)
{
    const struct fenced_panel *panel = context;
    if (fenced_held(panel->writer,panel->io)) return true;
    panel->writer->retained = true;
    return false;
}

static bool fenced_vectors(const struct bdw_fenced_flip *r, const struct bdw_fenced_flip_io *io)
{
    if (!fenced_held(r, io) || !bdw_air_fences_match(io->pixels.ctx, io->read_register)) return false;
    for (unsigned i = 0; i < BDW_EDP_BACKING_PAGES; ++i) {
        uint64_t front, back;
        if (!(i % 128) && !fenced_held(r, io)) return false;
        if (!io->pixels.read_pte(io->pixels.ctx, i, &front) || front != 0x8c001001ull + i * 4096ull ||
            !io->pixels.read_pte(io->pixels.ctx, BDW_EDP_FENCED_SLOT + i, &back) ||
            back != BDW_FENCED_PHYSICAL + i * 4096ull + 1) return false;
    }
    return fenced_held(r, io) && bdw_air_fences_match(io->pixels.ctx, io->read_register) &&
        fenced_held(r, io);
}

_Static_assert(BDW_FENCED_IMAGE_BYTES + 128u * 4096u == BDW_FENCED_BYTES &&
    BDW_EDP_FENCED_BASE % (6144u * 8u) == 0 && BDW_FENCED_IMAGE_BYTES % (6144u * 8u) == 0,
    "CPU access covers complete tile rows and excludes the display tail");

static bool fenced_pixels(struct bdw_fenced_flip *r, const struct bdw_fenced_flip_io *io,
                          uint32_t *backup, bool restore)
{
    const struct bdw_existing_flip_io *p = &io->pixels;
    if (!fenced_held(r, io)) return false;
    r->alias = p->map(p->ctx, 0xb0000000ull + BDW_EDP_FENCED_BASE, BDW_FENCED_PHYSICAL, BDW_FENCED_IMAGE_BYTES);
    if (!r->alias || ((uintptr_t)r->alias & 3) ||
        overlaps(r->alias, BDW_FENCED_IMAGE_BYTES, backup, BDW_FENCED_IMAGE_BYTES) ||
        overlaps(r->alias, BDW_FENCED_IMAGE_BYTES, r, sizeof(*r)) ||
        !fenced_vectors(r, io)) return false;
    const unsigned words = BDW_FENCED_IMAGE_BYTES / sizeof(*backup);
    if (!restore) {
        for (unsigned i = 0; i < words; ++i) {
            if (!(i % 16384) && !fenced_held(r, io)) return false;
            backup[i] = r->alias[i];
        }
    }
    for (unsigned i = 0; i < words; ++i) {
        if (!(i % 16384) && !fenced_held(r, io)) return false;
        r->alias[i] = restore ? backup[i] : BDW_EXISTING_COLOR;
    }
    if (!restore) r->painted = true;
    if (!fenced_held(r, io) || !p->visible(p->ctx, restore)) return false;
    for (unsigned i = 0; i < words; ++i) {
        if (!(i % 16384) && !fenced_held(r, io)) return false;
        if (r->alias[i] != (restore ? backup[i] : BDW_EXISTING_COLOR)) return false;
    }
    if (!fenced_held(r, io) || !p->unmap(p->ctx, r->alias, BDW_FENCED_IMAGE_BYTES)) return false;
    r->alias = 0;
    return fenced_vectors(r, io);
}

bool intel_bdw_fenced_flip_run(struct bdw_fenced_flip *r, const struct display_access_token *display,
    const struct bdw_fenced_flip_io *io, const struct bdw_flip_trial_io *flip,
    uint32_t expected_crc, uint32_t *backup, uint32_t bytes)
{
    if (!r || r->stage || !display || !io || !io->generation || !io->read_register || !flip ||
        !flip->crc.held || !flip->crc.snapshot || !flip->crc.read || !flip->crc.write ||
        !flip->crc.delay || !flip->crc.now || flip->plane.now != flip->crc.now ||
        !flip->plane.read || !flip->plane.write || !flip->plane.ownership || !flip->admit ||
        !flip->plane.ctx || flip->plane.ctx != io->pixels.ctx || flip->crc.context != io->pixels.ctx ||
        !io->pixels.read_pte || !io->pixels.map || !io->pixels.unmap || !io->pixels.visible ||
        !io->pixels.readers_retired || !expected_crc || expected_crc == UINT32_MAX ||
        !backup || ((uintptr_t)backup & 3) || bytes != BDW_FENCED_IMAGE_BYTES ||
        overlaps(backup, bytes, r, sizeof(*r)) || overlaps(backup, bytes, display, sizeof(*display)) ||
        overlaps(backup, bytes, io, sizeof(*io)) || overlaps(backup, bytes, flip, sizeof(*flip)) ||
        r->boot_gate || r->drain.object || !io->traffic.peer_writes_retired ||
        io->binding.display.owner != display->owner || io->binding.display.epoch != display->epoch) return false;

    uint64_t gate = scanout_boot_gate_enter(r, 0xc0000000, 0xb0000000, 0x10000000, BDW_EDP_FENCE_END);
    if (!gate) return false;
    if (!display_access_pin(display)) {
        scanout_boot_gate_leave(r, gate);
        return false;
    }
    r->boot_gate = gate;
    r->display = *display;
    r->stage = BDW_EXISTING_VALIDATE;
    r->generation = io->generation(io->pixels.ctx, &r->display);
    bool passed = false;
    if (!r->generation) goto close;
    if (!intel_bdw_fenced_flip_drain(r,io)) {
        if (r->drain.state == BDW_DRAIN_RETAINED ||
            io->generation(io->pixels.ctx,&r->display) != r->generation) goto retain;
        goto close;
    }
    if (!fenced_vectors(r, io) || !original_plane(&flip->plane) || !fenced_held(r, io)) goto retain;
    if (!io->pixels.readers_retired(io->pixels.ctx)) goto close;
    if (!fenced_vectors(r, io) || !original_plane(&flip->plane)) goto retain;

    r->stage = BDW_EXISTING_PAINT;
    if (!fenced_pixels(r, io, backup, false)) goto retain;
    r->stage = BDW_EXISTING_FLIP;
    struct fenced_panel panel = {r,io};
    const struct bdw_fenced_trial_owner owner = {r,r->drain.binding.root,&panel,panel_held};
    passed = intel_bdw_fenced_flip_trial(&r->flip, flip, expected_crc, &owner);
    if (intel_bdw_flip_trial_retained(&r->flip) || !fenced_held(r, io)) goto retain;

    r->stage = BDW_EXISTING_DRAIN;
    if (!io->pixels.readers_retired(io->pixels.ctx) || !fenced_vectors(r, io) ||
        !original_plane(&flip->plane)) goto retain;
    r->stage = BDW_EXISTING_RESTORE;
    if (!fenced_pixels(r, io, backup, true)) goto retain;
    r->restored = true;
    r->stage = BDW_EXISTING_DONE;
close:
    if ((r->drain.state == BDW_DRAIN_RETURNED && !fenced_held(r, io)) || !display_access_unpin(&r->display)) goto retain;
    if (!scanout_boot_gate_leave(r, r->boot_gate)) goto retain;
    return passed;
retain:
    r->retained = true;
    return false;
}
