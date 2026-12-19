#ifndef SRVROS_AIR61_DELIVERY_H
#define SRVROS_AIR61_DELIVERY_H
#include <stdbool.h>
#include <stdint.h>

/* Private, single-CPU Home observations. No coordinates or input payloads. */
enum { AIR61_DELIVERIES=160 };
struct air61_delivery {
    uint64_t previous,scan,oldest,newest,first_report,last_report,max_gap;
    uint64_t reports,changed,empty;
};
struct air61_deliveries {
    uint64_t total;
    struct air61_delivery rows[AIR61_DELIVERIES];
};
void air61_delivery_begin(void);
void air61_delivery_report(uint64_t dispatch,bool changed);
const struct air61_deliveries *air61_delivery_end(void);
#endif
