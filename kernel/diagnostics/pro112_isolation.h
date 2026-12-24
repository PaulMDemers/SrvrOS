#ifndef PRO112_ISOLATION_H
#define PRO112_ISOLATION_H

#include <stdbool.h>
#include <stdint.h>

/* Cold, dedicated legacy VT-d unit only. Four contiguous pinned pages:
 * absent DMA roots, absent interrupt entries, queue, completion status.
 * No physical backend or live firmware takeover. */
struct pro112_deny_pages {
    uint64_t root[512], interrupts[512], queue[512];
    uint32_t completion[1024];
};

/* Separate Q35-only fixture. One stopped xHCI peer can be started
 * after installation. Its four page-table pages follow the deny image.
 * The transport must pin and compare the entire eight-page image. */
struct pro112_usb_pages {
    struct pro112_deny_pages tables;
    uint64_t context[512], directory_pointer[512], directory[512], leaves[512];
};
bool pro112_usb_prepare(struct pro112_usb_pages *, uint32_t base);

/* Storage profile pre-stages a second batch beyond the initial queue
 * tail. Only the stopped peer path below can publish this batch. */
bool pro112_storage_prepare(struct pro112_usb_pages *, uint32_t base);

/* The live peer shares the bus 00 context and interrupt tables but
 * has its own directory tree. Compare all eleven pages at each phase. */
struct pro112_live_pages {
    struct pro112_usb_pages usb;
    uint64_t directory_pointer[512], directory[512], leaves[512];
};
bool pro112_live_prepare(struct pro112_live_pages *, uint32_t base);

enum pro112_deny_state { DENY_UNUSED, DENY_REFUSED, DENY_RETAINED, DENY_INSTALLED, DENY_RETIRED };
enum pro112_image {
    IMAGE_INITIAL, IMAGE_ACTIVE, IMAGE_REVOKED, IMAGE_DRAINED,
    IMAGE_INHERITED, IMAGE_INHERITED_REVOKED, IMAGE_INHERITED_DRAINED,
    IMAGE_FOUR, IMAGE_FOUR_REVOKED, IMAGE_FOUR_DRAINED,
    IMAGE_LOW, IMAGE_LOW_REVOKED, IMAGE_LOW_DRAINED
};

/* A separate, supervised Q35 predecessor. The high 32 bits identify
 * this handoff. The low bits report observed hardware and owner state. */
enum pro112_stage { OLD_BUSY, OLD_INTERRUPT, OLD_RELEASE, OLD_HELD };
enum pro112_observation {
    OLD_MASTER=1, OLD_MSI=2, OLD_RUNNING=4, OLD_BYTES=8,
    OLD_SOURCE=16, OLD_PENDING=32, OLD_SERVED=64, OLD_RELEASED=128
};
struct pro112_deny_io {
    void *ctx;
    /* Exclusive single writer, peers stopped and IRQ sources masked during install,
     * pages reserved and visible, prior work retired. Zero on loss, else
     * return the monotonic time. These obligations span calls too. */
    uint64_t (*guard)(void *);
    bool (*read)(void *, uint32_t reg, uint32_t *word);
    bool (*write)(void *, uint32_t reg, uint32_t word);
    /* Inherited phases require an independent comparison of all twelve
     * or fourteen pinned pages, including the batch and its status. */
    bool (*pages)(void *, uint32_t base, enum pro112_image);
    /* Optional, dedicated Q35 storage profiles only. Verify slot disable,
     * event consumption, halt, MSI and BME off throughout retirement.
     * clear64 must zero one aligned word. Four-level clears are staged
     * until publish. Other profiles require immediate visibility. */
    bool (*stopped)(void *);
    bool (*clear64)(void *, uint32_t address);
    /* Only for the cooperative fixture. The supervisor owns all writes
     * and latches any extra submission or lost exclusion in guard. */
    uint64_t (*observe)(void *, enum pro112_stage);
    /* Four-level Q35 fixture only. Publish all staged lines to the
     * device view, then compare that view via pages. Refresh the CPU
     * view of the separate wait line before every completion sample. */
    bool (*publish)(void *);
    bool (*completion)(void *, uint32_t *word);
};

enum pro112_walk { THREE_LEVEL, FOUR_HIGH, FOUR_LOW };
struct pro112_deny {
    const struct pro112_deny *self;
    struct pro112_deny_io io;
    uint64_t last, deadline;
    uint32_t base, writes, epoch;
    enum pro112_walk walk;
    enum pro112_deny_state state;
};

bool pro112_deny_prepare(struct pro112_deny_pages *, uint32_t base);
bool pro112_deny_install(struct pro112_deny *, struct pro112_deny_io,
                         uint32_t base, uint64_t deadline);
/* Installation and verification describe table state only. No authorization
 * for attachment, PCI writes, DMA or reuse. Retain everything on uncertainty. */
bool pro112_deny_verify(struct pro112_deny *);
/* One-shot, even on failure. A successful wait still leaves the vector,
 * data pages, queues and all tables reserved until VM destruction. */
bool pro112_storage_retire(struct pro112_deny *);
/* One-way removal of a known old EDU mapping on cold-profile Q35.
 * No root switch, new DMA grant, firmware adoption or page reuse. */
bool pro112_handoff_retire(struct pro112_deny *, struct pro112_deny_io,
                            uint32_t epoch, uint64_t deadline);
/* Four-level Q35 only, with two private top-level pages and a
 * separate visibility protocol. The cold installer remains 39-bit. */
bool pro112_four_retire(struct pro112_deny *, struct pro112_deny_io,
                        uint32_t epoch, uint64_t deadline, enum pro112_walk);
#endif
