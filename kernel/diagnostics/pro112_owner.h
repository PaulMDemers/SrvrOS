#pragma once
#include "bcm4360_sta.h"

struct limine_memmap_response;
struct pro112_stop_receipt {
    unsigned port_status, cfg_reads, offsets[3], requests, offset, value;
    unsigned refused, detail, allocated, peak, timers, callbacks;
    bool entered, interrupted, timed_out, unexpected, scrubbed;
    bool exit_unmapped, exit_stable, expected_stop;
};

/* Boot CPU only, before other clients. The first caller consumes the
 * attempt even on admission failure. No return value permits live I/O. */
const struct pro112_stop_receipt *pro112_owner_once(const struct limine_memmap_response *);

#ifdef SRVROS_PRO112_OWNER
/* Dedicated adapter linkage. The ordinary Air adapter cannot satisfy it. */
bool pro112_owner_take(const struct sta_bus *,struct sta_result *);
bool pro112_stop_attach(const struct sta_bus *,struct sta_result *);
#endif
