#ifndef SRVROS_IPV6_H
#define SRVROS_IPV6_H

/* The existing transport ABI carries 32-bit endpoint IDs. This range
 * cannot arrive as an IPv4 peer (127/8 is excluded from Ethernet RX).
 * IPv6 IDs remain stable for the life of the stack. */
#include <srvros/syscall_numbers.h>
#define SRV_IP6_INTERN 0u
#define SRV_IP6_ADDRESS 1u
#define SRV_IP6_UDP 2u
/* SYS_NET_IPV6 socket options take a UDP fd and a group ID or scalar. */
#define SRV_GROUP_JOIN 3u
#define SRV_GROUP_LEAVE 4u
#define SRV_GROUP_HOPS 5u
#define SRV_GROUP_LOOP 6u
/* Source operations take a group ID in rdx and source ID in rcx. */
#define SRV_GROUP_ADD_SOURCE 7u
#define SRV_GROUP_DROP_SOURCE 8u
/* Read-only address queries, never usable as transport IDs. */
#define SRV_IP6_PREFIX_ADDR 0x7fffffffu
/* Scoped keys distinguish identical addresses on different links. INTERN
 * accepts an interface index (zero selects the connected/default route). */
#define SRV_IP6_ALT 0x4000u
#define SRV_IP6_SECOND(id) (((id) & 0xffffc000u) == 0x7fff4000u)
#define SRV_IP6_ALT_PREFIX 0x7fff6000u
#define SRV_IP6_ALT_MAC 0x7fff6001u
#define SRV_BIND_ALT 8u
#define SRV_IP6_RESOLVER 0x7ffffffeu
/* Independent TCP listener modes 0 and 1 retain their IPv4 meaning. */
#define SRV_LISTEN_DUAL 2u
#define SRV_LISTEN_V6 4u
#define SRV_LISTEN_V6_LOOP 5u
#define SRV_LISTEN_V6_LINK 6u
#define SRV_BIND_V6_PREFIX 7u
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
