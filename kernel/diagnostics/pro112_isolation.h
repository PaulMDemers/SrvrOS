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

enum pro112_deny_state { DENY_UNUSED, DENY_REFUSED, DENY_RETAINED, DENY_INSTALLED };
struct pro112_deny_io {
    void *ctx;
    /* Exclusive single writer, peers stopped and IRQ sources masked during install,
     * pages reserved and visible, prior work retired. Zero on loss, else
     * return the monotonic time. These obligations span calls too. */
    uint64_t (*guard)(void *);
    bool (*read)(void *, uint32_t reg, uint32_t *word);
    bool (*write)(void *, uint32_t reg, uint32_t word);
    bool (*pages)(void *, uint32_t base, bool complete);
};

struct pro112_deny {
    const struct pro112_deny *self;
    struct pro112_deny_io io;
    uint64_t last, deadline;
    uint32_t base, writes;
    enum pro112_deny_state state;
};

bool pro112_deny_prepare(struct pro112_deny_pages *, uint32_t base);
bool pro112_deny_install(struct pro112_deny *, struct pro112_deny_io,
                         uint32_t base, uint64_t deadline);
/* Installation and verification describe table state only. No authorization
 * for attachment, PCI writes, DMA or reuse. Retain everything on uncertainty. */
bool pro112_deny_verify(struct pro112_deny *);
#endif
