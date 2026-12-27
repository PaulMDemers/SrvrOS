#ifndef SRVROS_IPV6_H
#define SRVROS_IPV6_H

/* The existing transport ABI carries 32-bit endpoint IDs. This range
 * cannot arrive as an IPv4 peer (127/8 is excluded from Ethernet RX).
 * IPv6 IDs remain stable for the life of the stack. */
#include <srvros/syscall_numbers.h>
#define SRV_IP6_INTERN 0u
#define SRV_IP6_ADDRESS 1u
#define SRV_IP6_UDP 2u
/* Independent TCP listener modes 0 and 1 retain their IPv4 meaning. */
#define SRV_LISTEN_DUAL 2u
#define SRV_LISTEN_V6 4u
#define SRV_LISTEN_V6_LOOP 5u
#define SRV_LISTEN_V6_LINK 6u
#define SRV_UDP6_ONLY 1u
#define SRV_UDP6_LOOP 3u
#define SRV_UDP6_LINK 5u
#define SRV_IP6_LOOP 0x7fff0001u
#define SRV_IP6_LINK 0x7fff0002u
#define SRV_IP6_KEY(ip) (((ip) >> 16) == 0x7fffu)
#define SRV_IP4_ONLY 1u
#define SRV_IP6_ONLY 2u
#define SRV_IP_DUAL 3u
#endif
