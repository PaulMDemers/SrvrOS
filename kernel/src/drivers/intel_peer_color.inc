#include <srvros/intel_bdw_existing_flip.h>

/* The PCI and DMA trial has closed. Only touch the already displayed
 * Limine pixels, never the padding or any part of the second surface. */
static bool peer_color_front(struct edp_adapter *a)
{
    const struct intel_capture_fb *f = &result.fb;
    uint64_t hash;
    return f->physical == 0xb0000000 && f->width == 1440 && f->height == 900 &&
        f->pitch == 6144 && f->bpp == 32 && f->model == 1 && f->red_size == 8 &&
        f->green_size == 8 && f->blue_size == 8 && f->red_shift == 16 && f->green_shift == 8 &&
        !f->blue_shift && backing.pte[0] == 0x8c001001ull && edp_check_backing(a, &hash) &&
        edp_expect(a, 0x70180, UINT32_MAX, 0xd8000400u) &&
        edp_expect(a, 0x70188, UINT32_MAX, 6144) && edp_expect(a, 0x701a4, UINT32_MAX, 0) &&
        edp_expect(a, 0x7019c, ~8u, 0) && edp_expect(a, 0x701ac, UINT32_MAX, 0) &&
        edp_held(a);
}

enum peer_color_op { COLOR_SAVE, COLOR_PAINT, COLOR_RESTORE };

static bool peer_color_pixels(struct edp_adapter *a, enum peer_color_op op)
{
    if (!peer_color_front(a)) return false;
    volatile uint32_t *pixels = a->backing.fb->address;
    for (unsigned y = 0; y < 900; ++y) {
        if (!(y % 8) && !edp_held(a)) return false;
        volatile uint32_t *row = pixels + y * 1536;
        uint32_t *saved = peer_frame_stage + y * 1440;
        for (unsigned x = 0; x < 1440; ++x) {
            if (op == COLOR_SAVE) saved[x] = row[x];
            else row[x] = op == COLOR_PAINT ? BDW_EXISTING_COLOR : saved[x];
        }
    }
    __asm__ volatile("mfence" ::: "memory");
    return edp_held(a);
}

bool intel_peer_color_probe(bool *retained)
{
    static struct bdw_edp_baseline_report r[5];
    static bool attempted;
    struct edp_adapter *a = &edp_session;
    if (!retained || attempted || !peer_order.selected || peer_order.rounds != 2 ||
        !peer_trial.released || peer_trial.retained || peer_trial.stage != PEER_IDENTITY_COMPLETE)
        return false;
    attempted = true;
    *a = (struct edp_adapter){0};
    bool dirty = false, ok = false;
    unsigned n = 0;
    if (edp_smi_supported() && trial_adapter(&a->backing) && console_sync() &&
        display_access_acquire(EDP_LEASE, &a->lease)) {
        a->smi = edp_smi();
        a->pinned = display_access_pin(&a->lease);
        if (a->pinned && edp_map_all(a) && peer_color_pixels(a, COLOR_SAVE)) {
            for (; n < 5; ++n) {
                if (n) {
                    dirty = true;
                    if (!peer_color_pixels(a, (n & 1) ? COLOR_PAINT : COLOR_RESTORE)) break;
                    dirty = n & 1;
                }
                a->crc = &r[n];
                if (!edp_capture_crc(a, retained) || *retained) break;
                if (n) {
                    uint32_t gap = r[n].frame[0] - r[n-1].frame[3];
                    if (!intel_bdw_edp_baseline_same(&r[0], &r[n]) || !gap || gap >= 0x80000000u ||
                        (n == 1 ? r[n].crc[3] == r[0].crc[3] : r[n].crc[3] != r[n & 1].crc[3]))
                        break;
                }
            }
            ok = n == 5;
        }
        a->crc = NULL;
        if (dirty && !*retained && !a->map_fault && !trial_mapping_fault &&
            peer_color_pixels(a, COLOR_RESTORE)) dirty = false;
        *retained = *retained || dirty || a->map_fault || trial_mapping_fault ||
            !edp_unmap_all(a) || (a->pinned && !display_access_unpin(&a->lease)) ||
            !display_access_release(&a->lease, true);
    }
    for (unsigned i = 0; i < n; ++i)
        console_printf("intel-peer-color-window: v=1 index=%u first=%u last=%u crc2=%x crc3=%x backing=%x\n",
            (uint64_t)i, (uint64_t)r[i].frame[0], (uint64_t)r[i].frame[3],
            (uint64_t)r[i].crc[2], (uint64_t)r[i].crc[3], r[i].sample.backing_hash);
    console_printf("intel-peer-color: v=1 windows=%u rgb=%x complete=%u retained=%u alternate_writes=0 ggtt_writes=0\n",
        (uint64_t)n, (uint64_t)BDW_EXISTING_COLOR, (uint64_t)(ok && !*retained), (uint64_t)*retained);
    return ok && !*retained;
}
