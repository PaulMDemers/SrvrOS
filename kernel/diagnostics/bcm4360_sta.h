#ifndef SRVROS_BCM4360_STA_H
#define SRVROS_BCM4360_STA_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

/* Local 6.30.223.271 amd64 STA interface, per wlc_pub.h and wlioctl.h.
 * Only the explicit receive and management trials can request a bounded PCI DMA window. */
struct sta_revision {
    uint32_t vendor, device, radio, chiprev, core, board, board_vendor, boardrev;
    uint32_t driver, ucode, bus, chip, phy, phyrev, analog, package, nvram;
};
enum sta_mode { STA_PREPARE, STA_RECEIVE, STA_PASSIVE, STA_TX_HOLD, STA_PROBE_ONCE, STA_ASSOCIATE };
/* Pinned amd64 STA prio2fifo. Invalid priorities never select a ring. */
static inline unsigned sta_tid_queue(unsigned tid) {
    static const uint8_t fifo[8]={1,0,0,1,2,2,3,3};
    return tid<8?fifo[tid]:4;
}
enum { STA_RX_BA_MAX=4, STA_RX_BA_BYTES=128+33, STA_HTTP_TX_MAX=1+3*12, STA_LEASE_TX_MAX=4096,
       STA_DATA_BAR_MAX=16, STA_LINK_MAX=16+STA_LEASE_TX_MAX+STA_RX_BA_MAX+STA_DATA_BAR_MAX, STA_BAR_BYTES=128+16+4 };
/* One directed exchange. Only public wire messages cross this boundary.
 * The password, PMK, PTK and unwrapped keys never enter the STA arena. */
enum { STA_LEASE_PLAIN=336, STA_DATA_BODY_MAX=1500+8+16, STA_GET_BYTES=56 };
static inline bool sta_data_body(unsigned n) {
    /* LLC/SNAP, IPv4 header or ARP, and CCMP header plus tag. */
    return n>=8+20+16 && n<=STA_DATA_BODY_MAX;
}
enum { STA_DATA_RX=16 };
struct sta_ciphertext {
    unsigned size;
    uint8_t frame[2048];
};
struct sta_data {
    bool (*pump)(void);
    unsigned tx_size;
    uint8_t destination[6];
    uint8_t tx[26+STA_DATA_BODY_MAX];
    unsigned head;
    struct sta_ciphertext rx[STA_DATA_RX];
};
struct sta_proof {
    void (*network)(struct sta_data *);
    struct sta_data data;
    bool (*advance)(bool third);
    bool (*install)(void);
    bool (*activate)(void);
    bool (*verify)(const uint8_t *,size_t);
    unsigned protected_size;
    uint8_t protected_frame[2048];
    unsigned size;
    unsigned reply_size;
    uint8_t rx[1123],reply[127],station_ie[28];
};
struct sta_link {
    unsigned stage,check,kind,header,length,queued,published,finished,freed;
    unsigned tx_slots[4],tx_wraps[4],tx_recycled;
    unsigned queue,done[4],proof_step,proof_error,m2,m2_queue,m2_length,m2_kind,m2_check,m2_polls;
    bool sending,m2_released,m3,verified;
    unsigned m4,m4_check,m4_length,m4_queue,m4_kind,m4_polls,protected_rx,protected_checked;
    bool installed,m4_released,active,removed,protected_valid,repeat_m3;
    unsigned data_tx,data_check,data_queue,data_kind,data_length,data_polls,data_released;
    unsigned data_rx,data_pending,data_peak,data_drops;
    bool data_mode,data_fault;
    unsigned ba_seq,ba_check,ba_tid,ba_window,ba_sent,m2_tid;
    uint8_t ba_body[9];
    unsigned ba_reply,ba_accepted,bar_seq,bar_check,bar_advance,bar_sent;
    bool bar_released;
    unsigned data_sequence,sync_seq,sync_check,sync_fifo,sync_kind,sync_lag;
    unsigned sync_mapped,sync_sent,sync_released;
    unsigned sync_chained,sync_deferred,sync_tail;
    bool sync_parked;
    /* Inbound ADDBA and the corresponding STA response are independent
     * of our outbound ADDBA/M2 pair. A request expires at callback exit. */
    unsigned rxba_seen,rxba_valid,rxba_mapped,rxba_check,rxba_sent,rxba_released;
    unsigned rxba_tid,rxba_limit,rxba_window,rxba_status,rxba_seq,rxba_candidate,rxba_type;
    unsigned rxba_fifo,rxba_queues,rxba_tids;
    bool rxba_pending;
    uint8_t rxba_token,rxba_reply[9];
    unsigned station_bytes,raw_m1,raw_m3,sta_m3,peer_exit,peer_reason;
    bool default_ie,rx_conflict;
    /* A live management indication requests orderly lease retirement.
     * Association-time peer exits remain hard handshake failures. */
    bool link_departed;
    unsigned peer_beacons;
    uint64_t last_peer_us;
    unsigned probes,auth,assoc,leave,auth_reply,assoc_reply,auth_status,assoc_status;
    unsigned polls,services,tx_only,processed,channel,scan_channel,read_error;
    unsigned callbacks,delivered,eapol,mac,irq,rx_irq;
    unsigned auth_format,auth_check,blocked_stage;
    unsigned leave_reason,leave_peer,leave_polls,listen_polls,m1;
    bool leave_released;
    unsigned peer_spec,probe_center,live_spec,spec_error,width,primary,channel_checks;
    unsigned startup_spec,startup_error,probe_spec,probe_bytes,tx_spec,tx_bytes;
    unsigned header_flags,home_checks;
    bool center_conflict;
    bool associated,disconnected;
};
struct sta_probe {
    unsigned gate,channel,scan_channel,initial,producer,reader,fault,polls;
    unsigned check,before,after,frames,candidates,responses,addressed,matching;
    bool sent,consumed;
};
struct sta_hold {
    unsigned phase,error,cancel,events,event,status,waits;
    unsigned maps,unmaps,requests,queue,offset,length,flags,control,kind,header;
    bool active,held,verified,idle,cleared;
};
struct sta_scan {
    bool allowed[197],visited[197];
    unsigned passive,phase,error,polls,visits,events,status,mac,refreshes,bytes,version,count;
    unsigned start_mac,delta,changed,transitions,hw_channel,scan_channel;
    unsigned partials,home_reads,fetches,capacity,retries,probes,readable,visits_low;
    unsigned wsec_error,auth_error,supp_error;
    unsigned policy_step,policy_error,restore_error,prior_auth,prior_wsec;
    bool policy_verified,policy_restored;
    unsigned tx_base[4],tx_control[4],tx_paused,tx_seen,tx_stops,tx_resumes,tx_repeats;
    unsigned tx_empty_before,tx_empty_after,tx_min_bytes;
    unsigned tx_offset,tx_width,tx_wanted,tx_before,tx_after,tx_state;
    bool complete,query,focus_retried;
    unsigned infra,auth,station_ready,station_error;
    unsigned set_infra,set_auth,read_infra,read_auth,named_auth,read_addr,read_public;
    unsigned station_sources,station_samples;
    bool live_peer;
    uint8_t station[6];
    uint32_t data[16384];
};
/* Diagnostic recipes deliberately stop after a small number of packets.
 * Ordinary Home recycles the rings for the lease lifetime. Reserve headroom
 * for 32-bit aggregate map counts and descriptor byte offsets. Per-poll,
 * outstanding descriptor, callback, replay and watchdog bounds still apply. */
static inline unsigned sta_lifetime_limit(bool personal,unsigned diagnostic) {
    return personal?(UINT32_MAX/16-4096):diagnostic;
}
struct sta_result;
struct sta_bus;
/* Optional translated, single-batch RX. The transport owns the only
 * producer store and returns CPU samples only after a verified drain. */
struct sta_batch {
    void *ctx;
    bool (*post)(void *,const struct sta_bus *,const struct sta_result *,const unsigned *addresses);
    bool (*finish)(void *,const struct sta_result *,uint8_t samples[8][2048]);
};
struct sta_bus {
    volatile uint8_t *regs, *ram;
    uint32_t base, ram_base;
    uint8_t *pool;
    uint32_t physical, capacity;
    unsigned (*read)(unsigned offset);
    bool (*write)(unsigned offset,unsigned value);
    uint64_t (*now)(void);
    bool (*delay)(uint64_t);
    void (*progress)(unsigned step,const char *name);
    bool (*watch)(int (*fn)(void *),void *,int *,struct sta_result *);
    void (*watch_stop)(void);
    bool (*before_listen)(void);
    bool (*master)(bool);
    struct sta_scan *scan,*focused;
    const char *target;
    unsigned target_size,target_channel;
    bool discovery_only; /* Wildcard scan without station policy writes. */
    bool single_batch; /* Fixed channel, no deferred work or refill. */
    bool retry_empty_focus;
    bool personal; /* One wildcard survey or one selected peer recheck. */
    bool (*scan_turn)(void);
    bool (*connect_turn)(void);
    bool (*prepare_peer)(void);
    struct sta_hold *hold;
    struct sta_probe *probe;
    struct sta_link *link;
    struct sta_proof *proof;
    bool (*valid_m1)(const uint8_t *,size_t);
    bool (*station_rsn)(const uint8_t *,unsigned);
    bool (*match_rsn)(const uint8_t *,unsigned);
    const uint8_t *join;
    void (*beacon)(const uint8_t *,unsigned,unsigned);
    const struct sta_batch *batch;
};
struct sta_result {
    unsigned error, refused, detail, allocated, peak, reads, writes, timers, pending, reclaimed;
    unsigned irq_ticks,irq_offset,milestones,object_writes;
    uint64_t up_us,probe_us;
    unsigned step,last_reg,last_delay,callbacks;
    bool timed_out;
    unsigned bands,channels,radio,init_calls,reset_calls,up_error,mpc_error,down_pending;
    unsigned ring_count,map_count,unmaps,active,rx_maps,tx_maps,packets;
    unsigned ring_live,ring_prior,ring_frees,ring_heads;
    unsigned rx_ctl,rx_index,rx_high,rx_status,tx_enabled,ring_valid,staged;
    unsigned held,requested,initial_index,initial_base,verified;
    unsigned fill_check,fill_slot,fill_bytes,fill_flags,fill_high;
    unsigned channel,tune_error,rx_gate,rx_after,rx_error,rx_tail,completed,nonempty;
    unsigned aux[5][6],aux_writes,aux_changed,aux_ones,aux_holes,pcie_status;
    unsigned mac_before,mac_listen,mac_after,tsf_delta,mac_irq,rx_irq,polls;
    unsigned checked_frames,beacons,beacon_fcs;
    unsigned irq_mask,stopped_reader;
    unsigned rounds,dpc_calls,processed,consumed,refill_requests,refill_target,refilled,live_tail;
    unsigned first_count,first_refill,service_gate,service_ticks;
    unsigned idle_requests,idle_suppressed,idle_value,idle_readback,idle_refilled;
    unsigned ring_slots,ring_bytes,recycled,cached_peak,timer_calls,elapsed_us;
    unsigned timer_requests,timer_repeats,timer_value,timer_expected,timer_readback,timer_refilled,timer_mac;
    unsigned filter_refreshes,timer_return;
    bool service_more;
    bool filter_restored,irq_polled,irq_claimed,irq_deferred;
    unsigned tx_idle,other_rx,tx_fault,tx_index,tx_status;
    bool attempted,mastered,published,stopped,fenced,received;
    bool attached, queried, activation, up, powered, io_checked;
#ifdef SRVROS_PRO112_ATTACH_MODEL
    unsigned refusals;
    bool detach_started, detach_returned, transaction_clean;
#elif defined(SRVROS_PRO112_RX)
    int radio_error,channel_error;
    unsigned requested_channel,target_channel,scan_channel;
    bool init_returned,up_returned,down_returned,detach_started,detach_returned;
#endif
    struct sta_revision rev;
};
struct sta_timer_call { void (*fn)(void *); void *arg; };
int bcm4360_timer_service(void *);
int bcm4360_scan_service(void *);
int bcm4360_rx_service(void *);
bool bcm4360_watch_test(void);
bool bcm4360_watch_run(int (*fn)(void *),void *,int *,struct sta_result *);
void bcm4360_watch_stop(void);
unsigned sta_home_width(unsigned spec);
unsigned sta_channel_width(unsigned primary,unsigned spec);
static inline unsigned sta_primary_spec(unsigned ch) {
    /* Restrict to non-DFS channels in the local profile. The hardware
     * channel list and both passive surveys are additional requirements. */
    if(ch>=1 && ch<=11)return 0x1000|ch;
    if((ch>=36 && ch<=48 && !(ch%4)) ||
       (ch>=149 && ch<=165 && (ch-149)%4==0))return 0xd000|ch;
    return 0;
}
bool sta_matches(uint16_t vendor,uint16_t device);
bool sta_attach(const struct sta_bus *bus,struct sta_result *result);
bool sta_prepare(const struct sta_bus *bus,struct sta_result *result);
bool air_bcm4360_packet_owner(uint64_t supervisor,uint64_t worker);
bool air_bcm4360_home_start(void);
bool air_bcm4360_home_turn(void);
bool air_bcm4360_connected_turn(uint64_t epoch,uint64_t polls,uint64_t packets,uint64_t beacons);
bool air_bcm4360_adaptive(void);
bool air_bcm4360_home_exited(void);
bool air_bcm4360_interactive(void);
void air_bcm4360_personal(bool automatic);
bool air_bcm4360_home_stop(void);
enum air_bcm_scope { AIR_BCM_ATTACH, AIR_BCM_PREPARE, AIR_BCM_PASSIVE, AIR_BCM_HOLD, AIR_BCM_PROBE, AIR_BCM_ASSOC, AIR_BCM_WPA, AIR_BCM_CHECK, AIR_BCM_HOME, AIR_BCM_PROFILES, AIR_BCM_TRANSFER };
bool air_bcm4360_probe(enum air_bcm_scope scope);
void air_bcm4360_prepare(enum sta_mode mode);
void air_bcm4360_prove(uint8_t pmk[32],uint8_t nonce[32],bool dhcp,uint8_t next_nonce[32],bool client);
void air_bcm4360_result(void);
bool air_bcm4360_retired(void);
#endif
