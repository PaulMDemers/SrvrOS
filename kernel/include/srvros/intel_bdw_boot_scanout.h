#ifndef SRVROS_INTEL_BDW_BOOT_SCANOUT_H
#define SRVROS_INTEL_BDW_BOOT_SCANOUT_H

#include <srvros/display_access.h>
#include <srvros/intel_bdw_ggtt.h>
#include <srvros/scanout_publish.h>

#define BDW_BOOT_GGTT_ENTRIES 1048576u

/* Proof is for one disjoint GGTT page, in the boot driver's reset epoch.
 * The original framebuffer stays pinned. Other display planes, cursor and
 * proxy must be unable to fetch from this page. PRI_SURF alone cannot prove it. */
enum bdw_boot_page_rights {
    BDW_PAGE_SCANOUT_PINNED = 1u << 0,
    BDW_PAGE_ENGINE_PORTS_SEALED = 1u << 1,
    /* Includes GPU writes, reads, prefetch and cache traffic. Earlier inbound
     * posted writes to peer destinations require the separate peer check. */
    BDW_PAGE_PRIOR_ACCESS_RETIRED = 1u << 2,
    BDW_PAGE_PROXY_EXCLUDED = 1u << 3,
    BDW_PAGE_FIRMWARE_EXCLUDED = 1u << 4,
    BDW_PAGE_ALIASES_PINNED = 1u << 5,
    BDW_PAGE_BACKING_VISIBLE = 1u << 6,
    /* Device paths, including any peer path to the aperture, must stay
     * excluded independently of engine submission and prior completion. */
    BDW_PAGE_REQUESTERS_EXCLUDED = 1u << 7,
    BDW_PAGE_REQUIRED = (1u << 8) - 1,
    /* The old owner has permanently yielded this exact alias. Its original
     * physical framebuffer remains pinned while the alias becomes scratch. */
    BDW_PAGE_ALIAS_RELINQUISHED = 1u << 8,
    /* The driver owns access to this exact alias through restoration. The
     * original physical extent, including the fetch tail, stays pinned. */
    BDW_PAGE_ALIAS_RANGE_EXCLUSIVE = 1u << 9,
};

struct bdw_boot_page;
struct bdw_boot_page_binding {
    const void *driver;
    uint64_t epoch, root, mmio, aperture, aperture_bytes, fence_end;
    struct display_access_token display;
    uint32_t index, plane, surface;
    uint64_t original, backing, marker[2];
};

/* The original driver owns this single-use source and its physical backing.
 * A provider must preserve both until clean return or machine recovery. */
struct bdw_boot_page_source {
    const struct bdw_boot_page_source *object;
    struct bdw_boot_page_binding binding;
    /* Optional boot driver loan. An inherited alias names the full pinned
     * framebuffer extent and targets its first page. Only a permanent
     * alias seed uses both scratch and inherited_backing in one source. */
    struct scanout_interval *driver_range;
    const struct scanout_interval *firmware_range;
    uint64_t scratch, inherited_backing, inherited_bytes;
    struct bdw_boot_page *consumer;
    bool consumed;
};

struct bdw_boot_page_proof {
    const struct bdw_boot_page_source *source;
    const void *driver;
    const struct scanout_interval *driver_range;
    const struct scanout_interval *firmware_range;
    uint64_t scratch, inherited_backing, inherited_bytes;
    uint64_t epoch, root, at;
    uint32_t index, rights, plane, programmed, live;
};

struct bdw_boot_page_io {
    void *ctx;
    bool (*prove)(void *, const struct bdw_boot_page_source *, struct bdw_boot_page_proof *);
    uint64_t (*now)(void *);
    bool (*read_pte)(void *, uint32_t offset, uint64_t *);
    /* The owner keeps both RAM pages and all aliases pinned. The native
     * backend rechecks the live requester and completion proofs immediately
     * before the store, and orders and posts invalidation. */
    enum intel_gt_write (*exchange)(void *, uint32_t offset, uint64_t expected, uint64_t replacement);
    enum intel_gt_write (*invalidate)(void *);
    bool (*post_invalidate)(void *);
    /* Read the first and last QWORD via the admitted CPU aperture alias. */
    bool (*read_aperture)(void *, uint64_t physical, uint64_t words[2]);
    /* Verify that older posted peer writes that could affect the exact loan
     * have completed and that its peer exclusion is still live. This is a
     * read-only check. A VT-d memory-drain acknowledgement is insufficient. */
    bool (*peer_writes_retired)(void *, const struct bdw_boot_page_source *,
                                const struct scanout_interval *loan);
    /* Observe first and last QWORD through the live GPU-only translation
     * using an independently admitted reader. PTE or physical RAM readback
     * does not establish the device's active translation. */
    bool (*read_gpu)(void *, uint64_t graphics_address, uint64_t words[2]);
};

enum bdw_boot_page_state {
    BDW_PAGE_NEW, BDW_PAGE_RUNNING, BDW_PAGE_REFUSED, BDW_PAGE_RETURNED, BDW_PAGE_RETAINED, BDW_PAGE_SEEDED,
};

enum bdw_boot_invalidate_step {
    BDW_BOOT_INVALIDATE_IDLE, BDW_BOOT_INVALIDATE_ISSUE, BDW_BOOT_INVALIDATE_POST,
};

struct bdw_boot_page {
    const struct bdw_boot_page *object;
    struct bdw_boot_page_source *source;
    struct bdw_boot_page_binding binding;
    const struct scanout_interval *driver_range;
    const struct scanout_interval *firmware_range;
    uint64_t scratch, inherited_backing, inherited_bytes;
    struct bdw_boot_page_io io;
    struct scanout_interval interval;
    const struct scanout_interval *outer_loan;
    uint64_t loan_serial, lender_serial;
    struct scanout_space_range lender_pages;
    struct scanout_space space;
    struct scanout_space_token range;
    struct scanout_publication publication;
    struct intel_bdw_ggtt_page entry;
    enum intel_gt_write seed_write, invalidate_write;
    uint64_t begin, last, baseline[2];
    uint64_t store_expected, store_replacement;
    unsigned state, stores, invalidation_writes, invalidations, apertures;
    enum bdw_boot_invalidate_step invalidate_step;
    uint32_t required_rights;
    bool store_pending, aperture_pending;
};

struct vmm_reserved_guard;
/* The allocator and display pin must still belong to the original operation. */
bool intel_bdw_boot_page_loan_held(const struct bdw_boot_page *);
/* Refresh the provider's timed hardware proof inside the native MMIO path. */
bool intel_bdw_boot_page_access_live(struct bdw_boot_page *);
/* Native exchange for the currently admitted store. The original CPU root
 * must already pin the sole writable MMIO page to this transaction. */
enum intel_gt_write intel_bdw_boot_page_store(struct bdw_boot_page *, const struct vmm_reserved_guard *,
                                              uint64_t alias, uint32_t offset, uint64_t expected, uint64_t value);
/* Both BAR0 pages must be pinned to the same boot-page transaction. The
 * System Agent register reads zero before and after the DWORD1 trigger.
 * Its posting read orders the write. BAR2 independently checks translation. */
enum intel_gt_write intel_bdw_boot_page_invalidate(struct bdw_boot_page *, const struct vmm_reserved_guard *,
                                                   uint64_t pte_alias, uint64_t invalidate_alias);
bool intel_bdw_boot_page_post_invalidate(struct bdw_boot_page *, const struct vmm_reserved_guard *,
                                         uint64_t pte_alias, uint64_t invalidate_alias);
/* Sample the exact BAR2 page independently of the PTE and private RAM.
 * The driver verifies the effective UC type before freezing the RO alias. */
bool intel_bdw_boot_page_read_aperture(struct bdw_boot_page *, const struct vmm_reserved_guard *,
                                       uint64_t alias, uint64_t physical, uint64_t words[2]);

/* Run on the boot CPU with submission disabled and zero-initialized driver
 * storage that survives a retained fault. A clean refusal permits the caller
 * to return its resources. Retention keeps the page, source, aliases and
 * display pin live even if the original PTE read back. */
bool intel_bdw_boot_page_run(struct bdw_boot_page *, struct bdw_boot_page_source *,
                             const struct bdw_boot_page_io *);
/* Requires an independently granted, never-published page with an exact zero
 * PTE. The scratch frame is the requested backing. A successful seed leaves
 * the parent and scratch resident for the boot. Faults after any possible
 * write retain the child and display pin as well. */
bool intel_bdw_boot_page_seed(struct bdw_boot_page *, struct bdw_boot_page_source *,
                              const struct bdw_boot_page_io *);
/* Permanently seed an exact relinquished firmware alias into the named
 * driver range. No PTE value supplies the grant. The provider must attest
 * permanent relinquishment alongside the ordinary live rights. */
bool intel_bdw_boot_page_seed_alias(struct bdw_boot_page *, struct bdw_boot_page_source *,
                                    const struct bdw_boot_page_io *);
/* Temporarily bind an occupied alias within a registered boot-driver range.
 * Require a fresh scope-specific proof with inherited_backing/inherited_bytes
 * describing the original pinned extent and scratch equal to zero. Keep the
 * exact original PTE and backing through both invalidations. Release the
 * range loan only after confirming that the restored translation is live. */
bool intel_bdw_boot_page_bind_alias(struct bdw_boot_page *, struct bdw_boot_page_source *,
                                    const struct bdw_boot_page_io *);
/* The composing owner keeps the exact driver or firmware loan alive and
 * returns it only after the child retires. An inherited extent requires
 * alias exclusivity for a temporary bind or relinquishment for a seed. */
bool intel_bdw_boot_page_in_loan(struct bdw_boot_page *, struct bdw_boot_page_source *,
                                const struct bdw_boot_page_io *, const struct scanout_interval *, bool seed);

#endif
