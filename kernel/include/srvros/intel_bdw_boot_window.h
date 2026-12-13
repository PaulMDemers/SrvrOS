#ifndef SRVROS_INTEL_BDW_BOOT_WINDOW_H
#define SRVROS_INTEL_BDW_BOOT_WINDOW_H
#include <srvros/intel_bdw_boot_drain.h>
#include <srvros/vmm.h>

/* CPU0, Air7,2. The boot owner supplies three independently audited UC
 * mappings, a sealed engine epoch, and the original pinned display. */
struct bdw_boot_window {
    const struct bdw_boot_window *self;
    struct bdw_boot_bind *bind;
    struct scanout_interval *range;
    const struct vmm_reserved_guard *guard;
    uint64_t root, epoch, guard_epoch, serial, view, table, invalidate, baseline[2];
    const void *driver;
    struct bdw_boot_page_io proofs;
    bool attempted, closed;
};

bool intel_bdw_boot_window_open(struct bdw_boot_window *, struct bdw_boot_bind *,
    struct scanout_interval *, const struct vmm_reserved_guard *, uint64_t root,
    uint64_t epoch, uint64_t view, uint64_t table, uint64_t invalidate, const uint64_t baseline[2]);
bool intel_bdw_boot_window_held(const struct bdw_boot_window *);
bool intel_bdw_boot_window_close(struct bdw_boot_window *);
/* The trusted parent must keep firmware, peer exclusion and the display
 * live. Only prove and peer_writes_retired are consumed from the page IO.
 * The window supplies all MMIO operations. A failed close retains all pins. */
bool intel_bdw_boot_window_bind(struct bdw_boot_window *, const struct bdw_boot_page_binding *,
    const struct bdw_boot_drain_io *, const struct bdw_boot_page_io *);
#endif
