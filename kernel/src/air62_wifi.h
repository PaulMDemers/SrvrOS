#pragma once
#include <stdbool.h>
#include <stdint.h>

struct air62_wifi_status {
    bool attached,started,published,connected,configured,removed,retired,closed;
    uint64_t tx,rx,total_tx,total_rx,leases,auto_connected,auto_attempts,saves,saved,forgets,profile_error;
    unsigned rows;
};
#ifdef SRVROS_AIR62_SAVED
struct air62_ping_status {
    uint64_t gateway_tries,gateway_ok,manual_tries,manual_ok;
};
extern struct air62_ping_status air62_pings;
/* Classify the two desktop probes by their call conventions. */
static inline void air62_ping_record(struct air62_ping_status *p, uint16_t seq,
                                    uint64_t timeout, bool timed, bool ok) {
    bool gateway=!timed && timeout==25 && seq>=0x5101 && seq<=0x5106;
    if(!gateway && !(timed && timeout==100 && seq>=1 && seq<=4))return;
    __atomic_fetch_add(gateway?&p->gateway_tries:&p->manual_tries,1,__ATOMIC_RELAXED);
    if(ok)__atomic_fetch_add(gateway?&p->gateway_ok:&p->manual_ok,1,__ATOMIC_RELAXED);
}
#endif
bool air62_wifi_run(bool (*launch)(void));
struct air62_wifi_status air62_wifi_status(void);
