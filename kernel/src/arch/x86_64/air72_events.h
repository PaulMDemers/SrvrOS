#ifndef SRVROS_AIR72_EVENTS_H
#define SRVROS_AIR72_EVENTS_H

#include <stdbool.h>
#include <stdint.h>

/* Air7,2 only. Caller has checked the firmware, root, clock and wake page,
 * quiesced logging and masked interrupts. Never used by ordinary Home. */
void air72_event_check(const volatile uint8_t *facs, bool arm);

#endif
