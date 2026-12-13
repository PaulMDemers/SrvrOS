#ifndef SRVROS_INTEL_BDW_BOOT_DRAIN_H
#define SRVROS_INTEL_BDW_BOOT_DRAIN_H

#include <srvros/intel_bdw_boot_scanout.h>

enum bdw_boot_drain_state {
    BDW_DRAIN_NEW, BDW_DRAIN_ADMITTING, BDW_DRAIN_WAITING, BDW_DRAIN_RELEASING,
    BDW_DRAIN_REFUSED, BDW_DRAIN_RETAINED, BDW_DRAIN_RETURNED,
};

struct bdw_boot_drain_io {
    void *ctx;
    /* Existing boot owner, root and reset epoch, PCI command 3, sealed engine
     * ports, excluded firmware/proxy, and exclusive L3 policy and steering.
     * For an inherited alias, original must name the independently pinned
     * first framebuffer page throughout the request and its release. */
    bool (*parent)(void *, const struct bdw_boot_page_binding *);
    uint64_t (*now)(void *);
    void (*pause)(void *);
    bool (*read)(void *, uint32_t offset, uint32_t *);
    bool (*read_pte)(void *, uint32_t index, uint64_t *);
    /* Change only the bank selector after checking the expected word.
     * An uncertain write keeps the original display and interval pinned. */
    enum intel_gt_write (*select_l3)(void *, uint32_t expected, uint32_t target);
    /* Request hardware control. GT_WRITE_NONE guarantees no action. The
     * ticket is live only while this provider owns the actual request. */
    enum intel_gt_write (*request)(void *, uint64_t *ticket);
    uint64_t (*held)(void *);
    /* DONE relinquishes this ticket. The arbiter can still be reopening. */
    enum intel_gt_write (*release)(void *, uint64_t ticket);
    /* Check the exact alias and pinned framebuffer extent, including the
     * fetch tail. Permanent publication also needs the old owner's yield.
     * This proof must stay valid after the traffic ticket is released. */
    bool (*alias_owned)(void *, const struct bdw_boot_page_binding *,
                        const struct scanout_interval *, uint64_t framebuffer_bytes, bool permanent);
    /* Verify the original backing and its entire fetch tail are independently
     * pinned, and firmware and display proxies cannot touch the full candidate
     * in this exact interval. This check is read-only and survives ticket return.
     * For a fenced observation the interval has no registry serial or lender.
     * Maintain exclusion of table and fence writers since the full alias walk. */
    bool (*surface_owned)(void *, const struct bdw_boot_page_binding *,
                           const struct scanout_interval *, uint64_t original_backing);
    /* All binds and inherited or full-surface observations require proof
     * that earlier posted peer writes reached their destinations and future traffic
     * remains excluded under this exact loan and live traffic ticket. The
     * drain must observe a fresh L3 writeback after this receipt. */
    bool (*peer_writes_retired)(void *, const struct bdw_boot_page_binding *,
                                 const struct scanout_interval *, uint64_t ticket);
    /* The same operations require live firmware,
     * display-proxy and peer exclusion for this exact binding and loan. Return zero if a hold is
     * absent or unverified. Each owner issues a new, never-reused
     * generation on acquisition and holds it across GPU reopening. */
    uint64_t (*firmware_generation)(void *, const struct bdw_boot_page_binding *, const struct scanout_interval *);
    uint64_t (*proxy_generation)(void *, const struct bdw_boot_page_binding *, const struct scanout_interval *);
    uint64_t (*peer_generation)(void *, const struct bdw_boot_page_binding *, const struct scanout_interval *);
    /* Read the currently enabled peer VT-d root with translation status
     * bracketed. Return zero if the early root or its tables have lost
     * protection. This is independent of the peer-write completion receipt. */
    uint64_t (*peer_root)(void *, uint64_t unit, const struct bdw_boot_page_binding *, const struct scanout_interval *);
};

/* Supplied by the earlier owner with a verified Limine Keep IOMMU response
 * and a live handoff for the platform's peer unit. A root match by itself
 * does not authenticate a hardware hold or retire any traffic. */
struct bdw_boot_peer_handoff {
    uint64_t unit, root, generation;
};

struct bdw_fenced_flip;
struct bdw_boot_drain {
    const struct bdw_fenced_flip *writer;
    const struct bdw_boot_drain *object;
    struct bdw_boot_page_binding binding;
    struct bdw_boot_drain_io io;
    struct scanout_interval interval;
    const struct scanout_interval *driver_range, *firmware_range;
    struct scanout_space_range target_pages, lender_pages;
    uint64_t loan_serial, lender_serial;
    uint64_t boot_gate;
    uint64_t firmware_generation, proxy_generation, peer_generation, peer_root;
    uint64_t begin, last, requested_at, release_begin, ticket, framebuffer_bytes, original_backing;
    uint32_t engine_acks;
    bool l3_ack, l3_selector_retained, permanent_alias, peer_completion_seen, fenced;
    unsigned state, polls, return_polls, l3_policy_checks, l3_selector_writes;
};

/* Serialized on the boot CPU. Use persistent zero-initialized storage.
 * A retained outcome keeps the interval and display pin through recovery.
 * A returned outcome describes a completed trial without ongoing authority. */
bool intel_bdw_boot_drain_run(struct bdw_boot_drain *, const struct bdw_boot_page_binding *,
                             const struct bdw_boot_drain_io *);
/* Exercise the same traffic transaction on a vacant page under an existing
 * driver grant. The exact loan stays live through the reopen checks. This
 * trial leaves both the page and its parent's publication state unchanged. */
bool intel_bdw_boot_drain_run_driver(struct bdw_boot_drain *, const struct bdw_boot_page_binding *,
                                    const struct scanout_interval *driver_range, const struct bdw_boot_drain_io *);
/* Test both completions under one live hold on the inherited alias. Require
 * a peer completion provider. The original slot stays unchanged. */
bool intel_bdw_boot_drain_run_inherited(struct bdw_boot_drain *, const struct bdw_boot_page_binding *,
                                       const struct scanout_interval *driver_range,
                                       uint64_t framebuffer_first, uint64_t framebuffer_bytes,
                                       const struct bdw_boot_drain_io *);
/* Qualify the same occupied-slot loan and drain without providing a writer. */
bool intel_bdw_boot_drain_run_occupied(struct bdw_boot_drain *, const struct bdw_boot_page_binding *,
                                      const struct scanout_interval *firmware_range, const struct bdw_boot_drain_io *);
/* Qualify the full existing Air 6 MiB alternate including its fetch tail.
 * Require peer completion for the full loan under the active traffic ticket.
 * No PTE or pixel writer. A later writable transfer needs its own live proof. */
bool intel_bdw_boot_drain_run_surface(struct bdw_boot_drain *, const struct bdw_boot_page_binding *,
                                     const struct scanout_interval *firmware_range, uint64_t original_backing,
                                     const struct bdw_boot_drain_io *);
/* Observe the separate X-tiled Air buffer inside the protected boot fence.
 * The interval reports exact bounds to the providers but is never a lease.
 * The caller independently proves the absence of outside aliases and supplies
 * real peer completion and all three continuous requester holds. */
bool intel_bdw_boot_drain_run_fenced(struct bdw_boot_drain *, const struct bdw_boot_page_binding *,
                                    uint64_t original_backing, const struct bdw_boot_peer_handoff *,
                                    const struct bdw_boot_drain_io *);

struct bdw_boot_bind {
    struct bdw_boot_drain hold;
    struct bdw_boot_page seed, page;
    struct bdw_boot_page_source scratch_source, private_source;
    struct bdw_boot_page_io page_io;
    /* A hardware window can require additional destination-specific
     * evidence at the peer boundary, before arming the L3 edge. */
    bool (*confirm_destinations)(void *, const struct bdw_boot_drain *);
};

/* A single hold covers first scratch publication, private bind, and rollback
 * to scratch. Both frames stay pinned under the provider. A retained result
 * keeps both children and the original hold and loan alive. Page proof
 * timestamps use the traffic provider's clock throughout the bind. */
bool intel_bdw_boot_bind(struct bdw_boot_bind *, const struct bdw_boot_page_binding *,
                         struct scanout_interval *driver_range, uint64_t private_frame,
                         const uint64_t private_marker[2], const struct bdw_boot_drain_io *,
                         const struct bdw_boot_page_io *);

/* Permanently seed scratch in an exact relinquished alias after a fresh
 * drain. Hold the original framebuffer through scratch, bind and rollback,
 * and keep checking the old owner's exclusion after GAM traffic reopens. */
bool intel_bdw_boot_bind_relinquished(struct bdw_boot_bind *, const struct bdw_boot_page_binding *,
                                      struct scanout_interval *, uint64_t framebuffer_first,
                                      uint64_t framebuffer_bytes, uint64_t private_frame,
                                      const uint64_t private_marker[2], const struct bdw_boot_drain_io *,
                                      const struct bdw_boot_page_io *);

/* Temporarily replace an inherited alias in a driver-owned, display-disjoint
 * interval. The provider independently proves the exact first framebuffer
 * page and keeps it pinned. Restore the inherited word before reopening any
 * reader. A GPU-only loan additionally requires a translated GPU observer
 * and all three outer holds through reopening. A clean return leaves the
 * boot driver's reservation registered. */
bool intel_bdw_boot_bind_inherited(struct bdw_boot_bind *, const struct bdw_boot_page_binding *,
                                   struct scanout_interval *driver_range,
                                   uint64_t framebuffer_first, uint64_t framebuffer_bytes,
                                   const struct bdw_boot_drain_io *, const struct bdw_boot_page_io *);

/* Borrow one occupied slot from its registered firmware interval. The native
 * provider must own the handoff, pin the original and replacement backing and
 * retain the traffic ticket through both invalidations and marker checks. The
 * original firmware reservation remains registered after a clean return. */
bool intel_bdw_boot_bind_occupied(struct bdw_boot_bind *, const struct bdw_boot_page_binding *,
                                  const struct scanout_interval *firmware_range,
                                  const struct bdw_boot_drain_io *, const struct bdw_boot_page_io *);

#endif
