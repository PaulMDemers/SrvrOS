#ifndef SRVROS_BCM43602_PROBE_H
#define SRVROS_BCM43602_PROBE_H
#include <stdbool.h>
/* Firmware startup requires its own opt-in. Bus mastering stays disabled. */
enum bcm43602_mode { BCM43602_NONE, BCM43602_COPY, BCM43602_START, BCM43602_RINGS, BCM43602_CONTROL, BCM43602_ISOLATION, BCM43602_REQUESTERS, BCM43602_ENGINES };
void bcm43602_inventory(bool layout,bool halted,enum bcm43602_mode mode);
void bcm43602_requesters_after_drivers(void);
bool bcm43602_engine_fenced(void);
bool bcm43602_exit_fenced(void);
#endif
