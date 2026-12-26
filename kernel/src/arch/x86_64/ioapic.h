#ifndef SRVROS_X86_64_IOAPIC_H
#define SRVROS_X86_64_IOAPIC_H

#include <stdbool.h>
#include <stdint.h>

bool ioapic_init(void);
bool ioapic_route_isa_irq(uint8_t irq, uint8_t vector);
bool ioapic_route_pci_irq(uint8_t irq, uint8_t vector);

/* CPU0 route preparation remains masked. Caller owns the source and must
 * install a handler before unmasking. Refuses an already unmasked route and
 * vectors without installed IRQ stubs. No ACPI conforming-flag assumptions. */
bool ioapic_read_gsi(uint32_t gsi,uint32_t *low,uint32_t *high);
bool ioapic_prepare_gsi(uint32_t gsi,uint8_t vector,bool active_low,bool level);
bool ioapic_mask_gsi(uint32_t gsi,bool masked);

/* Restore a previously read masked route only after source quiescence. Both
 * saved and current routes must be masked with no pending delivery/remote IRR. */
bool ioapic_restore_masked_gsi(uint32_t gsi, uint32_t low, uint32_t high);

/* CPU0. Pin an existing route without changing its mask or delivery.
 * Several users may hold the same stable route. Delivery status and
 * remote IRR may move on a live route. Release requires both clear.
 * A changed route permanently retains exclusion for this boot. */
struct ioapic_hold { uint64_t generation; };
bool ioapic_hold_gsi(struct ioapic_hold *, uint32_t gsi, uint32_t low, uint32_t high);
/* Join an existing owner's exact GSI without acquiring a newly sampled
 * route after drift. A live PCI route needs an observed CPU0 handler
 * whose context is the original hold. A masked route takes token zero.
 * Both holds and the handler remain pinned until the sharer leaves. */
bool ioapic_hold_join(struct ioapic_hold *,const struct ioapic_hold *owner,uint32_t gsi,uint64_t token);
bool ioapic_hold_leave(struct ioapic_hold *,const struct ioapic_hold *owner);
bool ioapic_hold_check(const struct ioapic_hold *);
bool ioapic_hold_release(struct ioapic_hold *);

#endif
