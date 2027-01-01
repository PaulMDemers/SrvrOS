#ifndef SRVROS_ROUTE_H
#define SRVROS_ROUTE_H
#include <stdint.h>
enum { SRV_ROUTE_GET, SRV_ROUTE_ADD, SRV_ROUTE_DELETE, SRV_ROUTE_REPLACE };
/* Addresses are network bytes. IPv6 uses the advertised router on link 0 or 1. */
struct srv_route {
    uint8_t family,bits,link,reserved;
    uint32_t metric;
    uint8_t prefix[16],gateway[4];
};
#endif
