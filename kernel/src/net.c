#include <srvros/dns_wire.h>
#include <srvros/dhcp_identity5.h>
#include <srvros/console.h>
#include <srvros/net_device.h>
/* Single-provider test and recovery builds omit the secondary registry. */
#pragma weak net_device_secondary_mac
#pragma weak net_device_secondary_send
#pragma weak net_device_secondary_poll
#include <srvros/heap.h>
#include <srvros/net.h>
#include <srvros/process.h>
#include <srvros/scheduler.h>
#include <srvros/syscall_numbers.h>
#include <srvros/timer.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ETH_HEADER_SIZE 14
#define ETH_TYPE_IPV4 0x0800
#define ETH_TYPE_ARP 0x0806

#define IP_PROTO_ICMP 1
#define IP_PROTO_TCP 6
#define IP_PROTO_UDP 17

#define TCP_FIN 0x01
#define TCP_SYN 0x02
#define TCP_RST 0x04
#define TCP_PSH 0x08
#define TCP_ACK 0x10

#define TCP_STATE_EMPTY 0
#define TCP_STATE_SYN_RECEIVED 1
#define TCP_STATE_ESTABLISHED 2
#define TCP_STATE_SYN_SENT 3
#define TCP_STATE_FIN_WAIT_1 4
#define TCP_STATE_FIN_WAIT_2 5
#define TCP_STATE_CLOSE_WAIT 6
#define TCP_STATE_LAST_ACK 7
#define TCP_STATE_TIME_WAIT 8
#define TCP_STATE_CLOSED 9 /* Application references only; no wire ownership. */

#define TCP_MAX_CONNECTIONS 128
#define UDP_MAX_SOCKETS 8
#define UDP_RX_QUEUE 64
#define UDP_PAYLOAD_MAX SRV_NET_UDP_PAYLOAD_MAX
#define NET_LISTENERS SRV_OPEN_MAX
#define NET_PENDING_REQUESTS 8
#define NET_CONNECTION_RX_INITIAL_SIZE 4096
#define NET_CONNECTION_RX_MAX_SIZE 32768
#define TCP_RX_WINDOW 4096
#define TCP_SEGMENT_PAYLOAD_MAX 1400
_Static_assert(TCP_SEGMENT_PAYLOAD_MAX <= SRV_SOCKET_TCP_TRY_COPY_MAX, "TCP send snapshot too small");
#define TCP_DEFAULT_SEND_MSS 536
#define TCP_TX_HISTORY 16
#define TCP_TX_WINDOW_BYTES (TCP_SEGMENT_PAYLOAD_MAX * 4)
#define TCP_RETRANSMIT_TICKS 25
#define TCP_RETRANSMIT_MAX 5
#define TCP_ZERO_WINDOW_TICKS 25
#define TCP_ZERO_WINDOW_MAX 12
#define NET_RX_RECOVERY_TICKS 50
#define TCP_CONNECT_TIMEOUT_TICKS 200
#define TCP_CLOSE_TIMEOUT_TICKS 200
#define TCP_TIME_WAIT_TICKS 80
#define TCP_IDLE_TIMEOUT_TICKS 6000
#define TCP_CLIENT_PORT_FIRST 49152
#define TCP_CLIENT_PORT_LAST 60999
#define ARP_CACHE_ENTRIES 8
#define ICMP_PING_ID 0x7372
#define DHCP_CLIENT_PORT 68
#define DHCP_SERVER_PORT 67
#define DHCP_DISCOVER 1
#define DHCP_OFFER 2
#define DHCP_REQUEST 3
#define DHCP_ACK 5
#define DHCP_NAK 6
#define DHCP_TIMEOUT_TICKS 200
#define DNS_PORT 53
#define DNS_CLIENT_PORT 53000
#define DNS_TIMEOUT_TICKS 100
#define DNS_RETRIES 3

#define NET_HANDLE_LISTENER 0x1000000000000000ull
#define NET_HANDLE_CONNECTION 0x2000000000000000ull
#define NET_HANDLE_UDP_SOCKET 0x3000000000000000ull
#define NET_HANDLE_MASK 0xf000000000000000ull
#define NET_HANDLE_VALUE_MASK 0x0fffffffffffffffull

#define TCP_LOOPBACK 0x7f000001u

struct net_listener {
    uint8_t families;
    bool scoped4;
    bool loopback;
    bool link_only;
    bool prefix_only;
    bool secondary;
    bool used;
    uint64_t id;
    uint32_t refs;
    struct process *owner;
    uint16_t port;
    uint8_t ipv4_ttl;
};

struct tcp_tx_record {
    bool used;
    uint8_t flags;
    uint8_t retries;
    uint16_t local_port;
    uint16_t payload_length;
    uint32_t seq;
    uint64_t deadline;
    uint8_t payload[TCP_SEGMENT_PAYLOAD_MAX];
};

struct tcp_connection {
    uint8_t state;
    uint8_t ipv4_ttl;
    bool pending;
    bool accepted;
    bool outbound;
    bool peer_closed;
    bool local_read_closed;
    bool local_write_closed;
    bool fin_pending;
    bool reset;
    bool request_counted;
    uint16_t error;
    uint32_t refs;
    uint8_t remote_mac[6];
    struct process *owner;
    uint32_t remote_ip;
    uint16_t local_port;
    uint16_t remote_port;
    uint16_t peer_window;
    uint16_t peer_mss;
    bool peer_window_valid;
    uint32_t peer_window_seq;
    uint32_t peer_window_ack;
    uint32_t local_seq;
    uint32_t remote_next;
    uint64_t id;
    uint8_t tx_next;
    uint64_t rx_length;
    uint64_t rx_offset;
    uint64_t rx_capacity;
    uint64_t close_deadline;
    uint64_t last_activity_tick;
    uint64_t zero_window_deadline;
    char *rx_data;
    uint8_t zero_window_probes; /* Consecutive unanswered probes. */
    uint8_t zero_window_backoff;
    struct tcp_tx_record tx_history[TCP_TX_HISTORY];
};

struct pending_request {
    bool used;
    struct process *owner;
    uint64_t connection_index;
    uint64_t connection_id;
    uint16_t port;
    uint64_t length;
};

struct udp_datagram {
    uint32_t remote_ip;
    uint16_t remote_port;
    uint16_t length;
    uint8_t data[UDP_PAYLOAD_MAX];
};

struct udp_socket {
    uint32_t groups[8],sources[8];
    uint8_t group_hops,group_if4;
    uint32_t bind4;
    bool group_loop;
    uint8_t families;
    bool local_only;
    bool link_only;
    bool prefix_only;
    bool secondary;
    bool used, link_lost;
    uint64_t id;
    uint32_t refs;
    struct process *owner;
    uint16_t local_port;
    uint8_t ipv4_ttl;
    bool broadcast_enabled;
    uint8_t head;
    uint8_t tail;
    uint8_t count;
    struct udp_datagram queue[UDP_RX_QUEUE];
};

struct arp_cache_entry {
    bool used;
    uint32_t ip;
    uint8_t mac[6];
    uint64_t updated_tick;
};

static uint8_t local_ip_bytes[4] = {10, 0, 2, 15};
static const uint8_t broadcast_mac[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
static uint8_t dhcp_server_ip_bytes[4];
static uint8_t dhcp_router_ip_bytes[4];
static uint8_t dhcp_dns_ip_bytes[4];
static uint8_t dhcp_offered_ip_bytes[4];
static bool icmp_ping_waiting;
static bool icmp_ping_busy;
static bool icmp_ping_reply;
static uint32_t icmp_ping_ip;
static uint16_t icmp_ping_sequence;
static uint64_t icmp_ping_start_tick;
/* One native DNS transaction owns these fields through ARP and all retries. */
static bool dns_query_active;
static uint32_t dns_server_ip;
static char dns_question_name[SRV_DNS_NAME_MAX + 1];
static uint32_t dns_answer_ip;
static uint16_t dns_query_id = 0x7372;
static bool dns_waiting;
static bool dns_answer_ready;
static bool dns_response_done;
static bool dhcp_configured;
static bool dhcp_in_progress;
static bool dhcp_have_offer;
static bool dhcp_request_sent;
static bool dhcp_retry_active;
/* Explicit one-shot probe keeps console out of the live USB/key window. */
static bool net_probe_quiet;
static uint32_t dhcp_retry_source_ip,dhcp_retry_relay_ip;
enum {
    DHCP_BOUNDED_WAIT_US=2000000,
    DHCP_WIRELESS_WAIT_US=10000000,
    DHCP_DISCOVER_RETRY_US=1000000,
    DHCP_CONNECTION_REQUEST_RETRY_US=250000,
    DHCP_POLL_WINDOW_US=1000,
    DHCP_POLLS_PER_WINDOW=64,
    DHCP_CLOCK_SAMPLE_LIMIT=20000,
};
struct dhcp_bounded_wait {
    struct net_bounded_probe *owner;
    uint64_t started_us,limit_us;
    bool allow_nak,nak;
};
static struct dhcp_bounded_wait *dhcp_bounded;
/* CPU0 diagnostic call context only. No worker/ordinary clients run in this
 * explicit quiet first-init profile. Scoped polls never yield or replace a
 * nested context;IRQ-nested publication uses the same frozen owner. */
static struct net_bounded_probe *bounded_poll_owner,*icmp_bounded_owner;
/* Diagnostic-only alias during the synchronous DHCP call, including sends
 * outside an RX poll. Never consulted by protocol/worker/provider admission. */
static struct net_bounded_probe *dhcp_identity_owner;
static struct net_dhcp_observation *bounded_dhcp_observation(void) {
    struct net_bounded_probe *p=bounded_poll_owner;
    return p && p->identity==(uintptr_t)p && p->busy && !p->closed &&
        p->dhcp_observation.started && !p->dhcp_observation.finished ? &p->dhcp_observation : NULL;
}
static bool dhcp_rx_refused(enum net_dhcp_reject reason) {
    struct net_dhcp_observation *o=bounded_dhcp_observation();
    if(o){
        if(!o->rejected)o->first_reject=reason;
        o->rejected++;o->last_reject=reason;o->reject_mask|=1ull<<reason;
    }
    return false;
}
static bool bounded_probe_check(struct net_bounded_probe *);
static bool bounded_probe_fail(struct net_bounded_probe *);
static uint32_t dhcp_xid = 0x73727672u;
struct ipv4_lease {
    uint64_t epoch,renew,rebind,expire,retry,last,request;
    uint32_t mask,xid,source,relay;
    bool sent,rebinding,expired;
};
static struct ipv4_lease ipv4_lease;
static uint64_t dhcp_request_us;
static uint32_t local_ip;
static const uint8_t *local_mac;
static bool initialized;
static bool worker_started;
static bool normal_worker_allocated,normal_worker_connection;
static bool managed_worker;
static uint64_t managed_generation;
static bool (*normal_worker_io_safe)(void);
static struct scheduler_wait_queue normal_worker_wait;
/* Explicit one-shot probe worker: thread/stack are prepared before a live key.
 * Its private parked thread and identity tombstone are retained until reboot.
 * No scheduler allocation, thread kill, VFS or process teardown runs at handoff. */
static struct probe_worker_state {
    struct scheduler_wait_queue parked_queue;
    const struct net_bounded_probe_io *source;
    struct net_bounded_probe_io io,guard;
    const uint8_t *station;
    uint8_t mac[6];
    uint64_t supervisor,thread,epoch,start_us,start_tick,last_us,last_tick,deadline_us,polls,turns;
    bool attempted,prepared,parked,active,ever_active,handoff_started,busy,poll_busy,checking,stop_requested,finished,failed;
    uintptr_t connection_scope;
    bool connection_mode,disconnected;
} probe_worker_slots[2];
static struct probe_worker_state *probe_worker_selected=&probe_worker_slots[0];
#define probe_worker (*probe_worker_selected)
/* Adapter-scoped admission, not a borrowed connection callback. Only stable
 * registry context/send identity and copied MAC survive a completed scope.
 * A failed scope permanently closes this explicit reconnect experiment. */
static struct {
    struct net_device_ops provider;
    uint8_t mac[6];
    const uint8_t *station;
    uint64_t epoch;
    uintptr_t scope_identity; /* Scalar comparison only; never dereferenced. */
    bool started,active,disconnecting,failed,resident,link_lost;
    bool (*quiet)(void);
} bounded_connection;
static bool probe_worker_table_empty(void);
static bool probe_worker_guard(void);
static uint64_t probe_worker_device_poll(uint64_t budget,bool verbose);
static uint64_t bounded_connection_lock(void);
static void bounded_connection_unlock(uint64_t);
/* Check the clock at publication too. A timer or socket can run before
 * the next worker poll that initiates reassociation. */
static bool lease_unusable(void) {
    if(!normal_worker_connection || !ipv4_lease.epoch)return false;
    uint64_t now=timer_monotonic_us();
    return ipv4_lease.expired || now<ipv4_lease.last || now>=ipv4_lease.expire;
}
static bool probe_worker_packet_allowed(void) {
    return (!normal_worker_connection || (bounded_connection.active && !lease_unusable())) &&
        (!probe_worker.handoff_started || probe_worker_guard());
}

static uint16_t ip_ident;
static uint64_t rx_frames;
static uint64_t tx_frames;
static uint64_t arp_packets;
static uint64_t ipv4_packets;
static uint64_t icmp_packets;
static uint64_t tcp_packets;
static uint64_t udp_packets;
static uint64_t http_requests;
static uint64_t accepted_requests;
static uint64_t completed_requests;
static uint64_t tcp_table_full_drops;
static uint64_t tcp_time_wait_reaped;
static uint64_t next_listener_id = 1;
static uint64_t next_connection_id = 1;
static uint64_t next_udp_socket_id = 1;
static uint16_t next_client_port = TCP_CLIENT_PORT_FIRST;
static uint16_t next_udp_port = TCP_CLIENT_PORT_FIRST;
static struct net_listener listeners[NET_LISTENERS];
static struct tcp_connection tcp_connections[TCP_MAX_CONNECTIONS];
static struct pending_request pending_requests[NET_PENDING_REQUESTS];
static struct udp_socket udp_sockets[UDP_MAX_SOCKETS];
static struct arp_cache_entry arp_cache[ARP_CACHE_ENTRIES];
static struct scheduler_wait_queue accept_wait_queue;
static struct scheduler_wait_queue read_wait_queue;
static struct scheduler_wait_queue write_wait_queue;
static struct scheduler_wait_queue connect_wait_queue;
static struct scheduler_wait_queue udp_wait_queue;
static struct scheduler_wait_queue rx_wait_queue;
static volatile uint64_t rx_signal_generation;
static uint64_t rx_irq_wakeups;
static uint64_t rx_recovery_wakeups;
static uint64_t rx_worker_polls;
static uint64_t rx_worker_empty_polls;
static uint64_t rx_worker_packets;
static uint64_t rx_last_recovery_tick;

static void close_connection(struct tcp_connection *connection);
static void tcp_expire_connection(struct tcp_connection *connection);

static uint64_t make_handle(uint64_t type, uint64_t value) {
    return type | (value & NET_HANDLE_VALUE_MASK);
}

static uint64_t handle_type(uint64_t handle) {
    return handle & NET_HANDLE_MASK;
}

static uint64_t handle_value(uint64_t handle) {
    return handle & NET_HANDLE_VALUE_MASK;
}

static uint16_t read_be16(const uint8_t *data) {
    return ((uint16_t)data[0] << 8) | data[1];
}

static uint32_t read_be32(const uint8_t *data) {
    return ((uint32_t)data[0] << 24) |
        ((uint32_t)data[1] << 16) |
        ((uint32_t)data[2] << 8) |
        data[3];
}

static void write_be16(uint8_t *data, uint16_t value) {
    data[0] = (uint8_t)(value >> 8);
    data[1] = (uint8_t)value;
}

static void write_be32(uint8_t *data, uint32_t value) {
    data[0] = (uint8_t)(value >> 24);
    data[1] = (uint8_t)(value >> 16);
    data[2] = (uint8_t)(value >> 8);
    data[3] = (uint8_t)value;
}

static void copy_bytes(uint8_t *dst, const uint8_t *src, uint64_t length) {
    for (uint64_t i = 0; i < length; i++) {
        dst[i] = src[i];
    }
}

static bool transfer_current(const struct net_transfer *transfer) {
    return !transfer || !transfer->current || transfer->current(transfer->context);
}
struct net_output {
    uint8_t *buffer;
    uint64_t *remaining;
    uint32_t *ip;
    uint16_t *port;
};
static int64_t net_output_copy(void *context, const uint8_t *data, uint64_t length,
    uint64_t remaining, uint32_t ip, uint16_t port) {
    struct net_output *out = context;
    if (length && !out->buffer) return SRV_ERR_FAULT;
    copy_bytes(out->buffer, data, length);
    if (out->remaining) *out->remaining = remaining;
    if (out->ip) *out->ip = ip;
    if (out->port) *out->port = port;
    return 0;
}

static void clear_bytes(uint8_t *dst, uint64_t length) {
    for (uint64_t i = 0; i < length; i++) {
        dst[i] = 0;
    }
}

static void set_local_ip_bytes(const uint8_t *bytes) {
    copy_bytes(local_ip_bytes, bytes, 4);
    local_ip = read_be32(local_ip_bytes);
}

static bool mac_equals(const uint8_t *a, const uint8_t *b) {
    for (uint64_t i = 0; i < 6; i++) {
        if (a[i] != b[i]) {
            return false;
        }
    }
    return true;
}

static bool is_for_local_mac(const uint8_t *mac) {
    bool broadcast = true;
    for (uint64_t i = 0; i < 6; i++) {
        if (mac[i] != 0xff) {
            broadcast = false;
        }
    }

    return broadcast || mac_equals(mac, local_mac);
}

static uint16_t checksum_bytes(const uint8_t *data, uint32_t length, uint32_t initial) {
    uint32_t sum = initial;
    uint32_t i = 0;

    while (i + 1 < length) {
        sum += ((uint16_t)data[i] << 8) | data[i + 1];
        i += 2;
    }
    if (i < length) {
        sum += ((uint16_t)data[i] << 8);
    }

    while ((sum >> 16) != 0) {
        sum = (sum & 0xffff) + (sum >> 16);
    }
    return (uint16_t)~sum;
}

static uint32_t checksum_add_bytes(const uint8_t *data, uint32_t length, uint32_t sum) {
    uint32_t i = 0;
    while (i + 1 < length) {
        sum += ((uint16_t)data[i] << 8) | data[i + 1];
        i += 2;
    }
    if (i < length) {
        sum += ((uint16_t)data[i] << 8);
    }
    return sum;
}

static uint16_t checksum_finish(uint32_t sum) {
    while ((sum >> 16) != 0) {
        sum = (sum & 0xffff) + (sum >> 16);
    }
    return (uint16_t)~sum;
}

static uint16_t tcp_checksum(uint32_t src_ip, uint32_t dst_ip, const uint8_t *tcp, uint16_t tcp_length) {
    uint32_t sum = 0;
    sum += (src_ip >> 16) & 0xffff;
    sum += src_ip & 0xffff;
    sum += (dst_ip >> 16) & 0xffff;
    sum += dst_ip & 0xffff;
    sum += IP_PROTO_TCP;
    sum += tcp_length;
    sum = checksum_add_bytes(tcp, tcp_length, sum);
    return checksum_finish(sum);
}

static uint16_t udp_checksum(uint32_t src_ip, uint32_t dst_ip, const uint8_t *udp, uint16_t udp_length) {
    uint32_t sum = 0;
    sum += (src_ip >> 16) & 0xffff;
    sum += src_ip & 0xffff;
    sum += (dst_ip >> 16) & 0xffff;
    sum += dst_ip & 0xffff;
    sum += IP_PROTO_UDP;
    sum += udp_length;
    sum = checksum_add_bytes(udp, udp_length, sum);
    return checksum_finish(sum);
}

static bool send_ethernet(uint8_t *frame, uint16_t length) {
    if (!probe_worker_packet_allowed()) return false;
    struct net_bounded_probe *scope=bounded_poll_owner;
    if (scope && !bounded_probe_check(scope)) return false;
    uint64_t flags = managed_worker ? bounded_connection_lock() : 0;
    bool sent=net_device_send(frame,length);
    if (managed_worker) bounded_connection_unlock(flags);
    if (scope && (bounded_poll_owner!=scope || !sent || !bounded_probe_check(scope)))
        return bounded_probe_fail(scope);
    if (probe_worker.handoff_started && !probe_worker_guard()) return false;
    if (sent) {
        tx_frames++;
        return true;
    }
    return false;
}

#include "net_ipv4_links.inc"
#include "net_link_dhcp.inc"

static bool send_arp_reply(const uint8_t *request,bool second) {
    uint8_t frame[42];
    const uint8_t *sender_mac = request + 22;
    const uint8_t *sender_ip = request + 28;

    copy_bytes(frame + 0, sender_mac, 6);
    copy_bytes(frame + 6, second?second_mac:local_mac, 6);
    write_be16(frame + 12, ETH_TYPE_ARP);

    write_be16(frame + 14, 1);
    write_be16(frame + 16, ETH_TYPE_IPV4);
    frame[18] = 6;
    frame[19] = 4;
    write_be16(frame + 20, 2);
    copy_bytes(frame + 22, second?second_mac:local_mac, 6);
    copy_bytes(frame + 28, second?second_bytes:local_ip_bytes, 4);
    copy_bytes(frame + 32, sender_mac, 6);
    copy_bytes(frame + 38, sender_ip, 4);

    return transmit4(second,frame, sizeof(frame));
}

static bool send_arp_request(uint32_t target_ip) {
    bool second=second_online() && connected4(true,target_ip);
    if(!target_ip) return false;
    uint8_t frame[42];
    for (uint64_t i = 0; i < 6; i++) {
        frame[i] = 0xff;
    }
    copy_bytes(frame + 6, second?second_mac:local_mac, 6);
    write_be16(frame + 12, ETH_TYPE_ARP);

    write_be16(frame + 14, 1);
    write_be16(frame + 16, ETH_TYPE_IPV4);
    frame[18] = 6;
    frame[19] = 4;
    write_be16(frame + 20, 1);
    copy_bytes(frame + 22, second?second_mac:local_mac, 6);
    copy_bytes(frame + 28, second?second_bytes:local_ip_bytes, 4);
    clear_bytes(frame + 32, 6);
    write_be32(frame + 38, target_ip);
    return transmit4(second,frame, sizeof(frame));
}

static void arp_cache_update(uint32_t ip, const uint8_t *mac) {
    struct arp_cache_entry *cache=second_online() && connected4(true,ip)?second_arp:arp_cache;
    if (ip == 0 || mac == 0) {
        return;
    }

    uint64_t oldest = 0;
    uint64_t oldest_tick = UINT64_MAX;
    for (uint64_t i = 0; i < ARP_CACHE_ENTRIES; i++) {
        if (cache[i].used && cache[i].ip == ip) {
            copy_bytes(cache[i].mac, mac, sizeof(cache[i].mac));
            cache[i].updated_tick = timer_ticks();
            return;
        }
        if (!cache[i].used) {
            oldest = i;
            oldest_tick = 0;
        } else if (oldest_tick != 0 && cache[i].updated_tick < oldest_tick) {
            oldest = i;
            oldest_tick = cache[i].updated_tick;
        }
    }

    cache[oldest].used = true;
    cache[oldest].ip = ip;
    copy_bytes(cache[oldest].mac, mac, sizeof(cache[oldest].mac));
    cache[oldest].updated_tick = timer_ticks();
}

static bool arp_cache_lookup(uint32_t ip, uint8_t *mac_out) {
    struct arp_cache_entry *cache=second_online() && connected4(true,ip)?second_arp:arp_cache;
    if (ip == 0 || mac_out == 0) {
        return false;
    }
    for (uint64_t i = 0; i < ARP_CACHE_ENTRIES; i++) {
        if (cache[i].used && cache[i].ip == ip) {
            copy_bytes(mac_out, cache[i].mac, sizeof(cache[i].mac));
            return true;
        }
    }
    return false;
}

static void dhcp_identity5_record(const uint8_t *,uint16_t,bool);
static bool send_ipv4_packet_from(const uint8_t *dst_mac,
    const uint8_t *src_ip_bytes,
    uint32_t dst_ip,
    uint8_t protocol,
    const uint8_t *payload,
    uint16_t payload_length, uint8_t ttl) {
    uint8_t frame[1514];
    uint16_t total_length = 20 + payload_length;

    if ((size_t)total_length + ETH_HEADER_SIZE > sizeof(frame)) {
        return false;
    }

    copy_bytes(frame + 0, dst_mac, 6);
    bool second=src_ip_bytes==second_bytes;
    copy_bytes(frame + 6, second?second_mac:local_mac, 6);
    write_be16(frame + 12, ETH_TYPE_IPV4);

    uint8_t *ip = frame + ETH_HEADER_SIZE;
    ip[0] = 0x45;
    ip[1] = 0;
    write_be16(ip + 2, total_length);
    write_be16(ip + 4, ip_ident++);
    write_be16(ip + 6, 0x4000);
    ip[8] = ttl ? ttl : SRV_IPV4_TTL_DEFAULT;
    ip[9] = protocol;
    write_be16(ip + 10, 0);
    copy_bytes(ip + 12, src_ip_bytes, 4);
    write_be32(ip + 16, dst_ip);
    write_be16(ip + 10, checksum_bytes(ip, 20, 0));

    copy_bytes(ip + 20, payload, payload_length);
    if(!second) dhcp_identity5_record(frame,ETH_HEADER_SIZE+total_length,true);
    return transmit4(second,frame, ETH_HEADER_SIZE + total_length);
}

static bool send_ipv4_packet(const uint8_t *dst_mac,
    uint32_t dst_ip,
    uint8_t protocol,
    const uint8_t *payload,
    uint16_t payload_length) {
    return send_ipv4_packet_from(dst_mac, ipv4_source(dst_ip), dst_ip, protocol, payload, payload_length, 0);
}

#ifdef SRVROS_AIR71_ENDURANCE
/* Keep the 1500-byte datagram out of the DNS builder's stack frame. */
__attribute__((noinline))
#endif
static bool send_udp_packet(const uint8_t *dst_mac,
    const uint8_t *src_ip_bytes,
    uint32_t dst_ip,
    uint16_t src_port,
    uint16_t dst_port,
    const uint8_t *payload,
    uint16_t payload_length, uint8_t ttl) {
    uint8_t packet[1500];
    uint16_t udp_length = payload_length + 8;
    if ((uint64_t)udp_length > sizeof(packet)) {
        return false;
    }

    write_be16(packet + 0, src_port);
    write_be16(packet + 2, dst_port);
    write_be16(packet + 4, udp_length);
    write_be16(packet + 6, 0);
    copy_bytes(packet + 8, payload, payload_length);
    return send_ipv4_packet_from(dst_mac, src_ip_bytes, dst_ip, IP_PROTO_UDP, packet, udp_length, ttl);
}

static bool rx_signaled(void *arg) { return rx_signal_generation!=*(uint64_t *)arg; }

/* Poll-only syscalls must actually block between attempts. Yield alone can
 * select this thread again with IRQs masked, starving the timeout clock when
 * all other work is asleep. RX wakes early; one tick covers providers without
 * reliable notifications. No scheduler policy or storage ownership changes. */
static void net_wait_tick(void) {
    uint64_t generation=rx_signal_generation;
    if(!scheduler_wait_timeout(&rx_wait_queue,rx_signaled,&generation,timer_ticks()+1)) scheduler_yield();
}

static bool resolve_route_mac(uint32_t remote_ip, uint8_t *mac_out);

static bool send_icmp_echo_with_mac(uint32_t remote_ip,uint16_t sequence,const uint8_t remote_mac[6]) {
    uint8_t packet[40];
    clear_bytes(packet, sizeof(packet));
    packet[0] = 8;
    packet[1] = 0;
    write_be16(packet + 4, ICMP_PING_ID);
    write_be16(packet + 6, sequence);
    const char payload[] = "srvros ping";
    copy_bytes(packet + 8, (const uint8_t *)payload, sizeof(payload) - 1);
    write_be16(packet + 2, checksum_bytes(packet, sizeof(packet), 0));
    return send_ipv4_packet(remote_mac, remote_ip, IP_PROTO_ICMP, packet, sizeof(packet));
}

static bool send_icmp_echo_request(uint32_t remote_ip, uint16_t sequence) {
    uint8_t remote_mac[6];
    if (!resolve_route_mac(remote_ip, remote_mac)) return false;
    return send_icmp_echo_with_mac(remote_ip,sequence,remote_mac);
}

static bool resolve_ipv4_mac(uint32_t ip, uint8_t *mac_out) {
    if (mac_out == 0 || !initialized || local_mac == 0 || (managed_worker && !local_ip)) {
        return false;
    }
    if (arp_cache_lookup(ip, mac_out)) {
        return true;
    }

    uint64_t generation = managed_generation;
    if (!send_arp_request(ip)) {
        return false;
    }

    uint64_t start = timer_ticks();
    while (timer_ticks() - start < 100) {
        /* Another caller may resolve a different target while this one waits.
         * Only this caller's address can satisfy its lookup. */
        if (process_should_exit_current() || generation != managed_generation) {
            return false;
        }
        if (arp_cache_lookup(ip, mac_out)) {
            return true;
        }
        (void)probe_worker_device_poll(32, false);
        net_wait_tick();
    }
    return false;
}

static uint32_t default_gateway_ip(void) {
    uint32_t router = read_be32(dhcp_router_ip_bytes);
    if (router != 0) {
        return router;
    }
    return ((uint32_t)10 << 24) | ((uint32_t)0 << 16) | ((uint32_t)2 << 8) | 2;
}

static uint32_t route_next_hop(uint32_t remote_ip) {
    return next_hop4(remote_ip);
}

static bool resolve_route_mac(uint32_t remote_ip, uint8_t *mac_out) {
    return resolve_ipv4_mac(route_next_hop(remote_ip), mac_out);
}

static bool dns_encode_name(uint8_t *packet, uint64_t *offset, uint64_t capacity, const char *name) {
    uint64_t label_start = 0;
    uint64_t i = 0;
    while (true) {
        if (name[i] == '.' || name[i] == '\0') {
            uint64_t label_length = i - label_start;
            if (label_length == 0 || label_length > 63 || *offset + label_length + 1 >= capacity) {
                return false;
            }
            packet[(*offset)++] = (uint8_t)label_length;
            for (uint64_t j = label_start; j < i; j++) {
                packet[(*offset)++] = (uint8_t)name[j];
            }
            if (name[i] == '\0') {
                if (*offset >= capacity) {
                    return false;
                }
                packet[(*offset)++] = 0;
                return true;
            }
            label_start = i + 1;
        }
        i++;
        if (i > 120) {
            return false;
        }
    }
}

static bool send_dns_query(uint32_t server_ip, const uint8_t *server_mac, const char *name, uint16_t query_id) {
    uint8_t packet[512];
    clear_bytes(packet, sizeof(packet));
    write_be16(packet + 0, query_id);
    write_be16(packet + 2, 0x0100);
    write_be16(packet + 4, 1);

    uint64_t offset = 12;
    if (!dns_encode_name(packet, &offset, sizeof(packet), name) || offset + 4 > sizeof(packet)) {
        return false;
    }
    write_be16(packet + offset, 1);
    offset += 2;
    write_be16(packet + offset, 1);
    offset += 2;

    return send_udp_packet(server_mac,
        local_ip_bytes,
        server_ip,
        DNS_CLIENT_PORT,
        DNS_PORT,
        packet,
        (uint16_t)offset, 0);
}

static void handle_dns_packet(const uint8_t *payload, uint16_t length) {
    if (!dns_waiting) return;
    /* Parser output is unchanged unless a complete validated answer exists. */
    int result = srv_dns_parse_a(payload, length, dns_query_id, dns_question_name, &dns_answer_ip);
    if (result < 0) return;
    if (result > 0) {
        dns_answer_ready = true;
    }
    dns_waiting = false;
    dns_response_done = true;
}

static void append_dhcp_option_ip(uint8_t *packet, uint64_t *offset, uint8_t option, const uint8_t *ip) {
    packet[(*offset)++] = option;
    packet[(*offset)++] = 4;
    copy_bytes(packet + *offset, ip, 4);
    *offset += 4;
}

static bool send_dhcp_message(uint8_t message_type, const uint8_t *requested_ip, const uint8_t *server_ip) {
    static const uint8_t zero_ip[4] = {0, 0, 0, 0};
    uint8_t packet[300];
    clear_bytes(packet, sizeof(packet));

    packet[0] = 1;
    packet[1] = 1;
    packet[2] = 6;
    if (dhcp_bounded && message_type==DHCP_REQUEST && !dhcp_request_sent)
        dhcp_request_us=dhcp_bounded->owner->last_us;
    write_be32(packet + 4, dhcp_xid);
    write_be16(packet + 10, 0x8000);
    copy_bytes(packet + 28, local_mac, 6);
    packet[236] = 0x63;
    packet[237] = 0x82;
    packet[238] = 0x53;
    packet[239] = 0x63;

    uint64_t offset = 240;
    packet[offset++] = 53;
    packet[offset++] = 1;
    packet[offset++] = message_type;
    packet[offset++] = 61;
    packet[offset++] = 7;
    packet[offset++] = 1;
    copy_bytes(packet + offset, local_mac, 6);
    offset += 6;
    if (message_type == DHCP_REQUEST && requested_ip != 0) {
        append_dhcp_option_ip(packet, &offset, 50, requested_ip);
    }
    if (message_type == DHCP_REQUEST && server_ip != 0) {
        append_dhcp_option_ip(packet, &offset, 54, server_ip);
    }
    packet[offset++] = 55;
    packet[offset++] = 4;
    packet[offset++] = 1;
    packet[offset++] = 3;
    packet[offset++] = 6;
    packet[offset++] = 15;
    packet[offset++] = 255;

    return send_udp_packet(broadcast_mac,
        zero_ip,
        0xffffffffu,
        DHCP_CLIENT_PORT,
        DHCP_SERVER_PORT,
        packet,
        sizeof(packet), 0);
}

/* The existing bounded owner scopes this observation. It adds no guard/clock
 * callbacks, retains no packet and cannot change send or receive admission. */
static void dhcp_identity5_record(const uint8_t *frame,uint16_t length,bool tx){
    struct net_bounded_probe *p=tx?dhcp_identity_owner:bounded_poll_owner;
    if(!p || p->identity!=(uintptr_t)p || !p->busy || p->closed ||
       !p->dhcp_observation.started || p->dhcp_observation.finished)return;
    struct net_dhcp_identity5 *t=&p->dhcp_identity;
    struct dhcp_identity5 r=dhcp_identity5_observe(frame,length,local_mac,dhcp_xid,
        read_be32(dhcp_offered_ip_bytes),read_be32(dhcp_server_ip_bytes));
    if(r.role!=4 && r.role!=5)return;
    if(tx){
        if(r.role!=4)return;
        t->tx_discover+=r.message==1;t->tx_request+=r.message==3;
        if(r.message==3)t->tx_request_mask=r.mask;
        t->tx_invalid+=r.mask!=DHCP_IDENTITY5_ALL;
    }else if(r.role==4){
        t->rx_client++;t->rx_client_mask=r.mask;
        bool self=r.mask==DHCP_IDENTITY5_ALL && (r.message==1 || r.message==3);
        t->rx_self_discover+=self && r.message==1;t->rx_self_request+=self && r.message==3;
        t->rx_client_mismatch+=!self;
    }else{
        t->rx_offer+=r.message==2;t->rx_ack+=r.message==5;
        t->rx_server_other+=r.message!=2 && r.message!=5;t->rx_server_mask=r.mask;
    }
    if(!tx)t->rx_malformed+=!r.message || !(r.mask&1);
}

static bool dhcp_retry_unicast(uint32_t ip) {
    return ip && ip!=UINT32_MAX && (ip>>24)!=0 && (ip>>24)!=127 && (ip>>28)<14;
}

/* Keep the radio lease clock independent of synchronous socket waits.
 * Calculate deadlines from the first REQUEST in the transaction, not
 * receipt of its ACK. Defaults also work for short test leases. */
static uint64_t dhcp_after(uint64_t now,uint64_t delay) {
    return delay>UINT64_MAX-now?UINT64_MAX:now+delay;
}
static struct ipv4_lease dhcp_clock(uint64_t epoch,uint64_t start,uint32_t seconds,
                                    uint32_t t1,uint32_t t2,uint32_t mask,uint32_t source,uint32_t relay) {
    uint64_t duration=seconds*1000000ull,renew=t1*1000000ull,rebind=t2*1000000ull;
    if(!rebind || rebind>=duration)rebind=duration*7/8;
    if(!renew || renew>=rebind)renew=duration/2;
    if(renew>=rebind)rebind=duration*7/8;
    bool infinite=seconds==UINT32_MAX;
    return (struct ipv4_lease){.epoch=epoch,.last=start,.mask=mask,.source=source,.relay=relay,
        .renew=infinite?UINT64_MAX:dhcp_after(start,renew),
        .rebind=infinite?UINT64_MAX:dhcp_after(start,rebind),
        .expire=infinite?UINT64_MAX:dhcp_after(start,duration)};
}

/* Explicit probe admission is stricter than the historical ordinary parser.
 * Parse the complete bounded message before any address/Offer/Request mutation.
 * The secured transport authenticates the AP;this remains DHCP source binding,
 * not cryptographic authentication of a remote DHCP server or relay. */
static bool dhcp_retry_packet(const uint8_t *p,uint16_t length,uint32_t source,unsigned *type,bool extending) {
    struct net_dhcp_observation *o=bounded_dhcp_observation();
    if(o){o->last_message=0;o->last_options=0;}
    if (length<241 || p[0]!=2 || p[1]!=1 || p[2]!=6 || read_be32(p+236)!=0x63825363u)
        return dhcp_rx_refused(NET_DHCP_RX_BOOTP);
    if (read_be32(p+4)!=(extending?ipv4_lease.xid:dhcp_xid)) return dhcp_rx_refused(NET_DHCP_RX_XID);
    if (!dhcp_retry_unicast(source)) return dhcp_rx_refused(NET_DHCP_RX_SOURCE);
    for (unsigned i=0;i<6;i++) if (p[28+i]!=local_mac[i]) return dhcp_rx_refused(NET_DHCP_RX_CLIENT);
    uint32_t address=read_be32(p+16),server=0,mask=0,router=0,dns=0;
    uint32_t lifetime=0,t1=0,t2=0;
    unsigned seen=0,message=0;bool end=false;
    for (uint64_t at=240;at<length;) {
        unsigned code=p[at++];
        if (!code) continue;
        if (code==255) {
            end=true;
            while (at<length) if (p[at++]) return dhcp_rx_refused(NET_DHCP_RX_OPTION_END);
            break;
        }
        if (at==length) return dhcp_rx_refused(NET_DHCP_RX_OPTION_BOUNDS);
        unsigned size=p[at++];
        if (size>length-at) return dhcp_rx_refused(NET_DHCP_RX_OPTION_BOUNDS);
        unsigned bit=code==53?1:code==54?2:code==1?4:code==3?8:code==6?16:code==51?32:code==58?64:code==59?128:0;
        if ((seen&bit) || code==52) return dhcp_rx_refused(NET_DHCP_RX_OPTION_DUPLICATE);
        seen|=bit;if(o)o->last_options=seen&63;
        if (code==53) {
            if (size!=1) return dhcp_rx_refused(NET_DHCP_RX_OPTION_SHAPE);
            message=p[at];
            if(o){o->last_message=message;o->offers+=message==DHCP_OFFER;o->acks+=message==DHCP_ACK;o->naks+=message==6;}
        }
        if (code==54 || code==1 || code==51 || code==58 || code==59) {
            if (size!=4) return dhcp_rx_refused(NET_DHCP_RX_OPTION_SHAPE);
            uint32_t value=read_be32(p+at);
            if (code==54) server=value;
            else if (code==1) mask=value;
            else if (code==58) t1=value;
            else if (code==59) t2=value;
            else if (value) lifetime=value;
            else return dhcp_rx_refused(NET_DHCP_RX_OPTION_SHAPE);
        }
        if (code==3 || code==6) {
            if (!size || size%4) return dhcp_rx_refused(NET_DHCP_RX_OPTION_SHAPE);
            for (unsigned i=0;i<size;i+=4) if (!dhcp_retry_unicast(read_be32(p+at+i))) return dhcp_rx_refused(NET_DHCP_RX_OPTION_SHAPE);
            if (code==3) router=read_be32(p+at);else dns=read_be32(p+at);
        }
        at+=size;
    }
    if (!end || (seen&3)!=3) return dhcp_rx_refused(NET_DHCP_RX_OPTION_END);
    if (extending) {
        struct ipv4_lease *l=&ipv4_lease;
        uint64_t now=timer_monotonic_us();
        uint32_t relay=read_be32(p+24);
        if(!l->sent || l->expired || now<l->last || now>=l->expire ||
           !dhcp_retry_unicast(server) || (relay && !dhcp_retry_unicast(relay)) ||
           (source!=server && source!=relay && !(source==l->source && relay==l->relay &&
             server==read_be32(dhcp_server_ip_bytes))) ||
           (!l->rebinding && server!=read_be32(dhcp_server_ip_bytes)))return false;
        if(message==DHCP_NAK && !address) {
            l->expired=true;
            return true;
        }
        if(message!=DHCP_ACK || !lifetime || address!=local_ip || address==server ||
           ((seen&4) && mask!=l->mask) || ((seen&8) && (router==address ||
           (router&l->mask)!=(address&l->mask))))return false;
        struct ipv4_lease next=dhcp_clock(l->epoch,l->request,lifetime,t1,t2,l->mask,source,relay);
        if(next.expire<=now)return false;
        next.last=now;
        *l=next;
        write_be32(dhcp_server_ip_bytes,server);
        if(seen&8)write_be32(dhcp_router_ip_bytes,router);
        if(seen&16)write_be32(dhcp_dns_ip_bytes,dns);
        return true;
    }
    if (message==DHCP_NAK && dhcp_bounded && dhcp_bounded->allow_nak) {
        if (!dhcp_have_offer || !dhcp_request_sent || dhcp_configured)
            return dhcp_rx_refused(NET_DHCP_RX_ACK_STATE);
        if (address || server!=read_be32(dhcp_server_ip_bytes) ||
            source!=dhcp_retry_source_ip || read_be32(p+24)!=dhcp_retry_relay_ip)
            return dhcp_rx_refused(NET_DHCP_RX_ACK_BINDING);
        *type=message;
        return true;
    }
    if (!dhcp_retry_unicast(address) || !dhcp_retry_unicast(server) ||
        address==server || (read_be32(p+24) && !dhcp_retry_unicast(read_be32(p+24)))) return dhcp_rx_refused(NET_DHCP_RX_ADDRESS);
    if (seen&4) {
        uint32_t inverse=~mask,host=address&inverse;
        if (!mask || !inverse || (inverse&(inverse+1)) || !host || host==inverse) return dhcp_rx_refused(NET_DHCP_RX_ADDRESS);
        if ((seen&8) && (router==address || (router&mask)!=(address&mask))) return dhcp_rx_refused(NET_DHCP_RX_ADDRESS);
    }
    if (message==DHCP_OFFER) {
        if (dhcp_have_offer || dhcp_request_sent || dhcp_configured) return dhcp_rx_refused(NET_DHCP_RX_OFFER_STATE);
    } else if (message==DHCP_ACK) {
        uint32_t inverse=~mask,host=address&inverse;
        if (!dhcp_have_offer || !dhcp_request_sent || dhcp_configured) return dhcp_rx_refused(NET_DHCP_RX_ACK_STATE);
        if (address!=read_be32(dhcp_offered_ip_bytes) || server!=read_be32(dhcp_server_ip_bytes) ||
            source!=dhcp_retry_source_ip || read_be32(p+24)!=dhcp_retry_relay_ip) return dhcp_rx_refused(NET_DHCP_RX_ACK_BINDING);
        if ((seen&63)!=63 || !mask || !inverse || (inverse&(inverse+1)) || !host || host==inverse ||
            !router || !dns || router==address || (router&mask)!=(address&mask)) return dhcp_rx_refused(NET_DHCP_RX_ACK_CONFIG);
        if(dhcp_bounded && dhcp_bounded->owner->connection_scope)
            ipv4_lease=dhcp_clock(dhcp_bounded->owner->epoch,dhcp_request_us,lifetime,t1,t2,mask,source,read_be32(p+24));
    } else return dhcp_rx_refused(NET_DHCP_RX_MESSAGE);
    *type=message;
    return true;
}

static void handle_dhcp_packet(const uint8_t *payload, uint16_t length,uint32_t source_ip) {
    if (ipv4_lease.sent && bounded_connection.resident && dhcp_configured &&
        ipv4_lease.epoch==bounded_connection.epoch && !dhcp_in_progress) {
        unsigned ignored=0;
        (void)dhcp_retry_packet(payload,length,source_ip,&ignored,true);
        return;
    }
    if (!dhcp_in_progress || length < 240) {
        (void)dhcp_rx_refused(NET_DHCP_RX_BOOTP);return;
    }
    if (read_be32(payload + 4) != dhcp_xid) {
        (void)dhcp_rx_refused(NET_DHCP_RX_XID);return;
    }
    if (payload[0] != 2 || payload[1] != 1 || payload[2] != 6 ||
        payload[236] != 0x63 || payload[237] != 0x82 ||
        payload[238] != 0x53 || payload[239] != 0x63) {
        (void)dhcp_rx_refused(NET_DHCP_RX_BOOTP);return;
    }
    if (dhcp_retry_active) {
        if (bounded_poll_owner && !bounded_probe_check(bounded_poll_owner)) {
            (void)dhcp_rx_refused(NET_DHCP_RX_OWNER);return;
        }
        if (dhcp_bounded &&
            (dhcp_bounded->owner!=bounded_poll_owner || dhcp_bounded->nak ||
             bounded_poll_owner->last_us-dhcp_bounded->started_us>=dhcp_bounded->limit_us)) {
            (void)dhcp_rx_refused(NET_DHCP_RX_OWNER);return;
        }
        unsigned type=0;
        if (!dhcp_retry_packet(payload,length,source_ip,&type,false)) return;
        if (type==DHCP_NAK) {
            dhcp_bounded->nak=true;
            struct net_dhcp_observation *o=bounded_dhcp_observation();
            if (o)o->end_reason=NET_DHCP_NAK;
            return;
        }
        if (type==DHCP_OFFER) {
            dhcp_retry_source_ip=source_ip;
            dhcp_retry_relay_ip=read_be32(payload+24);
        }
    }

    uint8_t message_type = 0;
    uint8_t server_id[4] = {0, 0, 0, 0};
    uint8_t router[4] = {0, 0, 0, 0};
    uint8_t dns[4] = {0, 0, 0, 0};
    uint64_t offset = 240;
    while (offset < length) {
        uint8_t option = payload[offset++];
        if (option == 0) {
            continue;
        }
        if (option == 255 || offset >= length) {
            break;
        }
        uint8_t option_length = payload[offset++];
        if (offset + option_length > length) {
            break;
        }
        if (option == 53 && option_length >= 1) {
            message_type = payload[offset];
        } else if (option == 54 && option_length >= 4) {
            copy_bytes(server_id, payload + offset, 4);
        } else if (option == 3 && option_length >= 4) {
            copy_bytes(router, payload + offset, 4);
        } else if (option == 6 && option_length >= 4) {
            copy_bytes(dns, payload + offset, 4);
        }
        offset += option_length;
    }

    if (message_type == DHCP_OFFER && !dhcp_request_sent) {
        copy_bytes(dhcp_offered_ip_bytes, payload + 16, 4);
        copy_bytes(dhcp_server_ip_bytes, server_id, 4);
        dhcp_have_offer = true;
        struct net_dhcp_observation *o=bounded_dhcp_observation();
        if(o){o->accepted_offer++;o->requests++;}
        dhcp_request_sent = send_dhcp_message(DHCP_REQUEST, dhcp_offered_ip_bytes, dhcp_server_ip_bytes);
        if(o)o->request_queued+=dhcp_request_sent;
    } else if (message_type == DHCP_ACK) {
        set_local_ip_bytes(payload + 16);
        copy_bytes(dhcp_server_ip_bytes, server_id, 4);
        copy_bytes(dhcp_router_ip_bytes, router, 4);
        copy_bytes(dhcp_dns_ip_bytes, dns, 4);
        dhcp_configured = true;
        dhcp_in_progress = false;
        struct net_dhcp_observation *o=bounded_dhcp_observation();
        if(o)o->accepted_ack++;
        if (!net_probe_quiet) console_printf("net: dhcp ipv4=%u.%u.%u.%u\n",
            local_ip_bytes[0],
            local_ip_bytes[1],
            local_ip_bytes[2],
            local_ip_bytes[3]);
    }
}

static void receive_arp(const uint8_t *frame, uint16_t length,bool second) {
    if (length < 42 || (managed_worker && !local_ip)) {
        return;
    }

    const uint8_t *arp = frame + ETH_HEADER_SIZE;
    if (read_be16(arp + 0) != 1 ||
        read_be16(arp + 2) != ETH_TYPE_IPV4 ||
        arp[4] != 6 ||
        arp[5] != 4) {
        return;
    }

    uint16_t opcode = read_be16(arp + 6);
    if (opcode != 1 && opcode != 2) {
        return;
    }
    arp_packets++;
    uint32_t sender_ip = read_be32(arp + 14);
    if((second_online() && connected4(true,sender_ip))!=second || (second && (!mac_equals(frame+6,arp+8) ||
       read_be32(arp+24)!=second_address || (arp[8]&1)))) return;
    arp_cache_update(sender_ip, arp + 8);
    if (opcode == 1 && read_be32(arp + 24) == (second?second_address:local_ip)) {
        send_arp_reply(frame,second);
    }
}

static void handle_arp(const uint8_t *frame,uint16_t length) {
    receive_arp(frame,length,false);
}

static void handle_icmp(const uint8_t *frame,
    uint16_t length,
    const uint8_t *ip,
    uint16_t ip_header_length,
    uint16_t ip_payload_length,
    uint32_t src_ip) {
    if (ip_payload_length < 8 || length < ETH_HEADER_SIZE + ip_header_length + ip_payload_length) {
        return;
    }

    const uint8_t *icmp = ip + ip_header_length;
    if (checksum_bytes(icmp, ip_payload_length, 0) != 0 ||
        ((icmp[0] == 0 || icmp[0] == 8) && icmp[1] != 0)) {
        return;
    }
    icmp_packets++;

    if (icmp[0] == 0) {
        if (icmp_ping_waiting &&
            src_ip == icmp_ping_ip &&
            read_be16(icmp + 4) == ICMP_PING_ID &&
            read_be16(icmp + 6) == icmp_ping_sequence) {
            if (icmp_bounded_owner) {
                if (icmp_bounded_owner!=bounded_poll_owner || ip_payload_length!=40 ||
                    !bounded_probe_check(icmp_bounded_owner)) return;
                static const char text[]="srvros ping";
                for (unsigned i=0;i<32;i++)
                    if (icmp[8+i]!=(i<sizeof(text)-1?(uint8_t)text[i]:0)) return;
            }
            icmp_ping_reply = true;
            icmp_ping_waiting = false;
        }
        return;
    }

    if (icmp[0] != 8) {
        return;
    }

    uint8_t reply[1480];
    if (ip_payload_length > sizeof(reply)) {
        return;
    }

    copy_bytes(reply, icmp, ip_payload_length);
    reply[0] = 0;
    reply[2] = 0;
    reply[3] = 0;
    write_be16(reply + 2, checksum_bytes(reply, ip_payload_length, 0));
    send_ipv4_packet_from(frame+6,ipv4_source(src_ip),src_ip,IP_PROTO_ICMP,reply,ip_payload_length,0);
}

static struct udp_socket *find_udp_reference(uint64_t socket_id) {
    if (handle_type(socket_id) != NET_HANDLE_UDP_SOCKET) {
        return 0;
    }

    uint64_t value = handle_value(socket_id);
    for (uint64_t i = 0; i < UDP_MAX_SOCKETS; i++) {
        if (udp_sockets[i].used && udp_sockets[i].id == value) {
            return &udp_sockets[i];
        }
    }
    return 0;
}

static struct udp_socket *find_udp_socket(uint64_t id) {
    struct udp_socket *s = find_udp_reference(id);
    return s && !s->link_lost ? s : NULL;
}

static struct udp_socket *find_udp_family(uint16_t port,uint8_t families) {
    if (port == 0) {
        return 0;
    }
    for (uint64_t i = 0; i < UDP_MAX_SOCKETS; i++) {
        if (udp_sockets[i].used && udp_sockets[i].local_port == port && (udp_sockets[i].families & families)) {
            return &udp_sockets[i];
        }
    }
    return 0;
}

static bool udp_port_reserved(uint16_t port) {
    return port == DHCP_CLIENT_PORT || port == DNS_CLIENT_PORT;
}

static uint16_t allocate_udp_port(void) {
    for (uint64_t tries = 0; tries <= TCP_CLIENT_PORT_LAST - TCP_CLIENT_PORT_FIRST; tries++) {
        uint16_t port = next_udp_port++;
        if (next_udp_port > TCP_CLIENT_PORT_LAST) {
            next_udp_port = TCP_CLIENT_PORT_FIRST;
        }
        if (!udp_port_reserved(port) && find_udp_family(port,SRV_IP_DUAL) == 0) {
            return port;
        }
    }
    return 0;
}

static bool udp_queue_push(struct udp_socket *socket,
    uint32_t remote_ip,
    uint16_t remote_port,
    const uint8_t *payload,
    uint16_t length) {
    if (socket == 0 || (payload == 0 && length != 0) || length > UDP_PAYLOAD_MAX) {
        return false;
    }

    if (socket->count == UDP_RX_QUEUE) {
        socket->head = (uint8_t)((socket->head + 1) % UDP_RX_QUEUE);
        socket->count--;
    }

    struct udp_datagram *datagram = &socket->queue[socket->tail];
    datagram->remote_ip = remote_ip;
    datagram->remote_port = remote_port;
    datagram->length = length;
    copy_bytes(datagram->data, payload, length);
    socket->tail = (uint8_t)((socket->tail + 1) % UDP_RX_QUEUE);
    socket->count++;
    return true;
}

static bool ip6_routed_key(uint32_t id);
static bool udp_member(const struct udp_socket *s,uint32_t group,uint32_t src) {
    if(!s || !group) return false;
    for(unsigned i=0;i<8;i++) if(s->groups[i]==group && (!s->sources[i] || s->sources[i]==src)) return true;
    return false;
}
static void udp_deliver(uint16_t dst_port,
    uint32_t remote_ip,
    uint16_t remote_port,
    const uint8_t *payload,
    uint16_t length) {
    struct udp_socket *socket = find_udp_family(dst_port,SRV_IP6_KEY(remote_ip)?SRV_IP6_ONLY:SRV_IP4_ONLY);
    if(socket && socket->bind4 && socket->bind4!=read_be32(ipv4_source(remote_ip))) return;
    if(socket && ((socket->local_only && remote_ip!=SRV_IP6_LOOP) ||
                  ((socket->prefix_only || socket->link_only) && socket->secondary!=SRV_IP6_SECOND(remote_ip)) ||
                  (socket->prefix_only && !ip6_routed_key(remote_ip)) ||
                  (socket->link_only && (remote_ip==SRV_IP6_LOOP || ip6_routed_key(remote_ip))))) return;
    if (socket == 0) {
        return;
    }
    if (udp_queue_push(socket, remote_ip, remote_port, payload, length)) {
        scheduler_wake_all(&udp_wait_queue);
        process_file_poll_wake();
    }
}

static void multicast_forward4(const uint8_t *ip,uint16_t n,bool second);
static void receive_udp(const uint8_t *ip, uint16_t ip_header_length, uint16_t ip_payload_length,bool second) {
    struct net_dhcp_observation *o=bounded_dhcp_observation();
    if(o)o->udp++;
    if (ip_payload_length < 8) {
        (void)dhcp_rx_refused(NET_DHCP_RX_UDP_LENGTH);return;
    }

    const uint8_t *udp = ip + ip_header_length;
    uint16_t src_port = read_be16(udp + 0);
    uint16_t dst_port = read_be16(udp + 2);
    uint16_t udp_length = read_be16(udp + 4);
    if (udp_length < 8 || udp_length > ip_payload_length) {
        (void)dhcp_rx_refused(NET_DHCP_RX_UDP_LENGTH);return;
    }
    uint16_t checksum = read_be16(udp + 6);
    if (checksum != 0 && udp_checksum(read_be32(ip + 12), read_be32(ip + 16), udp, udp_length) != 0) {
        (void)dhcp_rx_refused(NET_DHCP_RX_UDP_CHECKSUM);return;
    }
    udp_packets++;
    uint32_t dst=read_be32(ip+16);
    if((dst>>28)==14) {
        if(dynamic_multicast && ip_payload_length==udp_length)
            multicast_forward4(ip,ip_header_length+ip_payload_length,second);
        if(second) dst|=SRV_GROUP_ALT4;
        if(!udp_member(find_udp_family(dst_port,SRV_IP4_ONLY),dst,read_be32(ip+12))) return;
    }

    if (!second && src_port == DHCP_SERVER_PORT && dst_port == DHCP_CLIENT_PORT) {
        if(o)o->dhcp++;
        if ((dhcp_retry_active || ipv4_lease.sent) && (udp_length!=ip_payload_length || !ip[8])) {
            (void)dhcp_rx_refused(udp_length!=ip_payload_length?NET_DHCP_RX_UDP_LENGTH:NET_DHCP_RX_UDP_TTL);return;
        }
        handle_dhcp_packet(udp + 8, udp_length - 8,read_be32(ip+12));
    } else if (!second && src_port == DNS_PORT && dst_port == DNS_CLIENT_PORT &&
        dns_query_active && read_be32(ip + 12) == dns_server_ip) {
        handle_dns_packet(udp + 8, udp_length - 8);
    }

    if(ip[12]==127) return;
    udp_deliver(dst_port, read_be32(ip + 12), src_port, udp + 8, udp_length - 8);
}

static void handle_udp(const uint8_t *ip,uint16_t header,uint16_t payload) {
    receive_udp(ip,header,payload,false);
}

static struct tcp_connection *find_connection(uint16_t local_port, uint32_t remote_ip, uint16_t remote_port) {
    for (uint64_t i = 0; i < TCP_MAX_CONNECTIONS; i++) {
        if (tcp_connections[i].state != TCP_STATE_EMPTY &&
            tcp_connections[i].state != TCP_STATE_CLOSED && !tcp_connections[i].reset &&
            tcp_connections[i].local_port == local_port &&
            tcp_connections[i].remote_ip == remote_ip &&
            tcp_connections[i].remote_port == remote_port) {
            return &tcp_connections[i];
        }
    }

    return 0;
}

/* One-based slot per port keeps incoming SYN and ephemeral-port checks
 * constant-time. Revalidate slots before use, including after teardown. */
_Static_assert(NET_LISTENERS <= UINT8_MAX, "listener slot width");
static uint8_t listener_by_port[UINT16_MAX+1u];
static struct net_listener *find_listener_for_port(uint16_t port) {
    unsigned slot=listener_by_port[port];
    if(!slot) return NULL;
    struct net_listener *listener=&listeners[slot-1];
    return listener->used && listener->port==port ? listener : NULL;
}

static struct net_listener *find_listener(uint64_t listener_id) {
    if (handle_type(listener_id) != NET_HANDLE_LISTENER) {
        return 0;
    }

    uint64_t value = handle_value(listener_id);
    for (uint64_t i = 0; i < NET_LISTENERS; i++) {
        if (listeners[i].used && listeners[i].id == value) {
            return &listeners[i];
        }
    }

    return 0;
}

/* A long-lived connection can collide with a much newer ID. Treat the
 * index as a hint only and revalidate state and full identity on every hit. */
static struct tcp_connection *connection_hint[TCP_MAX_CONNECTIONS];
static struct tcp_connection *find_connection_by_id(uint64_t id) {
    struct tcp_connection *hint=connection_hint[id%TCP_MAX_CONNECTIONS];
    if (hint && hint->state!=TCP_STATE_EMPTY && hint->id==id) return hint;
    for (uint64_t i = 0; i < TCP_MAX_CONNECTIONS; i++) {
        if (tcp_connections[i].state != TCP_STATE_EMPTY &&
            tcp_connections[i].id == id) {
            connection_hint[id%TCP_MAX_CONNECTIONS]=&tcp_connections[i];
            return &tcp_connections[i];
        }
    }
    return 0;
}

static bool port_is_listening(uint16_t port) {
    return find_listener_for_port(port) != 0;
}

/* Protocol-owned closing slots remain addressable by packets/timers, but their
 * retired application handles must not expose data or acquire new references. */
static struct tcp_connection *find_referenced_connection_by_id(uint64_t id) {
    struct tcp_connection *connection = find_connection_by_id(id);
    return connection != 0 && connection->refs != 0 ? connection : 0;
}

static bool tcp_reap_expired_time_wait(uint64_t now) {
    bool reaped = false;
    for (uint64_t i = 0; i < TCP_MAX_CONNECTIONS; i++) {
        struct tcp_connection *connection = &tcp_connections[i];
        if (connection->state == TCP_STATE_TIME_WAIT &&
            connection->close_deadline != 0 &&
            now >= connection->close_deadline) {
            tcp_expire_connection(connection);
            tcp_time_wait_reaped++;
            reaped = true;
        }
    }
    return reaped;
}

static bool tcp_reclaim_oldest_time_wait(uint64_t now) {
    struct tcp_connection *oldest = 0;
    uint64_t oldest_deadline = UINT64_MAX;
    for (uint64_t i = 0; i < TCP_MAX_CONNECTIONS; i++) {
        struct tcp_connection *connection = &tcp_connections[i];
        if (connection->state != TCP_STATE_TIME_WAIT || connection->refs != 0) {
            continue;
        }
        if (connection->close_deadline != 0 && now >= connection->close_deadline) {
            close_connection(connection);
            tcp_time_wait_reaped++;
            return true;
        }
        if (connection->close_deadline < oldest_deadline) {
            oldest_deadline = connection->close_deadline;
            oldest = connection;
        }
    }
    if (oldest == 0) {
        return false;
    }
    close_connection(oldest);
    tcp_time_wait_reaped++;
    return true;
}

static struct tcp_connection *alloc_connection(uint16_t local_port,
    uint32_t remote_ip,
    uint16_t remote_port,
    const uint8_t *remote_mac) {
    struct net_listener *listener = find_listener_for_port(local_port);
    if (!listener || !(listener->families & (SRV_IP6_KEY(remote_ip)?SRV_IP6_ONLY:SRV_IP4_ONLY)) ||
        (listener->scoped4 && (remote_ip==TCP_LOOPBACK || ipv4_second(remote_ip)!=listener->secondary)) ||
        ((listener->prefix_only || listener->link_only) && listener->secondary!=SRV_IP6_SECOND(remote_ip)) ||
        (listener->prefix_only && !ip6_routed_key(remote_ip)) ||
        (listener->link_only && (remote_ip == SRV_IP6_LOOP || ip6_routed_key(remote_ip))) ||
        (listener->loopback && remote_ip != TCP_LOOPBACK && remote_ip != SRV_IP6_LOOP)) {
        return 0;
    }

    uint64_t now = timer_ticks();
    (void)tcp_reap_expired_time_wait(now);

    struct tcp_connection *connection = find_connection(local_port, remote_ip, remote_port);
    if (connection != 0) {
        if (connection->state == TCP_STATE_TIME_WAIT) {
            return 0;
        }
        return connection;
    }

retry:
    for (uint64_t i = 0; i < TCP_MAX_CONNECTIONS; i++) {
        if (tcp_connections[i].state == TCP_STATE_EMPTY) {
            tcp_connections[i].state = TCP_STATE_SYN_RECEIVED;
            tcp_connections[i].ipv4_ttl = listener->ipv4_ttl;
            tcp_connections[i].pending = false;
            tcp_connections[i].accepted = false;
            tcp_connections[i].outbound = false;
            tcp_connections[i].peer_closed = false;
            tcp_connections[i].local_read_closed = false;
            tcp_connections[i].local_write_closed = false;
            tcp_connections[i].fin_pending = false;
            tcp_connections[i].reset = false;
            tcp_connections[i].request_counted = false;
            tcp_connections[i].error = SRV_NETERR_NONE;
            tcp_connections[i].refs = 0;
            tcp_connections[i].owner = listener->owner;
            tcp_connections[i].remote_ip = remote_ip;
            tcp_connections[i].local_port = local_port;
            tcp_connections[i].remote_port = remote_port;
            tcp_connections[i].peer_window = TCP_RX_WINDOW;
            tcp_connections[i].peer_mss = TCP_DEFAULT_SEND_MSS;
            tcp_connections[i].peer_window_valid = false;
            tcp_connections[i].peer_window_seq = tcp_connections[i].peer_window_ack = 0;
            tcp_connections[i].local_seq = 0x73720000u + (uint32_t)remote_port;
            tcp_connections[i].remote_next = 0;
            tcp_connections[i].id = next_connection_id++;
            tcp_connections[i].tx_next = 0;
            tcp_connections[i].close_deadline = 0;
            tcp_connections[i].last_activity_tick = timer_ticks();
            tcp_connections[i].zero_window_deadline = 0;
            tcp_connections[i].zero_window_probes = 0;
            tcp_connections[i].zero_window_backoff = 0;
            clear_bytes((uint8_t *)tcp_connections[i].tx_history, sizeof(tcp_connections[i].tx_history));
            if (next_connection_id == 0) {
                next_connection_id = 1;
            }
            copy_bytes(tcp_connections[i].remote_mac, remote_mac, 6);
            return &tcp_connections[i];
        }
    }

    if (tcp_reclaim_oldest_time_wait(now)) {
        goto retry;
    }

    tcp_table_full_drops++;
    return 0;
}

static bool local_port_available(uint16_t port) {
    if (port_is_listening(port)) {
        return false;
    }
    for (uint64_t i = 0; i < TCP_MAX_CONNECTIONS; i++) {
        if (tcp_connections[i].state != TCP_STATE_EMPTY &&
            tcp_connections[i].local_port == port) {
            return false;
        }
    }
    return true;
}

static uint16_t allocate_tcp_port(void) {
    for (uint32_t attempts = 0; attempts <= TCP_CLIENT_PORT_LAST - TCP_CLIENT_PORT_FIRST; attempts++) {
        uint16_t port = next_client_port++;
        if (next_client_port > TCP_CLIENT_PORT_LAST) {
            next_client_port = TCP_CLIENT_PORT_FIRST;
        }
        if (local_port_available(port)) {
            return port;
        }
    }
    return 0;
}

static struct tcp_connection *find_connection_by_id_owner(uint64_t id, struct process *owner) {
    for (uint64_t i = 0; i < TCP_MAX_CONNECTIONS; i++) {
        if (tcp_connections[i].state != TCP_STATE_EMPTY &&
            tcp_connections[i].id == id &&
            tcp_connections[i].owner == owner) {
            return &tcp_connections[i];
        }
    }
    return 0;
}

static struct tcp_connection *alloc_client_connection_owned(uint32_t remote_ip,
    uint16_t remote_port,
    const uint8_t *remote_mac,struct process *owner,bool probe) {
    uint64_t now = timer_ticks();
    uint16_t local_port;
    (void)tcp_reap_expired_time_wait(now);

retry:
    local_port = allocate_tcp_port();
    if ((!owner && !probe) || !local_port) {
        if (owner || probe) {
            tcp_table_full_drops++;
        }
        return 0;
    }

    for (uint64_t i = 0; i < TCP_MAX_CONNECTIONS; i++) {
        if (tcp_connections[i].state == TCP_STATE_EMPTY) {
            tcp_connections[i].state = TCP_STATE_SYN_SENT;
            tcp_connections[i].ipv4_ttl = 0;
            tcp_connections[i].pending = false;
            tcp_connections[i].accepted = true;
            tcp_connections[i].outbound = true;
            tcp_connections[i].peer_closed = false;
            tcp_connections[i].local_read_closed = false;
            tcp_connections[i].local_write_closed = false;
            tcp_connections[i].fin_pending = false;
            tcp_connections[i].reset = false;
            tcp_connections[i].request_counted = false;
            tcp_connections[i].error = SRV_NETERR_NONE;
            tcp_connections[i].refs = 1;
            tcp_connections[i].owner = owner;
            tcp_connections[i].remote_ip = remote_ip;
            tcp_connections[i].local_port = local_port;
            tcp_connections[i].remote_port = remote_port;
            tcp_connections[i].peer_window = TCP_RX_WINDOW;
            tcp_connections[i].peer_mss = TCP_DEFAULT_SEND_MSS;
            tcp_connections[i].peer_window_valid = false;
            tcp_connections[i].peer_window_seq = tcp_connections[i].peer_window_ack = 0;
            tcp_connections[i].local_seq = 0x63720000u + (uint32_t)local_port;
            tcp_connections[i].remote_next = 0;
            tcp_connections[i].id = next_connection_id++;
            tcp_connections[i].tx_next = 0;
            tcp_connections[i].close_deadline = 0;
            tcp_connections[i].last_activity_tick = timer_ticks();
            tcp_connections[i].zero_window_deadline = 0;
            tcp_connections[i].zero_window_probes = 0;
            tcp_connections[i].zero_window_backoff = 0;
            clear_bytes((uint8_t *)tcp_connections[i].tx_history, sizeof(tcp_connections[i].tx_history));
            if (next_connection_id == 0) {
                next_connection_id = 1;
            }
            copy_bytes(tcp_connections[i].remote_mac, remote_mac, 6);
            return &tcp_connections[i];
        }
    }

    if (tcp_reclaim_oldest_time_wait(now)) {
        goto retry;
    }

    tcp_table_full_drops++;
    return 0;
}

static struct tcp_connection *alloc_client_connection(uint32_t remote_ip,uint16_t remote_port,
    const uint8_t *remote_mac) {
    return alloc_client_connection_owned(remote_ip,remote_port,remote_mac,process_current(),false);
}

static uint32_t tcp_sequence_advance(uint8_t flags, uint16_t payload_length) {
    uint32_t advance = payload_length;
    if ((flags & TCP_SYN) != 0) {
        advance++;
    }
    if ((flags & TCP_FIN) != 0) {
        advance++;
    }
    return advance;
}

static bool tcp_sequence_acked(uint32_t end, uint32_t ack) {
    return (int32_t)(ack - end) >= 0;
}

static bool tcp_ack_beyond_sent(const struct tcp_connection *connection, uint32_t ack) {
    return (int32_t)(ack - connection->local_seq) > 0;
}

static bool tcp_tx_free_slot(const struct tcp_connection *connection) {
    if (connection == 0) {
        return false;
    }
    for (uint8_t i = 0; i < TCP_TX_HISTORY; i++) {
        if (!connection->tx_history[i].used) {
            return true;
        }
    }
    return false;
}

static uint32_t tcp_tx_outstanding_bytes(const struct tcp_connection *connection) {
    if (connection == 0) {
        return 0;
    }

    uint32_t outstanding = 0;
    for (uint8_t i = 0; i < TCP_TX_HISTORY; i++) {
        const struct tcp_tx_record *record = &connection->tx_history[i];
        if (record->used) {
            outstanding += tcp_sequence_advance(record->flags, record->payload_length);
        }
    }
    return outstanding;
}

static void tcp_set_peer_window(struct tcp_connection *connection, uint16_t window) {
    if (connection == 0) {
        return;
    }

    uint16_t previous = connection->peer_window;
    connection->peer_window = window;
    if (window == 0) {
        if (connection->zero_window_deadline == 0) {
            connection->zero_window_deadline = timer_ticks() + TCP_ZERO_WINDOW_TICKS;
        }
    } else {
        connection->zero_window_deadline = 0;
        connection->zero_window_probes = 0;
        connection->zero_window_backoff = 0;
        if (previous == 0) {
            /* Persist replies prove the peer is alive. Resume ordinary retries
             * with a fresh budget after a possibly long closed window. */
            for (uint8_t i = 0; i < TCP_TX_HISTORY; i++) {
                if (connection->tx_history[i].used) {
                    connection->tx_history[i].retries = 0;
                    connection->tx_history[i].deadline = timer_ticks() + TCP_RETRANSMIT_TICKS;
                }
            }
        }
    }
    if (window > previous) {
        scheduler_wake_all(&write_wait_queue);
        process_tcp_wake(make_handle(NET_HANDLE_CONNECTION, connection->id));
    }
}

/* Use the original wire sequence, not a receive-prefix-adjusted sequence.
 * ACKs below SND.UNA cannot publish a newer advertised window. */
static void tcp_update_peer_window(struct tcp_connection *connection,
    uint32_t seq, uint32_t ack, uint16_t window) {
    uint32_t una = connection->local_seq - tcp_tx_outstanding_bytes(connection);
    if (tcp_ack_beyond_sent(connection, ack) || (int32_t)(ack - una) < 0) {
        return;
    }
    if (connection->peer_window_valid &&
        ((int32_t)(seq - connection->peer_window_seq) < 0 ||
         (seq == connection->peer_window_seq &&
          (int32_t)(ack - connection->peer_window_ack) < 0))) {
        return;
    }
    connection->peer_window_valid = true;
    connection->peer_window_seq = seq;
    connection->peer_window_ack = ack;
    tcp_set_peer_window(connection, window);
    /* A valid advertisement, even unchanged zero, proves responsiveness.
     * Keep backoff independent so replies do not restart frequent probing. */
    connection->zero_window_probes = 0;
}

static void tcp_touch_activity(struct tcp_connection *connection, uint64_t now) {
    if (connection != 0) {
        connection->last_activity_tick = now;
    }
}

static uint16_t tcp_receive_window(const struct tcp_connection *connection) {
    if (connection == 0 || connection->local_read_closed || connection->reset) {
        return 0;
    }

    uint64_t unread = connection->rx_length >= connection->rx_offset ?
        connection->rx_length - connection->rx_offset :
        0;
    if (unread >= NET_CONNECTION_RX_MAX_SIZE) {
        return 0;
    }
    uint64_t available = NET_CONNECTION_RX_MAX_SIZE - unread;
    if (available > 65535) {
        available = 65535;
    }
    return (uint16_t)available;
}

static uint16_t tcp_payload_limit(const struct tcp_connection *connection) {
    uint16_t mss = connection->peer_mss != 0 ? connection->peer_mss : TCP_DEFAULT_SEND_MSS;
    return mss < TCP_SEGMENT_PAYLOAD_MAX ? mss : TCP_SEGMENT_PAYLOAD_MAX;
}

static uint16_t tcp_tx_available_payload(const struct tcp_connection *connection) {
    if (connection == 0 || !tcp_tx_free_slot(connection)) {
        return 0;
    }

    uint32_t outstanding = tcp_tx_outstanding_bytes(connection);
    if (outstanding >= TCP_TX_WINDOW_BYTES) {
        return 0;
    }

    uint32_t available = TCP_TX_WINDOW_BYTES - outstanding;
    if (outstanding >= connection->peer_window) {
        return 0;
    }
    uint32_t peer_available = (uint32_t)connection->peer_window - outstanding;
    if (available > peer_available) {
        available = peer_available;
    }
    uint16_t limit = tcp_payload_limit(connection);
    return available > limit ? limit : (uint16_t)available;
}

static bool tcp_tx_has_space(const struct tcp_connection *connection, uint8_t flags, uint16_t payload_length) {
    uint32_t advance = tcp_sequence_advance(flags, payload_length);
    if (advance == 0) {
        return true;
    }
    if (connection == 0 || !tcp_tx_free_slot(connection)) {
        return false;
    }
    uint32_t outstanding = tcp_tx_outstanding_bytes(connection);
    if (outstanding + advance > TCP_TX_WINDOW_BYTES) {
        return false;
    }
    if (payload_length != 0 && outstanding + payload_length > connection->peer_window) {
        return false;
    }
    return true;
}

static uint32_t tcp_receive_advance(uint8_t flags, uint16_t payload_length) {
    uint32_t advance = payload_length;
    if ((flags & TCP_FIN) != 0) {
        advance++;
    }
    return advance;
}

/* Local sends use the regular TCP receive path, but never the NIC. Queue
 * them so ACKs cannot recurse into a sender before it publishes sequence
 * numbers and transmit history. A full ring applies transport backpressure. */
static void handle_tcp(const uint8_t *,uint16_t,const uint8_t *,uint16_t,uint16_t,uint32_t);
static uint32_t configured_dns_server(void);
#include "net_ipv6.inc"

#define TCP_LOCAL_SLOTS 32
struct local_segment {
    uint16_t length;
    bool ipv6,secondary;
    uint8_t bytes[ETH_HEADER_SIZE + 40 + 1500];
};
static struct local_segment local_segments[TCP_LOCAL_SLOTS];
static unsigned local_head, local_count;

static bool transmit_tcp(const uint8_t *mac, uint32_t dst, uint8_t *segment,
                         uint16_t length, uint8_t ttl) {
    if(SRV_IP6_KEY(dst) && !ip6_local(dst))
        return ip6_emit(ip6_iface(dst),mac,ip6_address(dst),IP_PROTO_TCP,segment,length,ttl);
    if (dst != TCP_LOOPBACK && !ip6_local(dst)) {
        write_be16(segment + 16, tcp_checksum(read_be32(ipv4_source(dst)), dst, segment, length));
        return send_ipv4_packet_from(mac, ipv4_source(dst), dst, IP_PROTO_TCP, segment, length, ttl);
    }
    uint64_t flags = bounded_connection_lock();
    if (local_count == TCP_LOCAL_SLOTS || length > 1500) {
        bounded_connection_unlock(flags);
        return false;
    }
    struct local_segment *slot = &local_segments[(local_head + local_count) % TCP_LOCAL_SLOTS];
    uint8_t *ip = slot->bytes + ETH_HEADER_SIZE;
    slot->ipv6=ip6_local(dst);
    slot->secondary=SRV_IP6_SECOND(dst);
    if(slot->ipv6) {
        ip6_header(ip,ip6_address(dst),ip6_address(dst),IP_PROTO_TCP,length,ttl);
        write_be16(segment+16,ip6_sum(ip,IP_PROTO_TCP,segment,length));
        copy_bytes(ip+40,segment,length);
    } else {
        write_be32(ip + 12, TCP_LOOPBACK);
        write_be32(ip + 16, TCP_LOOPBACK);
        write_be16(segment + 16, tcp_checksum(TCP_LOOPBACK, dst, segment, length));
        copy_bytes(ip + 20, segment, length);
    }
    slot->length = length;
    local_count++;
    net_request_poll();
    bounded_connection_unlock(flags);
    return true;
}

static bool send_tcp_segment_at(struct tcp_connection *connection,
    uint16_t local_port,
    uint32_t seq,
    uint8_t flags,
    const uint8_t *payload,
    uint16_t payload_length) {
    uint8_t segment[1500];
    uint16_t header_length = (flags & TCP_SYN) != 0 ? 24 : 20;
    uint16_t tcp_length = header_length + payload_length;

    if (payload_length > tcp_payload_limit(connection) ||
        tcp_length > sizeof(segment) || (payload_length != 0 && payload == 0)) {
        return false;
    }

    write_be16(segment + 0, local_port);
    write_be16(segment + 2, connection->remote_port);
    write_be32(segment + 4, seq);
    write_be32(segment + 8, connection->remote_next);
    segment[12] = (uint8_t)((header_length / 4) << 4);
    segment[13] = flags;
    write_be16(segment + 14, tcp_receive_window(connection));
    write_be16(segment + 16, 0);
    write_be16(segment + 18, 0);
    if ((flags & TCP_SYN) != 0) {
        segment[20] = 2; /* MSS, also present on retransmitted SYN/SYN-ACK. */
        segment[21] = 4;
        write_be16(segment + 22, TCP_SEGMENT_PAYLOAD_MAX);
    }
    if (payload_length != 0) {
        copy_bytes(segment + header_length, payload, payload_length);
    }
    if (!transmit_tcp(connection->remote_mac, connection->remote_ip,
            segment, tcp_length, connection->ipv4_ttl)) {
        return false;
    }

    tcp_touch_activity(connection, timer_ticks());
    return true;
}

static void tcp_record_tx(struct tcp_connection *connection,
    uint16_t local_port,
    uint32_t seq,
    uint8_t flags,
    const uint8_t *payload,
    uint16_t payload_length) {
    if (connection == 0 || tcp_sequence_advance(flags, payload_length) == 0) {
        return;
    }
    if (payload_length > TCP_SEGMENT_PAYLOAD_MAX || (payload_length != 0 && payload == 0)) {
        return;
    }

    uint8_t slot = connection->tx_next;
    for (uint8_t i = 0; i < TCP_TX_HISTORY; i++) {
        uint8_t candidate = (connection->tx_next + i) % TCP_TX_HISTORY;
        if (!connection->tx_history[candidate].used) {
            slot = candidate;
            break;
        }
    }

    struct tcp_tx_record *record = &connection->tx_history[slot];
    record->used = true;
    record->flags = flags;
    record->retries = 0;
    record->local_port = local_port;
    record->payload_length = payload_length;
    record->seq = seq;
    record->deadline = timer_ticks() + TCP_RETRANSMIT_TICKS;
    if (payload_length != 0) {
        copy_bytes(record->payload, payload, payload_length);
    }
    connection->tx_next = (slot + 1) % TCP_TX_HISTORY;
}

static bool send_tcp_segment(struct tcp_connection *connection,
    uint16_t local_port,
    uint8_t flags,
    const uint8_t *payload,
    uint16_t payload_length) {
    bool local = connection->remote_ip == TCP_LOOPBACK || ip6_local(connection->remote_ip);
    uint64_t irq = local ? bounded_connection_lock() : 0;
    uint32_t seq = connection->local_seq;
    bool sent = tcp_tx_has_space(connection, flags, payload_length) &&
        send_tcp_segment_at(connection, local_port, seq, flags, payload, payload_length);
    if (sent) {
        tcp_record_tx(connection, local_port, seq, flags, payload, payload_length);
        connection->local_seq += tcp_sequence_advance(flags, payload_length);
    }
    if (local) bounded_connection_unlock(irq);
    return sent;
}

static void send_tcp_reset(const uint8_t *dst_mac,
    uint32_t dst_ip,
    uint16_t local_port,
    uint16_t remote_port,
    uint32_t seq,
    uint32_t ack,
    uint8_t flags,
    uint16_t payload_length) {
    if (dst_mac == 0 || (flags & TCP_RST) != 0) {
        return;
    }

    uint8_t segment[20];
    uint8_t response_flags = TCP_RST;
    uint32_t response_seq = ack;
    uint32_t response_ack = 0;
    if ((flags & TCP_ACK) == 0) {
        response_flags = TCP_RST | TCP_ACK;
        response_seq = 0;
        response_ack = seq + tcp_sequence_advance(flags, payload_length);
    }

    write_be16(segment + 0, local_port);
    write_be16(segment + 2, remote_port);
    write_be32(segment + 4, response_seq);
    write_be32(segment + 8, response_ack);
    segment[12] = 5 << 4;
    segment[13] = response_flags;
    write_be16(segment + 14, 0);
    write_be16(segment + 16, 0);
    write_be16(segment + 18, 0);
    (void)transmit_tcp(dst_mac, dst_ip, segment, sizeof(segment), 0);
}

static void close_connection(struct tcp_connection *connection) {
    if (connection == 0) {
        return;
    }

    for (uint64_t i = 0; i < NET_PENDING_REQUESTS; i++) {
        if (pending_requests[i].used && pending_requests[i].connection_id == connection->id) {
            pending_requests[i].used = false;
        }
    }

    connection->state = TCP_STATE_EMPTY;
    connection->pending = false;
    connection->accepted = false;
    connection->outbound = false;
    connection->peer_closed = false;
    connection->local_read_closed = false;
    connection->local_write_closed = false;
    connection->fin_pending = false;
    connection->reset = false;
    connection->request_counted = false;
    connection->error = SRV_NETERR_NONE;
    connection->refs = 0;
    connection->peer_window = TCP_RX_WINDOW;
    connection->peer_mss = TCP_DEFAULT_SEND_MSS;
    connection->peer_window_valid = false;
    connection->peer_window_seq = connection->peer_window_ack = 0;
    connection->rx_length = 0;
    connection->rx_offset = 0;
    connection->rx_capacity = 0;
    connection->tx_next = 0;
    connection->close_deadline = 0;
    connection->last_activity_tick = 0;
    connection->zero_window_deadline = 0;
    connection->zero_window_probes = 0;
    connection->zero_window_backoff = 0;
    clear_bytes((uint8_t *)connection->tx_history, sizeof(connection->tx_history));
    if (connection->rx_data != 0) {
        kfree(connection->rx_data);
        connection->rx_data = 0;
    }
    scheduler_wake_all(&accept_wait_queue);
    scheduler_wake_all(&read_wait_queue);
    scheduler_wake_all(&write_wait_queue);
    scheduler_wake_all(&connect_wait_queue);
    process_tcp_wake(make_handle(NET_HANDLE_CONNECTION, connection->id));
}

static bool tcp_state_can_read(uint8_t state) {
    return state == TCP_STATE_ESTABLISHED ||
        state == TCP_STATE_FIN_WAIT_1 ||
        state == TCP_STATE_FIN_WAIT_2 ||
        state == TCP_STATE_CLOSE_WAIT || state == TCP_STATE_TIME_WAIT ||
        state == TCP_STATE_CLOSED;
}

static bool tcp_state_can_write(uint8_t state) {
    return state == TCP_STATE_ESTABLISHED || state == TCP_STATE_CLOSE_WAIT;
}

static bool tcp_state_closing(uint8_t state) {
    return state == TCP_STATE_FIN_WAIT_1 ||
        state == TCP_STATE_FIN_WAIT_2 ||
        state == TCP_STATE_LAST_ACK ||
        state == TCP_STATE_TIME_WAIT;
}

static void tcp_fail_connection(struct tcp_connection *connection, uint16_t error, uint64_t now) {
    if (connection == 0) {
        return;
    }

    connection->reset = true;
    connection->peer_closed = true;
    connection->local_write_closed = true;
    connection->fin_pending = false;
    connection->error = error == SRV_NETERR_NONE ? SRV_NETERR_RESET : error;
    connection->close_deadline = now + TCP_CLOSE_TIMEOUT_TICKS;
    scheduler_wake_all(&read_wait_queue);
    scheduler_wake_all(&write_wait_queue);
    scheduler_wake_all(&connect_wait_queue);
    process_tcp_wake(make_handle(NET_HANDLE_CONNECTION, connection->id));
}

/* Invalidate the old route while the old address still identifies its
 * connections. Never retransmit TCP data using a different lease. */
static void lease_changed(bool second) {
    managed_generation++;
    uint64_t now=timer_ticks();
    for(unsigned i=0;i<TCP_MAX_CONNECTIONS;i++) {
        struct tcp_connection *c=&tcp_connections[i];
        if(c->state==TCP_STATE_EMPTY || c->state==TCP_STATE_CLOSED || c->reset ||
           c->remote_ip==TCP_LOOPBACK || SRV_IP6_KEY(c->remote_ip)) continue;
        if(ipv4_second(c->remote_ip)==second) tcp_fail_connection(c,SRV_NETERR_RESET,now);
    }
    for(unsigned i=0;i<ROUTE_LISTENERS;i++) {
        struct multicast_listener *r=&downstream[i];
        if(!r->v6 && r->second==second) r->until=0;
    }
    pim_forget(second,false);
    other_querier[second][0]=next_query[second][0]=0;
    startup_queries[second][0]=0;
    igmp1_until[second]=legacy_until[second?3:0]=0;
}

static void tcp_enter_time_wait(struct tcp_connection *connection) {
    if (connection == 0) {
        return;
    }
    connection->state = TCP_STATE_TIME_WAIT;
    connection->local_write_closed = true;
    connection->fin_pending = false;
    connection->peer_closed = true;
    connection->close_deadline = timer_ticks() + TCP_TIME_WAIT_TICKS;
    scheduler_wake_all(&read_wait_queue);
    scheduler_wake_all(&write_wait_queue);
    scheduler_wake_all(&connect_wait_queue);
    process_tcp_wake(make_handle(NET_HANDLE_CONNECTION, connection->id));
}

static void tcp_expire_connection(struct tcp_connection *connection) {
    if (connection->refs == 0) {
        close_connection(connection);
        return;
    }
    if (!connection->reset && connection->state != TCP_STATE_TIME_WAIT) {
        tcp_fail_connection(connection, SRV_NETERR_TIMEDOUT, timer_ticks());
    }
    /* Keep the descriptor identity, first error and orderly unread bytes until
     * the application closes. Timers and table pressure cannot steal refs. */
    connection->state = TCP_STATE_CLOSED;
    connection->peer_closed = true;
    connection->local_write_closed = true;
    connection->fin_pending = false;
    connection->close_deadline = 0;
    connection->zero_window_deadline = 0;
    clear_bytes((uint8_t *)connection->tx_history, sizeof(connection->tx_history));
    if (connection->reset && connection->rx_data != 0) {
        kfree(connection->rx_data);
        connection->rx_data = 0;
        connection->rx_capacity = connection->rx_length = connection->rx_offset = 0;
    }
    scheduler_wake_all(&read_wait_queue);
    scheduler_wake_all(&write_wait_queue);
    scheduler_wake_all(&connect_wait_queue);
    process_tcp_wake(make_handle(NET_HANDLE_CONNECTION, connection->id));
}

static bool tcp_send_fin(struct tcp_connection *connection) {
    if (connection == 0 || connection->reset) {
        return true;
    }
    if (connection->local_write_closed && !connection->fin_pending) {
        return true;
    }
    if (!tcp_tx_has_space(connection, TCP_ACK | TCP_FIN, 0)) {
        connection->fin_pending = true;
        connection->local_write_closed = true;
        if (connection->close_deadline == 0) {
            connection->close_deadline = timer_ticks() + TCP_CLOSE_TIMEOUT_TICKS;
        }
        process_tcp_wake(make_handle(NET_HANDLE_CONNECTION, connection->id));
        return true;
    }
    if (!send_tcp_segment(connection, connection->local_port, TCP_ACK | TCP_FIN, 0, 0)) {
        return false;
    }
    connection->fin_pending = false;
    connection->local_write_closed = true;
    connection->close_deadline = timer_ticks() + TCP_CLOSE_TIMEOUT_TICKS;
    if (connection->peer_closed || connection->state == TCP_STATE_CLOSE_WAIT) {
        connection->state = TCP_STATE_LAST_ACK;
    } else if (connection->state == TCP_STATE_ESTABLISHED || connection->state == TCP_STATE_SYN_RECEIVED) {
        connection->state = TCP_STATE_FIN_WAIT_1;
    }
    process_tcp_wake(make_handle(NET_HANDLE_CONNECTION, connection->id));
    return true;
}

static void tcp_handle_fin(struct tcp_connection *connection, bool ack_flag) {
    /* Only tcp_handle_ack can establish that our FIN was acknowledged. */
    (void)ack_flag;
    if (connection == 0) {
        return;
    }
    connection->peer_closed = true;
    send_tcp_segment(connection, connection->local_port, TCP_ACK, 0, 0);
    if (connection->state == TCP_STATE_FIN_WAIT_2) {
        tcp_enter_time_wait(connection);
    } else if (connection->state == TCP_STATE_ESTABLISHED) {
        connection->state = connection->local_write_closed ? TCP_STATE_LAST_ACK : TCP_STATE_CLOSE_WAIT;
        connection->close_deadline = timer_ticks() + TCP_CLOSE_TIMEOUT_TICKS;
    } else if (connection->state == TCP_STATE_SYN_RECEIVED) {
        connection->state = TCP_STATE_CLOSE_WAIT;
        connection->close_deadline = timer_ticks() + TCP_CLOSE_TIMEOUT_TICKS;
    }
    /* FIN_WAIT_1 plus peer_closed represents simultaneous close until our
     * FIN is ACKed. LAST_ACK likewise retains its outstanding FIN record. */
    scheduler_wake_all(&read_wait_queue);
    scheduler_wake_all(&write_wait_queue);
    scheduler_wake_all(&connect_wait_queue);
    process_tcp_wake(make_handle(NET_HANDLE_CONNECTION, connection->id));
}

static bool tcp_ack_tx_records(struct tcp_connection *connection, uint32_t ack) {
    if (connection == 0 || tcp_ack_beyond_sent(connection, ack)) {
        return false;
    }

    bool acked_fin = false;
    bool progressed = false;
    for (uint8_t i = 0; i < TCP_TX_HISTORY; i++) {
        struct tcp_tx_record *record = &connection->tx_history[i];
        if (!record->used) {
            continue;
        }
        uint32_t end = record->seq + tcp_sequence_advance(record->flags, record->payload_length);
        if (tcp_sequence_acked(end, ack)) {
            if ((record->flags & TCP_FIN) != 0) {
                acked_fin = true;
            }
            clear_bytes((uint8_t *)record, sizeof(*record));
            progressed = true;
        } else if ((int32_t)(ack - record->seq) > 0) {
            /* ACK may split a segment. Keep only unacknowledged sequence
             * space so retries and byte-window accounting use the suffix. */
            uint32_t consumed = ack - record->seq;
            record->seq = ack;
            if ((record->flags & TCP_SYN) != 0) {
                record->flags &= (uint8_t)~TCP_SYN;
                consumed--;
            }
            uint16_t bytes = consumed < record->payload_length ?
                (uint16_t)consumed : record->payload_length;
            for (uint16_t j = bytes; j < record->payload_length; j++) {
                record->payload[j - bytes] = record->payload[j];
            }
            record->payload_length -= bytes;
            /* A partial ACK cannot consume the trailing FIN. */
            progressed = true;
        }
    }
    if (progressed) {
        if (connection->fin_pending) {
            if (!tcp_send_fin(connection)) {
                tcp_fail_connection(connection, SRV_NETERR_RESET, timer_ticks());
            }
        }
        scheduler_wake_all(&write_wait_queue);
        process_tcp_wake(make_handle(NET_HANDLE_CONNECTION, connection->id));
    }
    return acked_fin;
}

static void tcp_handle_ack(struct tcp_connection *connection, uint32_t ack) {
    if (connection == 0 || tcp_ack_beyond_sent(connection, ack)) {
        return;
    }
    bool acked_fin = tcp_ack_tx_records(connection, ack);
    if (connection->state == TCP_STATE_FIN_WAIT_1 && acked_fin) {
        connection->state = connection->peer_closed ? TCP_STATE_TIME_WAIT : TCP_STATE_FIN_WAIT_2;
        connection->close_deadline = timer_ticks() +
            (connection->state == TCP_STATE_TIME_WAIT ? TCP_TIME_WAIT_TICKS : TCP_CLOSE_TIMEOUT_TICKS);
    } else if (connection->state == TCP_STATE_LAST_ACK && acked_fin) {
        tcp_enter_time_wait(connection);
    } else if (connection->state == TCP_STATE_TIME_WAIT) {
        connection->close_deadline = timer_ticks() + TCP_TIME_WAIT_TICKS;
    }
}

static bool tcp_persist_active(const struct tcp_connection *connection) {
    return !connection->reset && tcp_state_can_write(connection->state) &&
        !connection->local_write_closed && connection->peer_window == 0 &&
        connection->zero_window_deadline != 0;
}

static void tcp_retransmit_due(uint64_t now) {
    for (uint64_t i = 0; i < TCP_MAX_CONNECTIONS; i++) {
        struct tcp_connection *connection = &tcp_connections[i];
        if (connection->state == TCP_STATE_EMPTY || connection->state == TCP_STATE_CLOSED || connection->reset) {
            continue;
        }

        /* Persist owns data retries while the peer's receive window is closed.
         * Ordinary retry exhaustion must not kill a responsive closed window. */
        if (tcp_persist_active(connection)) {
            continue;
        }
        for (uint8_t j = 0; j < TCP_TX_HISTORY; j++) {
            struct tcp_tx_record *record = &connection->tx_history[j];
            if (!record->used || now < record->deadline) {
                continue;
            }

            if (record->retries >= TCP_RETRANSMIT_MAX) {
                tcp_fail_connection(connection,
                    connection->state == TCP_STATE_SYN_SENT ? SRV_NETERR_TIMEDOUT : SRV_NETERR_RESET,
                    now);
                break;
            }

            send_tcp_segment_at(connection,
                record->local_port,
                record->seq,
                record->flags,
                record->payload,
                record->payload_length);
            record->retries++;
            record->deadline = now + TCP_RETRANSMIT_TICKS * (uint64_t)(record->retries + 1);
        }
    }
}

static void tcp_zero_window_probe_due(uint64_t now) {
    for (uint64_t i = 0; i < TCP_MAX_CONNECTIONS; i++) {
        struct tcp_connection *connection = &tcp_connections[i];
        if (!tcp_persist_active(connection) || now < connection->zero_window_deadline) {
            continue;
        }

        if (connection->zero_window_probes >= TCP_ZERO_WINDOW_MAX) {
            tcp_fail_connection(connection, SRV_NETERR_TIMEDOUT, now);
            continue;
        }

        uint32_t una = connection->local_seq - tcp_tx_outstanding_bytes(connection);
        const uint8_t *payload = 0;
        uint16_t payload_length = 0;
        uint32_t seq = una - 1;
        for (uint8_t j = 0; j < TCP_TX_HISTORY; j++) {
            const struct tcp_tx_record *record = &connection->tx_history[j];
            if (record->used && record->seq == una && record->payload_length != 0) {
                /* Retry just the first unacknowledged byte, without consuming
                 * sequence space or altering the retained retransmit record. */
                payload = record->payload;
                payload_length = 1;
                seq = una;
                break;
            }
        }
        /* With no queued data, an old-sequence empty probe elicits an ACK.
         * An empty segment at SND.NXT may be silently accepted by the peer. */
        (void)send_tcp_segment_at(connection, connection->local_port, seq,
            TCP_ACK, payload, payload_length);
        connection->zero_window_probes++;
        if (connection->zero_window_backoff < 3) {
            connection->zero_window_backoff++;
        }
        uint64_t delay = TCP_ZERO_WINDOW_TICKS << connection->zero_window_backoff;
        if (delay > TCP_CLOSE_TIMEOUT_TICKS) {
            delay = TCP_CLOSE_TIMEOUT_TICKS;
        }
        connection->zero_window_deadline = now + delay;
    }
}

static void tcp_idle_cleanup_due(uint64_t now) {
    for (uint64_t i = 0; i < TCP_MAX_CONNECTIONS; i++) {
        struct tcp_connection *connection = &tcp_connections[i];
        if (connection->state == TCP_STATE_EMPTY || connection->state == TCP_STATE_CLOSED ||
            connection->reset ||
            tcp_state_closing(connection->state) ||
            connection->last_activity_tick == 0 ||
            now - connection->last_activity_tick < TCP_IDLE_TIMEOUT_TICKS) {
            continue;
        }

        tcp_fail_connection(connection, SRV_NETERR_TIMEDOUT, now);
    }
}

static uint64_t connection_index(struct tcp_connection *connection) {
    return (uint64_t)(connection - tcp_connections);
}

static bool append_connection_data(struct tcp_connection *connection,
    const uint8_t *payload,
    uint16_t payload_length) {
    if (connection == 0 || payload == 0 || payload_length == 0) {
        return false;
    }

    if (connection->rx_offset != 0) {
        uint64_t remaining = connection->rx_length - connection->rx_offset;
        for (uint64_t i = 0; i < remaining; i++) {
            connection->rx_data[i] = connection->rx_data[connection->rx_offset + i];
        }
        connection->rx_length = remaining;
        connection->rx_offset = 0;
    }

    uint64_t needed = connection->rx_length + payload_length;
    if (needed > NET_CONNECTION_RX_MAX_SIZE) {
        return false;
    }
    if (needed > connection->rx_capacity) {
        uint64_t next_capacity = connection->rx_capacity == 0 ?
            NET_CONNECTION_RX_INITIAL_SIZE :
            connection->rx_capacity * 2;
        while (next_capacity < needed) {
            next_capacity *= 2;
        }
        if (next_capacity > NET_CONNECTION_RX_MAX_SIZE) {
            next_capacity = NET_CONNECTION_RX_MAX_SIZE;
        }

        char *next_buffer = kmalloc(next_capacity);
        if (next_buffer == 0) {
            return false;
        }
        for (uint64_t i = 0; i < connection->rx_length; i++) {
            next_buffer[i] = connection->rx_data[i];
        }
        if (connection->rx_data != 0) {
            kfree(connection->rx_data);
        }
        connection->rx_data = next_buffer;
        connection->rx_capacity = next_capacity;
    }

    for (uint64_t i = 0; i < payload_length; i++) {
        connection->rx_data[connection->rx_length + i] = (char)payload[i];
    }
    connection->rx_length += payload_length;
    scheduler_wake_all(&read_wait_queue);
    process_tcp_wake(make_handle(NET_HANDLE_CONNECTION, connection->id));
    return true;
}

static bool ensure_pending_connection(struct tcp_connection *connection, uint16_t port) {
    if (connection == 0) {
        return false;
    }
    if (connection->accepted || connection->pending) {
        return true;
    }

    for (uint64_t i = 0; i < NET_PENDING_REQUESTS; i++) {
        if (!pending_requests[i].used) {
            struct pending_request *request = &pending_requests[i];
            request->used = true;
            request->owner = connection->owner;
            request->connection_index = connection_index(connection);
            request->connection_id = connection->id;
            request->port = port;
            request->length = connection->rx_length;
            connection->pending = true;
            scheduler_wake_all(&accept_wait_queue);
            process_file_poll_wake();
            return true;
        }
    }

    return false;
}

/* Validate the complete option list before any ACK/window/reset mutation.
 * Unknown length-delimited options are skipped; only SYN negotiates MSS. */
static bool tcp_parse_options(const uint8_t *tcp, uint8_t header_length,
    uint8_t flags, uint16_t *mss) {
    bool have_mss = false;
    *mss = TCP_DEFAULT_SEND_MSS;
    for (uint8_t offset = 20; offset < header_length;) {
        uint8_t kind = tcp[offset++];
        if (kind == 0) {
            return true; /* End of list; remaining header bytes are padding. */
        }
        if (kind == 1) {
            continue;
        }
        if (offset >= header_length) {
            return false;
        }
        uint8_t length = tcp[offset];
        if (length < 2 || length > header_length - (offset - 1)) {
            return false;
        }
        if (kind == 2) {
            if (length != 4) {
                return false;
            }
            if ((flags & TCP_SYN) != 0) {
                uint16_t value = read_be16(tcp + offset + 1);
                if (have_mss || value == 0) {
                    return false; /* Ambiguous or unusable SYN offer. */
                }
                have_mss = true;
                *mss = value < TCP_SEGMENT_PAYLOAD_MAX ? value : TCP_SEGMENT_PAYLOAD_MAX;
            }
        }
        offset += length - 1;
    }
    return true;
}

static void handle_tcp(const uint8_t *frame,
    uint16_t length,
    const uint8_t *ip,
    uint16_t ip_header_length,
    uint16_t ip_payload_length,
    uint32_t src_ip) {
    if (ip_payload_length < 20 || length < ETH_HEADER_SIZE + ip_header_length + ip_payload_length) {
        return;
    }

    const uint8_t *tcp = ip + ip_header_length;
    uint16_t src_port = read_be16(tcp + 0);
    uint16_t dst_port = read_be16(tcp + 2);
    uint32_t seq = read_be32(tcp + 4);
    uint32_t ack = read_be32(tcp + 8);
    uint8_t data_offset = (tcp[12] >> 4) * 4;
    uint8_t flags = tcp[13];
    uint16_t advertised_window = read_be16(tcp + 14);

    if (data_offset < 20 || data_offset > ip_payload_length) {
        return;
    }
    if (!SRV_IP6_KEY(src_ip) && tcp_checksum(src_ip, read_be32(ip + 16), tcp, ip_payload_length) != 0) {
        return;
    }

    uint16_t peer_mss;
    if (!tcp_parse_options(tcp, data_offset, flags, &peer_mss)) {
        return;
    }
    tcp_packets++;
    uint16_t data_length = ip_payload_length - data_offset;

    if ((flags & TCP_RST) != 0) {
        struct tcp_connection *old = find_connection(dst_port, src_ip, src_port);
        if (old != 0) {
            if (old->state == TCP_STATE_TIME_WAIT) return;
            if (old->state == TCP_STATE_SYN_SENT) {
                if ((flags & TCP_ACK) == 0 || ack != old->local_seq) return;
            } else if (seq != old->remote_next) {
                if ((uint32_t)(seq - old->remote_next) < tcp_receive_window(old)) {
                    send_tcp_segment(old, old->local_port, TCP_ACK, 0, 0);
                }
                return;
            }
            if (old->refs == 0) {
                close_connection(old);
                return;
            }
            tcp_fail_connection(old,
                old->state == TCP_STATE_SYN_SENT ? SRV_NETERR_REFUSED : SRV_NETERR_RESET,
                timer_ticks());
        }
        return;
    }

    if ((flags & TCP_SYN) != 0) {
        struct tcp_connection *existing = find_connection(dst_port, src_ip, src_port);
        if (existing != 0 && existing->state != TCP_STATE_SYN_SENT) {
            if (existing->state == TCP_STATE_SYN_RECEIVED && seq + 1 == existing->remote_next) {
                /* Resend the original SYN; a retransmission consumes no new sequence. */
                struct tcp_tx_record *syn = 0;
                for (uint8_t i = 0; i < TCP_TX_HISTORY; i++) {
                    if (existing->tx_history[i].used && (existing->tx_history[i].flags & TCP_SYN) != 0) {
                        syn = &existing->tx_history[i];
                        break;
                    }
                }
                if (syn != 0) {
                    send_tcp_segment_at(existing, syn->local_port, syn->seq, syn->flags, 0, 0);
                } else {
                    /* Initial transport refusal recorded no SYN: retry the first send. */
                    send_tcp_segment(existing, existing->local_port, TCP_SYN | TCP_ACK, 0, 0);
                }
            } else {
                send_tcp_segment(existing, existing->local_port, TCP_ACK, 0, 0);
            }
            return;
        }
        if (!port_is_listening(dst_port)) {
            struct tcp_connection *client = find_connection(dst_port, src_ip, src_port);
            if (client != 0 && client->state == TCP_STATE_SYN_SENT && (flags & TCP_ACK) != 0) {
                /* No SYN payload: exactly our SYN must be acknowledged. */
                if (ack != client->local_seq) {
                    send_tcp_reset(frame + 6, src_ip, dst_port, src_port, seq, ack, flags, data_length);
                    return;
                }
                copy_bytes(client->remote_mac, frame + 6, 6);
                client->peer_mss = peer_mss;
                tcp_update_peer_window(client, seq, ack, advertised_window);
                client->remote_next = seq + 1;
                tcp_ack_tx_records(client, ack);
                client->state = TCP_STATE_ESTABLISHED;
                send_tcp_segment(client, client->local_port, TCP_ACK, 0, 0);
                scheduler_wake_all(&connect_wait_queue);
                process_tcp_wake(make_handle(NET_HANDLE_CONNECTION, client->id));
            } else {
                send_tcp_reset(frame + 6, src_ip, dst_port, src_port, seq, ack, flags, data_length);
            }
            return;
        }
        struct tcp_connection *connection = alloc_connection(dst_port, src_ip, src_port, frame + 6);
        if (connection == 0) {
            send_tcp_reset(frame + 6, src_ip, dst_port, src_port, seq, ack, flags, data_length);
            return;
        }
        connection->peer_mss = peer_mss;
        tcp_set_peer_window(connection, advertised_window);
        connection->remote_next = seq + 1;
        send_tcp_segment(connection, connection->local_port, TCP_SYN | TCP_ACK, 0, 0);
        return;
    }

    struct tcp_connection *connection = find_connection(dst_port, src_ip, src_port);
    if (connection == 0) {
        send_tcp_reset(frame + 6, src_ip, dst_port, src_port, seq, ack, flags, data_length);
        return;
    }

    if (connection->state == TCP_STATE_SYN_SENT || (flags & TCP_ACK) == 0) return;
    uint32_t window_seq = seq;
    const uint8_t *payload = tcp + data_offset;
    uint32_t receive_advance = tcp_receive_advance(flags, data_length);
    if (receive_advance != 0 && (int32_t)(seq - connection->remote_next) < 0) {
        uint32_t duplicate = connection->remote_next - seq;
        if (duplicate >= receive_advance) {
            send_tcp_segment(connection, connection->local_port, TCP_ACK, 0, 0);
            return;
        }
        /* Only a duplicate prefix is skipped; the new suffix must still be
         * in order and fit the receive window. FIN retains its sequence. */
        payload += duplicate;
        data_length -= (uint16_t)duplicate;
        receive_advance -= duplicate;
        seq = connection->remote_next;
    }
    uint16_t window = tcp_receive_window(connection);
    bool acceptable = receive_advance == 0 ?
        (seq == connection->remote_next || (uint32_t)(seq - connection->remote_next) < window) :
        (seq == connection->remote_next && !connection->peer_closed &&
            (receive_advance <= window || data_length == 0));
    /* This bounded receiver accepts in-order data (including a trimmed
     * overlap). Reject gaps and excess data before ACK/window side effects. */
    if (!acceptable) {
        send_tcp_segment(connection, connection->local_port, TCP_ACK, 0, 0);
        return;
    }

    /* Reject unsent-data ACKs before window, receive-data or FIN mutation.
     * SYN-RECEIVED retains its stricter final-handshake validation below. */
    if (connection->state != TCP_STATE_SYN_RECEIVED && (flags & TCP_ACK) != 0 &&
        tcp_ack_beyond_sent(connection, ack)) {
        send_tcp_segment(connection, connection->local_port, TCP_ACK, 0, 0);
        return;
    }
    if (connection->state == TCP_STATE_SYN_RECEIVED) {
        if ((flags & TCP_ACK) == 0) {
            return;
        }
        /* We send no SYN payload: only the ACK of our SYN at the next peer
         * sequence completes this passive open. Do not expose a half-open
         * socket through listener readiness. */
        if (seq != connection->remote_next) {
            send_tcp_segment(connection, connection->local_port, TCP_ACK, 0, 0);
            return;
        }
        if (ack != connection->local_seq) {
            send_tcp_reset(frame + 6, src_ip, dst_port, src_port, seq, ack, flags, data_length);
            return;
        }
        connection->state = TCP_STATE_ESTABLISHED;
        /* Accept readiness is connection readiness, not request-data readiness.
         * A peer may wait for a server greeting before sending its first byte.
         * Queue exactly once, including an empty final ACK; later payload uses
         * the same connection and read waiters. */
        if (!ensure_pending_connection(connection, dst_port)) {
            send_tcp_reset(frame + 6, src_ip, dst_port, src_port, seq, ack, flags, data_length);
            close_connection(connection);
            return;
        }
    }

    copy_bytes(connection->remote_mac, frame + 6, 6);
    tcp_touch_activity(connection, timer_ticks());
    tcp_update_peer_window(connection, window_seq, ack, advertised_window);
    if ((flags & TCP_ACK) != 0) {
        tcp_handle_ack(connection, ack);
    }

    if (tcp_state_can_read(connection->state) && data_length != 0) {
        if (connection->local_read_closed) {
            connection->remote_next = seq + receive_advance;
            if ((flags & TCP_FIN) != 0) {
                tcp_handle_fin(connection, (flags & TCP_ACK) != 0);
            } else {
                send_tcp_segment(connection, connection->local_port, TCP_ACK, 0, 0);
            }
            return;
        }
        if (!append_connection_data(connection, payload, data_length)) {
            /* A clean memory refusal consumes no peer sequence or FIN.
             * Retain references and unread data; let the peer retry later. */
            send_tcp_segment(connection, connection->local_port, TCP_ACK, 0, 0);
            return;
        }
        connection->remote_next = seq + receive_advance;
        if (!connection->outbound && !connection->request_counted) {
            /* Passive opens entered the accept queue at handshake completion. */
            http_requests++;
            connection->request_counted = true;
        }
        if ((flags & TCP_FIN) != 0) {
            tcp_handle_fin(connection, (flags & TCP_ACK) != 0);
        } else {
            send_tcp_segment(connection, connection->local_port, TCP_ACK, 0, 0);
        }
        if ((flags & TCP_FIN) != 0) {
            scheduler_wake_all(&read_wait_queue);
            process_tcp_wake(make_handle(NET_HANDLE_CONNECTION, connection->id));
        }
        return;
    }

    if ((flags & TCP_FIN) != 0) {
        connection->remote_next = seq + receive_advance;
        tcp_handle_fin(connection, (flags & TCP_ACK) != 0);
    }
}

static void receive_ipv4(const uint8_t *frame, uint16_t length,bool second) {
    struct net_dhcp_observation *o=bounded_dhcp_observation();
    if(o)o->ipv4++;
    if (length < ETH_HEADER_SIZE + 20) {
        (void)dhcp_rx_refused(NET_DHCP_RX_IP_HEADER);return;
    }

    const uint8_t *ip = frame + ETH_HEADER_SIZE;
    uint8_t version = ip[0] >> 4;
    uint16_t header_length = (ip[0] & 0x0f) * 4;
    uint16_t total_length = read_be16(ip + 2);

    uint32_t dst_ip = read_be32(ip + 16);
    if (version != 4 ||
        header_length < 20 ||
        total_length < header_length ||
        length < ETH_HEADER_SIZE + total_length) {
        (void)dhcp_rx_refused(NET_DHCP_RX_IP_HEADER);return;
    }
    bool lease=clients[second].enabled && ip[9]==IP_PROTO_UDP &&
        total_length>=header_length+8 && read_be16(ip+header_length)==67 && read_be16(ip+header_length+2)==68;
    if (!lease && dst_ip != (second?second_address:local_ip) && dst_ip != 0xffffffffu &&
        !((ip[9]==IP_PROTO_UDP || ip[9]==2 || ip[9]==103 || pim_sm) && (dst_ip>>28)==14)) {
        (void)dhcp_rx_refused(NET_DHCP_RX_IP_DESTINATION);return;
    }
    if (checksum_bytes(ip, header_length, 0) != 0) {
        (void)dhcp_rx_refused(NET_DHCP_RX_IP_CHECKSUM);return;
    }
    /* No IP reassembly exists in this profile. Never interpret a fragment as
     * an independent transport packet. DF alone is valid; reserved/MF/offset
     * bits must be clear before TCP, UDP or ICMP sees the payload. */
    if ((read_be16(ip + 6) & 0xbfffu) != 0) {
        (void)dhcp_rx_refused(NET_DHCP_RX_IP_FRAGMENT);return;
    }

    ipv4_packets++;
    uint16_t payload_length = total_length - header_length;
    uint32_t src_ip = read_be32(ip + 12);

    if(lease) {
        lease_receive(second,frame,ip+header_length,payload_length);
        return;
    }
    if(clients[second].enabled && !link_address(second)) return;
    if(ip[9]==103) {
        if(managed_worker || bounded_connection.started || (frame[6]&1) || mac_equals(frame+6,second?second_mac:local_mac)) return;
        if(payload_length>=8 && dst_ip==link_address(second) &&
           (!checksum_bytes(ip+header_length,payload_length,0) ||
            (ip[header_length]==0x21 && !checksum_bytes(ip+header_length,8,0))))
            pim_control(false,second,ip+12,ip+16,frame+6,ip+header_length,payload_length);
        if(ip[8]==1 && dst_ip==0xe000000du && !checksum_bytes(ip+header_length,payload_length,0))
            pim_receive(false,second,ip+12,ip+header_length,payload_length,frame+6);
        return;
    }
    if(pim_sm && (dst_ip>>28)==14 && ip[9]!=2 && ip[9]!=17) {
        if(!managed_worker && !bounded_connection.started && !(frame[6]&1) &&
           !mac_equals(frame+6,second?second_mac:local_mac) && pim_group(false,ip+16))
            multicast_forward4(ip,total_length,second);
        return;
    }
    if(second_online() && ((ipv4_second(src_ip)!=second && !(pim_sm && ip[9]==17 && pim_asm(false,ip+16))) || src_ip==second_address ||
       (second && connected4(true,src_ip) && !usable_host4(src_ip,link_mask[1])))) return;
    if (ip[9]==2 && !managed_worker && !bounded_connection.started) {
        uint64_t flags=bounded_connection_lock();
        igmp_query(ip,header_length,payload_length,second);
        bounded_connection_unlock(flags);
    } else if (ip[9] == IP_PROTO_ICMP) {
        handle_icmp(frame, length, ip, header_length, payload_length, src_ip);
    } else if (ip[9] == IP_PROTO_TCP) {
        /* Only the in-kernel queue may supply local TCP endpoints. */
        if ((src_ip >> 24) == 127 || (ip[16] == 127)) return;
        /* The ordinary RX worker is preemptible. Match the socket reader's
         * IRQ exclusion across compaction, wakeup and sequence publication.
         * Cover one TCP segment, leaving the driver poll outside this scope. */
        uint64_t flags = bounded_connection_lock();
        handle_tcp(frame, length, ip, header_length, payload_length, src_ip);
        bounded_connection_unlock(flags);
    } else if (ip[9] == IP_PROTO_UDP) {
        if(second) receive_udp(ip,header_length,payload_length,true);
        else handle_udp(ip, header_length, payload_length);
    }
}

static void handle_ipv4(const uint8_t *frame,uint16_t length) {
    receive_ipv4(frame,length,false);
}

void net_handle_ethernet_frame(const uint8_t *frame, uint16_t length) {
    struct net_dhcp_observation *o=bounded_dhcp_observation();
    if(o)o->frames++;
    if (!probe_worker_packet_allowed()) {
        (void)dhcp_rx_refused(NET_DHCP_RX_OWNER);return;
    }
    dhcp_identity5_record(frame,length,false);
    if (!initialized || frame == 0 || length < ETH_HEADER_SIZE ||
        (!is_for_local_mac(frame) &&
         !(frame[0]==1 && frame[1]==0 && frame[2]==0x5e && read_be16(frame+12)==ETH_TYPE_IPV4) && !(frame[0]==0x33 && frame[1]==0x33 && read_be16(frame+12)==0x86dd))) {
        (void)dhcp_rx_refused(NET_DHCP_RX_ETHERNET);return;
    }

    rx_frames++;
    uint16_t ethertype = read_be16(frame + 12);
    if (ethertype == 0x86dd) {
        uint64_t irq=bounded_connection_lock();
        ip6_receive(interfaces,frame,length,false);
        bounded_connection_unlock(irq);
    } else if (ethertype == ETH_TYPE_ARP) {
        handle_arp(frame, length);
    } else if (ethertype == ETH_TYPE_IPV4) {
        handle_ipv4(frame, length);
    }
}

void net_request_poll(void) {
    rx_signal_generation++;
    scheduler_wake_all(&rx_wait_queue);
}

void net_notify_rx(void) {
    rx_irq_wakeups++;
    net_request_poll();
}

void net_notify_rx_deferred(void *arg) {
    (void)arg;
    net_notify_rx();
}

static void net_tcp_maintain(uint64_t now) {
    tcp_retransmit_due(now);
    tcp_zero_window_probe_due(now);
    tcp_idle_cleanup_due(now);
    (void)tcp_reap_expired_time_wait(now);
    for (uint64_t i = 0; i < TCP_MAX_CONNECTIONS; i++) {
        struct tcp_connection *connection = &tcp_connections[i];
        if (connection->state != TCP_STATE_EMPTY &&
            (connection->reset || connection->fin_pending || tcp_state_closing(connection->state)) &&
            connection->close_deadline != 0 &&
            now >= connection->close_deadline) {
            tcp_expire_connection(connection);
        }
    }

}

#ifdef SRVROS_AIR71_CPU_WAKE
#include "air71_cpu_wake.h"
#endif
void net_timer_tick(void) {
    /* Explicit prepared mode never publishes/reenters TCP from timer IRQ.
     * Wake the sole service turn instead; ordinary IRQ behavior stays intact. */
    if (probe_worker.attempted) {
        if (probe_worker.active) {
#ifdef SRVROS_AIR71_CPU_WAKE
            if (air71_tick.timer) air71_tick.net=true;
#endif
            rx_signal_generation++;
            scheduler_wake_all(&rx_wait_queue);
        }
        return;
    }
    if (!initialized || !worker_started || (normal_worker_io_safe && !normal_worker_io_safe())) return;
#ifdef SRVROS_AIR71_CPU_WAKE
    if (air71_tick.timer) air71_tick.net=true;
#endif
    uint64_t now=timer_ticks();
    net_tcp_maintain(now);
    if (now-rx_last_recovery_tick<NET_RX_RECOVERY_TICKS) return;
    rx_last_recovery_tick=now;rx_recovery_wakeups++;rx_signal_generation++;
    scheduler_wake_all(&rx_wait_queue);
}



static bool normal_worker_ready(void *arg) {
    (void)arg;
    return worker_started;
}

static bool normal_worker_io_ready(void *arg) {
    return normal_worker_ready(arg) && normal_worker_io_safe && normal_worker_io_safe();
}

/* Three ticks at 100 Hz. Stay at full rate from just before T1 through
 * renewal, rebinding and expiry. Publishing an expired address is separately
 * prohibited even if the worker is descheduled. */
static bool resident_quiet(void) {
    const struct ipv4_lease *l=&ipv4_lease;
    return bounded_connection.quiet && l->epoch && l->epoch==bounded_connection.epoch &&
        !l->sent && !l->expired && l->renew>l->last && l->renew-l->last>50000 &&
        bounded_connection.quiet() && probe_worker_table_empty();
}

static void drain_local_tcp(void) {
    for (unsigned i = 0; i < TCP_LOCAL_SLOTS; i++) {
        uint64_t flags = bounded_connection_lock();
        if (!local_count) {
            bounded_connection_unlock(flags);
            break;
        }
        struct local_segment *slot = &local_segments[local_head];
        if(slot->ipv6) ip6_receive(&interfaces[slot->secondary],slot->bytes,54+slot->length,true);
        else handle_tcp(slot->bytes, ETH_HEADER_SIZE + 20 + slot->length,
                   slot->bytes + ETH_HEADER_SIZE, 20, slot->length, TCP_LOOPBACK);
        local_head = (local_head + 1) % TCP_LOCAL_SLOTS;
        local_count--;
        bounded_connection_unlock(flags);
    }
}

static void net_worker(void *arg) {
    (void)arg;

    for (;;) {
        if(!worker_started) {
            if(!scheduler_wait(&normal_worker_wait,normal_worker_ready,NULL))scheduler_yield();
            continue;
        }
        uint64_t generation=rx_signal_generation;
        drain_local_tcp();
        uint64_t received;
        bool quiet=false;
        if(normal_worker_connection) {
            /* A resident connection can stop and park this task. Serialize a
             * whole bounded production poll with the shutdown transaction. */
            uint64_t flags=bounded_connection_lock();
            bool live=worker_started && bounded_connection.active && bounded_connection.resident;
            bool safe=live && (!normal_worker_io_safe || normal_worker_io_safe());
            received=safe?net_device_poll(32,false):0;
            quiet=safe && !received && resident_quiet();
            bounded_connection_unlock(flags);
            if(!live)continue;
        } else received=probe_worker_device_poll(32,false);
        if(initialized && !managed_worker && !normal_worker_connection && !probe_worker.attempted) {
            discovery_poll(interfaces,received==0);
            if(interfaces[1].mac) {
                uint64_t second=net_device_secondary_poll(32,secondary_receive);
                discovery_poll(&interfaces[1],second==0);
                received+=second;
            }
            lease_poll();
            multicast_router_poll();
            multicast_poll();
        }
        rx_worker_polls++;
        if (received != 0) {
            rx_worker_packets += received;
            continue;
        }
        rx_worker_empty_polls++;
        /* A live independent IRQ/USB service already signals receive work.
         * Keep the existing recovery bound for lost notifications; providers
         * without that path default to each-tick polling unless a resident
         * provider and the stack both permit a short idle wait. TCP timers and USB
         * transmit servicing remain independent of this empty receive wait.
         * Check the pre-poll generation under the scheduler lock to avoid a
         * notification lost between the empty poll and blocking. */
        uint64_t now=timer_ticks();
        uint64_t interval=interfaces[1].mac || report_pending()?1:net_device_rx_wake_ready()?NET_RX_RECOVERY_TICKS:quiet?3:1;
        uint64_t deadline=now>UINT64_MAX-interval?UINT64_MAX:now+interval;
        if(!scheduler_wait_timeout(&rx_wait_queue,rx_signaled,&generation,deadline)) scheduler_yield();
    }
}

static void net_init_mode(bool quiet) {
    net_probe_quiet=quiet;
    set_local_ip_bytes(local_ip_bytes);
    net_device_select();
    local_mac = net_device_mac();

    if (local_mac == 0) {
        if (!quiet) console_write("net: no supported network device, stack idle\n");
        net_probe_quiet=false;
        initialized = false;
        return;
    }

    clear_bytes((uint8_t *)interfaces,sizeof(interfaces));
    clear_bytes((uint8_t *)dh6,sizeof(dh6));
    clear_bytes((uint8_t *)&pd,sizeof(pd));
    clear_bytes((uint8_t *)reports,sizeof(reports));
    igmp1_until[0]=igmp1_until[1]=0;
    clear_bytes((uint8_t *)legacy_until,sizeof(legacy_until));
    if(!quiet && !managed_worker && net_device_secondary_mac &&
       net_device_secondary_poll && net_device_secondary_send)
        interfaces[1].mac=net_device_secondary_mac();
    second_mac=interfaces[1].mac;
    write_be32(second_bytes,second_address);
    clear_bytes((uint8_t *)second_arp,sizeof(second_arp));
    lease_init(!quiet && !managed_worker);
    multicast_router_reset();
    for(unsigned i=0;i<2;i++) {
        struct ip6_interface *nic=&interfaces[i];
        const uint8_t *mac=iface_mac(nic);
        if(!mac) continue;
        nic->link_probe.state=nic->prefix_probe.state=DAD_PENDING;
        uint8_t *link=nic->ip6_link;
        link[0]=0xfe;link[1]=0x80;
        copy_bytes(link+8,mac,3);link[8]^=2;
        link[11]=0xff;link[12]=0xfe;copy_bytes(link+13,mac+3,3);
    }
    initialized = true;
    if (!quiet) console_printf("net: provider=%s\n",net_device_name());
    if (!quiet && managed_worker) console_write("net: IPv4 managed by the wired link service\n");
    else if (!quiet && clients[0].enabled) console_write("net: eth0 DHCP enabled\n");
    else if (!quiet) console_printf("net: static ipv4=%u.%u.%u.%u tcp=:80 icmp=on dhcp=available\n",
        local_ip_bytes[0],
        local_ip_bytes[1],
        local_ip_bytes[2],
        local_ip_bytes[3]);
}

void net_init(void) { net_init_mode(false); }

bool net_init_bounded_probe(void) {
    if (initialized || worker_started || dhcp_in_progress || dhcp_retry_active || net_probe_quiet) return false;
    net_init_mode(true);
    return initialized;
}

static bool allocate_normal_worker(bool connection,bool (*io_safe)(void)) {
    if(normal_worker_allocated)return normal_worker_connection==connection && normal_worker_io_safe==io_safe;
    normal_worker_connection=connection;
    normal_worker_io_safe=io_safe;
    normal_worker_allocated=io_safe?
        scheduler_spawn_io_service("net-wifi",net_worker,NULL,normal_worker_io_ready):
        scheduler_spawn("net-poll",net_worker,NULL);
    if(!normal_worker_allocated){normal_worker_connection=false;normal_worker_io_safe=NULL;}
    return normal_worker_allocated;
}

static void resume_normal_worker(void) {
    rx_last_recovery_tick=timer_ticks();
    worker_started=true;
    scheduler_wake_all(&normal_worker_wait);
}

bool net_start_worker(void) {
    if (probe_worker.attempted || bounded_connection.started || normal_worker_connection) return false;
    if (!initialized) {
        return false;
    }
    if (worker_started) {
        return true;
    }

    if(!allocate_normal_worker(false,NULL))return false;
    resume_normal_worker();
    return true;
}

bool net_start_managed_worker(const struct net_device_ops *provider) {
    if (initialized || managed_worker || !net_device_select() || !net_device_selected_is(provider)) return false;
    clear_bytes(local_ip_bytes, sizeof local_ip_bytes);
    managed_worker = true;
    net_init();
    if (net_start_worker()) return true;
    managed_worker = false;
    return false;
}

int64_t net_dhcp_request(void) {
    if(clients[0].enabled) return local_ip?(int64_t)local_ip:SRV_ERR_AGAIN;
    if (managed_worker) return dhcp_configured ? (int64_t)local_ip : SRV_ERR_AGAIN;
    if (dhcp_retry_active) {
        return SRV_ERR_AGAIN;
    }
    if (!initialized || local_mac == 0) {
        return -1;
    }

    dhcp_xid += 0x1021u;
    if (dhcp_xid == 0) {
        dhcp_xid = 0x73727672u;
    }
    dhcp_configured = false;
    dhcp_in_progress = true;
    dhcp_have_offer = false;
    dhcp_request_sent = false;
    clear_bytes(dhcp_offered_ip_bytes, sizeof(dhcp_offered_ip_bytes));
    clear_bytes(dhcp_server_ip_bytes, sizeof(dhcp_server_ip_bytes));
    clear_bytes(dhcp_router_ip_bytes, sizeof(dhcp_router_ip_bytes));
    clear_bytes(dhcp_dns_ip_bytes, sizeof(dhcp_dns_ip_bytes));

    if (!send_dhcp_message(DHCP_DISCOVER, 0, 0)) {
        dhcp_in_progress = false;
        return -1;
    }

    uint64_t start = timer_ticks();
    while (timer_ticks() - start < DHCP_TIMEOUT_TICKS) {
        if (dhcp_configured) {
            return (int64_t)local_ip;
        }
        (void)probe_worker_device_poll(32, false);
        if (dhcp_have_offer && !dhcp_request_sent) {
            (void)send_dhcp_message(DHCP_REQUEST, dhcp_offered_ip_bytes, dhcp_server_ip_bytes);
        }
        net_wait_tick();
    }

    dhcp_in_progress = false;
    return -1;
}

/* The registry send result is only copied/queued admission. The explicit
 * transport guard,not that bool,resulting packet count or elapsed time,owns
 * the proof that a new Discover may follow the first ciphertext. */
struct dhcp_retry_wait {
    const struct net_dhcp_retry_guard *borrowed;
    struct net_dhcp_retry_guard guard;
    const uint8_t *station;
    uint8_t mac[6];
    uint32_t xid;
    uint64_t start_tick,start_us,last_tick,last_us;
};

static bool dhcp_retry_guard_same(const struct dhcp_retry_wait *wait) {
    return wait->borrowed->context==wait->guard.context &&
        wait->borrowed->current==wait->guard.current &&
        wait->borrowed->retry_ready==wait->guard.retry_ready;
}

static bool dhcp_retry_current(struct dhcp_retry_wait *wait) {
    if (!dhcp_retry_guard_same(wait) || !wait->guard.current(wait->guard.context) ||
        !dhcp_retry_guard_same(wait)) return false;
    struct net_device_link link={0};
    if (!net_device_link(&link) || !link.up || !dhcp_retry_guard_same(wait) ||
        !initialized || !dhcp_retry_active || dhcp_xid!=wait->xid ||
        local_mac!=wait->station || net_device_mac()!=wait->station) return false;
    for (unsigned i=0;i<6;i++) if (wait->station[i]!=wait->mac[i]) return false;
    /* Link inspection may quarantine or replace an owner. Recheck the exact
     * secured epoch after it,then sample clocks after the final callback. */
    if (process_should_exit_current() || !dhcp_retry_guard_same(wait) ||
        !wait->guard.current(wait->guard.context) || !dhcp_retry_guard_same(wait)) return false;
    uint64_t tick=timer_ticks(),us=timer_monotonic_us();
    if (tick<wait->last_tick || us<wait->last_us ||
        tick-wait->start_tick>=DHCP_TIMEOUT_TICKS || us-wait->start_us>=2000000u)
        return false;
    wait->last_tick=tick;wait->last_us=us;
    return true;
}

int64_t net_dhcp_request_discover_retry(const struct net_dhcp_retry_guard *guard) {
    if (!initialized || !local_mac || !guard || !guard->current || !guard->retry_ready)
        return -1;
    if (dhcp_retry_active || dhcp_in_progress) return SRV_ERR_AGAIN;
    struct dhcp_retry_wait wait={.borrowed=guard,.guard=*guard,.station=local_mac};
    for (unsigned i=0;i<6;i++) wait.mac[i]=local_mac[i];
    wait.start_tick=wait.last_tick=timer_ticks();
    wait.start_us=wait.last_us=timer_monotonic_us();
    dhcp_retry_active=true;
    dhcp_xid+=0x1021u;
    if (!dhcp_xid) dhcp_xid=0x73727672u;
    wait.xid=dhcp_xid;
    dhcp_configured=false;dhcp_in_progress=true;
    dhcp_have_offer=false;dhcp_request_sent=false;
    dhcp_retry_source_ip=dhcp_retry_relay_ip=0;
    clear_bytes(dhcp_offered_ip_bytes,sizeof dhcp_offered_ip_bytes);
    clear_bytes(dhcp_server_ip_bytes,sizeof dhcp_server_ip_bytes);
    clear_bytes(dhcp_router_ip_bytes,sizeof dhcp_router_ip_bytes);
    clear_bytes(dhcp_dns_ip_bytes,sizeof dhcp_dns_ip_bytes);
    int64_t result=-1;
    bool retried=false;
    if (!dhcp_retry_current(&wait) || !send_dhcp_message(DHCP_DISCOVER,0,0) ||
        !dhcp_retry_current(&wait)) goto done;
    for (unsigned polls=0;polls<20000u;polls++) {
        if (!dhcp_retry_current(&wait)) goto done;
        if (dhcp_configured) {
            if (dhcp_have_offer && dhcp_request_sent) result=(int64_t)local_ip;
            goto done;
        }
        (void)probe_worker_device_poll(32,false);
        if (!dhcp_retry_current(&wait)) goto done;
        if (dhcp_configured) {
            if (dhcp_have_offer && dhcp_request_sent) result=(int64_t)local_ip;
            goto done;
        }
        /* The existing packet handler publishes an Offer and attempts its
         * Request once. Failed/uncertain queued Request is never retried here. */
        if (dhcp_have_offer && !dhcp_request_sent) goto done;
        if (!retried && !dhcp_have_offer && !dhcp_request_sent &&
            wait.last_tick-wait.start_tick>=DHCP_TIMEOUT_TICKS/2 &&
            wait.last_us-wait.start_us>=1000000u) {
            if (!dhcp_retry_guard_same(&wait) ||
                !wait.guard.retry_ready(wait.guard.context) ||
                !dhcp_retry_current(&wait)) goto done;
            /* Recheck after callbacks without granting another transaction. */
            if (dhcp_have_offer || dhcp_request_sent || dhcp_configured) continue;
            retried=true;
            if (!send_dhcp_message(DHCP_DISCOVER,0,0) || !dhcp_retry_current(&wait)) goto done;
        }
        net_wait_tick();
    }
done:
    dhcp_in_progress=false;
    if (result<0) dhcp_configured=false;
    dhcp_retry_active=false;
    return result;
}

static uint32_t configured_dns_server(void) {
    if(primary_dns) return primary_dns;
    uint32_t dns = read_be32(dhcp_dns_ip_bytes);
    if (dns != 0) {
        return dns;
    }
    return ((uint32_t)10 << 24) | ((uint32_t)0 << 16) | ((uint32_t)2 << 8) | 3;
}

int64_t net_dns_resolve(const char *name, uint32_t *ip_out) {
    if (!initialized || name == 0 || name[0] == '\0' || ip_out == 0) {
        return -1;
    }
    /* CPU0 network calls yield only at explicit waits. Reserve before ARP,
     * and retain ownership after reply publication until the caller returns. */
    if (dns_query_active) {
        return SRV_ERR_AGAIN;
    }
    size_t name_length = 0;
    while (name_length < sizeof(dns_question_name) - 1 && name[name_length]) name_length++;
    if (name_length == sizeof(dns_question_name) - 1) return -1;
    copy_bytes((uint8_t *)dns_question_name, (const uint8_t *)name, name_length + 1);
    dns_query_active = true;
    int64_t result = -1;
    dns_server_ip = configured_dns_server();
    uint8_t server_mac[6];
    /* The DNS server can be off-link. Resolve the next hop just as
     * bounded DNS and normal UDP do, retaining the server IP on wire. */
    if (!resolve_route_mac(dns_server_ip, server_mac)) {
        goto done;
    }

    for (uint64_t attempt = 0; attempt < DNS_RETRIES; attempt++) {
        dns_query_id++;
        if (dns_query_id == 0) {
            dns_query_id = 0x7372;
        }
        dns_answer_ip = 0;
        dns_answer_ready = false;
        dns_response_done = false;
        dns_waiting = true;
        if (!send_dns_query(dns_server_ip, server_mac, dns_question_name, dns_query_id)) {
            goto done;
        }

        uint64_t start = timer_ticks();
        for (;;) {
            if (process_should_exit_current()) {
                goto done;
            }
            if (dns_answer_ready) {
                *ip_out = dns_answer_ip;
                result = 0;
                goto done;
            }
            /* A reply can be published during the last poll or wait. Consume
             * that completion before expiring this transaction ID. */
            if (dns_response_done || timer_ticks() - start >= DNS_TIMEOUT_TICKS) {
                break;
            }
            (void)probe_worker_device_poll(32, false);
            net_wait_tick();
        }
        dns_waiting = false;
    }
done:
    dns_waiting = false;
    dns_query_active = false;
    return result;
}

static bool bounded_probe_fail(struct net_bounded_probe *p) {
    if (p && p->identity==(uintptr_t)p && !p->closed) {p->failed=true;p->protocol_failed=false;}
    return false;
}
static void bounded_probe_protocol_fail(struct net_bounded_probe *p) {
    if(p && p->identity==(uintptr_t)p && !p->closed && !p->failed){p->protocol_failed=true;p->failed=true;}
}

static void bounded_probe_scrub(void *data,size_t size) {
    volatile uint8_t *p=data;
    while (size--) *p++=0;
}

static bool bounded_io_same(const struct net_bounded_probe_io *a,const struct net_bounded_probe_io *b) {
    return a->context==b->context && a->current==b->current && a->retry_ready==b->retry_ready;
}

static bool bounded_probe_table(struct net_bounded_probe *p) {
    return p->source && p->io.current && p->io.retry_ready && p->epoch &&
        p->epoch==p->epoch_guard && p->deadline_us==p->deadline_guard &&
        bounded_io_same(&p->io,&p->io_guard) && bounded_io_same(&p->io,p->source);
}

static bool bounded_probe_validate(struct net_bounded_probe *p,bool aborting) {
    if (!p || p->identity!=(uintptr_t)p || p->closed) return false;
    if (p->failed!=aborting || (aborting && !p->protocol_failed) || p->checking || !p->busy ||
        ((p->connection_scope || bounded_connection.started) &&
         (!p->connection_scope || !bounded_connection.started || !bounded_connection.active ||
          bounded_connection.failed || bounded_connection.scope_identity!=(uintptr_t)p ||
          p->epoch!=bounded_connection.epoch))) return bounded_probe_fail(p);
    p->checking=true;
    struct net_device_link link={0};
    if (!bounded_probe_table(p) || !p->io.current(p->io.context,p->epoch) ||
        !bounded_probe_table(p) || !net_device_link(&link) || !link.up ||
        !bounded_probe_table(p) || !initialized || !net_probe_quiet || worker_started ||
        !p->station || local_mac!=p->station || net_device_mac()!=p->station) goto failed;
    for (unsigned i=0;i<6;i++) if (p->station[i]!=p->mac[i]) goto failed;
    if (process_should_exit_current() || !bounded_probe_table(p) ||
        !p->io.current(p->io.context,p->epoch) || !bounded_probe_table(p) ||
        p->failed!=aborting || (aborting && !p->protocol_failed)) goto failed;
    /* No external callback follows these samples before the result. */
    uint64_t tick=timer_ticks(),us=timer_monotonic_us();
    if (tick<p->last_tick || us<p->last_us || tick-p->start_tick>=1500 ||
        us<p->start_us || us>=p->deadline_us || p->polls>=150000u) goto failed;
    p->last_tick=tick;p->last_us=us;p->checking=false;
    return true;
failed:
    p->checking=false;
    return bounded_probe_fail(p);
}

static bool bounded_probe_check(struct net_bounded_probe *p) {
    return bounded_probe_validate(p,false);
}

static bool bounded_probe_enter(struct net_bounded_probe *p) {
    if (!p || p->identity!=(uintptr_t)p || p->closed) return false;
    if (p->busy) return bounded_probe_fail(p);
    p->busy=true;
    if (bounded_probe_check(p)) return true;
    p->busy=false;
    return false;
}

static void bounded_probe_relax(void) {
#if defined(__x86_64__) || defined(__i386__)
    __asm__ volatile("pause":::"memory");
#else
    __asm__ volatile("":::"memory");
#endif
}

static bool bounded_probe_progress(struct net_bounded_probe *p,unsigned *local,unsigned limit) {
    struct net_bounded_probe *previous=bounded_poll_owner;
    if (previous) {
        bounded_probe_fail(previous);
        return bounded_probe_fail(p);
    }
    if (!bounded_probe_check(p) || (local && *local>=limit)) return bounded_probe_fail(p);
    if (local) (*local)++;
    p->polls++;
    bounded_poll_owner=p;
    (void)probe_worker_device_poll(32,false);
    bool same=bounded_poll_owner==p;
    bounded_poll_owner=previous;
    if (!same || !bounded_probe_check(p)) return bounded_probe_fail(p);
    bounded_probe_relax();
    return true;
}

static bool bounded_probe_init(struct net_bounded_probe *p,const struct net_bounded_probe_io *io,
    uint64_t epoch,uint64_t deadline_us,bool connection) {
    if (probe_worker.handoff_started || !p || !io || !io->current || !io->retry_ready || !epoch) return false;
    const uint8_t *bytes=(const uint8_t *)p;
    for (size_t i=0;i<sizeof *p;i++) if (bytes[i]) return false;
    p->identity=(uintptr_t)p;p->source=io;p->io=p->io_guard=*io;
    p->connection_scope=connection;
    p->epoch=p->epoch_guard=epoch;p->deadline_us=p->deadline_guard=deadline_us;
    p->start_us=p->last_us=timer_monotonic_us();p->start_tick=p->last_tick=timer_ticks();
    p->station=local_mac;
    if (local_mac) copy_bytes(p->mac,local_mac,6);
    if (!initialized || !net_probe_quiet || worker_started || dhcp_in_progress || dhcp_retry_active ||
        dns_query_active || icmp_ping_waiting || bounded_poll_owner || icmp_bounded_owner ||
        deadline_us<=p->start_us || deadline_us-p->start_us>15000000u) return bounded_probe_fail(p);
    p->busy=true;bool ok=bounded_probe_check(p);p->busy=false;return ok;
}

bool net_bounded_probe_init(struct net_bounded_probe *p,const struct net_bounded_probe_io *io,
    uint64_t epoch,uint64_t deadline_us) {
    if (bounded_connection.started) return false;
    return bounded_probe_init(p,io,epoch,deadline_us,false);
}

static uint64_t bounded_connection_lock(void) {
#ifdef SRVROS_NET_IRQ_HOST_TEST
    return net_test_irq_save();
#elif defined(SRVROS_NET_DEVICE_HOST_TEST) || defined(SRVROS_NET_PREPARED_WORKER_HOST_TEST)
    return 0;
#else
    uint64_t flags;__asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");return flags;
#endif
}
static void bounded_connection_unlock(uint64_t flags) {
#ifdef SRVROS_NET_IRQ_HOST_TEST
    net_test_irq_restore(flags);
#elif defined(SRVROS_NET_DEVICE_HOST_TEST) || defined(SRVROS_NET_PREPARED_WORKER_HOST_TEST)
    (void)flags;
#else
    if(flags&(1ull<<9))__asm__ volatile("sti":::"memory");
#endif
}
static bool bounded_connection_adapter(void) {
    if (!bounded_connection.started || !net_device_selected_is(&bounded_connection.provider) ||
        local_mac!=bounded_connection.station || net_device_mac()!=bounded_connection.station) return false;
    for (unsigned i=0;i<6;i++) if (local_mac[i]!=bounded_connection.mac[i]) return false;
    return true;
}
bool net_bounded_probe_init_connection(struct net_bounded_probe *p,const struct net_bounded_probe_io *io,
    const struct net_device_ops *provider,uint64_t epoch,uint64_t deadline_us) {
    if (!p || !io || !io->context || !io->current || !io->retry_ready || !provider || !provider->send || !epoch) return false;
    const uint8_t *bytes=(const uint8_t *)p;
    for (size_t i=0;i<sizeof *p;i++) if (bytes[i]) return false;
    uint64_t flags=bounded_connection_lock();bool good=false;
    if (bounded_connection.failed || bounded_connection.active || bounded_connection.disconnecting ||
        epoch<=bounded_connection.epoch ||
        (probe_worker.attempted && !(probe_worker.connection_mode && net_probe_worker_prepared())) ||
        worker_started || !probe_worker_table_empty()) goto done;
    if (!bounded_connection.started) {
        if (initialized || net_probe_quiet || !net_init_bounded_probe()) goto done;
        if (!net_device_selected_is(provider)) goto done;
        bounded_connection.provider=(struct net_device_ops){.context=provider->context,.send=provider->send};
        bounded_connection.station=local_mac;
        for(unsigned i=0;i<6;i++) bounded_connection.mac[i]=local_mac[i];
        bounded_connection.started=true;
    }
    if (!initialized || !net_probe_quiet || provider->context!=bounded_connection.provider.context ||
        provider->send!=bounded_connection.provider.send || !net_device_selected_is(provider) ||
        !bounded_connection_adapter()) goto done;
    for(unsigned i=0;i<6;i++) if(provider->mac[i]!=bounded_connection.mac[i]) goto done;
    bounded_connection.active=true;bounded_connection.epoch=epoch;
    bounded_connection.scope_identity=(uintptr_t)p;
    /* Both scalar object identity and connection mode bind before the common
     * initializer invokes the first owner callback. No copied scope acquires
     * this authority by changing its own self pointer. */
    good=bounded_probe_init(p,io,epoch,deadline_us,true);
    if (!good || !bounded_connection_adapter() || !probe_worker_table_empty()) {
        p->failed=true;bounded_connection.failed=true;good=false;
    }
 done:
    bounded_connection_unlock(flags);return good;
}

bool net_bounded_probe_current(struct net_bounded_probe *p) {
    if (!bounded_probe_enter(p)) return false;
    p->busy=false;return true;
}

bool net_bounded_probe_poll(struct net_bounded_probe *p) {
    if (!bounded_probe_enter(p)) return false;
    bool ok=bounded_probe_progress(p,NULL,0);p->busy=false;return ok;
}

static void bounded_probe_close(struct net_bounded_probe *p) {
    p->closed=true;p->busy=p->checking=false;
    bounded_probe_scrub(&p->io,sizeof p->io);bounded_probe_scrub(&p->io_guard,sizeof p->io_guard);
    bounded_probe_scrub(p->mac,sizeof p->mac);p->source=NULL;p->station=NULL;
}

bool net_bounded_probe_finish(struct net_bounded_probe *p) {
    if (!p || p->identity!=(uintptr_t)p || p->closed) return false;
    if ((p->connection_scope || bounded_connection.started) &&
        (!p->connection_scope || !bounded_connection.started ||
         bounded_connection.scope_identity!=(uintptr_t)p || p->epoch!=bounded_connection.epoch)) return false;
    if (p->busy) return bounded_probe_fail(p);
    p->busy=true;
    bool ok=!p->failed && bounded_probe_check(p);
    bounded_probe_close(p);
    if (p->connection_scope && !bounded_connection.disconnecting && !bounded_connection.resident &&
        !(probe_worker.connection_mode && probe_worker.handoff_started &&
          probe_worker.connection_scope==(uintptr_t)p)) bounded_connection.failed=true;
    return ok;
}

static void deconfigure_ipv4(void) {
    ipv4_lease=(struct ipv4_lease){0};
    dhcp_request_us=0;
    clear_bytes(local_ip_bytes,sizeof local_ip_bytes);local_ip=0;
    clear_bytes(dhcp_server_ip_bytes,sizeof dhcp_server_ip_bytes);
    clear_bytes(dhcp_router_ip_bytes,sizeof dhcp_router_ip_bytes);
    clear_bytes(dhcp_dns_ip_bytes,sizeof dhcp_dns_ip_bytes);
    clear_bytes(dhcp_offered_ip_bytes,sizeof dhcp_offered_ip_bytes);
    dhcp_configured=dhcp_have_offer=dhcp_request_sent=false;
    dhcp_retry_source_ip=dhcp_retry_relay_ip=0;
    clear_bytes((uint8_t *)arp_cache,sizeof arp_cache);
    dns_server_ip=dns_answer_ip=0;dns_answer_ready=dns_response_done=false;
    clear_bytes((uint8_t *)dns_question_name,sizeof dns_question_name);
    icmp_ping_reply=false;icmp_ping_ip=0;icmp_ping_sequence=0;icmp_ping_start_tick=0;
}

bool net_managed_link_down(const struct net_device_ops *provider, bool stop_worker) {
    uint64_t flags = bounded_connection_lock();
    bool owned = managed_worker && net_device_selected_is(provider) && !dhcp_retry_active;
    if (owned) {
        managed_generation++;
        deconfigure_ipv4();
        dns_response_done = true;
        dns_waiting = icmp_ping_waiting = false;
        uint64_t now = timer_ticks();
        for (unsigned i = 0; i < TCP_MAX_CONNECTIONS; i++) {
            struct tcp_connection *connection = &tcp_connections[i];
            if (connection->state != TCP_STATE_EMPTY && connection->state != TCP_STATE_CLOSED && !connection->reset) {
                if (connection->pending && !connection->accepted) close_connection(connection);
                else tcp_fail_connection(connection, SRV_NETERR_RESET, now);
            }
        }
        if (stop_worker) worker_started = false;
        net_notify_rx();
    }
    bounded_connection_unlock(flags);
    return owned;
}

bool net_managed_worker_resume(const struct net_device_ops *provider) {
    uint64_t flags = bounded_connection_lock();
    bool ready = initialized && managed_worker && normal_worker_allocated && !normal_worker_connection &&
        !worker_started && !dhcp_retry_active && !dhcp_configured && net_device_selected_is(provider);
    if (ready) resume_normal_worker();
    bounded_connection_unlock(flags);
    return ready;
}

/* RFC 2131 section 4.4.5. The resident worker already serializes RX and
 * shutdown. Never block for ARP here or poll the provider recursively. */
static bool dhcp_maintain(uint64_t now,bool tx_idle) {
    struct ipv4_lease *l=&ipv4_lease;
    if(l->expired || now<l->last || now>=l->expire) {
        l->expired=true;
        return false;
    }
    l->last=now;
    if(now<l->renew || !tx_idle)return true;
    if(now>=l->rebind && !l->rebinding) {
        l->rebinding=true;
        l->retry=0;
    }
    if(now<l->retry)return true;
    uint32_t dest=l->rebinding?UINT32_MAX:read_be32(dhcp_server_ip_bytes);
    uint32_t hop=((dest^local_ip)&l->mask)?read_be32(dhcp_router_ip_bytes):dest;
    uint8_t mac[6];
    l->retry=dhcp_after(now,1000000);
    if(l->rebinding)copy_bytes(mac,broadcast_mac,6);
    else if(!arp_cache_lookup(hop,mac)) {
        (void)send_arp_request(hop);
        return true;
    }
    if(!l->sent) {
        dhcp_xid+=0x1021u;
        if(!dhcp_xid)dhcp_xid=0x73727672u;
        l->xid=dhcp_xid;
        l->request=now;
    }
    uint8_t p[300]={1,1,6};
    write_be32(p+4,l->xid);
    copy_bytes(p+12,local_ip_bytes,4);
    copy_bytes(p+28,local_mac,6);
    write_be32(p+236,0x63825363u);
    p[240]=53;p[241]=1;p[242]=DHCP_REQUEST;
    p[243]=61;p[244]=7;p[245]=1;
    copy_bytes(p+246,local_mac,6);
    p[252]=55;p[253]=6;p[254]=1;p[255]=3;p[256]=6;p[257]=51;p[258]=58;p[259]=59;p[260]=255;
    if(send_udp_packet(mac,local_ip_bytes,dest,DHCP_CLIENT_PORT,DHCP_SERVER_PORT,p,sizeof p,0)) {
        l->sent=true;
        uint64_t delay=((l->rebinding?l->expire:l->rebind)-now)/2;
        l->retry=dhcp_after(now,delay<60000000?60000000:delay);
    }
    return true;
}
#ifdef SRVROS_AIR71_GATEWAY
/* Called only from the resident RX worker under its connection lock.
 * Refuse stale bindings without refreshing the cache or renewing DHCP. */
bool net_gateway_lease_current(const struct net_bounded_probe *p,uint64_t epoch,
                               uint32_t address,uint32_t router,const uint8_t mac[6]) {
    uint8_t cached[6];
    uint64_t now=timer_monotonic_us();
    if(!p || !p->closed || p->identity!=(uintptr_t)p || !p->connection_scope ||
       p->failed || p->disconnected || p->epoch!=epoch || p->epoch_guard!=epoch ||
       !bounded_connection.active || !bounded_connection.resident || bounded_connection.failed ||
       bounded_connection.scope_identity!=(uintptr_t)p || bounded_connection.epoch!=epoch ||
       !worker_started || !normal_worker_connection || !bounded_connection_adapter() ||
       !dhcp_configured || ipv4_lease.epoch!=epoch || ipv4_lease.expired ||
       now<ipv4_lease.last || now>=ipv4_lease.renew || now>=ipv4_lease.expire ||
       p->deadline_us!=p->deadline_guard || now>=dhcp_after(p->deadline_us,56000000ull) ||
       !address || address!=local_ip || !router || router!=read_be32(dhcp_router_ip_bytes) ||
       !mac || !arp_cache_lookup(router,cached))return false;
    for(unsigned i=0;i<6;i++)if(mac[i]!=cached[i])return false;
    return true;
}
#endif

bool net_dhcp_lease_service(const struct net_bounded_probe *p,bool tx_idle) {
    return p && p->closed && p->identity==(uintptr_t)p && p->connection_scope &&
        bounded_connection.active && bounded_connection.resident && !bounded_connection.failed &&
        bounded_connection.scope_identity==(uintptr_t)p && bounded_connection.epoch==p->epoch &&
        ipv4_lease.epoch==p->epoch && dhcp_configured && worker_started &&
        dhcp_maintain(timer_monotonic_us(),tx_idle);
}

static void bounded_connection_deconfigure(void) {
    deconfigure_ipv4();
    bounded_connection.active=false;bounded_connection.scope_identity=0;bounded_connection.resident=false;
}

bool net_bounded_connection_start_worker(struct net_bounded_probe *p,bool (*io_safe)(void)) {
    return net_bounded_connection_start_adaptive(p,io_safe,NULL);
}

bool net_bounded_connection_start_adaptive(struct net_bounded_probe *p,bool (*io_safe)(void),
                                           bool (*quiet)(void)) {
    uint64_t flags=bounded_connection_lock();
    bool good=false;
    if(!p || p->identity!=(uintptr_t)p || !p->connection_scope || p->closed || p->failed ||
       bounded_connection.scope_identity!=(uintptr_t)p || bounded_connection.epoch!=p->epoch ||
       !bounded_connection.active || bounded_connection.failed || bounded_connection.resident ||
       !dhcp_configured || !local_ip || worker_started || probe_worker.attempted ||
       !probe_worker_table_empty() || !bounded_connection_adapter() ||
       !net_bounded_probe_current(p) || !allocate_normal_worker(true,io_safe))goto done;
    bounded_connection.quiet=quiet;
    bounded_connection.resident=true;
    if(!net_bounded_probe_finish(p)) {
        bounded_connection.resident=false;
        bounded_connection.failed=true;
        goto done;
    }
    resume_normal_worker();
    good=true;
done:
    bounded_connection_unlock(flags);
    return good;
}

static bool bounded_stop_worker(struct net_bounded_probe *p,bool lost) {
    uint64_t flags=bounded_connection_lock();
    bool good=p && p->identity==(uintptr_t)p && p->closed && p->connection_scope && !p->busy &&
        !p->failed && !p->disconnected && !p->source && !p->io.context && !p->io_guard.context &&
        bounded_connection.active && !bounded_connection.failed && bounded_connection.resident &&
        bounded_connection.scope_identity==(uintptr_t)p && bounded_connection.epoch==p->epoch && p->epoch==p->epoch_guard &&
        worker_started && normal_worker_connection && bounded_connection_adapter() &&
        (lost ? !dhcp_in_progress && !dhcp_retry_active && !bounded_poll_owner && !icmp_bounded_owner :
                probe_worker_table_empty());
    if(good && lost) {
        /* Never send FIN or continue a datagram on the replacement. Keep
         * descriptor identities pinned until each application closes them. */
        managed_generation++;
        bounded_connection.link_lost=true;
        dns_waiting=icmp_ping_waiting=false;
        uint64_t now=timer_ticks();
        for(unsigned i=0;i<TCP_MAX_CONNECTIONS;i++){
            struct tcp_connection *c=&tcp_connections[i];
            if(c->state==TCP_STATE_EMPTY)continue;
            if(!c->refs){close_connection(c);continue;}
            if(!c->reset)tcp_fail_connection(c,SRV_NETERR_RESET,now);
            tcp_expire_connection(c);
        }
        for(unsigned i=0;i<UDP_MAX_SOCKETS;i++){
            struct udp_socket *s=&udp_sockets[i];
            if(!s->used)continue;
            s->link_lost=true;
            s->local_port=s->head=s->tail=s->count=0;
            clear_bytes((uint8_t *)s->queue,sizeof s->queue);
        }
        scheduler_wake_all(&udp_wait_queue);
        process_file_poll_wake();
    }
    if(good) {
        worker_started=false;
        bounded_connection_deconfigure();
        if(lost)dns_response_done=true;
        p->disconnected=true;
        net_notify_rx();
    }
    bounded_connection_unlock(flags);
    return good;
}

bool net_bounded_connection_stop_worker(struct net_bounded_probe *p) {
    return bounded_stop_worker(p,false);
}

bool net_bounded_connection_lost(struct net_bounded_probe *p) {
    return bounded_stop_worker(p,true);
}

bool net_bounded_probe_disconnect(struct net_bounded_probe *p) {
    if (!p || p->identity!=(uintptr_t)p || p->closed || !p->connection_scope ||
        !bounded_connection.started || bounded_connection.scope_identity!=(uintptr_t)p ||
        p->epoch!=bounded_connection.epoch || p->epoch_guard!=bounded_connection.epoch) return false;
    uint64_t flags=bounded_connection_lock();bool good=false;
    if (!bounded_connection.started || !bounded_connection.active || bounded_connection.failed ||
        bounded_connection.scope_identity!=(uintptr_t)p) goto done;
    if (p->busy || p->checking || p->failed || bounded_connection.disconnecting ||
        probe_worker.attempted || worker_started || !initialized || !net_probe_quiet ||
        !probe_worker_table_empty() || !bounded_connection_adapter()) goto failed;
    bounded_connection.disconnecting=true;
    /* Finish is the final original current/link/MAC/clock check. No external
     * callback follows its success before these CPU0-owned bytes are scrubbed. */
    good=net_bounded_probe_finish(p);
    bounded_connection.disconnecting=false;
    if (!good || bounded_connection.failed || !bounded_connection_adapter() || !probe_worker_table_empty()) goto failed;
    bounded_connection_deconfigure();
    p->disconnected=true;good=true;goto done;
 failed:
    bounded_connection.failed=true;p->failed=true;good=false;
 done:
    bounded_connection_unlock(flags);return good;
}

bool net_bounded_connection_discard_failed(struct net_bounded_probe *p) {
    uint64_t flags=bounded_connection_lock();
    /* Never call back through the failed adapter. Require the original
     * open scope and no outstanding stack work before clearing its lease. */
    bool owned=p && p->identity==(uintptr_t)p && p->connection_scope &&
        p->failed && !p->protocol_failed && !p->closed && !p->busy && !p->checking &&
        !p->disconnected && bounded_connection.started && bounded_connection.active &&
        bounded_connection.scope_identity==(uintptr_t)p && p->epoch==bounded_connection.epoch &&
        p->epoch_guard==p->epoch && !bounded_connection.disconnecting && !bounded_connection.resident &&
        !probe_worker.attempted && !worker_started && initialized && net_probe_quiet &&
        bounded_connection_adapter() && probe_worker_table_empty();
    if(owned) {
        bounded_connection.failed=true;
        bounded_probe_close(p);
        bounded_connection_deconfigure();
    }
    bounded_connection_unlock(flags);
    return owned;
}

bool net_bounded_connection_abort_bootstrap(struct net_bounded_probe *p) {
    uint64_t flags=bounded_connection_lock();bool good=false;
    if(!p || p->identity!=(uintptr_t)p || p->closed || !p->connection_scope ||
       !bounded_connection.started || !bounded_connection.active ||
       bounded_connection.scope_identity!=(uintptr_t)p || bounded_connection.epoch!=p->epoch)goto done;
    if(!p->failed || !p->protocol_failed || p->busy || p->checking || p->disconnected ||
       bounded_connection.failed || bounded_connection.disconnecting || bounded_connection.resident ||
       probe_worker.attempted || worker_started || !bounded_connection_adapter() ||
       !probe_worker_table_empty())goto failed;
    p->busy=true;
    good=bounded_probe_validate(p,true) && bounded_connection_adapter() && probe_worker_table_empty();
    p->busy=false;
    if(!good)goto failed;
    bounded_probe_close(p);
    bounded_connection_deconfigure();
    p->disconnected=true;good=true;goto done;
failed:
    bounded_connection.failed=true;
    bounded_probe_fail(p);
done:
    bounded_connection_unlock(flags);return good;
}

/* CPU0 callers serialize under IRQ exclusion. This guards only the prepared
 * probe; it does not claim SMP serialization or arbitrary callback reentrancy. */
static uint64_t probe_worker_lock(void) {
#ifdef SRVROS_NET_PREPARED_WORKER_HOST_TEST
    return 0;
#else
    uint64_t f;__asm__ volatile("pushfq; popq %0; cli":"=r"(f)::"memory");return f;
#endif
}
static void probe_worker_unlock(uint64_t f) {
#ifdef SRVROS_NET_PREPARED_WORKER_HOST_TEST
    (void)f;
#else
    if(f&(1ull<<9))__asm__ volatile("sti":::"memory");
#endif
}
static bool probe_worker_fail(void) {
    probe_worker.failed=true;probe_worker.active=false;worker_started=false;
    return false;
}
static bool probe_worker_table_empty(void) {
    if (dhcp_in_progress || dhcp_retry_active || dns_query_active || dns_waiting ||
        icmp_ping_waiting || bounded_poll_owner || icmp_bounded_owner) return false;
    for(unsigned i=0;i<TCP_MAX_CONNECTIONS;i++) {
        const struct tcp_connection *c=&tcp_connections[i];
        /* Application close is not wire retirement: TIME_WAIT remains live. */
        if(bounded_connection.link_lost && c->state==TCP_STATE_CLOSED && c->reset &&
           c->refs && !c->pending && c->local_write_closed && !c->fin_pending)continue;
        if(c->state!=TCP_STATE_EMPTY || c->refs || c->pending || c->rx_data || c->rx_length) return false;
        for(unsigned j=0;j<TCP_TX_HISTORY;j++)if(c->tx_history[j].used)return false;
    }
    for(unsigned i=0;i<NET_LISTENERS;i++)if(listeners[i].used)return false;
    for(unsigned i=0;i<NET_PENDING_REQUESTS;i++)if(pending_requests[i].used)return false;
    for(unsigned i=0;i<UDP_MAX_SOCKETS;i++)if(udp_sockets[i].used && !udp_sockets[i].link_lost)return false;
    return true;
}
static bool probe_worker_same(void) {
    return probe_worker.active && !probe_worker.failed && probe_worker.source && bounded_io_same(&probe_worker.io,&probe_worker.guard) &&
        bounded_io_same(&probe_worker.io,probe_worker.source) &&
        probe_worker.io.context && probe_worker.io.current && probe_worker.io.retry_ready && probe_worker.epoch;
}
static bool probe_worker_guard(void) {
    uint64_t f=probe_worker_lock();bool ok=false;
    if(!probe_worker.active || probe_worker.failed || probe_worker.finished || probe_worker.checking ||
       (probe_worker.connection_mode && (!bounded_connection.started || !bounded_connection.active ||
        bounded_connection.failed || bounded_connection.scope_identity!=probe_worker.connection_scope ||
        bounded_connection.epoch!=probe_worker.epoch))) goto failed;
    probe_worker.checking=true;
    struct net_device_link link={0};
    if(!probe_worker_same() || !probe_worker.io.current(probe_worker.io.context,probe_worker.epoch) ||
       !probe_worker_same() || !initialized || !net_probe_quiet || !worker_started ||
       local_mac!=probe_worker.station || net_device_mac()!=probe_worker.station ||
       !net_device_link(&link) || !link.up || !probe_worker_same())goto checked_failed;
    for(unsigned i=0;i<6;i++)if(probe_worker.station[i]!=probe_worker.mac[i])goto checked_failed;
    if(!probe_worker.io.current(probe_worker.io.context,probe_worker.epoch) || !probe_worker_same())goto checked_failed;
    uint64_t tick=timer_ticks(),us=timer_monotonic_us();
    if(!probe_worker.active || probe_worker.failed || !worker_started || tick<probe_worker.last_tick || us<probe_worker.last_us || tick-probe_worker.start_tick>=1500 ||
       us<probe_worker.start_us || us>=probe_worker.deadline_us || probe_worker.polls>=150000u)goto checked_failed;
    probe_worker.last_tick=tick;probe_worker.last_us=us;probe_worker.checking=false;ok=true;goto done;
checked_failed:
    probe_worker.checking=false;
failed:
    (void)probe_worker_fail();
done:
    probe_worker_unlock(f);return ok;
}
static uint64_t probe_worker_device_poll(uint64_t budget,bool verbose) {
    if (managed_worker) {
        uint64_t flags = bounded_connection_lock();
        uint64_t count = worker_started ? net_device_poll(budget,verbose) : 0;
        bounded_connection_unlock(flags);
        return count;
    }
    if(!probe_worker.handoff_started)return net_device_poll(budget,verbose);
    uint64_t f=probe_worker_lock();
    if(probe_worker.poll_busy || !probe_worker_guard()) {
        (void)probe_worker_fail();probe_worker_unlock(f);return 0;
    }
    probe_worker.poll_busy=true;probe_worker.polls++;
    uint64_t count=net_device_poll(budget,verbose);
    probe_worker.poll_busy=false;bool ok=probe_worker_guard();
    probe_worker_unlock(f);return ok?count:0;
}
static bool probe_worker_runnable(void *arg) {
    const struct probe_worker_state *w=arg;
    return w==probe_worker_selected && w->active;
}
static bool probe_worker_rx_or_stopped(void *arg) {
    return !probe_worker.active || rx_signal_generation!=*(uint64_t *)arg;
}
static bool probe_worker_turn(void) {
    /* No wait/yield inside this turn; provider callbacks must be finite and
     * nonblocking. Any uncertain/foreign/recursive ownership remains retained. */
    uint64_t f=probe_worker_lock();
    if(scheduler_current_thread_id()!=probe_worker.thread || probe_worker.busy || !probe_worker_guard()) {
        probe_worker_unlock(f);return probe_worker_fail();
    }
    probe_worker.busy=true;probe_worker.parked=false;probe_worker.turns++;
    uint64_t count=probe_worker_device_poll(32,false);rx_worker_polls++;
    if(count)rx_worker_packets+=count;else rx_worker_empty_polls++;
    bool ok=probe_worker_guard();
    if(ok) {net_tcp_maintain(probe_worker.last_tick);ok=probe_worker_guard();}
    probe_worker.busy=false;probe_worker_unlock(f);return ok;
}
static void prepared_net_worker(void *arg) {
    struct probe_worker_state *w=arg;
    if(w!=&probe_worker_slots[0] && w!=&probe_worker_slots[1])return;
    uint64_t f=probe_worker_lock(),id=scheduler_current_thread_id();
    if(!id || id==w->supervisor || (w->thread && id!=w->thread)) {
        w->failed=true;w->active=false;probe_worker_unlock(f);return;
    }
    w->thread=id;probe_worker_unlock(f);
    for(;;) {
        f=probe_worker_lock();
        if(!w->active) {
            w->parked=true;w->busy=false;probe_worker_unlock(f);
            /* The old continuation waits on its OWN permanent object. It can
             * never borrow the next worker's queue or publication authority. */
            if(!scheduler_wait(&w->parked_queue,probe_worker_runnable,w))scheduler_yield();
            continue;
        }
        if(w!=probe_worker_selected){w->failed=true;w->active=false;probe_worker_unlock(f);continue;}
        uint64_t generation=rx_signal_generation;probe_worker_unlock(f);
        if(!probe_worker_turn())continue;
        uint64_t now=timer_ticks(),deadline=now==UINT64_MAX?now:now+1;
        if(!scheduler_wait_timeout(&rx_wait_queue,probe_worker_rx_or_stopped,&generation,deadline))scheduler_yield();
    }
}
bool net_prepare_probe_worker(void) {
    uint64_t f=probe_worker_lock(),id=scheduler_current_thread_id();bool ok=false;
    if(!id || initialized || worker_started || net_probe_quiet || probe_worker.attempted ||
       dhcp_in_progress || dhcp_retry_active)goto done;
    probe_worker.attempted=true;probe_worker.supervisor=id;
    probe_worker.prepared=scheduler_spawn("net-probe",prepared_net_worker,&probe_worker);
    ok=probe_worker.prepared;
    if(!ok)probe_worker.failed=true;
done:
    probe_worker_unlock(f);return ok;
}
bool net_prepare_connection_probe_worker(void) {
    uint64_t f=probe_worker_lock(),id=scheduler_current_thread_id();bool ok=false;
    if(!id || worker_started || !probe_worker_table_empty())goto done;
    if(!probe_worker.attempted){
        if(probe_worker_selected!=&probe_worker_slots[0] || initialized || net_probe_quiet || bounded_connection.started)goto done;
        probe_worker.connection_mode=true;
    }else{
        struct probe_worker_state *old=probe_worker_selected;
        struct net_device_link link={0};
        if(old!=&probe_worker_slots[0] || !old->connection_mode || old->supervisor!=id ||
           !old->finished || !old->disconnected || old->failed || !old->parked || old->parked_queue.waiters!=1 ||
           old->active || old->busy || old->poll_busy || old->checking || !old->stop_requested ||
           old->source || old->station || old->io.context || old->guard.context ||
           !bounded_connection.started || bounded_connection.active || bounded_connection.disconnecting ||
           bounded_connection.failed || bounded_connection.scope_identity || !bounded_connection_adapter() ||
           !net_device_link(&link) || link.up || probe_worker_slots[1].attempted)goto done;
        probe_worker_selected=&probe_worker_slots[1];
        probe_worker.connection_mode=true;
    }
    probe_worker.attempted=true;probe_worker.supervisor=id;
    probe_worker.prepared=scheduler_spawn("net-probe",prepared_net_worker,&probe_worker);
    ok=probe_worker.prepared;
    if(!ok)probe_worker.failed=true;
 done:
    probe_worker_unlock(f);return ok;
}

bool net_probe_worker_prepared(void) {
    uint64_t f=probe_worker_lock();bool ok=scheduler_current_thread_id()==probe_worker.supervisor &&
        probe_worker.prepared && probe_worker.thread && probe_worker.parked &&
        probe_worker.parked_queue.waiters==1 && !probe_worker.active && !probe_worker.ever_active && !probe_worker.handoff_started && !probe_worker.stop_requested && !probe_worker.finished && !probe_worker.failed;
    probe_worker_unlock(f);return ok;
}
bool net_probe_worker_handoff(struct net_bounded_probe *p) {
    uint64_t f=probe_worker_lock();bool ok=false;
    if(!net_probe_worker_prepared() || !p || !p->identity || p->identity!=(uintptr_t)p || p->closed ||
       p->busy || !probe_worker_table_empty() || !net_bounded_probe_current(p))goto done;
    if(p->connection_scope){
        if(!probe_worker.connection_mode || !bounded_connection.active || bounded_connection.failed ||
           bounded_connection.scope_identity!=(uintptr_t)p || bounded_connection.epoch!=p->epoch)goto done;
        probe_worker.connection_scope=(uintptr_t)p;
    }else if(probe_worker.connection_mode)goto done;
    probe_worker.source=p->source;probe_worker.io=p->io;probe_worker.guard=p->io_guard;
    probe_worker.station=p->station;copy_bytes(probe_worker.mac,p->mac,6);
    probe_worker.epoch=p->epoch;probe_worker.start_us=p->start_us;probe_worker.start_tick=p->start_tick;
    probe_worker.last_us=p->last_us;probe_worker.last_tick=p->last_tick;
    probe_worker.deadline_us=p->deadline_us;probe_worker.polls=p->polls;
    /* Original bootstrap is terminal BEFORE the worker can run or IRQs enable
     * its maintenance. Never reset the original deadline or aggregate polls. */
    probe_worker.handoff_started=true;
    if(!net_bounded_probe_finish(p)) {probe_worker_fail();goto done;}
    probe_worker.ever_active=probe_worker.active=true;probe_worker.parked=false;worker_started=true;
    ok=probe_worker_guard();
    scheduler_wake_all(&probe_worker.parked_queue);
done:
    probe_worker_unlock(f);return ok;
}
bool net_probe_worker_current(void) {
    uint64_t f=probe_worker_lock();bool ok=scheduler_current_thread_id()==probe_worker.supervisor && probe_worker_guard();
    probe_worker_unlock(f);return ok;
}
bool net_probe_worker_empty(void) {
    uint64_t f=probe_worker_lock();bool ok=scheduler_current_thread_id()==probe_worker.supervisor &&
        !probe_worker.busy && probe_worker_guard() && probe_worker_table_empty();
    probe_worker_unlock(f);return ok;
}
bool net_probe_worker_stop(void) {
    uint64_t f=probe_worker_lock();bool ok=false;
    if(scheduler_current_thread_id()!=probe_worker.supervisor || !probe_worker.prepared || !probe_worker.thread ||
       probe_worker.busy || probe_worker.poll_busy || probe_worker.checking || probe_worker.finished ||
       (!probe_worker.handoff_started && (!probe_worker.parked || probe_worker.parked_queue.waiters!=1)))goto done;
    probe_worker.handoff_started=true; /* Terminal cancellation also seals unused admission. */
    probe_worker.stop_requested=true;probe_worker.active=false;worker_started=false;
    scheduler_wake_all(&rx_wait_queue);ok=true;
done:
    probe_worker_unlock(f);return ok;
}
bool net_probe_worker_snapshot(struct net_probe_worker_info *out) {
    uint64_t f=probe_worker_lock();bool ok=false;
    if(!out || scheduler_current_thread_id()!=probe_worker.supervisor || !probe_worker.attempted)goto done;
    *out=(struct net_probe_worker_info){.prepared=probe_worker.prepared,.parked=probe_worker.parked,
        .active=probe_worker.active,.handoff_started=probe_worker.handoff_started,.ever_active=probe_worker.ever_active,
        .busy=probe_worker.busy,.poll_busy=probe_worker.poll_busy,.checking=probe_worker.checking,
        .stop_requested=probe_worker.stop_requested,.finished=probe_worker.finished,.failed=probe_worker.failed,
        .parked_waiters=probe_worker.parked_queue.waiters,.worker_identity=probe_worker.thread,
        .supervisor_identity=probe_worker.supervisor,.start_us=probe_worker.start_us,.last_us=probe_worker.last_us,
        .deadline_us=probe_worker.deadline_us,.start_tick=probe_worker.start_tick,.last_tick=probe_worker.last_tick,
        .polls=probe_worker.polls,.turns=probe_worker.turns};
    ok=true;
 done:
    probe_worker_unlock(f);return ok;
}
bool net_probe_worker_finish(void) {
    uint64_t f=probe_worker_lock();bool ok=false;
    if(scheduler_current_thread_id()!=probe_worker.supervisor || !probe_worker.stop_requested || probe_worker.active ||
       probe_worker.busy || probe_worker.poll_busy || !probe_worker.parked || probe_worker.parked_queue.waiters!=1 ||
       probe_worker.checking || probe_worker.finished || !probe_worker_table_empty())goto done;
    /* Private blocked thread's condition borrows only permanent static flags.
     * No provider/process/key callback remains on its parked continuation. */
    probe_worker.source=NULL;probe_worker.station=NULL;
    bounded_probe_scrub(&probe_worker.io,sizeof probe_worker.io);bounded_probe_scrub(&probe_worker.guard,sizeof probe_worker.guard);
    bounded_probe_scrub(probe_worker.mac,sizeof probe_worker.mac);probe_worker.finished=true;
    ok=!probe_worker.failed;
done:
    probe_worker_unlock(f);return ok;
}

/* The HTTP supervisor calls this only after retiring its child and finishing
 * the transferred worker, while its original external provider guard is still
 * live. No worker/transport callbacks run during this CPU0 transaction. */
bool net_probe_worker_disconnect(struct net_bounded_probe *p) {
    uint64_t f=probe_worker_lock();bool ok=false;
    if(!p || p->identity!=(uintptr_t)p || !p->closed || p->failed || p->busy || p->checking ||
       !p->connection_scope || p->disconnected || !p->epoch || p->epoch!=p->epoch_guard ||
       scheduler_current_thread_id()!=probe_worker.supervisor || !probe_worker.connection_mode ||
       probe_worker.connection_scope!=(uintptr_t)p || probe_worker.epoch!=p->epoch ||
       !probe_worker.finished || !probe_worker.stop_requested || !probe_worker.ever_active ||
       probe_worker.failed || probe_worker.disconnected || !probe_worker.parked ||
       probe_worker.parked_queue.waiters!=1 || probe_worker.active || probe_worker.busy ||
       probe_worker.poll_busy || probe_worker.checking || probe_worker.source || probe_worker.station ||
       worker_started || !initialized || !net_probe_quiet || !probe_worker_table_empty() ||
       !bounded_connection.started || !bounded_connection.active || bounded_connection.failed ||
       bounded_connection.disconnecting || bounded_connection.scope_identity!=(uintptr_t)p ||
       bounded_connection.epoch!=p->epoch || !bounded_connection_adapter())goto done;
    bounded_connection_deconfigure();
    p->disconnected=probe_worker.disconnected=true;ok=true;
 done:
    probe_worker_unlock(f);return ok;
}

static bool bounded_abort_worker_ready(void) {
    const struct net_bounded_probe_io empty={0};
    return scheduler_current_thread_id()==probe_worker.supervisor && probe_worker.connection_mode &&
        probe_worker.prepared && probe_worker.finished && probe_worker.stop_requested &&
        !probe_worker.ever_active && !probe_worker.active && !probe_worker.busy && !probe_worker.poll_busy &&
        !probe_worker.checking && !probe_worker.failed && !probe_worker.disconnected && !probe_worker.connection_scope &&
        probe_worker.parked && probe_worker.parked_queue.waiters==1 && !probe_worker.source && !probe_worker.station &&
        bounded_io_same(&probe_worker.io,&empty) && bounded_io_same(&probe_worker.guard,&empty) &&
        !worker_started && initialized && net_probe_quiet;
}
static bool bounded_abort_binding(const struct net_bounded_probe *p,
    const struct net_bounded_probe_io *original,const struct net_bounded_probe_io *guard,
    uint64_t epoch,uint64_t deadline) {
    /* Check address identity before dereferencing the mutable source. The
     * caller supplies its independently retained original static IO address. */
    return p->identity==(uintptr_t)p && p->source==original && p->busy && p->checking &&
        p->failed && p->protocol_failed && !p->closed && !p->disconnected && p->connection_scope &&
        p->epoch==epoch && p->epoch_guard==epoch && p->deadline_us==deadline && p->deadline_guard==deadline &&
        bounded_io_same(&p->io,guard) && bounded_io_same(&p->io_guard,guard) && bounded_io_same(original,guard) &&
        bounded_connection.started && bounded_connection.active && !bounded_connection.failed &&
        !bounded_connection.disconnecting && bounded_connection.scope_identity==(uintptr_t)p && bounded_connection.epoch==epoch &&
        bounded_abort_worker_ready();
}
bool net_probe_worker_abort_connection(struct net_bounded_probe *p,
    const struct net_bounded_probe_io *original,uint64_t epoch,uint64_t deadline) {
    uint64_t f=probe_worker_lock();bool ok=false;
    if(!p || p->identity!=(uintptr_t)p || !bounded_connection.started || !bounded_connection.active ||
       bounded_connection.scope_identity!=(uintptr_t)p || bounded_connection.epoch!=epoch)goto done;
    if(!p || !original || !epoch || p->identity!=(uintptr_t)p || p->source!=original ||
       p->busy || p->checking || !p->failed || !p->protocol_failed || p->closed || p->disconnected ||
       !p->connection_scope || p->epoch!=epoch || p->epoch_guard!=epoch ||
       p->deadline_us!=deadline || p->deadline_guard!=deadline ||
       scheduler_current_thread_id()!=probe_worker.supervisor || !probe_worker.connection_mode ||
       !probe_worker.prepared || !probe_worker.finished || !probe_worker.stop_requested ||
       probe_worker.ever_active || probe_worker.active || probe_worker.busy || probe_worker.poll_busy ||
       probe_worker.checking || probe_worker.failed || probe_worker.disconnected || probe_worker.connection_scope ||
       !probe_worker.parked || probe_worker.parked_queue.waiters!=1 || probe_worker.source || probe_worker.station ||
       worker_started || !initialized || !net_probe_quiet || !probe_worker_table_empty())goto done;
    const struct net_bounded_probe_io guard=*original;
    const uint64_t start_us=p->start_us,start_tick=p->start_tick,last_us=p->last_us,last_tick=p->last_tick,polls=p->polls;
    if(!guard.context || !guard.current || !guard.retry_ready)goto done;
    p->busy=p->checking=true;
    struct net_device_link link={0};
    if(!bounded_abort_binding(p,original,&guard,epoch,deadline) ||
       !guard.current(guard.context,epoch) || !bounded_abort_binding(p,original,&guard,epoch,deadline) ||
       !net_device_link(&link) || !link.up || !bounded_abort_binding(p,original,&guard,epoch,deadline) ||
       !bounded_connection_adapter() || !p->station || p->station!=local_mac || net_device_mac()!=p->station)goto failed;
    for(unsigned i=0;i<6;i++)if(p->mac[i]!=p->station[i])goto failed;
    if(!guard.current(guard.context,epoch) || !bounded_abort_binding(p,original,&guard,epoch,deadline) ||
       !bounded_connection_adapter() || !p->station || p->station!=local_mac || net_device_mac()!=p->station ||
       !probe_worker_table_empty() || process_should_exit_current())goto failed;
    for(unsigned i=0;i<6;i++)if(p->mac[i]!=p->station[i])goto failed;
    if(p->start_us!=start_us || p->start_tick!=start_tick || p->last_us!=last_us || p->last_tick!=last_tick || p->polls!=polls)goto failed;
    uint64_t us=timer_monotonic_us(),tick=timer_ticks();
    if(us<p->last_us || us<p->start_us || us>=deadline || tick<p->last_tick || tick-p->start_tick>=1500 || p->polls>=150000u)goto failed;
    p->last_us=us;p->last_tick=tick;
    /* No callback follows the final guard/clock/table checks. Close only
     * software references; failed history and all native DMA/keys remain. */
    bounded_connection_deconfigure();bounded_connection.failed=true;
    p->closed=p->disconnected=true;p->busy=p->checking=false;
    bounded_probe_scrub(&p->io,sizeof p->io);bounded_probe_scrub(&p->io_guard,sizeof p->io_guard);
    bounded_probe_scrub(p->mac,sizeof p->mac);p->source=NULL;p->station=NULL;
    probe_worker.disconnected=true;ok=true;goto done;
 failed:
    p->busy=p->checking=false;bounded_connection.failed=true;bounded_probe_fail(p);
 done:
    /* A refused original live scope cannot regain cleanup permission by
     * restoring the bad field later. Foreign/stale scopes cannot fuse it. */
    if(!ok && p && p->identity==(uintptr_t)p && bounded_connection.active &&
       bounded_connection.scope_identity==(uintptr_t)p){bounded_connection.failed=true;bounded_probe_fail(p);}
    probe_worker_unlock(f);return ok;
}

static bool bounded_probe_alias(const struct net_bounded_probe *p,const void *out,size_t size) {
    uintptr_t a=(uintptr_t)p,b=(uintptr_t)out;
    return a<=b?b-a<sizeof *p:a-b<size;
}

static bool bounded_resolve_mac(struct net_bounded_probe *p,uint32_t ip,uint8_t mac[6],unsigned *polls,
    unsigned limit,struct net_dns_observation *dns) {
    uint8_t found[6]={0};bool ok=false;
    if (!bounded_probe_check(p)) goto done;
    if (arp_cache_lookup(ip,found)) {
        if (!bounded_probe_check(p)) goto done;
        if(dns)dns->arp_cached=true;
        copy_bytes(mac,found,6);ok=true;goto done;
    }
    uint64_t tick=p->last_tick,us=p->last_us;
    if (!bounded_probe_check(p)) goto done;
    bool queued=send_arp_request(ip);
    if(dns)dns->arp_queued=queued;
    if(!queued) {
        if(dns)dns->end_reason=NET_DNS_ARP_SEND_FAILED;
        goto failed;
    }
    if(!bounded_probe_check(p))goto done;
    for (unsigned i=0;i<10000u;i++) {
        if (!bounded_probe_check(p)) goto done;
        if (p->last_tick-tick>=100 || p->last_us-us>=1000000u) break;
        if (arp_cache_lookup(ip,found)) {
            if (!bounded_probe_check(p)) goto done;
            copy_bytes(mac,found,6);p->arp_resolutions++;ok=true;goto done;
        }
        if (!bounded_probe_progress(p,polls,limit)) goto done;
    }
    if(dns) {
        dns->end_reason=NET_DNS_ARP_WAIT_LIMIT;
        if(p->connection_scope && !probe_worker.attempted)goto done;
    }
failed:
    bounded_probe_fail(p);
done:
    bounded_probe_scrub(found,sizeof found);return ok;
}

int64_t net_prepare_route_bounded(struct net_bounded_probe *p,uint32_t remote_ip) {
    if(!bounded_probe_enter(p))return -1;
    uint8_t mac[6]={0};unsigned polls=0;int64_t result=-1;
    if(remote_ip && bounded_resolve_mac(p,route_next_hop(remote_ip),mac,&polls,10000u,NULL) && bounded_probe_check(p))result=0;
    bounded_probe_scrub(mac,sizeof mac);if(result<0)bounded_probe_fail(p);p->busy=false;return result;
}

/* A masked-IRQ USB owner can read the reference clock while retaining the
 * transport. Allow bursts within each millisecond, keeping the two-second
 * exchange below the enclosing probe's aggregate poll budget. */
static bool bounded_dhcp_wait_for_window(struct net_bounded_probe *p,uint64_t start_us,uint64_t window) {
    uint64_t previous=p->last_us;
    for (unsigned sample=0;sample<DHCP_CLOCK_SAMPLE_LIMIT;sample++) {
        uint64_t now=timer_monotonic_us();
        if (now<previous) return bounded_probe_fail(p);
        if ((now-start_us)/DHCP_POLL_WINDOW_US>window) return true;
        previous=now;
        bounded_probe_relax();
    }
    return false;
}

enum dhcp_policy { DHCP_PROBE, DHCP_PACED, DHCP_PACED_RETRY, DHCP_DESKTOP, DHCP_WIRELESS };

static int64_t net_dhcp_request_bounded_mode(struct net_bounded_probe *p, enum dhcp_policy policy,
    bool (*request_settled)(void *,uint64_t)) {
    bool paced=policy==DHCP_PACED || policy==DHCP_PACED_RETRY;
    bool wireless=policy==DHCP_WIRELESS;
    if (paced && (!p || !p->connection_scope)) return -1;
    if (!bounded_probe_enter(p)) return -1;
    int64_t result=-1;bool started=false,retried=false;unsigned polls=0;
    uint64_t request_at=0,window=0;
    unsigned window_polls=0;
    bool request_observed=false;
    struct net_dhcp_observation *o=&p->dhcp_observation;
    clear_bytes((uint8_t *)o,sizeof *o);o->version=1;o->end_reason=NET_DHCP_GUARD_FAILED;
    clear_bytes((uint8_t *)&p->dhcp_identity,sizeof p->dhcp_identity);p->dhcp_identity.version=1;
    uint64_t tick=p->last_tick,us=p->last_us;
    struct dhcp_bounded_wait wait={.owner=p,.started_us=us,
        .limit_us=wireless?DHCP_WIRELESS_WAIT_US:DHCP_BOUNDED_WAIT_US,
        .allow_nak=wireless || request_settled!=NULL};
    uint64_t last_send=us,backoff=DHCP_DISCOVER_RETRY_US,resumed=us;
    if (dhcp_in_progress || dhcp_retry_active) {o->end_reason=NET_DHCP_BUSY;goto done;}
    dhcp_retry_active=dhcp_in_progress=started=true;o->started=1;
    ipv4_lease=(struct ipv4_lease){0};dhcp_request_us=us;
    dhcp_bounded=&wait;
    dhcp_identity_owner=p;
    dhcp_xid+=0x1021u;if (!dhcp_xid) dhcp_xid=0x73727672u;
    uint32_t xid=dhcp_xid;
    dhcp_configured=dhcp_have_offer=dhcp_request_sent=false;
    dhcp_retry_source_ip=dhcp_retry_relay_ip=0;
    clear_bytes(dhcp_offered_ip_bytes,4);clear_bytes(dhcp_server_ip_bytes,4);
    clear_bytes(dhcp_router_ip_bytes,4);clear_bytes(dhcp_dns_ip_bytes,4);
    if (!bounded_probe_check(p)) goto done;
    o->discovers++;
    bool queued=send_dhcp_message(DHCP_DISCOVER,0,0);o->discover_queued+=queued;
    if (!queued) {o->end_reason=NET_DHCP_SEND_FAILED;goto done;}
    if (!bounded_probe_check(p)) goto done;
    for (;;) {
        if (!bounded_probe_check(p) || dhcp_xid!=xid) goto done;
        uint64_t elapsed=p->last_us-us;
        if (elapsed>=wait.limit_us) {o->end_reason=NET_DHCP_TIME_LIMIT;goto done;}
        if (dhcp_configured) {if (dhcp_have_offer && dhcp_request_sent) result=(int64_t)local_ip;goto done;}
        uint64_t current_window=elapsed/DHCP_POLL_WINDOW_US;
        if (current_window!=window) {window=current_window;window_polls=0;}
        if (window_polls==DHCP_POLLS_PER_WINDOW) {
            if (bounded_dhcp_wait_for_window(p,us,window)) continue;
            if (!p->failed) o->end_reason=NET_DHCP_POLL_LIMIT;
            goto done;
        }
        window_polls++;
        if (!bounded_probe_progress(p,&polls,UINT32_MAX) || dhcp_xid!=xid) goto done;
        if (wait.nak) {o->end_reason=NET_DHCP_NAK;goto done;}
        /* Receive admission checks the clock at delivery. A valid ACK can
         * already be committed when the poll returns across the deadline. */
        if (dhcp_configured) {if (dhcp_have_offer && dhcp_request_sent) result=(int64_t)local_ip;goto done;}
        if (p->last_us-us>=wait.limit_us) {o->end_reason=NET_DHCP_TIME_LIMIT;goto done;}
        if (dhcp_have_offer && !dhcp_request_sent) {o->end_reason=NET_DHCP_REQUEST_FAILED;goto done;}
        if (request_settled && dhcp_request_sent && !o->request_retries) {
            if (!request_observed) {request_at=p->last_us;request_observed=true;}
            if (p->last_us-request_at>=DHCP_CONNECTION_REQUEST_RETRY_US) {
                bool settled=request_settled(p->io.context,p->epoch);
                if (!bounded_probe_check(p) || dhcp_xid!=xid) goto done;
                if (p->last_us-us>=wait.limit_us) {
                    o->end_reason=NET_DHCP_TIME_LIMIT;goto done;
                }
                if (settled && dhcp_have_offer && dhcp_request_sent && !dhcp_configured && !wait.nak) {
                    o->requests++;
                    queued=send_dhcp_message(DHCP_REQUEST,dhcp_offered_ip_bytes,dhcp_server_ip_bytes);
                    o->request_queued+=queued;
                    if (!queued) {o->end_reason=NET_DHCP_RETRY_FAILED;goto done;}
                    o->request_retries++;
                    if (!bounded_probe_check(p)) goto done;
                }
            }
        }
        bool awaiting_offer = !dhcp_have_offer && !dhcp_request_sent;
        bool awaiting_ack = (wireless || policy==DHCP_PACED_RETRY) && dhcp_have_offer && dhcp_request_sent;
        /* A Request starts its own retry clock. Keep the XID, selected
         * server and absolute receive deadline across both phases. */
        if (wireless && awaiting_ack && !request_observed) {
            request_observed=true;
            last_send=p->last_us;
            backoff=DHCP_DISCOVER_RETRY_US;
        }
        bool retry_due=wireless ?
            p->last_us-last_send>=backoff && (awaiting_ack?o->requests<3:o->discovers<4) :
            !retried && p->last_us-us>=DHCP_DISCOVER_RETRY_US;
        if (retry_due && (awaiting_offer || awaiting_ack)) {
            if (!bounded_probe_table(p) || !p->io.retry_ready(p->io.context,p->epoch) || !bounded_probe_check(p)) {o->end_reason=NET_DHCP_RETRY_FAILED;goto done;}
            if (p->last_us-us>=wait.limit_us) {o->end_reason=NET_DHCP_TIME_LIMIT;goto done;}
            if (dhcp_configured || dhcp_have_offer != awaiting_ack || dhcp_request_sent != awaiting_ack) continue;
            retried=true;
            last_send=p->last_us;
            backoff*=2;
            if (awaiting_ack) {
                o->requests++;
                queued=send_dhcp_message(DHCP_REQUEST,dhcp_offered_ip_bytes,dhcp_server_ip_bytes);
                o->request_queued+=queued;
                if (wireless && queued) o->request_retries++;
            } else {
                o->discovers++;
                queued=send_dhcp_message(DHCP_DISCOVER,0,0);
                o->discover_queued+=queued;
            }
            if (!queued) {o->end_reason=NET_DHCP_SEND_FAILED;goto done;}
            if (!bounded_probe_check(p)) goto done;
            p->dhcp_retries++;
        }
        /* The wireless bootstrap runs before the RX worker starts.
         * Sleep only between complete polls. Recheck the owner, XID and
         * absolute deadline at the top of the loop on every wake. */
        if (paced) net_wait_tick();
        else if (wireless && p->last_us-resumed>=2000) {
            net_wait_tick();
            resumed=timer_monotonic_us();
        }
    }
done:
    if (started) {
        dhcp_bounded=NULL;dhcp_identity_owner=NULL;dhcp_in_progress=dhcp_retry_active=false;
        if (result<0) dhcp_configured=false;
    }
    if (result<0) bounded_probe_protocol_fail(p);
    else if (!bounded_probe_check(p)) {result=-1;dhcp_configured=false;}
    o->success=result>=0;o->finished=1;
    if(o->success)o->end_reason=NET_DHCP_SUCCESS;
    if(started){o->have_offer=dhcp_have_offer;o->request_sent=dhcp_request_sent;o->configured=dhcp_configured;}
    o->polls=polls;o->elapsed_us=p->last_us-us;o->elapsed_ticks=p->last_tick-tick;
    p->busy=false;return result;
}

int64_t net_dhcp_request_bounded(struct net_bounded_probe *p) {
    return net_dhcp_request_bounded_mode(p, DHCP_PROBE, NULL);
}

int64_t net_dhcp_request_bounded_paced(struct net_bounded_probe *p) {
    return net_dhcp_request_bounded_mode(p, DHCP_PACED, NULL);
}

int64_t net_dhcp_request_bounded_paced_retry_request(struct net_bounded_probe *p) {
    return net_dhcp_request_bounded_mode(p, DHCP_PACED_RETRY, NULL);
}

int64_t net_dhcp_request_wireless(struct net_bounded_probe *p) {
    if (!p || !p->connection_scope || bounded_connection.scope_identity!=(uintptr_t)p ||
        bounded_connection.resident)return -1;
    return net_dhcp_request_bounded_mode(p,DHCP_WIRELESS,NULL);
}

int64_t net_dhcp_request_connection(struct net_bounded_probe *p,
    bool (*request_settled)(void *,uint64_t)) {
    if (!p || !request_settled || !p->connection_scope ||
        bounded_connection.scope_identity!=(uintptr_t)p || bounded_connection.resident)return -1;
    return net_dhcp_request_bounded_mode(p,DHCP_DESKTOP,request_settled);
}

int64_t net_dns_resolve_bounded(struct net_bounded_probe *p,const char *name,uint32_t *ip_out) {
    if(p && p->identity==(uintptr_t)p && !p->closed && !p->busy)
        p->dns_observation=(struct net_dns_observation){.end_reason=NET_DNS_GUARD_FAILED};
    if (!bounded_probe_enter(p)) return -1;
    int64_t result=-1;bool started=false;unsigned polls=0;uint8_t mac[6]={0};
    struct net_dns_observation *o=&p->dns_observation;
    o->end_reason=NET_DNS_ARGUMENT;
    if (!name || !ip_out || bounded_probe_alias(p,ip_out,sizeof *ip_out) || dns_query_active) goto done;
    size_t size=0;while (size<sizeof dns_question_name-1 && name[size]) size++;
    if (!size || size==sizeof dns_question_name-1) goto done;
    copy_bytes((uint8_t *)dns_question_name,(const uint8_t *)name,size+1);
    dns_query_active=started=true;dns_server_ip=configured_dns_server();
    uint32_t next_hop=route_next_hop(dns_server_ip);
    o->via_gateway=next_hop!=dns_server_ip;
    if(!next_hop){o->end_reason=NET_DNS_NO_ROUTE;goto done;}
    o->end_reason=NET_DNS_GUARD_FAILED;
    bool resolved=bounded_resolve_mac(p,next_hop,mac,&polls,40000u,o);
    o->arp_polls=polls;
    if(!resolved)goto done;
    for (unsigned attempt=0;attempt<DNS_RETRIES;attempt++) {
        if (!bounded_probe_check(p)) goto done;
        dns_query_id++;if (!dns_query_id) dns_query_id=0x7372;
        dns_answer_ip=0;dns_answer_ready=dns_response_done=false;dns_waiting=true;
        uint64_t tick=p->last_tick,us=p->last_us;
        if (!bounded_probe_check(p)) goto done;
        if(!send_dns_query(dns_server_ip,mac,dns_question_name,dns_query_id)) {
            o->end_reason=NET_DNS_QUERY_SEND_FAILED;goto done;
        }
        if(!bounded_probe_check(p))goto done;
        p->dns_queries++;
        bool expired=false;
        for (unsigned i=0;i<10000u;i++) {
            if (!bounded_probe_check(p)) goto done;
            if (p->last_tick-tick>=100 || p->last_us-us>=1000000u) {expired=true;break;}
            if (dns_answer_ready) {
                uint32_t answer=dns_answer_ip;
                if (!bounded_probe_check(p)) goto done;
                *ip_out=answer;o->end_reason=NET_DNS_ANSWER;result=0;goto done;
            }
            if (dns_response_done) {expired=true;break;}
            if (!bounded_probe_progress(p,&polls,40000u)) goto done;
        }
        dns_waiting=false;
        if (!expired) break; /* Frozen-clock phase cap is terminal. */
    }
    o->end_reason=NET_DNS_QUERY_WAIT_LIMIT;
done:
    o->query_polls=polls-o->arp_polls;
    if (started) {
        dns_waiting=dns_query_active=dns_answer_ready=dns_response_done=false;
        dns_server_ip=dns_answer_ip=0;bounded_probe_scrub(dns_question_name,sizeof dns_question_name);
    }
    bounded_probe_scrub(mac,sizeof mac);
    if (result<0) bounded_probe_protocol_fail(p);
    p->busy=false;return result;
}

static int http_probe_status(const uint8_t *bytes,size_t length) {
    if(length<14)return 0;
    static const uint8_t prefix[]="HTTP/1.";
    for(unsigned i=0;i<sizeof prefix-1;i++)if(bytes[i]!=prefix[i])return -1;
    if((bytes[7]!='0' && bytes[7]!='1') || bytes[8]!=' ' || bytes[9]<'2' || bytes[9]>'5' ||
       bytes[10]<'0' || bytes[10]>'9' || bytes[11]<'0' || bytes[11]>'9' ||
       (bytes[12]!=' ' && bytes[12]!='\r'))return -1;
    for(size_t i=12;i+3<length;i++)
        if(bytes[i]=='\r' && bytes[i+1]=='\n' && bytes[i+2]=='\r' && bytes[i+3]=='\n')
            return 100*(bytes[9]-'0')+10*(bytes[10]-'0')+(bytes[11]-'0');
    return 0;
}

/* A resident client borrows the closed bootstrap identity. It cannot
 * re-enter the old provider callbacks or turn a failed request into a
 * second connection. The normal worker is the only RX poller. */
static bool http_worker_current(struct net_bounded_probe *p,const struct net_bounded_probe_io *io) {
    if(!p || p->identity!=(uintptr_t)p || !p->closed || !p->connection_scope ||
       p->failed || p->disconnected || !bounded_connection.active || !bounded_connection.resident ||
       bounded_connection.failed || bounded_connection.scope_identity!=(uintptr_t)p ||
       p->epoch!=bounded_connection.epoch || p->epoch_guard!=p->epoch ||
       p->deadline_us!=p->deadline_guard || !worker_started || !normal_worker_connection ||
       !bounded_connection_adapter() || !io->context || io->context!=bounded_connection.provider.context ||
       !io->current || !io->retry_ready || !io->current(io->context,p->epoch) ||
       process_should_exit_current())return false;
    uint64_t now=timer_monotonic_us(),tick=timer_ticks();
    if(now<p->last_us || tick<p->last_tick)return false;
#ifdef SRVROS_AIR71_ENDURANCE
    /* Only the private resident HTTP worker has two extra 28 s waits.
     * The sealed DHCP/DNS probe and all per-request limits stay intact. */
    if(now>=dhcp_after(p->deadline_us,56000000ull) || tick-p->start_tick>=7100 ||
       ipv4_lease.epoch!=p->epoch || lease_unusable() || now>=ipv4_lease.renew)return false;
#else
    if(now>=p->deadline_us || tick-p->start_tick>=1500)return false;
#endif
    p->last_us=now;
    p->last_tick=tick;
    return true;
}

static bool http_current(struct net_bounded_probe *p,const struct net_bounded_probe_io *io) {
    if(!io)return bounded_probe_check(p);
    if(p->http_observation.end_reason==NET_HTTP_GUARD_FAILED)return false;
    if(http_worker_current(p,io))return true;
    p->http_observation.end_reason=NET_HTTP_GUARD_FAILED;
    return false;
}

static bool http_progress(struct net_bounded_probe *p,const struct net_bounded_probe_io *io,unsigned *polls) {
    if(!io)return bounded_probe_progress(p,polls,40000);
    /* A received segment may itself have queued an ACK. Yield through
     * its release before allowing the next send on a single-slot NIC. */
    uint64_t start=p->last_us;
    do {
        if(++*polls>40000)break;
        net_wait_tick();
        if(!http_current(p,io))return false;
        if(io->retry_ready(io->context,p->epoch))return true;
    } while(p->last_us-start<250000);
    p->http_observation.end_reason=NET_HTTP_GUARD_FAILED;
    return false;
}

static int64_t http_status(struct net_bounded_probe *p,uint32_t remote_ip,
                           const struct net_bounded_probe_io *io) {
    static const uint8_t request[]=NET_HTTP_PROBE_REQUEST;
    if(io) {
        if(!http_worker_current(p,io) || p->busy || p->http_observation.end_reason!=NET_HTTP_NOT_STARTED ||
           !io->retry_ready(io->context,p->epoch))return -1;
        p->busy=true;
    } else if(!bounded_probe_enter(p))return -1;
    struct net_http_observation *o=&p->http_observation;
    *o=(struct net_http_observation){.end_reason=NET_HTTP_SETUP_FAILED};
    struct tcp_connection *c=NULL;
    unsigned polls=0;
    uint8_t mac[6]={0};
    int status=-1;
    if(p->connection_scope && (probe_worker.attempted ||
       !p->dhcp_observation.success || p->dns_observation.end_reason!=NET_DNS_ANSWER))goto done;
    if(!remote_ip || !dhcp_configured || !probe_worker_table_empty())goto done;
    if(io) {
        if(!arp_cache_lookup(route_next_hop(remote_ip),mac))goto done;
    } else if(worker_started || !bounded_resolve_mac(p,route_next_hop(remote_ip),mac,&polls,10000u,NULL))goto done;
    c=alloc_client_connection_owned(remote_ip,80,mac,NULL,true);
    if(!c || !send_tcp_segment(c,c->local_port,TCP_SYN,NULL,0))goto done;
    uint64_t start=p->last_us;
    unsigned before=polls;
    while(c->state==TCP_STATE_SYN_SENT && !c->reset && p->last_us-start<2000000u) {
        if(!http_progress(p,io,&polls))break;
    }
    o->syn_polls=polls-before;
    if(!http_current(p,io))goto done;
    if(c->state!=TCP_STATE_ESTABLISHED || c->reset) {
        o->end_reason=c->state==TCP_STATE_SYN_SENT && !c->reset?NET_HTTP_SYN_TIMEOUT:NET_HTTP_PEER_FAILED;
        goto done;
    }
    if(!send_tcp_segment(c,c->local_port,TCP_ACK|TCP_PSH,request,sizeof request-1))goto done;
    start=p->last_us;
    before=polls;
    o->end_reason=NET_HTTP_RESPONSE_TIMEOUT;
    while(http_current(p,io)) {
        if(c->reset) {o->end_reason=NET_HTTP_PEER_FAILED;break;}
        int received=http_probe_status((const uint8_t *)c->rx_data,c->rx_length);
        if(received) {
            status=received;
            o->end_reason=status>=200?NET_HTTP_ANSWER:NET_HTTP_PEER_FAILED;
            break;
        }
        if(c->peer_closed || c->rx_length>=TCP_RX_WINDOW) {o->end_reason=NET_HTTP_PEER_FAILED;break;}
        if(p->last_us-start>=3000000u || !http_progress(p,io,&polls))break;
    }
    o->response_polls=polls-before;
done:
    if(c) {
        /* This private probe consumes only the headers. Terminate any
         * established connection before dropping the slot and its body. */
        if(tcp_state_can_read(c->state) && !c->reset && !p->failed &&
           o->end_reason!=NET_HTTP_GUARD_FAILED) {
            if(!send_tcp_segment(c,c->local_port,TCP_RST|TCP_ACK,NULL,0) ||
               (io && !http_progress(p,io,&polls)))status=-1;
        }
        close_connection(c);
    }
    bounded_probe_scrub(mac,sizeof mac);
    if(p->failed)o->end_reason=NET_HTTP_GUARD_FAILED;
    if(!io && status<200)bounded_probe_protocol_fail(p);
    p->busy=false;
    return status>=200?status:-1;
}

int64_t net_http_status_bounded(struct net_bounded_probe *p,uint32_t remote_ip) {
    return http_status(p,remote_ip,NULL);
}

int64_t net_http_status_worker(struct net_bounded_probe *p,uint32_t remote_ip,
                               const struct net_bounded_probe_io *io) {
    if(!io)return -1;
    struct net_bounded_probe_io local=*io;
    return http_status(p,remote_ip,&local);
}

int64_t net_http_series_worker(struct net_bounded_probe *p,uint32_t ip,
    const struct net_bounded_probe_io *io,bool (*between)(unsigned,int64_t)) {
    if(!io || !between)return -1;
    struct net_bounded_probe_io local=*io;
    for(unsigned completed=1;;completed++) {
        int64_t status=http_status(p,ip,&local);
        if(status<200 || status>=400 || completed==NET_HTTP_SERIES_COUNT)return status;
        /* Keep the original epoch, clock limits and DNS result. Only
         * rearm the HTTP observation after the private slot and its
         * final TX have retired, on both sides of the scheduler wait. */
        if(p->http_observation.end_reason!=NET_HTTP_ANSWER || !probe_worker_table_empty() ||
           !http_worker_current(p,&local) || !local.retry_ready(local.context,p->epoch) ||
           !between(completed,status) || !http_worker_current(p,&local) || p->busy ||
           p->http_observation.end_reason!=NET_HTTP_ANSWER || !probe_worker_table_empty() ||
           !local.retry_ready(local.context,p->epoch))return -1;
        p->http_observation=(struct net_http_observation){0};
    }
}

int64_t net_ping_bounded(struct net_bounded_probe *p,uint32_t remote_ip,uint16_t sequence,uint64_t *elapsed_ticks_out) {
    if (!bounded_probe_enter(p)) return -1;
    int64_t result=-1;bool started=false;unsigned polls=0;uint8_t mac[6]={0};
    if (!remote_ip || icmp_ping_waiting || icmp_bounded_owner ||
        (elapsed_ticks_out && bounded_probe_alias(p,elapsed_ticks_out,sizeof *elapsed_ticks_out))) goto done;
    icmp_bounded_owner=p;started=true;icmp_ping_waiting=icmp_ping_reply=false;
    icmp_ping_ip=remote_ip;icmp_ping_sequence=sequence;
    if (!bounded_resolve_mac(p,route_next_hop(remote_ip),mac,&polls,20000u,NULL)) goto done;
    uint64_t tick=p->last_tick,us=p->last_us;
    icmp_ping_start_tick=tick;icmp_ping_waiting=true;
    if (!bounded_probe_check(p) || !send_icmp_echo_with_mac(remote_ip,sequence,mac) || !bounded_probe_check(p)) goto done;
    p->pings_sent++;
    for (unsigned i=0;i<10000u;i++) {
        if (!bounded_probe_check(p) || p->last_tick-tick>=100 || p->last_us-us>=1000000u) goto done;
        if (icmp_ping_reply) {
            if (!bounded_probe_check(p)) goto done;
            if (elapsed_ticks_out) *elapsed_ticks_out=p->last_tick-tick;
            p->pings_matched++;result=0;goto done;
        }
        if (!bounded_probe_progress(p,&polls,20000u)) goto done;
    }
done:
    if (started) {
        icmp_bounded_owner=NULL;icmp_ping_waiting=icmp_ping_reply=false;
        icmp_ping_ip=0;icmp_ping_sequence=0;icmp_ping_start_tick=0;
    }
    bounded_probe_scrub(mac,sizeof mac);
    if (result<0) bounded_probe_protocol_fail(p);
    p->busy=false;return result;
}

void net_print_status(void) {
    uint64_t pending = 0;
    uint64_t tcp_count = 0;
    uint64_t tcp_time_wait_count = 0;
    for (uint64_t i = 0; i < NET_PENDING_REQUESTS; i++) {
        if (pending_requests[i].used) {
            pending++;
        }
    }
    for (uint64_t i = 0; i < TCP_MAX_CONNECTIONS; i++) {
        if (tcp_connections[i].state != TCP_STATE_EMPTY) {
            tcp_count++;
            if (tcp_connections[i].state == TCP_STATE_TIME_WAIT) {
                tcp_time_wait_count++;
            }
        }
    }

    uint64_t listener_count = 0;
    for (uint64_t i = 0; i < NET_LISTENERS; i++) {
        if (listeners[i].used) {
            listener_count++;
        }
    }

    console_printf("net: stack=%s worker=%s ip=%u.%u.%u.%u dhcp=%s listeners=%u rx=%u tx=%u arp=%u ipv4=%u icmp=%u tcp=%u udp=%u queued=%u accepted=%u done=%u\n",
        initialized ? "ready" : "down",
        worker_started ? "on" : "off",
        local_ip_bytes[0],
        local_ip_bytes[1],
        local_ip_bytes[2],
        local_ip_bytes[3],
        dhcp_configured ? "yes" : "no",
        listener_count,
        rx_frames,
        tx_frames,
        arp_packets,
        ipv4_packets,
        icmp_packets,
        tcp_packets,
        udp_packets,
        pending,
        accepted_requests,
        completed_requests);
    console_printf("net: worker polls=%u empty=%u packets=%u irq_wakeups=%u recovery_wakeups=%u generation=%u\n",
        rx_worker_polls,
        rx_worker_empty_polls,
        rx_worker_packets,
        rx_irq_wakeups,
        rx_recovery_wakeups,
        rx_signal_generation);
    console_printf("net: dns=%u.%u.%u.%u router=%u.%u.%u.%u\n",
        dhcp_dns_ip_bytes[0],
        dhcp_dns_ip_bytes[1],
        dhcp_dns_ip_bytes[2],
        dhcp_dns_ip_bytes[3],
        dhcp_router_ip_bytes[0],
        dhcp_router_ip_bytes[1],
        dhcp_router_ip_bytes[2],
        dhcp_router_ip_bytes[3]);
    console_printf("net: tcp slots=%u/%u time_wait=%u full=%u time_wait_reaped=%u close_timeout=%ut time_wait_timeout=%ut\n",
        tcp_count,
        TCP_MAX_CONNECTIONS,
        tcp_time_wait_count,
        tcp_table_full_drops,
        tcp_time_wait_reaped,
        TCP_CLOSE_TIMEOUT_TICKS,
        TCP_TIME_WAIT_TICKS);
}

static const char *tcp_state_name(uint8_t state) {
    switch (state) {
    case TCP_STATE_SYN_RECEIVED:
        return "SYN-RECV";
    case TCP_STATE_ESTABLISHED:
        return "ESTABLISHED";
    case TCP_STATE_SYN_SENT:
        return "SYN-SENT";
    case TCP_STATE_FIN_WAIT_1:
        return "FIN-WAIT-1";
    case TCP_STATE_FIN_WAIT_2:
        return "FIN-WAIT-2";
    case TCP_STATE_CLOSE_WAIT:
        return "CLOSE-WAIT";
    case TCP_STATE_LAST_ACK:
        return "LAST-ACK";
    case TCP_STATE_TIME_WAIT:
        return "TIME-WAIT";
    case TCP_STATE_CLOSED:
        return "CLOSED";
    default:
        return "UNKNOWN";
    }
}

static void copy_state_name(char *destination, uint64_t capacity, const char *source) {
    uint64_t i = 0;
    if (capacity == 0) {
        return;
    }
    while (source != 0 && source[i] != '\0' && i + 1 < capacity) {
        destination[i] = source[i];
        i++;
    }
    destination[i] = '\0';
}

static uint64_t listener_pending_count(uint16_t port) {
    uint64_t count = 0;
    for (uint64_t i = 0; i < NET_PENDING_REQUESTS; i++) {
        if (pending_requests[i].used && pending_requests[i].port == port) {
            count++;
        }
    }
    return count;
}

static uint8_t tcp_net_flags(const struct tcp_connection *connection) {
    uint8_t flags = 0;
    if (connection->pending) {
        flags |= SRV_NET_FLAG_PENDING;
    }
    if (connection->accepted) {
        flags |= SRV_NET_FLAG_ACCEPTED;
    }
    if (connection->outbound) {
        flags |= SRV_NET_FLAG_OUTBOUND;
    }
    if (connection->peer_closed) {
        flags |= SRV_NET_FLAG_PEER_CLOSED;
    }
    if (connection->local_read_closed) {
        flags |= SRV_NET_FLAG_READ_CLOSED;
    }
    if (connection->local_write_closed) {
        flags |= SRV_NET_FLAG_WRITE_CLOSED;
    }
    if (connection->fin_pending) {
        flags |= SRV_NET_FLAG_FIN_PENDING;
    }
    if (connection->reset) {
        flags |= SRV_NET_FLAG_RESET;
    }
    return flags;
}

int64_t net_list(uint64_t index, struct srv_net_info *info) {
    if (info == 0) {
        return -1;
    }

    uint64_t total = NET_LISTENERS + TCP_MAX_CONNECTIONS + UDP_MAX_SOCKETS;
    for (uint64_t slot = index; slot < total; slot++) {
        clear_bytes((uint8_t *)info, sizeof(*info));
        info->abi_version = SRV_NET_ABI_VERSION;
        info->struct_size = sizeof(*info);
        if (slot < NET_LISTENERS) {
            const struct net_listener *listener = &listeners[slot];
            if (!listener->used) {
                continue;
            }
            info->kind = SRV_NET_KIND_TCP_LISTENER;
            info->id = listener->id;
            info->pid = listener->owner != 0 ? process_pid(listener->owner) : 0;
            info->rx_queued = listener_pending_count(listener->port);
            info->rx_capacity = NET_PENDING_REQUESTS;
            info->local_ip = listener->loopback ? TCP_LOOPBACK :
                listener->scoped4 && listener->secondary ? second_address : local_ip;
            info->local_port = listener->port;
            copy_state_name(info->state_name, sizeof(info->state_name), "LISTEN");
            return (int64_t)(slot + 1);
        }

        uint64_t tcp_slot = slot - NET_LISTENERS;
        if (tcp_slot < TCP_MAX_CONNECTIONS) {
            const struct tcp_connection *connection = &tcp_connections[tcp_slot];
            if (connection->state == TCP_STATE_EMPTY) {
                continue;
            }
            info->kind = SRV_NET_KIND_TCP_CONNECTION;
            info->id = connection->id;
            info->pid = connection->owner != 0 ? process_pid(connection->owner) : 0;
            info->state = connection->state;
            info->rx_queued = connection->rx_length >= connection->rx_offset ?
                connection->rx_length - connection->rx_offset :
                0;
            info->rx_capacity = connection->rx_capacity;
            info->tx_outstanding = tcp_tx_outstanding_bytes(connection);
            info->tx_available = tcp_tx_available_payload(connection);
            info->close_deadline = connection->close_deadline;
            info->last_activity_tick = connection->last_activity_tick;
            info->local_ip = connection->remote_ip == TCP_LOOPBACK ? TCP_LOOPBACK : read_be32(ipv4_source(connection->remote_ip));
            info->remote_ip = connection->remote_ip;
            info->local_port = connection->local_port;
            info->remote_port = connection->remote_port;
            info->peer_window = connection->peer_window;
            info->error = connection->error;
            info->flags = tcp_net_flags(connection);
            copy_state_name(info->state_name, sizeof(info->state_name), tcp_state_name(connection->state));
            return (int64_t)(slot + 1);
        }

        uint64_t udp_slot = tcp_slot - TCP_MAX_CONNECTIONS;
        const struct udp_socket *socket = &udp_sockets[udp_slot];
        if (!socket->used) {
            continue;
        }
        info->kind = SRV_NET_KIND_UDP_SOCKET;
        info->id = socket->id;
        info->pid = socket->owner != 0 ? process_pid(socket->owner) : 0;
        info->rx_queued = socket->count;
        info->rx_capacity = UDP_RX_QUEUE;
        info->local_ip = local_ip;
        info->local_port = socket->local_port;
        copy_state_name(info->state_name, sizeof(info->state_name), socket->link_lost?"CLOSED":"OPEN");
        return (int64_t)(slot + 1);
    }

    return 0;
}

bool net_status_info_try_without_device(struct srv_net_status_info *info) {
    if(!info || initialized || worker_started || !net_device_registry_empty())return false;
    /* With IF0 held by the caller, inventory is empty and link is unreachable.
     * The ordinary formatter reads only fixed boot-lifetime RAM tables. */
    return net_status_info(info)==0;
}

int64_t net_status_info(struct srv_net_status_info *info) {
    if (info == 0) {
        return -1;
    }

    clear_bytes((uint8_t *)info, sizeof(*info));
    info->abi_version = SRV_NET_ABI_VERSION;
    info->struct_size = sizeof(*info);
    info->adapter_count=net_device_inventory(info->adapters,SRV_NET_ADAPTER_MAX);
    info->initialized = initialized ? 1 : 0;
    struct net_device_link link;
    if(initialized && net_device_link(&link)) {
        info->link_flags=SRV_NET_LINK_KNOWN|(link.up?SRV_NET_LINK_UP:0)|(link.full_duplex?SRV_NET_LINK_FULL_DUPLEX:0)|(link.duplex_known?SRV_NET_LINK_DUPLEX_KNOWN:0);
        info->link_speed_mbps=link.speed_mbps;
    }
    if (bounded_connection.started) info->link_flags |= SRV_NET_LINK_CLIENT_ONLY;
    info->worker_started = worker_started ? 1 : 0;
    bool expired=lease_unusable();
    info->dhcp_configured = dhcp_configured && !expired ? 1 : 0;
    info->tcp_connection_capacity = TCP_MAX_CONNECTIONS;
    info->tcp_table_full_drops = tcp_table_full_drops;
    info->tcp_time_wait_reaped = tcp_time_wait_reaped;
    info->tcp_close_timeout_ticks = TCP_CLOSE_TIMEOUT_TICKS;
    info->tcp_time_wait_ticks = TCP_TIME_WAIT_TICKS;
    if(!expired) {
        info->local_ip = local_ip;
        info->router_ip = read_be32(dhcp_router_ip_bytes);
        info->dns_ip = primary_dns?primary_dns:read_be32(dhcp_dns_ip_bytes);
    }
    info->rx_frames = rx_frames;
    info->tx_frames = tx_frames;
    info->arp_packets = arp_packets;
    info->ipv4_packets = ipv4_packets;
    info->icmp_packets = icmp_packets;
    info->tcp_packets = tcp_packets;
    info->udp_packets = udp_packets;
    info->http_requests = http_requests;
    info->accepted_requests = accepted_requests;
    info->completed_requests = completed_requests;
    info->rx_worker_polls = rx_worker_polls;
    info->rx_worker_empty_polls = rx_worker_empty_polls;
    info->rx_worker_packets = rx_worker_packets;
    info->rx_irq_wakeups = rx_irq_wakeups;
    info->rx_recovery_wakeups = rx_recovery_wakeups;
    info->rx_signal_generation = rx_signal_generation;
    if (local_mac != 0) {
        copy_bytes(info->local_mac, local_mac, sizeof(info->local_mac));
    }
    /* Status reports a cached mapping, never a shared caller completion. */
    for (uint64_t i = 0; i < ARP_CACHE_ENTRIES; i++) {
        if (arp_cache[i].used) {
            info->arp_valid = 1;
            info->arp_ip = arp_cache[i].ip;
            copy_bytes(info->arp_mac, arp_cache[i].mac, sizeof(info->arp_mac));
            break;
        }
    }

    for (uint64_t i = 0; i < NET_LISTENERS; i++) {
        if (listeners[i].used) {
            info->listener_count++;
        }
    }
    for (uint64_t i = 0; i < TCP_MAX_CONNECTIONS; i++) {
        if (tcp_connections[i].state != TCP_STATE_EMPTY) {
            info->tcp_connection_count++;
            if (tcp_connections[i].state == TCP_STATE_TIME_WAIT) {
                info->tcp_time_wait_count++;
            }
        }
    }
    for (uint64_t i = 0; i < UDP_MAX_SOCKETS; i++) {
        if (udp_sockets[i].used) {
            info->udp_socket_count++;
        }
    }
    for (uint64_t i = 0; i < NET_PENDING_REQUESTS; i++) {
        if (pending_requests[i].used) {
            info->pending_count++;
        }
    }
    return 0;
}

int64_t net_arp_list(uint64_t index, struct srv_arp_info *info) {
    if (info == 0) {
        return -1;
    }

    unsigned limit=second_online()?2*ARP_CACHE_ENTRIES:ARP_CACHE_ENTRIES;
    for (uint64_t slot = index; slot < limit; slot++) {
        struct arp_cache_entry *entry=slot<ARP_CACHE_ENTRIES?&arp_cache[slot]:&second_arp[slot-ARP_CACHE_ENTRIES];
        if (!entry->used) {
            continue;
        }
        clear_bytes((uint8_t *)info, sizeof(*info));
        info->abi_version = SRV_NET_ABI_VERSION;
        info->struct_size = sizeof(*info);
        info->ip = entry->ip;
        copy_bytes(info->mac, entry->mac, sizeof(info->mac));
        info->updated_tick = entry->updated_tick;
        return (int64_t)(slot + 1);
    }
    return 0;
}

int64_t net_ping(uint32_t remote_ip, uint16_t sequence, uint64_t timeout_ticks, uint64_t *elapsed_ticks_out) {
    if (icmp_bounded_owner || icmp_ping_busy) return SRV_ERR_AGAIN;
    if (!initialized || remote_ip == 0) {
        return -1;
    }
    if (timeout_ticks == 0) {
        timeout_ticks = 100;
    }

    uint64_t generation = managed_generation;
    icmp_ping_busy = true;
    icmp_ping_ip = remote_ip;
    icmp_ping_sequence = sequence;
    icmp_ping_start_tick = timer_ticks();
    icmp_ping_reply = false;
    icmp_ping_waiting = true;
    if (!send_icmp_echo_request(remote_ip, sequence)) {
        icmp_ping_waiting = false;
        icmp_ping_busy = false;
        return -1;
    }

    while (generation == managed_generation && timer_ticks() - icmp_ping_start_tick < timeout_ticks) {
        if (icmp_ping_reply) {
            if (elapsed_ticks_out != 0) {
                *elapsed_ticks_out = timer_ticks() - icmp_ping_start_tick;
            }
            icmp_ping_busy = false;
            return 0;
        }
        (void)probe_worker_device_poll(32, false);
        net_wait_tick();
    }

    icmp_ping_waiting = false;
    icmp_ping_busy = false;
    return -1;
}

static int64_t listen_tcp(uint16_t port, uint8_t ttl, bool loopback, bool allow_alias,uint8_t families) {
    /* An independent listener would outlive the user-controlled connection
     * and prevent probe_worker_table_empty() at disconnect. This policy
     * also holds during the gap between connection generations. */
    if (!initialized || bounded_connection.started) {
        return -1;
    }

    struct process *owner = process_current();
    if (owner == 0) {
        return -1;
    }

    /* Share the outbound allocator so ephemeral listeners cannot reuse
     * active or closing connections or a listener owned by this process. */
    if (port == 0) {
        port = allocate_tcp_port();
        if (port == 0) return -1;
    }

    struct net_listener *existing = find_listener_for_port(port);
    if (existing) {
        if (!allow_alias || existing->owner != owner || existing->families != families || existing->loopback != loopback ||
            existing->refs == UINT32_MAX) return -1;
        /* A configured open cannot change an already shared listener. */
        if (ttl && ttl != (existing->ipv4_ttl ? existing->ipv4_ttl : SRV_IPV4_TTL_DEFAULT))
            return -1;
        existing->refs++;
        return (int64_t)make_handle(NET_HANDLE_LISTENER, existing->id);
    }

    for (uint64_t i = 0; i < NET_LISTENERS; i++) {
        if (!listeners[i].used) {
            listeners[i].used = true;
            listeners[i].id = next_listener_id++;
            listeners[i].refs = 1;
            listeners[i].owner = owner;
            listeners[i].port = port;
            listener_by_port[port]=(uint8_t)(i+1);
            listeners[i].ipv4_ttl = ttl;
            listeners[i].loopback = loopback;
            listeners[i].families = families;
            listeners[i].scoped4 = false;
            listeners[i].secondary = false;
            listeners[i].link_only = false;
            listeners[i].prefix_only = false;
            if (next_listener_id == 0) {
                next_listener_id = 1;
            }
            return (int64_t)make_handle(NET_HANDLE_LISTENER, listeners[i].id);
        }
    }

    return SRV_ERR_NFILE;
}

int64_t net_listen6(uint16_t port,uint8_t ttl,unsigned mode) {
    if(mode==SRV_LISTEN_V4_PRIMARY || mode==SRV_LISTEN_V4_SECOND) {
        bool alt=mode==SRV_LISTEN_V4_SECOND;
        if(alt && !second_online()) return SRV_ERR_INVAL;
        int64_t handle=listen_tcp(port,ttl,false,false,SRV_IP4_ONLY);
        if(handle>=0) {
            struct net_listener *listener=find_listener(handle);
            listener->scoped4=true;listener->secondary=alt;
        }
        return handle;
    }
    bool secondary=(mode&SRV_BIND_ALT)!=0;
    if(secondary && !interfaces[1].mac) return SRV_ERR_INVAL;
    mode&=~SRV_BIND_ALT;
    int64_t handle=listen_tcp(port,ttl,mode==SRV_LISTEN_V6_LOOP,false,
                              mode==SRV_LISTEN_DUAL?SRV_IP_DUAL:SRV_IP6_ONLY);
    if(handle>=0) find_listener(handle)->secondary=secondary;
    if(handle>=0 && mode==SRV_BIND_V6_PREFIX) find_listener(handle)->prefix_only=true;
    if(handle>=0 && mode==SRV_LISTEN_V6_LINK) find_listener(handle)->link_only=true;
    return handle;
}

int64_t net_listen_new(uint16_t port, uint8_t ttl, bool loopback) {
    return listen_tcp(port, ttl, loopback, false,SRV_IP4_ONLY);
}

/* Native callers may reopen their own listener. Independent POSIX sockets
 * use net_listen_new instead, even if the two callers share a process. */
int64_t net_listen_scoped(uint16_t port, uint8_t ttl, bool loopback) {
    return listen_tcp(port, ttl, loopback, true,SRV_IP4_ONLY);
}

int64_t net_listen_with_ttl(uint16_t port, uint8_t ttl) {
    return net_listen_scoped(port, ttl, false);
}

int64_t net_listen(uint16_t port) {
    return net_listen_with_ttl(port, 0);
}

int64_t net_udp_open(void) {
    if (!initialized) {
        return -1;
    }

    struct process *owner = process_current();
    if (owner == 0) {
        return -1;
    }

    for (uint64_t i = 0; i < UDP_MAX_SOCKETS; i++) {
        if (!udp_sockets[i].used) {
            clear_bytes((uint8_t *)&udp_sockets[i], sizeof(udp_sockets[i]));
            udp_sockets[i].used = true;
            udp_sockets[i].families=SRV_IP4_ONLY;
            udp_sockets[i].group_hops=1;
            udp_sockets[i].group_loop=true;
            udp_sockets[i].id = next_udp_socket_id++;
            udp_sockets[i].refs = 1;
            udp_sockets[i].owner = owner;
            if (next_udp_socket_id == 0) {
                next_udp_socket_id = 1;
            }
            return (int64_t)make_handle(NET_HANDLE_UDP_SOCKET, udp_sockets[i].id);
        }
    }

    return -1;
}

int64_t net_group_option(uint64_t handle,unsigned op,uint32_t value,uint32_t source) {
    struct udp_socket *s=find_udp_socket(handle);
    if(!s) return SRV_ERR_BADF;
    if(op==SRV_IP4_BIND) {
        if(s->local_port || (value!=local_ip && !(second_online() && value==second_address)))
            return SRV_ERR_INVAL;
        s->bind4=value;return 0;
    }
    if(op==SRV_GROUP_IP4_IF) {
        if(value>1 && !(value==3 && second_online())) return SRV_ERR_INVAL;
        s->group_if4=value;return 0;
    }
    if(op==SRV_GROUP_HOPS && value<=255) { s->group_hops=value;return 0; }
    if(op==SRV_GROUP_LOOP && value<=1) { s->group_loop=value;return 0; }
    bool join=op==SRV_GROUP_JOIN || op==SRV_GROUP_ADD_SOURCE;
    if(!join && op!=SRV_GROUP_LEAVE && op!=SRV_GROUP_DROP_SOURCE) return SRV_ERR_INVAL;
    if((op>=SRV_GROUP_ADD_SOURCE)!=(source!=0)) return SRV_ERR_INVAL;
    if(source) {
        if(SRV_IP6_KEY(value)) {
            const uint8_t *a=ip6_address(source);
            if(!a || a[0]==0xff || ip6_iface(value)!=ip6_iface(source)) return SRV_ERR_INVAL;
        } else if(SRV_IP6_KEY(source) || source>=0xe0000000u) return SRV_ERR_INVAL;
    }
    if(SRV_IP6_KEY(value)) {
        const uint8_t *addr=ip6_address(value);
        if(!addr || addr[0]!=0xff || !(s->families&SRV_IP6_ONLY)) return SRV_ERR_INVAL;
    } else if(((value>>28)!=14 && !((value>>28)==15 && second_online())) || !(s->families&SRV_IP4_ONLY)) return SRV_ERR_INVAL;
    for(unsigned i=0;i<8;i++) if(s->groups[i]==value) {
        if((source==0)!=(s->sources[i]==0)) return SRV_ERR_INVAL;
        if(s->sources[i]!=source) continue;
        if(join) return SRV_ERR_ADDRINUSE;
        group_remove(s,i);
        return 0;
    }
    if(join) for(unsigned i=0;i<8;i++) if(!s->groups[i]) {
        struct membership before={0};
        group_state(value,&before);
        s->groups[i]=value;s->sources[i]=source;
        for(unsigned k=0;k<before.count;k++) if(before.source[k]==source) return 0;
        group_change(value,source,true,before.any);
        return 0;
    }
    return SRV_ERR_INVAL;
}

int64_t net_udp6(uint64_t handle,unsigned mode) {
    struct udp_socket *socket=find_udp_socket(handle);
    if(!socket || socket->local_port) return SRV_ERR_INVAL;
    bool secondary=(mode&SRV_BIND_ALT)!=0;
    mode&=~SRV_BIND_ALT;
    if(secondary && (!interfaces[1].mac || (mode!=SRV_UDP6_LINK && mode!=SRV_BIND_V6_PREFIX)))
        return SRV_ERR_INVAL;
    if(mode && mode!=SRV_UDP6_ONLY && mode!=SRV_UDP6_LOOP && mode!=SRV_UDP6_LINK && mode!=SRV_BIND_V6_PREFIX)
        return SRV_ERR_INVAL;
    socket->families=mode?SRV_IP6_ONLY:SRV_IP_DUAL;
    socket->local_only=mode==SRV_UDP6_LOOP;
    socket->secondary=secondary;
    socket->link_only=mode==SRV_UDP6_LINK;
    socket->prefix_only=mode==SRV_BIND_V6_PREFIX;
    return 0;
}

int64_t net_udp_bind(uint64_t socket_id, uint16_t port) {
    struct udp_socket *socket = find_udp_socket(socket_id);
    if (!initialized || socket == 0 || socket->local_port != 0) {
        return -1;
    }

    uint16_t selected = port == 0 ? allocate_udp_port() : port;
    if (selected == 0 || udp_port_reserved(selected)) {
        return -1;
    }

    struct udp_socket *existing = find_udp_family(selected,socket->families);
    if (existing != 0 && existing != socket) {
        return -1;
    }

    socket->local_port = selected;
    return 0;
}

int64_t net_udp_broadcast(uint64_t socket_id, bool set, bool enabled) {
    struct udp_socket *socket = find_udp_socket(socket_id);
    if (!socket) return SRV_ERR_BADF;
    if (!set) return socket->broadcast_enabled;
    socket->broadcast_enabled = enabled;
    return 0;
}

int64_t net_udp_send_checked(uint64_t socket_id,
    uint32_t remote_ip,
    uint16_t remote_port,
    const uint8_t *buffer,
    uint64_t length, bool dontwait, const struct net_transfer *transfer) {
    if (!initialized || remote_ip == 0 || remote_port == 0 || length > UDP_PAYLOAD_MAX ||
        (length != 0 && buffer == 0)) {
        return -1;
    }

    if (!transfer_current(transfer)) return SRV_ERR_BADF;
    struct udp_socket *socket = find_udp_socket(socket_id);
    if (socket == 0) {
        return -1;
    }

    bool second=ipv4_second(remote_ip) || (remote_ip==UINT32_MAX && second_online() && socket->bind4==second_address);
    bool broadcast = (second && remote_ip==(second_address|~link_mask[1])) || remote_ip == UINT32_MAX || (local_ip && remote_ip == (local_ip | ~link_mask[0]));
    if (broadcast && !socket->broadcast_enabled) return SRV_ERR_ACCES;

    if (socket->local_port == 0 && net_udp_bind(socket_id, 0) < 0) {
        return -1;
    }

    if((remote_ip>>28)==14) {
        if(!(socket->families&SRV_IP4_ONLY)) return SRV_ERR_INVAL;
        uint8_t group[6]={1,0,0x5e,(remote_ip>>16)&127,remote_ip>>8,remote_ip};
        bool alt=socket->group_if4==3 || (!socket->group_if4 && socket->bind4==second_address && second_online());
        uint32_t self=alt?second_address:local_ip;
        uint32_t key=remote_ip|(alt?SRV_GROUP_ALT4:0);
        if(socket->group_hops && !send_udp_packet(group,alt?second_bytes:local_ip_bytes,remote_ip,socket->local_port,
            remote_port,buffer,length,socket->group_hops)) return -1;
        if(socket->group_loop && udp_member(find_udp_family(remote_port,SRV_IP4_ONLY),key,self))
            udp_deliver(remote_port,self,socket->local_port,buffer,length);
        return length;
    }
    if (broadcast) {
        return send_udp_packet(broadcast_mac, second?second_bytes:local_ip_bytes, remote_ip, socket->local_port,
            remote_port, buffer, (uint16_t)length, socket->ipv4_ttl) ? (int64_t)length : -1;
    }

    if(SRV_IP6_KEY(remote_ip)) {
        if(!(socket->families&SRV_IP6_ONLY) || length>1452) return SRV_ERR_INVAL;
        uint8_t mac[6];
        uint16_t source=socket->local_port;
        struct ip6_interface *nic=ip6_iface(remote_ip);
        int64_t rc=ip6_route(remote_ip,mac,dontwait);
        if(rc) return rc;
        if(!transfer_current(transfer) || find_udp_socket(socket_id)!=socket ||
           socket->local_port!=source) return SRV_ERR_BADF;
        uint8_t frame[1514],*ip=frame+14,*udp=ip+40;
        write_be16(udp,source);write_be16(udp+2,remote_port);
        write_be16(udp+4,length+8);write_be16(udp+6,0);
        copy_bytes(udp+8,buffer,length);
        const uint8_t *dst=ip6_address(remote_ip);
        if(dst[0]==0xff) {
            if(socket->group_hops && !ip6_emit(nic,mac,dst,IP_PROTO_UDP,udp,length+8,socket->group_hops))
                return -1;
            if(socket->group_loop) {
                uint32_t self=ip6_intern(nic,ip6_wide(dst)?nic->ip6_config.address:nic->ip6_link,true);
                if(self && udp_member(find_udp_family(remote_port,SRV_IP6_ONLY),remote_ip,self))
                    udp_deliver(remote_port,self,source,buffer,length);
            }
            return length;
        }
        if(!ip6_local(remote_ip))
            return ip6_emit(nic,mac,dst,IP_PROTO_UDP,udp,length+8,64)?(int64_t)length:-1;
        ip6_header(ip,dst,dst,IP_PROTO_UDP,length+8,64);
        uint16_t sum=ip6_sum(ip,IP_PROTO_UDP,udp,length+8);
        write_be16(udp+6,sum?sum:0xffff);
        uint64_t irq=bounded_connection_lock();
        ip6_receive(nic,frame,62+length,true);
        bounded_connection_unlock(irq);
        return length;
    }
    if(socket->bind4 && socket->bind4!=read_be32(ipv4_source(remote_ip))) return SRV_ERR_INVAL;
    if ((second && remote_ip==second_address) || remote_ip == local_ip || remote_ip == TCP_LOOPBACK) {
        udp_deliver(remote_port, remote_ip, socket->local_port, buffer, (uint16_t)length);
        return (int64_t)length;
    }

    uint16_t source_port = socket->local_port;
    uint8_t remote_mac[6];
    if (dontwait && !arp_cache_lookup(route_next_hop(remote_ip), remote_mac)) {
        (void)send_arp_request(route_next_hop(remote_ip));
        return SRV_ERR_AGAIN;
    }
    if (!dontwait && !resolve_route_mac(remote_ip, remote_mac)) {
        return -1;
    }

    /* ARP resolution can block and run a final close/reuse of this slot.
     * Revalidate the original identity before publishing a datagram. */
    if (!transfer_current(transfer)) return SRV_ERR_BADF;
    socket = find_udp_socket(socket_id);
    if (socket == 0 || socket->local_port != source_port) {
        return -1;
    }
    return send_udp_packet(remote_mac,
        ipv4_source(remote_ip),
        remote_ip,
        socket->local_port,
        remote_port,
        buffer,
        (uint16_t)length, socket->ipv4_ttl) ? (int64_t)length : -1;
}

int64_t net_udp_sendto_mode(uint64_t handle, uint32_t ip, uint16_t port,
    const uint8_t *data, uint64_t length, bool nonblock) {
    return net_udp_send_checked(handle, ip, port, data, length, nonblock, NULL);
}

int64_t net_udp_sendto(uint64_t socket_id, uint32_t remote_ip, uint16_t remote_port,
    const uint8_t *buffer, uint64_t length) {
    return net_udp_sendto_mode(socket_id, remote_ip, remote_port, buffer, length, false);
}

struct udp_wait_arg {
    uint64_t socket_id;
    const struct net_transfer *transfer;
};

static bool udp_recv_ready(void *arg) {
    struct udp_wait_arg *wait = arg;
    if (wait == 0 || !transfer_current(wait->transfer) || process_should_exit_current() || process_signal_pending_current()) {
        return true;
    }

    for (uint64_t i = 0; i < UDP_MAX_SOCKETS; i++) {
        if (udp_sockets[i].used &&
            udp_sockets[i].id == wait->socket_id) {
            return udp_sockets[i].link_lost || udp_sockets[i].count != 0;
        }
    }
    return true;
}

int64_t net_udp_recv_checked(uint64_t socket_id, uint64_t capacity, bool nonblock,
    const struct net_transfer *transfer) {
    if (!initialized || !transfer || !transfer->copyout) return -1;
    struct udp_socket *socket = find_udp_socket(socket_id);
    if (socket == 0) {
        return -1;
    }
    if (socket->local_port == 0 && net_udp_bind(socket_id, 0) < 0) {
        return -1;
    }

    struct udp_wait_arg wait = {
        .socket_id = handle_value(socket_id),
        .transfer = transfer,
    };
    for (;;) {
        if (!transfer_current(transfer)) return SRV_ERR_BADF;
        if (process_should_exit_current()) {
            return -1;
        }

        socket = find_udp_socket(socket_id);
        if (socket == 0) {
            return -1;
        }
        if (socket->count != 0) {
            struct udp_datagram *datagram = &socket->queue[socket->head];
            uint64_t copied = capacity < datagram->length ? capacity : datagram->length;
            int64_t result = transfer->copyout(transfer->context, datagram->data,
                copied, 0, datagram->remote_ip, datagram->remote_port);
            if (result < 0) return result;
            socket->head = (uint8_t)((socket->head + 1) % UDP_RX_QUEUE);
            socket->count--;
            return (int64_t)copied;
        }

        probe_worker_device_poll(32, false);
        if (nonblock) {
            return SRV_ERR_AGAIN;
        }
        if (!scheduler_wait(&udp_wait_queue, udp_recv_ready, &wait)) {
            scheduler_yield();
        }
        if (process_signal_pending_current()) {
            return SRV_ERR_INTR;
        }
    }
}

int64_t net_udp_recvfrom(uint64_t handle, uint8_t *buffer, uint64_t capacity,
    uint32_t *ip, uint16_t *port, bool nonblock) {
    if (capacity && !buffer) return -1;
    struct net_output out = {.buffer=buffer, .ip=ip, .port=port};
    const struct net_transfer transfer = {.context=&out, .copyout=net_output_copy};
    return net_udp_recv_checked(handle, capacity, nonblock, &transfer);
}

int64_t net_sockname(uint64_t handle, uint32_t *ip_out, uint16_t *port_out) {
    if (!initialized || ip_out == 0 || port_out == 0) {
        return -1;
    }

    if (handle_type(handle) == NET_HANDLE_LISTENER) {
        struct net_listener *listener = find_listener(handle);
        if (listener == 0) {
            return -1;
        }
        *ip_out = listener->loopback ? TCP_LOOPBACK :
                listener->scoped4 && listener->secondary ? second_address : local_ip;
        *port_out = listener->port;
        return 0;
    }

    if (handle_type(handle) == NET_HANDLE_CONNECTION) {
        struct tcp_connection *connection = find_referenced_connection_by_id(handle_value(handle));
        if (connection == 0) {
            return -1;
        }
        *ip_out = SRV_IP6_KEY(connection->remote_ip) ?
            (connection->remote_ip==SRV_IP6_LOOP?SRV_IP6_LOOP:
             ip6_global(ip6_address(connection->remote_ip))?
             (SRV_IP6_SECOND(connection->remote_ip)?SRV_IP6_ALT_PREFIX:SRV_IP6_PREFIX_ADDR):
             (SRV_IP6_LINK|(connection->remote_ip&SRV_IP6_ALT))) :
            connection->remote_ip == TCP_LOOPBACK ? TCP_LOOPBACK : read_be32(ipv4_source(connection->remote_ip));
        *port_out = connection->local_port;
        return 0;
    }

    if (handle_type(handle) == NET_HANDLE_UDP_SOCKET) {
        struct udp_socket *socket = find_udp_socket(handle);
        if (socket == 0) {
            return -1;
        }
        *ip_out = socket->bind4?socket->bind4:local_ip;
        *port_out = socket->local_port;
        return 0;
    }

    return -1;
}

int64_t net_peername(uint64_t handle, uint32_t *ip_out, uint16_t *port_out) {
    if (!initialized || ip_out == 0 || port_out == 0) {
        return -1;
    }

    if (handle_type(handle) != NET_HANDLE_CONNECTION) {
        return -1;
    }

    struct tcp_connection *connection = find_referenced_connection_by_id(handle_value(handle));
    if (connection == 0) {
        return -1;
    }
    *ip_out = connection->remote_ip;
    *port_out = connection->remote_port;
    return 0;
}

int64_t net_shutdown(uint64_t handle, int how) {
    if (!initialized || handle_type(handle) != NET_HANDLE_CONNECTION || how < 0 || how > 2) {
        return -1;
    }

    struct tcp_connection *connection = find_referenced_connection_by_id(handle_value(handle));
    if (connection == 0 || connection->state == TCP_STATE_CLOSED || !tcp_state_can_read(connection->state)) {
        return -1;
    }

    if (how == 0 || how == 2) {
        connection->local_read_closed = true;
        connection->rx_offset = connection->rx_length;
        scheduler_wake_all(&read_wait_queue);
    }
    if ((how == 1 || how == 2) && !connection->local_write_closed) {
        if (!tcp_send_fin(connection)) {
            return -1;
        }
    }

    process_tcp_wake(make_handle(NET_HANDLE_CONNECTION, connection->id));
    return 0;
}

int64_t net_error(uint64_t handle) {
    if (!initialized || handle_type(handle) != NET_HANDLE_CONNECTION) {
        return -1;
    }

    struct tcp_connection *connection = find_referenced_connection_by_id(handle_value(handle));
    if (connection == 0) {
        return -1;
    }
    if (connection->reset) {
        return connection->error == SRV_NETERR_NONE ? SRV_NETERR_RESET : connection->error;
    }
    if (connection->state == TCP_STATE_SYN_SENT) {
        return SRV_NETERR_INPROGRESS;
    }
    return SRV_NETERR_NONE;
}

int64_t net_ipv4_ttl(uint64_t handle, bool set, uint8_t ttl) {
    uint8_t *value = NULL;
    switch (handle_type(handle)) {
    case NET_HANDLE_LISTENER: {
        struct net_listener *listener = find_listener(handle);
        if (listener) value = &listener->ipv4_ttl;
        break;
    }
    case NET_HANDLE_CONNECTION: {
        struct tcp_connection *connection = find_referenced_connection_by_id(handle_value(handle));
        if (connection) value = &connection->ipv4_ttl;
        break;
    }
    case NET_HANDLE_UDP_SOCKET: {
        struct udp_socket *socket = find_udp_socket(handle);
        if (socket) value = &socket->ipv4_ttl;
        break;
    }
    }
    if (!value) return SRV_ERR_BADF;
    if (set) {
        *value = ttl;
        return 0;
    }
    return *value ? *value : SRV_IPV4_TTL_DEFAULT;
}

struct connect_wait_arg {
    struct process *owner;
    uint64_t connection_id;
};

static bool connect_ready(void *arg) {
    struct connect_wait_arg *wait = arg;
    if (wait == 0 || wait->owner == 0 || process_should_exit_current() || process_signal_pending_current()) {
        return true;
    }

    struct tcp_connection *connection = find_connection_by_id_owner(wait->connection_id, wait->owner);
    return connection == 0 ||
        connection->state == TCP_STATE_ESTABLISHED ||
        connection->reset ||
        connection->peer_closed;
}

int64_t net_connect_try(uint32_t remote_ip, uint16_t remote_port) {
    if (!initialized || !local_mac || (!local_ip && !second_online()) || !remote_ip || !remote_port ||
        !process_current() || process_should_exit_current()) return -1;

    uint8_t remote_mac[6];
    /* Do not even allocate a client port before cache-only route admission. */
    if(SRV_IP6_KEY(remote_ip)) {
        struct ip6_peer *peer=ip6_peer(remote_ip);
        if(peer && peer->address[0]==0xff) return SRV_ERR_INVAL;
        if(peer && !ip6_local(remote_ip) && (!ip6_global(peer->address) || ip6_direct(ip6_iface(remote_ip),peer->address)) &&
           !__atomic_load_n(&peer->resolved,__ATOMIC_ACQUIRE)) return SRV_ERR_AGAIN;
        if(ip6_route(remote_ip,remote_mac,true)) return -1;
    } else if ((remote_ip >> 24) == 127 && remote_ip != TCP_LOOPBACK) return -1;
    else if (remote_ip == TCP_LOOPBACK) clear_bytes(remote_mac, sizeof(remote_mac));
    else if (!arp_cache_lookup(route_next_hop(remote_ip), remote_mac)) return SRV_ERR_AGAIN;
    struct tcp_connection *connection = alloc_client_connection(remote_ip, remote_port, remote_mac);
    if (!connection) return -1;
    uint64_t id = connection->id;
    if (!send_tcp_segment(connection, connection->local_port, TCP_SYN, NULL, 0)) {
        close_connection(connection);
        return -1;
    }
    return (int64_t)make_handle(NET_HANDLE_CONNECTION, id);
}

int64_t net_connect_with_ttl(uint32_t remote_ip, uint16_t remote_port, bool nonblock, uint8_t ttl) {
    if (!initialized || remote_ip == 0 || remote_port == 0) {
        return -1;
    }

    uint8_t remote_mac[6];
    if(SRV_IP6_KEY(remote_ip)) {
        const uint8_t *dst=ip6_address(remote_ip);
        if(!dst || dst[0]==0xff) return SRV_ERR_INVAL;
        if(ip6_route(remote_ip,remote_mac,false)) return -1;
    } else if ((remote_ip >> 24) == 127 && remote_ip != TCP_LOOPBACK) return -1;
    else if (remote_ip == TCP_LOOPBACK) clear_bytes(remote_mac, sizeof(remote_mac));
    else if (!resolve_route_mac(remote_ip, remote_mac)) {
        return -1;
    }

    struct tcp_connection *connection = alloc_client_connection(remote_ip, remote_port, remote_mac);
    if (connection == 0) {
        return -1;
    }
    connection->ipv4_ttl = ttl;
    uint64_t connection_id = connection->id;
    struct process *owner = connection->owner;
    if (!send_tcp_segment(connection, connection->local_port, TCP_SYN, 0, 0)) {
        close_connection(connection);
        return -1;
    }

    if (nonblock) {
        return (int64_t)make_handle(NET_HANDLE_CONNECTION, connection_id);
    }

    struct connect_wait_arg wait = {
        .owner = owner,
        .connection_id = connection_id,
    };
    uint64_t deadline = timer_ticks() + TCP_CONNECT_TIMEOUT_TICKS;
    for (;;) {
        if (process_should_exit_current()) {
            close_connection(find_connection_by_id_owner(connection_id, owner));
            return -1;
        }

        connection = find_connection_by_id_owner(connection_id, owner);
        if (connection == 0) {
            return -1;
        }
        if (connection->state == TCP_STATE_ESTABLISHED) {
            return (int64_t)make_handle(NET_HANDLE_CONNECTION, connection_id);
        }
        if (connection->reset || connection->peer_closed) {
            int64_t result = connection->error == SRV_NETERR_NONE ?
                -SRV_NETERR_RESET :
                -(int64_t)connection->error;
            close_connection(connection);
            return result;
        }
        if (timer_ticks() >= deadline) {
            close_connection(connection);
            return -SRV_NETERR_TIMEDOUT;
        }

        probe_worker_device_poll(32, false);
        if (!scheduler_wait_timeout(&connect_wait_queue, connect_ready, &wait, deadline)) {
            scheduler_yield();
        }
        if (process_signal_pending_current()) {
            close_connection(find_connection_by_id_owner(connection_id, owner));
            return SRV_ERR_INTR;
        }
    }
}

int64_t net_connect(uint32_t remote_ip, uint16_t remote_port, bool nonblock) {
    return net_connect_with_ttl(remote_ip, remote_port, nonblock, 0);
}

struct accept_wait_arg { uint64_t handle; const struct net_transfer *transfer; };
static bool accept_ready(void *arg) {
    struct accept_wait_arg *wait = arg;
    if (!wait || !transfer_current(wait->transfer)) return true;
    struct net_listener *listener = find_listener(wait->handle);
    if (listener == 0 || !listener->used || process_should_exit_current() || process_signal_pending_current()) {
        return true;
    }

    for (uint64_t i = 0; i < NET_PENDING_REQUESTS; i++) {
        struct pending_request *request = &pending_requests[i];
        if (request->used && request->port == listener->port) {
            return true;
        }
    }
    return false;
}

int64_t net_accept_checked(uint64_t listener_id, uint64_t capacity, bool nonblock,
    const struct net_transfer *transfer) {
    if (!transfer || !transfer->copyout) return -1;
    if (!initialized) {
        return -1;
    }

    struct net_listener *listener = find_listener(listener_id);
    if (listener == 0) {
        return -1;
    }

    struct accept_wait_arg wait = {listener_id, transfer};
    for (;;) {
        if (!transfer_current(transfer)) return SRV_ERR_BADF;
        listener = find_listener(listener_id);
        if (!listener) return SRV_ERR_BADF;
        if (process_should_exit_current()) {
            return -1;
        }

        for (uint64_t i = 0; i < NET_PENDING_REQUESTS; i++) {
            struct pending_request *request = &pending_requests[i];
            if (request->used && request->port == listener->port) {
                struct tcp_connection *connection = &tcp_connections[request->connection_index];
                uint64_t remaining = connection->rx_length - connection->rx_offset;
                uint64_t copied = remaining < capacity ? remaining : capacity;
                int64_t result = transfer->copyout(transfer->context,
                    connection->rx_data ? (const uint8_t *)connection->rx_data + connection->rx_offset : NULL,
                    copied, remaining - copied, connection->remote_ip, connection->remote_port);
                if (result < 0) return result;
                connection->rx_offset += copied;
                request->used = false;
                connection->pending = false;
                connection->accepted = true;
                connection->refs = 1;
                accepted_requests++;
                if (copied) (void)send_tcp_segment(connection, connection->local_port, TCP_ACK, 0, 0);
                return (int64_t)make_handle(NET_HANDLE_CONNECTION, request->connection_id);
            }
        }

        probe_worker_device_poll(32, false);
        if (nonblock) {
            return SRV_ERR_AGAIN;
        }
        if (!scheduler_wait(&accept_wait_queue, accept_ready, &wait)) {
            scheduler_yield();
        }
        if (process_signal_pending_current()) {
            return SRV_ERR_INTR;
        }
    }
}

int64_t net_accept(uint64_t handle, char *buffer, uint64_t capacity,
    uint64_t *remaining, bool nonblock) {
    struct net_output out = {.buffer=(uint8_t *)buffer, .remaining=remaining};
    const struct net_transfer transfer = {.context=&out, .copyout=net_output_copy};
    return net_accept_checked(handle, buffer ? capacity : 0, nonblock, &transfer);
}

struct read_wait_arg {
    uint64_t connection_id;
    const struct net_transfer *transfer;
};

static bool read_ready(void *arg) {
    struct read_wait_arg *wait = arg;
    if (wait == 0 || !transfer_current(wait->transfer) || process_should_exit_current() || process_signal_pending_current()) {
        return true;
    }

    for (uint64_t i = 0; i < TCP_MAX_CONNECTIONS; i++) {
        struct tcp_connection *connection = &tcp_connections[i];
        if (connection->state != TCP_STATE_EMPTY && connection->refs != 0 &&
            connection->id == wait->connection_id) {
            return connection->rx_length != connection->rx_offset || connection->peer_closed || connection->reset;
        }
    }
    return true;
}

int64_t net_read_checked(uint64_t connection_id, uint64_t length, bool nonblock, bool peek, const struct net_transfer *transfer) {
    if (!initialized || (!transfer || !transfer->copyout) ||
        handle_type(connection_id) != NET_HANDLE_CONNECTION ||
        find_referenced_connection_by_id(handle_value(connection_id)) == 0) {
        return -1;
    }
    if (length == 0) {
        return 0;
    }

    uint64_t value = handle_value(connection_id);
    struct read_wait_arg wait = {
        .connection_id = value,
        .transfer = transfer,
    };
    for (;;) {
        if (!transfer_current(transfer)) return SRV_ERR_BADF;
        if (process_should_exit_current()) {
            return -1;
        }

        bool found = false;
        for (uint64_t i = 0; i < TCP_MAX_CONNECTIONS; i++) {
            struct tcp_connection *connection = &tcp_connections[i];
            if (connection->state != TCP_STATE_EMPTY && connection->refs != 0 && connection->id == value) {
                found = true;
                if (connection->reset) {
                    return -1;
                }
                if (connection->local_read_closed) {
                    return 0;
                }
                if (!tcp_state_can_read(connection->state)) {
                    break;
                }
                uint64_t remaining = connection->rx_length - connection->rx_offset;
                if (remaining != 0) {
                    uint64_t copied = length < remaining ? length : remaining;
                    int64_t result = transfer->copyout(transfer->context,
                        (const uint8_t *)connection->rx_data + connection->rx_offset, copied,
                        remaining - copied, connection->remote_ip, connection->remote_port);
                    if (result < 0) return result;
                    if (!peek) {
                        connection->rx_offset += copied;
                        (void)send_tcp_segment(connection, connection->local_port, TCP_ACK, 0, 0);
                    }
                    return (int64_t)copied;
                }

                if (connection->peer_closed) {
                    return 0;
                }
                break;
            }
        }
        if (!found) {
            return -1;
        }

        probe_worker_device_poll(32, false);
        if (nonblock) {
            return SRV_ERR_AGAIN;
        }
        if (!scheduler_wait(&read_wait_queue, read_ready, &wait)) {
            scheduler_yield();
        }
        if (process_signal_pending_current()) {
            return SRV_ERR_INTR;
        }
    }
}

int64_t net_read(uint64_t handle, char *buffer, uint64_t length, bool nonblock) {
    if (length && !buffer) return -1;
    struct net_output out = {.buffer=(uint8_t *)buffer};
    const struct net_transfer transfer = {.context=&out, .copyout=net_output_copy};
    return net_read_checked(handle, length, nonblock, false, &transfer);
}
int64_t net_peek(uint64_t handle, char *buffer, uint64_t length, bool nonblock) {
    if (length && !buffer) return -1;
    struct net_output out = {.buffer=(uint8_t *)buffer};
    const struct net_transfer transfer = {.context=&out, .copyout=net_output_copy};
    return net_read_checked(handle, length, nonblock, true, &transfer);
}

struct write_wait_arg {
    uint64_t connection_id;
    const struct net_transfer *transfer;
};

static bool write_ready(void *arg) {
    struct write_wait_arg *wait = arg;
    if (wait == 0 || !transfer_current(wait->transfer) || process_should_exit_current() || process_signal_pending_current()) {
        return true;
    }

    for (uint64_t i = 0; i < TCP_MAX_CONNECTIONS; i++) {
        struct tcp_connection *connection = &tcp_connections[i];
        if (connection->state != TCP_STATE_EMPTY && connection->refs != 0 &&
            connection->id == wait->connection_id) {
            return connection->reset ||
                connection->local_write_closed ||
                !tcp_state_can_write(connection->state) ||
                tcp_tx_available_payload(connection) != 0;
        }
    }
    return true;
}

int64_t net_respond_try_checked(uint64_t connection_id, const char *buffer, uint64_t length,
    const struct net_transfer *transfer) {
    if (!initialized || (!buffer && length) ||
        handle_type(connection_id) != NET_HANDLE_CONNECTION ||
        !find_referenced_connection_by_id(handle_value(connection_id))) return -1;
    if (!length) return 0;
    if (!transfer_current(transfer)) return SRV_ERR_BADF;
    if (process_should_exit_current()) return -1;
    /* The identity callback may have closed/replaced the referenced handle. */
    struct tcp_connection *connection = find_referenced_connection_by_id(handle_value(connection_id));
    if (!connection || !tcp_state_can_write(connection->state) ||
        connection->local_write_closed || connection->reset) return -1;
    uint16_t available = tcp_tx_available_payload(connection);
    if (!available) return SRV_ERR_AGAIN;
    uint16_t chunk = length > available ? available : (uint16_t)length;
    if (!send_tcp_segment(connection, connection->local_port, TCP_ACK | TCP_PSH,
        (const uint8_t *)buffer, chunk)) return -1;
    return chunk;
}

int64_t net_respond_checked(uint64_t connection_id, const char *buffer, uint64_t length, bool nonblock, const struct net_transfer *transfer) {
    if (!initialized || (buffer == 0 && length != 0) ||
        handle_type(connection_id) != NET_HANDLE_CONNECTION ||
        find_referenced_connection_by_id(handle_value(connection_id)) == 0) {
        return -1;
    }
    if (length == 0) {
        return 0;
    }

    uint64_t value = handle_value(connection_id);
    uint64_t sent = 0;
    struct write_wait_arg wait = {
        .connection_id = value,
        .transfer = transfer,
    };
    for (;;) {
        if (!transfer_current(transfer)) return sent ? (int64_t)sent : SRV_ERR_BADF;
        if (process_should_exit_current()) {
            return sent == 0 ? -1 : (int64_t)sent;
        }

        bool found = false;
        for (uint64_t i = 0; i < TCP_MAX_CONNECTIONS; i++) {
            struct tcp_connection *connection = &tcp_connections[i];
            if (connection->state != TCP_STATE_EMPTY && connection->refs != 0 && connection->id == value) {
                found = true;
                if (!tcp_state_can_write(connection->state) ||
                    connection->local_write_closed ||
                    connection->reset) {
                    return sent == 0 ? -1 : (int64_t)sent;
                }

                uint16_t available = tcp_tx_available_payload(connection);
                if (available == 0) {
                    break;
                }

                uint64_t remaining = length - sent;
                uint16_t chunk = remaining > available ? available : (uint16_t)remaining;
                if (!send_tcp_segment(connection,
                    connection->local_port,
                    TCP_ACK | TCP_PSH,
                    (const uint8_t *)buffer + sent,
                    chunk)) {
                    return sent == 0 ? -1 : (int64_t)sent;
                }
                sent += chunk;
                probe_worker_device_poll(16, false);
                scheduler_yield();
                if (sent == length) {
                    return (int64_t)sent;
                }
                break;
            }
        }
        if (!found) {
            return sent == 0 ? -1 : (int64_t)sent;
        }
        if (sent != 0) {
            return (int64_t)sent;
        }

        probe_worker_device_poll(32, false);
        if (nonblock) {
            return SRV_ERR_AGAIN;
        }
        if (!scheduler_wait(&write_wait_queue, write_ready, &wait)) {
            scheduler_yield();
        }
        if (process_signal_pending_current()) {
            return SRV_ERR_INTR;
        }
    }
}

int64_t net_respond(uint64_t handle, const char *data, uint64_t length, bool nonblock) {
    return net_respond_checked(handle, data, length, nonblock, NULL);
}

int64_t net_readable_bytes(uint64_t handle) {
    if (handle_type(handle) == NET_HANDLE_CONNECTION) {
        struct tcp_connection *connection = find_referenced_connection_by_id(handle_value(handle));
        if (!connection) return SRV_ERR_BADF;
        return connection->rx_length > connection->rx_offset ?
            (int64_t)(connection->rx_length - connection->rx_offset) : 0;
    }
    if (handle_type(handle) == NET_HANDLE_UDP_SOCKET) {
        struct udp_socket *socket = find_udp_socket(handle);
        if (!socket) return SRV_ERR_BADF;
        return socket->count ? socket->queue[socket->head].length : 0;
    }
    return SRV_ERR_NOTTY;
}

uint16_t net_poll_events(uint64_t handle, uint16_t events) {
    if (!initialized) {
        return SRV_POLLNVAL;
    }

    probe_worker_device_poll(32, false);
    return net_peek_events(handle, events);
}

/* The RX worker owns device service for persistent queues. A readiness
 * check here must not poll the NIC or recursively publish more events. */
uint16_t net_peek_events(uint64_t handle, uint16_t events) {
    if (!initialized) return SRV_POLLNVAL;
    if (handle_type(handle) == NET_HANDLE_LISTENER) {
        struct net_listener *listener = find_listener(handle);
        if (listener == 0) {
            return SRV_POLLNVAL;
        }

        uint16_t revents = 0;
        if ((events & SRV_POLLIN) != 0) {
            for (uint64_t i = 0; i < NET_PENDING_REQUESTS; i++) {
                struct pending_request *request = &pending_requests[i];
                if (request->used && request->port == listener->port) {
                    revents |= SRV_POLLIN;
                    break;
                }
            }
        }
        return revents;
    }

    if (handle_type(handle) == NET_HANDLE_CONNECTION) {
        struct tcp_connection *connection = find_referenced_connection_by_id(handle_value(handle));
        if (!connection) return SRV_POLLNVAL;
        uint16_t revents = 0;
        if ((events & SRV_POLLIN) != 0 &&
            (connection->rx_length != connection->rx_offset ||
                connection->peer_closed ||
                connection->local_read_closed)) {
            revents |= SRV_POLLIN;
        }
        if ((events & SRV_POLLOUT) != 0 &&
            tcp_state_can_write(connection->state) &&
            !connection->local_write_closed &&
            !connection->reset &&
            tcp_tx_available_payload(connection) != 0) {
            revents |= SRV_POLLOUT;
        }
        if (connection->reset) {
            revents |= SRV_POLLERR;
        }
        if (connection->peer_closed) {
            revents |= SRV_POLLHUP;
        }
        return revents;
    }

    if (handle_type(handle) == NET_HANDLE_UDP_SOCKET) {
        struct udp_socket *socket = find_udp_socket(handle);
        if (socket == 0) {
            return SRV_POLLNVAL;
        }

        uint16_t revents = 0;
        if ((events & SRV_POLLIN) != 0 && socket->count != 0) {
            revents |= SRV_POLLIN;
        }
        if ((events & SRV_POLLOUT) != 0) {
            revents |= SRV_POLLOUT;
        }
        return revents;
    }

    return SRV_POLLNVAL;
}

int64_t net_hold(uint64_t handle) {
    if (!initialized) {
        return -1;
    }

    if (handle_type(handle) == NET_HANDLE_CONNECTION) {
        struct tcp_connection *connection = find_referenced_connection_by_id(handle_value(handle));
        if (connection == 0 || connection->refs == UINT32_MAX) {
            return -1;
        }
        connection->refs++;
        return 0;
    }

    if (handle_type(handle) == NET_HANDLE_LISTENER) {
        struct net_listener *listener = find_listener(handle);
        if (listener == 0 || listener->refs == UINT32_MAX) {
            return -1;
        }
        listener->refs++;
        return 0;
    }

    if (handle_type(handle) == NET_HANDLE_UDP_SOCKET) {
        struct udp_socket *socket = find_udp_socket(handle);
        if (socket == 0 || socket->refs == UINT32_MAX) {
            return -1;
        }
        socket->refs++;
        return 0;
    }

    return -1;
}

int64_t net_close(uint64_t handle) {
    if (!initialized) {
        return -1;
    }

    if (handle_type(handle) == NET_HANDLE_CONNECTION) {
        struct tcp_connection *connection = find_referenced_connection_by_id(handle_value(handle));
        if (connection == 0 || connection->refs == 0) {
            return -1;
        }
        connection->refs--;
        scheduler_wake_all(&read_wait_queue);
        scheduler_wake_all(&write_wait_queue);
        if (connection->refs != 0) {
            return 0;
        }
        /* The protocol owns retransmits/FIN until completion or timeout. An
         * exiting creator must not discard them after its last descriptor. */
        connection->owner = 0;
        scheduler_wake_all(&read_wait_queue);
        scheduler_wake_all(&write_wait_queue);
        if (connection->reset || connection->state == TCP_STATE_SYN_SENT || connection->state == TCP_STATE_CLOSED) {
            close_connection(connection);
        } else if (tcp_state_can_write(connection->state) && !connection->local_write_closed) {
            if (!tcp_send_fin(connection)) {
                close_connection(connection);
            }
        } else if (tcp_state_closing(connection->state) && connection->close_deadline == 0) {
            connection->close_deadline = timer_ticks() + TCP_CLOSE_TIMEOUT_TICKS;
        }
        completed_requests++;
        return 0;
    }

    if (handle_type(handle) == NET_HANDLE_LISTENER) {
        struct net_listener *listener = find_listener(handle);
        if (listener == 0 || listener->refs == 0) {
            return -1;
        }
        listener->refs--;
        scheduler_wake_all(&accept_wait_queue);
        if (listener->refs != 0) {
            return 0;
        }

        uint16_t port = listener->port;
        listener_by_port[port]=0;
        listener->used = false;
        for (uint64_t i = 0; i < NET_PENDING_REQUESTS; i++) {
            if (pending_requests[i].used && pending_requests[i].port == port) {
                pending_requests[i].used = false;
            }
        }
        for (uint64_t i = 0; i < TCP_MAX_CONNECTIONS; i++) {
            if (tcp_connections[i].state != TCP_STATE_EMPTY &&
                tcp_connections[i].local_port == port &&
                tcp_connections[i].refs == 0 &&
                !tcp_connections[i].accepted) {
                close_connection(&tcp_connections[i]);
            }
        }
        return 0;
    }

    if (handle_type(handle) == NET_HANDLE_UDP_SOCKET) {
        struct udp_socket *socket = find_udp_reference(handle);
        if (socket == 0 || socket->refs == 0) {
            return -1;
        }
        socket->refs--;
        scheduler_wake_all(&udp_wait_queue);
        if (socket->refs != 0) {
            return 0;
        }
        for(unsigned i=0;i<8;i++) if(socket->groups[i]) group_remove(socket,i);
        clear_bytes((uint8_t *)socket, sizeof(*socket));
        scheduler_wake_all(&udp_wait_queue);
        process_file_poll_wake();
        return 0;
    }

    return -1;
}

bool net_process_owned(struct process *p) {
    if(!p)return false;
    for(unsigned i=0;i<NET_PENDING_REQUESTS;i++)if(pending_requests[i].used && pending_requests[i].owner==p)return true;
    for(unsigned i=0;i<NET_LISTENERS;i++)if(listeners[i].used && listeners[i].owner==p)return true;
    for(unsigned i=0;i<TCP_MAX_CONNECTIONS;i++)if(tcp_connections[i].state!=TCP_STATE_EMPTY && tcp_connections[i].owner==p)return true;
    for(unsigned i=0;i<UDP_MAX_SOCKETS;i++)if(udp_sockets[i].used && udp_sockets[i].owner==p)return true;
    return false;
}
void net_process_cleanup(struct process *process) {
    if (process == 0) {
        return;
    }

    for (uint64_t i = 0; i < NET_PENDING_REQUESTS; i++) {
        if (pending_requests[i].used && pending_requests[i].owner == process) {
            struct net_listener *listener = find_listener_for_port(pending_requests[i].port);
            if (listener == 0 || listener->refs == 0) {
                pending_requests[i].used = false;
            } else {
                pending_requests[i].owner = 0;
            }
        }
    }

    for (uint64_t i = 0; i < NET_LISTENERS; i++) {
        if (listeners[i].used && listeners[i].owner == process) {
            if (listeners[i].refs == 0) {
                listener_by_port[listeners[i].port]=0;
                listeners[i].used = false;
            } else {
                listeners[i].owner = 0;
            }
        }
    }

    for (uint64_t i = 0; i < TCP_MAX_CONNECTIONS; i++) {
        if (tcp_connections[i].state != TCP_STATE_EMPTY &&
            tcp_connections[i].owner == process) {
            struct tcp_connection *connection = &tcp_connections[i];
            struct net_listener *listener = find_listener_for_port(connection->local_port);
            bool inherited_backlog = !connection->accepted && !connection->outbound &&
                listener != 0 && listener->refs != 0;
            if (connection->refs == 0 && !inherited_backlog) {
                close_connection(&tcp_connections[i]);
            } else {
                tcp_connections[i].owner = 0;
            }
        }
    }

    for (uint64_t i = 0; i < UDP_MAX_SOCKETS; i++) {
        if (udp_sockets[i].used && udp_sockets[i].owner == process) {
            if (udp_sockets[i].refs == 0) {
                clear_bytes((uint8_t *)&udp_sockets[i], sizeof(udp_sockets[i]));
            } else {
                udp_sockets[i].owner = 0;
            }
        }
    }
}

void net_process_wake(struct process *process) {
    (void)process;
    scheduler_wake_all(&accept_wait_queue);
    scheduler_wake_all(&read_wait_queue);
    scheduler_wake_all(&connect_wait_queue);
    scheduler_wake_all(&write_wait_queue);
    scheduler_wake_all(&udp_wait_queue);
    process_file_poll_wake();
}
