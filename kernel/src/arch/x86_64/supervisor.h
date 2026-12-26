#pragma once
#include <stdbool.h>
#include <stdint.h>

struct limine_mp_response;

/* Boot-time reservation of one AP outside the scheduler. Caller must
 * retain all mappings, boot structures, code and context until reset.
 * The AP has no allocator, scheduler, general interrupts or TLB shootdown.
 * Publication does not imply readiness. Require a separate handshake. */
bool supervisor_launch(struct limine_mp_response *, unsigned apic_id,
                       void (*entry)(void *),void *ctx);
bool supervisor_faulted(void);
/* Permanent, initially clear. Only the AP trap stub writes it. */
const unsigned *supervisor_fault_latch(void);
