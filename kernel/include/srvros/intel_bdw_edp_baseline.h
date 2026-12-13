#ifndef SRVROS_INTEL_BDW_EDP_BASELINE_H
#define SRVROS_INTEL_BDW_EDP_BASELINE_H

#include <srvros/intel_bdw_edp_source.h>

#define BDW_EDP_CRC_CTL 0x60050u
#define BDW_EDP_CRC_RES 0x60064u
#define BDW_EDP_FRAME 0x70040u
#define BDW_EDP_PIPE_IMR 0x44404u
#define BDW_EDP_PIPE_IIR 0x44408u
#define BDW_EDP_PIPE_IER 0x4440cu
#define BDW_EDP_FIFO_UNDERRUN (1u << 31)
#define BDW_EDP_CRC_ENABLE 0x80000000u
#define BDW_EDP_CRC_DONE 0x10000000u
#define BDW_EDP_CRC_ERROR 0x20000000u
#define BDW_EDP_CRC_IRQS (BDW_EDP_CRC_DONE | BDW_EDP_CRC_ERROR)
#define BDW_EDP_CRC_FRAMES 4u
#define BDW_EDP_BACKING_PAGES 1484u
#define BDW_EDP_FENCED_BASE 0x01080000u
#define BDW_EDP_FENCED_SLOT (BDW_EDP_FENCED_BASE / 4096u)
#define BDW_EDP_FENCE_END 0x02200000u
#define BDW_FENCED_PHYSICAL 0x8d081000ull
#define BDW_FENCED_BYTES (BDW_EDP_BACKING_PAGES * 4096u)
#define BDW_AIR_TILE_FENCE UINT64_C(0x021ff02f00000001)

/* Under the caller's fence writer exclusion, verify all 32 hardware
 * descriptors. A matching snapshot alone confers no access rights. */
static inline bool bdw_air_fences_match(void *ctx, bool (*read)(void *, uint32_t, uint32_t *))
{
    for (unsigned i = 0; i < 32; ++i) {
        uint32_t hi, lo, again;
        uint32_t offset = 0x100000u + i * 8u;
        uint64_t expected = i ? 0 : BDW_AIR_TILE_FENCE;
        if (!read(ctx, offset + 4, &hi) || !read(ctx, offset, &lo) ||
            !read(ctx, offset + 4, &again) || hi != again ||
            (((uint64_t)hi << 32) | lo) != expected) return false;
    }
    return true;
}

enum bdw_edp_baseline_status {
    BDW_EDP_BASELINE_REFUSED, BDW_EDP_BASELINE_OK, BDW_EDP_BASELINE_INCOMPLETE,
};

struct bdw_edp_baseline_sample {
    uint32_t port, buffer, transport, lcpll, cdclk;
    uint32_t phy[BDW_EDP_PHY_ENTRIES][2];
    uint64_t backing_hash;
};

struct bdw_edp_baseline_report {
    enum bdw_edp_baseline_status status;
    struct bdw_edp_baseline_sample sample;
    uint32_t frame[BDW_EDP_CRC_FRAMES], crc[BDW_EDP_CRC_FRAMES];
    uint32_t original_mask, poll_iir;
    unsigned events, writes, reason;
    bool restored, retained;
};

/* Each snapshot verifies the original powered route and all reserved primary
 * mappings, including the 128-entry fetch tail. The provider must own the
 * immutable software/kernel/IRQ epoch and forbid framebuffer writers while
 * held. Read/write are ordered exact Broadwell MMIO. An unreadable or
 * unexpectedly changed control register leaves the lease retained. */
struct bdw_edp_baseline_io {
    void *context;
    bool (*held)(void *);
    bool (*snapshot)(void *, struct bdw_edp_baseline_sample *);
    bool (*read)(void *, uint32_t, uint32_t *);
    enum intel_gt_write (*write)(void *, uint32_t, uint32_t);
    uint64_t (*now)(void *);
    void (*delay)(void *, uint32_t);
};

/* The display owner supplies continuous plane and route checks through
 * held(). Sample the primary tap only, without an eDP link snapshot. */
bool intel_bdw_primary_crc(const struct bdw_edp_baseline_io *, struct bdw_edp_baseline_report *);
bool intel_bdw_edp_baseline(const struct bdw_edp_baseline_io *, struct bdw_edp_baseline_report *);
bool intel_bdw_edp_same_link(const struct bdw_edp_baseline_sample *, const struct bdw_edp_baseline_sample *);
bool intel_bdw_edp_baseline_same(const struct bdw_edp_baseline_report *,
                                 const struct bdw_edp_baseline_report *);

struct bdw_edp_span_counts {
    unsigned matches[2], outside_aliases[2];
};

struct bdw_edp_readers {
    /* Primary, cursor, sprite, programmed left, live left. */
    uint32_t pipe[3][5];
    /* VGA, FBC, FBC status, DDI, PSR, PSR status, transcoder. */
    uint32_t aux[7];
};

/* Current Air single-plane route only. The caller separately proves the
 * inherited image/tail extent. These declarations cannot retire a reader. */
static inline unsigned intel_bdw_edp_reader_blockers(const struct bdw_edp_readers *r,
                                                      uint32_t primary, uint32_t ddi, uint32_t trans)
{
    unsigned blockers = 0;
    for (unsigned p = 0; p < 3; ++p) {
        if (r->pipe[p][0] != (p ? 0 : primary) || r->pipe[p][1] || r->pipe[p][2] ||
            r->pipe[p][3] || r->pipe[p][4])
            blockers |= 1;
    }
    if (!(r->aux[0] & (1u << 31))) blockers |= 2;
    if ((r->aux[1] & (1u << 31)) || (r->aux[2] & 0xfffu)) blockers |= 4;
    if ((r->aux[4] & (1u << 31)) || (r->aux[5] & (7u << 29))) blockers |= 8;
    if (r->aux[3] != ddi || ddi != 0x82200000u || r->aux[6] != trans || trans != 0xc0000000u)
        blockers |= 16;
    return blockers;
}

/* Count observations for two adjacent, equal-sized spans of the inherited
 * low-address linear PTE pattern. The caller validates the geometry and
 * supplies each table entry once. This confers no ownership. */
static inline void intel_bdw_edp_observe_span_pte(struct bdw_edp_span_counts *counts,
                                                 uint64_t first_pte, unsigned first, unsigned pages,
                                                 unsigned slot, uint64_t word)
{
    if (slot >= first && slot < first + 2 * pages && word == first_pte + slot * 4096ull)
        ++counts->matches[(slot - first) / pages];

    const uint64_t span_bytes = pages * 4096ull;
    const uint64_t base = (first_pte & ~4095ull) + first * 4096ull;
    /* Overcount a possible alias if only its low address agrees. */
    const uint64_t address = word & 0xfffff000ull;
    if (!(word & 1u) || address < base || address >= base + 2 * span_bytes)
        return;
    const unsigned span = (address - base) / span_bytes;
    const unsigned span_first = first + span * pages;
    if (slot < span_first || slot >= span_first + pages)
        ++counts->outside_aliases[span];
}

#ifdef SRVROS_INTEL_EDP_BASELINE
#ifdef SRVROS_INTEL_EDP_ALIAS_FLIP
bool intel_edp_alias_flip_probe(bool *retained);
#endif
bool intel_edp_span_handoff_probe(bool *retained, bool drain);
bool intel_edp_baseline_probe(bool *retained, bool display_cycle, bool flr_preflight,
                             bool dark_well, bool pci_hold, bool dark_pwm, bool dark_pps, bool live_ggtt);
#endif
#endif
