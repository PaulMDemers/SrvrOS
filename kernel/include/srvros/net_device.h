#ifndef SRVROS_NET_DEVICE_H
#define SRVROS_NET_DEVICE_H
#include <stdbool.h>
#include <stdint.h>
#include <srvros/syscall_numbers.h>
#define NET_DEVICE_FRAME_MAX 1514
struct net_device_link { bool up, full_duplex, duplex_known;uint16_t speed_mbps; };
/* Register before net_init. The selected provider is immutable for this boot.
 * Callback context stays valid until net_device_retire reports drained. Names
 * and MAC metadata are copied; slots/selection remain boot-lifetime tombstones.
 * Hardware quiescence is a separate prerequisite before reclaiming DMA.
 * All callbacks may run with interrupts disabled and must not block on another
 * thread. send must copy/queue the frame before returning; the caller retains
 * ownership. poll delivers complete frames through net_handle_ethernet_frame and must
 * tolerate a send callback during delivery. USB providers must use asynchronous
 * DMA, never their synchronous control/storage transaction path here. */
typedef void (*net_receive_fn)(const uint8_t *,uint16_t);
struct net_device_ops {
    const char *name;
    void *context;
    uint8_t mac[6];
    unsigned priority;
    bool (*send)(void *context,const uint8_t *frame,uint16_t length);
    uint64_t (*poll)(void *context,uint64_t budget,bool verbose);
    bool (*link)(void *context,struct net_device_link *out);
    /* Optional, side-effect-free live readiness. True means an independent IRQ
     * or service calls net_notify_rx for receive work; TX servicing must also
     * progress without net_worker polling. False/absent keeps one-tick polling.
     * A bounded recovery poll remains even when notifications are available. */
    bool (*rx_wake_ready)(void *context);
    /* Opt into secondary operation. Deliver only to the supplied receiver. */
    uint64_t (*poll_scoped)(void *context,uint64_t budget,net_receive_fn receive);
};
const uint8_t *net_device_secondary_mac(void);
bool net_device_secondary_send(const uint8_t *frame,uint16_t length);
uint64_t net_device_secondary_poll(uint64_t budget,net_receive_fn receive);
bool net_device_register(const struct net_device_ops *ops);
bool net_device_select(void);
/* Callback-free registry proof. Caller keeps IF0 through its use; even a
 * retired registration refuses, since its metadata belongs to the provider. */
bool net_device_registry_empty(void);
/* CPU0 retirement: identity is the registered (context,send) pair. Blocks new
 * callbacks immediately; false means unknown identity or references still held.
 * Retry after callbacks unwind. True is idempotent and releases this
 * registration's callable context references, not hardware ownership. Retire
 * every registration sharing a context before freeing it. No failover, slot
 * reuse or re-registration; identity keys remain opaque tombstones. */
bool net_device_retire(const struct net_device_ops *identity);
/* Enumerates without servicing RX/TX or delivering frames. Link callbacks may
 * read device configuration and quarantine their provider on an access fault. */
unsigned net_device_inventory(struct srv_net_adapter_info *out,unsigned capacity);
const char *net_device_name(void);
const uint8_t *net_device_mac(void);
/* Read-only sealed selection query by the registered context/send identity.
 * Invokes no provider callbacks,grants no reference or hardware authority and
 * returns false for unselected,unknown or retiring registrations. */
bool net_device_selected_is(const struct net_device_ops *identity);
/* Caller keeps interrupts masked while quiescing the sole provider. */
bool net_device_sole_selected_idle(const struct net_device_ops *identity);
bool net_device_send(const uint8_t *frame,uint16_t length);
uint64_t net_device_poll(uint64_t budget,bool verbose);
bool net_device_link(struct net_device_link *out);
bool net_device_rx_wake_ready(void);
#endif
