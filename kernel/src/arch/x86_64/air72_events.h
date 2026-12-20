#ifndef SRVROS_AIR72_EVENTS_H
#define SRVROS_AIR72_EVENTS_H

#include <stdbool.h>
#include <stdint.h>
#include <srvros/arch.h>

/* Air7,2 only. Caller has checked the firmware, root, clock and wake page,
 * quiesced logging and masked interrupts. Never used by ordinary Home. */
bool air72_event_check(const volatile uint8_t *facs, enum air72_s3_check check);

#endif
