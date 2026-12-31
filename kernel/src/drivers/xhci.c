#ifdef SRVROS_PRO121_ORDER
#include "../arch/x86_64/pro121_order.h"
#endif
#include <srvros/usb_control.h>
#ifdef SRVROS_AIR71_CPU_WAKE
#include "../air71_cpu_wake.h"
/* Only set inside the CPU0 worker's IRQ-masked drain. Other event consumers
 * (including synchronous storage and probe polling) do not own these counts. */
static struct usb_counts *worker_pass;
#define USB_OBSERVE(field) do { if (worker_pass) worker_pass->field++; } while (0)
#else
#define USB_OBSERVE(field) ((void)0)
#endif
#include <srvros/device_abi.h>
#include <srvros/wifi_service.h>
#include <srvros/heap.h>
#include <srvros/net_device.h>
#include <srvros/net.h>
#include <srvros/usb_ecm.h>
#include <srvros/usb_uvc.h>
#include <srvros/mt76_probe.h>
#include <srvros/mt76_fence5.h>
#include <srvros/mt76_bringup.h>
#include <srvros/mt76_mcu.h>
#include <srvros/mt76_mac_cycle.h>
#include <srvros/mt76_calibration.h>
#include <srvros/mt76_poweron_calibration.h>
#include <srvros/mt76_rx.h>
#include <srvros/mt76_rx_window.h>
#include <srvros/mt76_discovery.h>
#include <srvros/mt76_scan.h>
#include <srvros/mt76_scan_batch.h>
#include <srvros/mt76_channel_plan.h>
#include <srvros/mt76_channel_tune.h>
#include <srvros/mt76_radio.h>
#include <srvros/mt76_rx.h>
#include <srvros/latency.h>
#include <srvros/console.h>
#include <srvros/keyboard.h>
#include <srvros/mouse.h>
#include "air61_delivery.h"
#include <srvros/pci.h>
#include <srvros/pmm.h>
#include <srvros/scheduler.h>
#include <srvros/sha256.h>
#include <srvros/timer.h>
#include <srvros/vmm.h>
#include <srvros/xhci.h>
#include <srvros/block.h>
#include <srvros/usb_storage.h>
#include <srvros/apple_trackpad.h>
#include <srvros/trackpad_pointer.h>

#include <stdbool.h>
#include <stdint.h>

#define XHCI_CLASS_SERIAL_BUS 0x0c
#define XHCI_SUBCLASS_USB 0x03
#define XHCI_PROG_IF_XHCI 0x30
#define XHCI_MMIO_VIRTUAL_BASE 0xffffc00120000000ull
#define XHCI_MMIO_MAP_SIZE (64ull * 1024ull)
#define XHCI_TRB_COUNT 64
#define XHCI_EVENT_TRB_COUNT 64
#define XHCI_MAX_PORTS 32
#define XHCI_MAX_DEVICES 32
#define XHCI_MAX_HUB_PORTS 15
#define XHCI_MAX_PROTOCOLS 8
#ifndef XHCI_RESET_TIMEOUT
#define XHCI_RESET_TIMEOUT 10000000ull
#endif
#ifndef XHCI_COMMAND_TIMEOUT
#define XHCI_COMMAND_TIMEOUT 10000000ull
#endif
#ifndef XHCI_HALT_TIMEOUT
#define XHCI_HALT_TIMEOUT XHCI_RESET_TIMEOUT
#endif
#ifndef XHCI_TRANSFER_TIMEOUT
#define XHCI_TRANSFER_TIMEOUT 20000000ull
#endif
#define XHCI_INPUT_PROBE_TICKS_PER_SECOND 100ull
#define XHCI_INPUT_PROBE_TSC_PER_SECOND 3000000000ull
#define XHCI_INPUT_PROBE_SPIN_LIMIT 4000000ull

#define XHCI_USBCMD_RUN 0x00000001u
#define XHCI_USBCMD_HCRST 0x00000002u
#define XHCI_USBCMD_INTE 0x00000004u
#define XHCI_USBSTS_HCH 0x00000001u
#define XHCI_USBSTS_EINT 0x00000008u
#define XHCI_USBSTS_CNR 0x00000800u
#define XHCI_EXT_CAP_LEGACY 0x01
#define XHCI_EXT_CAP_SUPPORTED_PROTOCOL 0x02
#define XHCI_LEGACY_BIOS_OWNED (1u << 16)
#define XHCI_LEGACY_OS_OWNED (1u << 24)
/* USBLEGCTLSTS: preserve reserved/RO bits; clear enables and W1C events. */
#define XHCI_LEGACY_PRESERVE ((7u << 1) | (0xffu << 5) | (7u << 17))
#define XHCI_LEGACY_EVENTS (7u << 29)

#define XHCI_OP_USBCMD 0x00
#define XHCI_OP_USBSTS 0x04
#define XHCI_OP_PAGESIZE 0x08
#define XHCI_OP_DNCTRL 0x14
#define XHCI_OP_CRCR 0x18
#define XHCI_OP_DCBAAP 0x30
#define XHCI_OP_CONFIG 0x38
#define XHCI_OP_PORTS 0x400
#define XHCI_PORTSC_CCS 0x00000001u
#define XHCI_PORTSC_PED 0x00000002u
#define XHCI_PORTSC_PR 0x00000010u
#define XHCI_PORTSC_PP 0x00000200u
#define XHCI_PORTSC_CHANGE_MASK 0x00fe0000u
#define XHCI_PORTSC_CSC (1u << 17)
#define XHCI_PORTSC_WRC (1u << 19)
#define XHCI_PORTSC_PRC (1u << 21)
#define XHCI_PORTSC_RESET_CHANGES (XHCI_PORTSC_WRC | XHCI_PORTSC_PRC)
#define XHCI_PORTSC_PLC (1u << 22)
#define XHCI_PORTSC_PLS (15u << 5)
#define XHCI_PORTSC_LWS (1u << 16)
#define XHCI_PORTSC_U3 (3u << 5)
#define XHCI_STOP_SUSPEND (1u << 23)
/* PORTSC neutral writes preserve RO/RWS fields, never PED (RW1C), reset
 * strobes, or change acknowledgements. PLS writes need LWS, which stays clear. */
#define XHCI_PORTSC_RO ((1u << 0) | (1u << 3) | (0xfu << 10) | (1u << 30))
#define XHCI_PORTSC_RWS ((0xfu << 5) | (1u << 9) | (3u << 14) | (7u << 25))

#define XHCI_INTR0 0x20
#define XHCI_INTR_IMAN 0x00
#define XHCI_INTR_IMOD 0x04
#define XHCI_INTR_ERSTSZ 0x08
#define XHCI_INTR_ERSTBA 0x10
#define XHCI_INTR_ERDP 0x18

#define XHCI_TRB_TYPE_ENABLE_SLOT 9
#define XHCI_TRB_TYPE_DISABLE_SLOT 10
#define XHCI_TRB_TYPE_LINK 6
#define XHCI_TRB_TYPE_NORMAL 1
#define XHCI_TRB_TYPE_SETUP_STAGE 2
#define XHCI_TRB_TYPE_DATA_STAGE 3
#define XHCI_TRB_TYPE_STATUS_STAGE 4
#define XHCI_TRB_TYPE_ADDRESS_DEVICE 11
#define XHCI_ADDRESS_BSR (1u << 9)
#define XHCI_TRB_TYPE_CONFIGURE_ENDPOINT 12
#define XHCI_TRB_TYPE_EVALUATE_CONTEXT 13
#define XHCI_TRB_TYPE_RESET_ENDPOINT 14
#define XHCI_TRB_TYPE_SET_DEQUEUE 16
#define XHCI_TRB_TYPE_STOP_ENDPOINT 15
#define XHCI_TRB_TYPE_NOOP 23
#define XHCI_TRB_TYPE_TRANSFER_EVENT 32
#define XHCI_TRB_TYPE_COMMAND_COMPLETION 33

#define XHCI_TRB_IOC (1u << 5)
#define XHCI_TRB_ISP (1u << 2)
#define XHCI_TRB_IDT (1u << 6)
#define XHCI_SETUP_TRT_OUT (2u << 16)
#define XHCI_SETUP_TRT_IN (3u << 16)
#define XHCI_SETUP_TRT_NONE (0u << 16)
#define XHCI_DATA_DIR_IN (1u << 16)
#define XHCI_STATUS_DIR_IN (1u << 16)

#define USB_REQ_SET_PROTOCOL 11
#define USB_CLASS_HID 3
#define USB_HUB_STATUS_CHANGE_MASK 0xffff0000u
#define USB_HID_SUBCLASS_BOOT 1
#define USB_HID_PROTOCOL_KEYBOARD 1
#define USB_HID_PROTOCOL_MOUSE 2
#define USB_ENDPOINT_INTERRUPT 3

struct xhci_trb {
    uint32_t parameter_low;
    uint32_t parameter_high;
    uint32_t status;
    uint32_t control;
} __attribute__((packed));

struct xhci_erst_entry {
    uint64_t ring_segment_base;
    uint32_t ring_segment_size;
    uint32_t reserved;
} __attribute__((packed));

struct xhci_port_state {
    uint32_t portsc;
    uint32_t initial_portsc;
    uint32_t reset_portsc;
    const char *reset_result;
    uint8_t reset_attempts;
    uint8_t slot_type;
    uint8_t protocol_index;
};

struct xhci_protocol {
    bool present;
    uint8_t first_port;
    uint8_t port_count;
    uint8_t slot_type;
    uint16_t revision;
    char name[5];
};

struct xhci_bulk_endpoint {
    uint8_t dci, burst;
    uint16_t packet;
    uint64_t ring_phys, enqueue;
    struct xhci_trb *ring;
    bool cycle;
};

#define XHCI_NET_QUEUE 8
struct xhci_network_endpoint {
    struct xhci_bulk_endpoint hw;
    uint64_t buffer_phys,trb;
    uint8_t *buffer;
    uint32_t requested,remaining;
    uint8_t completion;
    bool pending,done;
};
struct xhci_network {
    struct usb_ecm_config config;
    struct usb_ecm_link link;
    struct xhci_network_endpoint ep[3]; /* TX, RX, notifications */
    bool ready,failed,polling,tx_zero,tx_suspended,registered;
    uint8_t mac[6];
    unsigned head,count;
    uint16_t length[XHCI_NET_QUEUE];
    uint8_t queue[XHCI_NET_QUEUE][NET_DEVICE_FRAME_MAX];
    uint64_t tx_started,tx_packets,rx_packets,drops,errors,notifications,notify_completed_us;
};

/* Independent endpoint on the same physical USB slot as the keyboard.
 * Capture only until real reports validate the transport and contact model. */
struct xhci_trackpad_endpoint {
    bool candidate,ready,pending,cycle;
    uint8_t dci,interval,report_type;
    uint16_t packet;
    uint64_t ring_phys,buffer_phys,enqueue,trb;
    struct xhci_trb *ring;
    uint8_t *buffer;
    uint64_t reports,contact_reports,button_reports,malformed,errors;
    uint32_t last_length,last_completion;
    struct apple_trackpad_frame frame;
    struct trackpad_pointer pointer;
    uint64_t vertical_commits, tap_pending_frames, typing_two_frames;
    uint64_t scroll_positive, scroll_negative, secondary_presses;
    uint64_t scroll_events,typing_suppressed,palm_suppressed,typing_until;
    uint64_t drag_frames,drag_rebases,drag_handoffs,tap_primary,tap_secondary;
    uint32_t max_touch_major,max_touch_minor;
    uint64_t pointer_motion, pointer_events,pointer_buttons,pointer_cancels,held_motion;
    uint64_t lifts;
    uint64_t last_contact_us;
    struct input_timing contact_gap,rearm_time;
    uint32_t max_contacts;
    struct xhci_trackpad_sample samples[XHCI_TRACKPAD_SAMPLES];
};

/* One retained main-packet IN endpoint, independent of MCU replies. */
struct xhci_wifi_passive {
    bool attempted,waiting,wait_complete,capture_attempted,complete,inspected,beacon;
    uint64_t waited_us;unsigned polls,actual,view_status,beacon_status,consumed,mpdu;
    uint16_t frame_control,interval;uint8_t ssid_size,channel;
    bool privacy,rsn,wpa,probe_response,ds_present;
};
struct xhci_wifi_window {
    struct mt76_rx_window state;
    struct mt76_rx_window_plan plan;
    bool prepared, polling, delivered, initial_early;
};
struct xhci_wifi_channel {
    struct mt76_channel_preview state;
    bool active,pinned,forward_failed,last_failed_write,cleanup_started,cleanup_bad;
    unsigned forward,callbacks,exchanges,owned_checks,cleanup_phase,guard_index,restore_index;
    uint16_t published,cleanup_mask;
    uint64_t identity[18];
};
struct xhci_wifi_tune_event { uint32_t value; uint16_t address; uint8_t kind,poll; };
struct xhci_wifi_tune {
    struct mt76_channel_tune state;
    bool active,pinned,forward_failed,last_failed_write,cleanup_gate;
    unsigned callbacks,exchanges,owned_checks,pos,count,after_vco,observe_at;
    bool observing;
    uint16_t published;
    uint64_t identity[18];
    struct xhci_wifi_tune_event event[384];
};
struct xhci_wifi_rx {
    struct xhci_bulk_endpoint ep;
    uint64_t buffer_phys,trb,stop_dequeue,waited_us;
    uint8_t *buffer;
    uint32_t requested,remaining,completion,stop_state;
    unsigned reads,posts,events,late_events;
    uint32_t guards[2][3];
    bool active,attempted,configured,pending,done,stopping,stop_attempted,stopped,failed,wait_ok,passive_during_wait;
};

struct xhci_wifi_retry {
    uint8_t *buffer;
    uint64_t physical,identity[2];
    unsigned events,completion,remaining,late;
    bool enabled,attempted,posted;
};
struct xhci_wifi_burst {
    uint8_t *buffer[9];
    uint64_t physical[9],pin_pointer[9],pin_physical[9];
    struct mt76_rx_window_plan plan;
    struct mt76_rx_window state;
    unsigned first,posts,late,early_events,early_completion,early_remaining;
    bool enabled,prepared,delivered;
};
struct xhci_wifi_receive {
    struct xhci_bulk_endpoint ep;
    struct mt76_mac_cycle mac;
    struct mt76_rx_view view;struct mt76_rx_beacon beacon;
    struct xhci_wifi_retry retry;
    struct xhci_wifi_burst burst;
    uint64_t buffer_phys,trb,dequeue,identity[6],elapsed_us;
    uint8_t *buffer;
    unsigned reads,writes,waits,polls,stalled,events,late,completion,remaining,actual,view_status,beacon_status;
    uint32_t guards[4];
    bool attempted,active,retarget_attempted,retargeted,posted,pending,done;
    bool stopping,stop_attempted,stopped,mac_active,mac_quiescent,polling,during_window,failed,complete,inspected;
};
struct xhci_wifi_scan {
    bool attempted,active,failed;
    unsigned index,completed,late;
    struct { struct xhci_wifi_tune tune; struct xhci_wifi_receive receive; } visit[3];
    struct mt76_scan_input input[3];
    struct mt76_scan result;
    struct mt76_scan_batch_visit batch_visit[3];
    struct mt76_scan_batch batch;
    bool channel_diagnosis_attempted,channel_diagnosis_complete;
    uint8_t advertised_channel[3][8];
};
/* Diagnostic state only: no completion/ownership authority or recovery grant. */
enum wifi_mcu_bulk_result {
    WIFI_MCU_BULK_NONE, WIFI_MCU_BULK_REFUSED, WIFI_MCU_BULK_SUCCESS,
    WIFI_MCU_BULK_COMPLETION_FAILED, WIFI_MCU_BULK_ELAPSED,
    WIFI_MCU_BULK_STALLED, WIFI_MCU_BULK_CLOCK_REVERSED
};
struct xhci_wifi_mcu_bulk_receipt {
    uint64_t sequence,elapsed_us,trb,ring,endpoint_dequeue;
    unsigned dci,requested,reason,completion,remaining,flags,endpoint_state;
    unsigned event_start,event_end,event_start_cycle,event_end_cycle,polls,dispatched;
    bool endpoint_valid;
    /* Diagnostic publication pins and later RAM/event snapshots only. */
    struct xhci_trb *published_ring;
    uint64_t published_parameter;
    unsigned published_slot,published_cycle;
    struct {
        bool valid;
        unsigned index,producer_index,producer_cycle,expected_cycle;
        uint64_t expected_parameter,submitted_parameter,link_parameter;
        uint32_t submitted_status,submitted_control,link_status,link_control;
    } ring_observation;
    struct {
        bool valid,overflow;
        unsigned slot,seen,transfers,relevant,exact,samples,dropped;
        struct xhci_trb sample[4];
    } events;
};
/* Calibration-only observations. No payload bytes, ownership or recovery grant. */
struct xhci_wifi_mcu_loss_snapshot {
    unsigned valid,nonzero,stable,reply_match,sequence,event,length;
    unsigned consumer,cycle,available;
    struct xhci_trb next;
};
struct xhci_wifi_mcu_loss_trace {
    uint64_t sequence,trb,buffer_phys,ring_phys,start_us,elapsed_us;
    uint8_t *buffer;
    struct xhci_trb *ring;
    unsigned slot,step,published,consumed,consumed_exact,dispatched,dispatched_exact,claimed;
    unsigned overflow,late_attempted,late_completed,late_reason,original_reason,original_flags,final_flags;
    struct xhci_wifi_mcu_loss_snapshot original,final;
};
struct xhci_home_channel {
    bool attempted,complete;
    unsigned sampled,writes,verified,commands;
    uint32_t before[MT76_HOME_CHANNEL_COUNT];
};
struct xhci_wifi_mcu {
    struct xhci_bulk_endpoint response;
    uint64_t bulk_sequence;
    struct xhci_wifi_mcu_bulk_receipt last_bulk,bulk_failure;
    bool bulk_failure_valid;
    struct xhci_wifi_mcu_loss_trace loss_trace;
    uint64_t buffer_phys, trb;
    uint8_t *buffer;
    uint32_t remaining, requested, completion;
    uint8_t dci;
    bool attempted, configured, pending, done, failed;
    bool identity_validated, write_attempted, write_validated, pair_attempted, timing_active;
    struct mt76_mcu_timing timing;
    int timing_sent;
    struct mt76_mcu_mac mac;
    struct mt76_mcu_mac format;
    unsigned format_submitted;
    bool format_active;
    struct mt76_bbp_probe bbp;
    bool bbp_active;
    struct mt76_mcu_mac compact[MT76_MCU_COMPACT_PHASES];
    unsigned compact_next, compact_limit, compact_submitted[MT76_MCU_COMPACT_PHASES];
    bool compact_mode, compact_active;
    bool txbe_observe_active, txbe_first_active, txbe_first_submitted, txbe_second_mode;
    bool clock_mode,clock_active,clock_submitted,clock_pair_mode;
    struct mt76_clock_probe clock;
    bool bbp_after_mac_mode,bbp_switch_mode,bbp_switch_active;
    unsigned bbp_switch_submitted;
    struct mt76_bbp_switch bbp_switch;
    bool dcoc_mode,dcoc_active,dcoc_submitted;
    struct mt76_dcoc dcoc;
    bool skey_mode,skey_active;
    unsigned skey_submitted;
    struct mt76_skey skey;
    bool wcid_mode,wcid_active;
    unsigned wcid_submitted;
    struct mt76_wcid wcid;
    bool mac_tail_mode,mac_tail_active;
    unsigned mac_tail_submitted;
    struct mt76_mac_tail mac_tail;
    bool mac_fixed_mode,mac_fixed_active;
    unsigned mac_fixed_submitted;
    struct mt76_mac_fixed mac_fixed;
    bool efuse_map_mode,efuse_map_active;
    struct mt76_efuse_map efuse_map;
    struct mt76_efuse_map_gate efuse_map_gate;
    bool rf_probe_mode,rf_probe_active,rf_probe_submitted;
    unsigned rf_probe_reads;
    struct mt76_rf_probe rf_probe;
    bool rf_central_mode,rf_central_active;
    unsigned rf_central_submitted;
    struct mt76_rf_central rf_central;
    bool rf_six_mode,rf_six_active;
    unsigned rf_six_submitted;
    enum mt76_mcu_timing_status rf_central_status;
    struct mt76_rf_six rf_six;
    bool rf_csr_mode,rf_csr_active;
    unsigned rf_csr_submitted;
    struct mt76_rf_csr rf_csr;
    bool rf_bank5_mode,rf_bank5_active;
    unsigned rf_bank5_submitted;
    struct mt76_rf_table rf_bank5;
    bool rf_bank6_mode,rf_bank6_active;
    unsigned rf_bank6_submitted;
    struct mt76_rf_table rf_bank6;
    bool rf_vga_mode,rf_vga_active;
    unsigned rf_vga_submitted;
    struct mt76_rf_table rf_vga;
    bool rf_g20_mode,rf_g20_active;
    unsigned rf_g20_submitted;
    struct mt76_rf_table rf_g20;
    bool channel_state_mode,channel_state_active,channel_observe_mode,vco_ready_mode,usb_cycle_mode,usb_cycle_active;
    struct mt76_usb_cycle usb_cycle;
    unsigned usb_cycle_submitted;
    bool bw_observe_mode,bw_observe_active;
    unsigned bw_observe_submitted;
    struct mt76_bw_observe bw_observe;
    bool bbp20_mode,bbp20_active;unsigned bbp20_submitted;struct mt76_bbp20 bbp20;
    bool channel_probe_mode,channel_probe_active;unsigned channel_probe_submitted;struct mt76_channel_probe channel_probe;
    bool band2g_mode,band2g_active,band_mac_active;unsigned band2g_submitted,band_mac_submitted;struct mt76_rf_table band2g;struct mt76_band_mac band_mac;
    bool synth1_mode,synth1_active;unsigned synth1_submitted;struct mt76_synth1 synth1;
    bool post_mode,post_active,post_mac_active;unsigned post_submitted,post_mac_submitted;struct mt76_rf_table post;struct mt76_post_mac post_mac;
    bool gain_mode,gain_active,gain_inventory_active;struct mt76_rx_fields gain_fields;struct mt76_efuse_map_gate gain_gate;unsigned gain_inventory_submitted;struct mt76_gain_inventory gain_inventory;
    bool channel_bbp_mode,channel_bbp_active;unsigned channel_bbp_submitted;struct mt76_channel_bbp channel_bbp;
    bool post_vco_mode,post_vco_active;unsigned post_vco_submitted,post_vco_delays;struct mt76_post_vco post_vco;
    bool passive_mode;struct xhci_wifi_passive passive;
    bool window_mode,window_long_mode,discovery_mode;struct xhci_wifi_window window;
    struct mt76_discovery discovery;unsigned discovery_checks;
    bool channel_mode;struct xhci_wifi_channel channel;
    bool tune_mode;struct xhci_wifi_tune tune;
    bool receive_mode;struct xhci_wifi_receive receive;
    bool scan_mode,scan_retry_mode,scan_batch_mode;struct xhci_wifi_scan scan;
    bool poweron_mode,poweron_active;unsigned poweron_ops,poweron_reads,poweron_writes,poweron_waits,poweron_commands,poweron_ack_mask;struct mt76_calibration poweron;
    bool cal_probe_mode,cal_probe_active;unsigned cal_probe_ops,cal_probe_reads,cal_probe_writes,cal_probe_waits;struct mt76_calibration_probe cal_probe;
    bool rx_lifecycle_mode,mac_cycle_mode;struct xhci_wifi_rx rx;struct mt76_mac_cycle mac_cycle;
    bool agc_state_mode,agc_state_active;unsigned agc_state_submitted;struct mt76_agc_state agc_state;
    unsigned channel_state_submitted;
    struct mt76_channel_state channel_state;
    bool path_mode,path_active;
    unsigned path_submitted;
    struct mt76_path path;
    bool rf_wait_mode,rf_wait_active;
    unsigned rf_wait_submitted,rf_wait_delays;
    struct mt76_rf_wait rf_wait;
    bool rf_cal_mode,rf_cal_active;
    unsigned rf_cal_submitted;
    struct mt76_rf_cal rf_cal;
    bool rf_trim_mode,rf_trim_active;
    unsigned rf_trim_submitted;
    struct mt76_rf_table rf_trim;
    bool trim_fields_active;
    struct mt76_trim_fields trim_fields;
    struct mt76_efuse_map_gate trim_fields_gate;
    bool rf_table_mode,rf_table_active;
    unsigned rf_table_submitted;
    struct mt76_rf_table rf_table;
    struct xhci_home_channel home_channel;
    bool home_baseline_attempted,home_baseline_complete;
    unsigned home_baseline_writes,home_baseline_verified;
    bool rf_state_mode,rf_state_active;
    unsigned rf_state_submitted;
    struct mt76_rf_state rf_state;
    bool rf_write_mode,rf_write_active;
    unsigned rf_write_submitted;
    struct mt76_rf_write rf_write;
    bool ant_init_mode,ant_fields_active,ant_init_active;
    struct mt76_ant_fields ant_fields;
    struct mt76_efuse_map_gate ant_fields_gate;
    struct mt76_ant_init ant_init;
    unsigned ant_init_submitted;
    bool ant_snapshot_mode,ant_snapshot_active;
    unsigned ant_snapshot_submitted;
    struct mt76_ant_snapshot ant_snapshot;
    bool mac_board_mode,mac_board_active;
    unsigned mac_board_submitted;
    struct mt76_mac_board mac_board;
    bool mac_address_mode,mac_address_validate_mode,mac_header_active,mac_address_active;
    uint8_t mac_header_private[16];
    struct mt76_mac_header_result mac_header;
    struct mt76_efuse_map_gate mac_header_gate;
    struct mt76_mac_address_result mac_address;
    struct {
        bool attempted,ok,timeout,quarantined;
        unsigned operation,cc,residue,stage;
        int actual;
    } mac_address_usb;
    struct mt76_mac_address_gate mac_address_gate;
    bool table_mode,table_active,mac_snapshot_mode,mac_snapshot_active,mac_raw_mode;
    struct mt76_mac_snapshot mac_snapshot;
    bool mac_route_mode,mac_route_active,mac_route_submitted;
    bool mac_policy_mode,mac_policy_active,mac_policy_submitted;
    struct mt76_mcu_mac mac_policy;
    struct mt76_mcu_mac mac_protect;
    struct mt76_mcu_mac mac_contention;
    struct mt76_mcu_mac mac_txsw;
    struct mt76_mcu_mac mac_beacon;
    struct mt76_mcu_mac mac_vht;
    struct mt76_mcu_mac mac_buffer;
    struct mt76_mcu_mac mac_fce;
    struct mt76_mcu_mac mac_ampdu;
    bool mac_ampdu_mode,mac_ampdu_active,mac_ampdu_submitted;
    bool mac_fce_mode,mac_fce_active,mac_fce_submitted,mac_fce_validate;
    bool mac_buffer_mode,mac_buffer_active,mac_buffer_submitted;
    bool mac_vht_mode,mac_vht_active,mac_vht_submitted;
    bool mac_beacon_mode,mac_beacon_active,mac_beacon_submitted;
    bool mac_txsw_mode,mac_txsw_active,mac_txsw_submitted;
    bool mac_contention_mode,mac_contention_active,mac_contention_submitted;
    bool mac_protect_mode,mac_protect_active,mac_protect_submitted;
    bool mac_policy_observe,mac_policy_validate;
    uint32_t mac_policy_mismatch;
    struct mt76_mcu_mac mac_route;
    unsigned table_submitted;
    struct mt76_bbp_table table;
    bool txbe_access_active, txbe_access_submitted, txbe_direct_mode, txbe_direct_submitted;
    struct mt76_txbe_access txbe_access;
    uint64_t txbe_access_us[2][MT76_TXBE_SAMPLES];
    struct mt76_txbe_first txbe_first;
    uint64_t txbe_first_us[2][MT76_TXBE_SAMPLES];
    struct mt76_txbe_observation txbe_observation;
    uint64_t txbe_sample_us[MT76_TXBE_SAMPLES];
    struct mt76_mcu_mac bbp_batch;
    unsigned bbp_batch_submitted;
    bool bbp_batch_active;
    struct mt76_mcu_mac bbp_agc;
    unsigned bbp_agc_submitted;
    bool bbp_agc_active;
    struct mt76_mcu_mac bbp_front;
    unsigned bbp_front_submitted;
    bool bbp_front_active;
    struct mt76_mcu_mac bbp_setup;
    unsigned bbp_setup_submitted;
    bool bbp_setup_active;
    unsigned mac_submitted;
    bool mac_active;
};

struct xhci_wifi_firmware {
    bool ready, radio_reset_active, home_resident;
    struct mt76_home_state home;
    unsigned radio_reset_writes;
    struct mt76_radio_prepare radio_reset;
    struct xhci_wifi_mcu mcu;
    struct xhci_bulk_endpoint ep;
    uint64_t allocation, buffer_phys, scratch_phys, trb;
    uint8_t *buffer, *scratch;
    const uint8_t *image;
    size_t image_size, chunk;
    uint32_t remaining, cfg, descriptor;
    uint32_t wlan_before, wlan_after, cmb;
    bool wlan_valid, wlan_written, mac_startup_written, control_idt;
    uint32_t last_read_address, last_read_value, read_count;
    unsigned phase, completion;
    uint32_t control_count, control_cc, control_residue, control_stage;
    uint16_t control_value, control_index, control_length;
    uint8_t control_request, control_type;
    int control_actual;
    bool control_ok, control_timeout;
    uint64_t control_elapsed_us, control_dequeue;
    uint32_t control_ep_state;
    uint64_t control_setup, control_data, control_status;
    uint64_t stop_dequeue, stop_event_pointer;
    uint32_t stop_state, stop_event_cc, stop_event_residue;
    bool stop_attempted, stop_ok;
    uint32_t retry_mask, recovery_attempts, recovery_success;
    uint64_t retired_ring[2], retired_buffer[2], recovery_ring, recovery_buffer;
    bool configured, attempted, active, failed, pending, done, cfg_valid, descriptor_valid, reset_seen;
    struct mt76_prepare_session preparation;
    struct mt76_firmware_session upload;
};

enum rtl8188cu_power_phase {
    RTL8188CU_POWER_BEFORE_REGULATOR,
    RTL8188CU_POWER_AFTER_ISO_CLEAR,
    RTL8188CU_POWER_BEFORE_AUTO_ON,
    RTL8188CU_POWER_AFTER_AUTO_ON,
    RTL8188CU_POWER_FIRMWARE_READY,
    RTL8188CU_POWER_BEFORE_APS,
    RTL8188CU_POWER_BEFORE_RF_RELEASE,
    RTL8188CU_POWER_AFTER_RF_RELEASE,
    RTL8188CU_POWER_PHASE_COUNT,
};

static bool hotplug_enabled,hotplug_enumerating;
#include "hid_mouse.inc"

struct xhci_device {
    struct hid_mouse_layout mouse_layout;
    uint8_t mouse_directions, wheel_directions;
    bool wheel_reported;
    bool hotplug_managed,media_pending,boot_media,hid_counted,configuration_counted;
    uint16_t hub_insertions,boot_retry_ports,hub_empty_ports;
    bool hub_powering,boot_scan_pending;
    uint64_t hub_insert_after;
    bool present;
    bool ep0_quarantined;
    bool retry_full_descriptor;
    bool wifi_probe_attempted, wifi_probe_ok;
    bool rtl8188cu_probe_attempted,rtl8188cu_identified;
    bool rtl8188cu_firmware_attempted,rtl8188cu_firmware_active;
    bool rtl8822bu_probe_attempted,rtl8822bu_identified;
    bool rtl8822bu_firmware_attempted,rtl8822bu_firmware_active;
    bool rtl8188cu_firmware_ready;
    uint64_t rtl8188cu_download_started_us;
    uint32_t rtl8188cu_power_samples[RTL8188CU_POWER_PHASE_COUNT];
    unsigned rtl8188cu_power_valid;
    struct mt76_identity wifi_identity;
    bool wifi_calibration_attempted, wifi_calibration_active, wifi_efuse_control_valid;
    uint32_t wifi_efuse_control;
    struct xhci_wifi_firmware firmware;
    bool addressed;
    bool configured;
    bool removed,control_pending,control_failed;
    bool retiring,slot_disabled,wifi_replaced;
    bool control_short,control_recovery_attempted,hub_status_pending;
    uint8_t control_completion,control_td_count,hub_poll_port;
    uint64_t control_td[3],retired_ep0_ring_phys,hub_status_since;
    uint64_t retired_interrupt_ring_phys;
    bool interrupt_recovery_attempted,interrupt_stop_verified;
    bool hid_keyboard;
    bool hid_mouse;
    bool hid_boot_mouse;
    bool hid_boot_keyboard;
    bool hid_absolute_pointer;
    bool hid_have_absolute;
    bool interrupt_pending;
    bool interrupt_ready;
    bool interrupt_failed;
    uint8_t slot_id;
    uint8_t port_id;
    uint8_t parent_slot_id;
    uint8_t hub_port_id;
    uint8_t hub_ports,hub_tt_think_time,tt_cleanup_owner;
    uint32_t hub_port_status;
    bool tt_cleanup_failed;
    uint8_t slot_type;
    uint8_t speed;
    uint16_t ep0_max_packet;
    uint8_t device_class;
    uint8_t device_subclass;
    uint8_t device_protocol;
    uint8_t configuration_count;
    uint8_t configuration_value;
    uint8_t interface_count;
    bool have_interface_descriptor;
    uint8_t first_interface_class;
    uint8_t first_interface_subclass;
    uint8_t first_interface_protocol;
    uint8_t interface_number;
    uint8_t interrupt_dci;
    uint8_t interrupt_interval;
    uint16_t vendor_id;
    uint16_t product_id;
    uint16_t device_bcd;
    uint16_t interrupt_max_packet;
    uint8_t interrupt_max_burst;
    const char *stage;
    uint32_t route_string;
    uint64_t input_context_phys;
    uint64_t output_context_phys;
    uint64_t ep0_ring_phys;
    uint64_t interrupt_ring_phys;
    uint64_t descriptor_buffer_phys;
    uint64_t interrupt_buffer_phys;
    uint8_t *input_context;
    uint8_t *output_context;
    struct xhci_trb *ep0_ring;
    struct xhci_trb *interrupt_ring;
    uint8_t *descriptor_buffer;
    uint8_t workspace_descriptor[18];
    uint16_t workspace_config_length;
    uint8_t *interrupt_buffer;
    uint64_t ep0_enqueue;
    uint64_t interrupt_enqueue;
    bool ep0_cycle;
    bool interrupt_cycle;
    uint64_t interrupt_trb;
    struct xhci_trackpad_endpoint trackpad;
    struct xhci_bulk_endpoint bulk_ep[2]; /* OUT, IN */
    uint64_t bulk_buffer_phys, bulk_trb;
    uint8_t *bulk_buffer;
    uint8_t bulk_dci, bulk_completion;
    uint32_t bulk_remaining;
    bool bulk_pending, bulk_done, bulk_failed, uvc_candidate;
    struct scheduler_wait_queue bulk_wait;
    uint64_t bulk_wait_calls,bulk_wait_us;
    bool bulk_timed;
    struct usb_bulk_timing bulk_timing;
    uint64_t bulk_service_at;
    const char *bulk_reason;
    uint64_t bulk_elapsed_us, bulk_spins;
    uint32_t bulk_length;
    struct usb_storage storage;
    struct xhci_network *network;
    uint8_t previous_report[8];
    struct keyboard_hid_state keyboard_state;
    uint16_t previous_absolute_x;
    uint16_t previous_absolute_y;
    uint64_t control_success;
    uint64_t interrupt_success;
    uint64_t interrupt_errors;
    uint64_t last_interrupt_completion;
    uint64_t last_interrupt_remaining;
    uint64_t hid_reports;
    uint64_t mouse_reports;
};

struct xhci_state {
    bool present;
    bool operational;
    bool stopping,stopped,controller_owned,reclaiming,reclaimed,worker_retired,bus_master_disabled;
    uint64_t poll_users,diagnostic_users,reclaimed_frames,scratchpad_array_phys,scratchpad_array_pages;
    uint64_t sync_users,stop_events,hub_poll_cursor;
    struct xhci_device *storage_sync_owner;
    const char *stage;
    const char *handoff;
    uint16_t scratchpad_count;
    uint16_t scratchpads_allocated;
    const struct pci_device *pci;
    uint64_t mmio_phys;
    uint64_t mmio_virt;
    uint64_t op_base;
    uint64_t rt_base;
    uint64_t db_base;
    uint8_t cap_length;
    uint16_t hci_version;
    uint32_t hcs_params1;
    uint32_t hcs_params2;
    uint32_t hcs_params3;
    uint32_t hcc_params1;
    uint32_t db_off;
    uint32_t rts_off;
    uint32_t page_size;
    uint8_t max_slots;
    uint8_t port_count;
    uint64_t dcbaa_phys;
    uint64_t *dcbaa;
    struct xhci_trb *command_ring;
    uint64_t command_ring_phys;
    uint64_t command_enqueue;
    bool command_cycle;
    struct xhci_trb *event_ring;
    uint64_t event_ring_phys;
    uint64_t event_dequeue;
    bool event_cycle;
    struct xhci_erst_entry *erst;
    uint64_t erst_phys;
    bool command_pending,command_failed;
    uint64_t command_events;
    uint64_t noop_completions;
    uint64_t enable_slot_completions;
    uint64_t ports_reset;
    uint64_t ports_enabled;
    uint64_t addressed_devices;
    uint64_t configured_devices;
    uint64_t hid_keyboards;
    uint64_t hid_mice;
    uint64_t hubs_seen;
    uint64_t hub_ports_powered;
    uint64_t hub_ports_reset;
    bool scanning_boot_roots;
    uint64_t boot_descriptor_deadline;
    uint64_t routed_devices;
    uint64_t unsupported_devices;
    uint64_t transfer_events;
    uint64_t device_record_full;
    uint64_t last_completion_code;
    uint64_t last_slot_id;
    uint64_t last_command_pointer;
    uint64_t last_expected_command_pointer;
    uint64_t command_pointer_mismatches;
    uint64_t protocol_count;
    struct xhci_port_state ports[XHCI_MAX_PORTS];
    struct xhci_protocol protocols[XHCI_MAX_PROTOCOLS];
    struct xhci_device devices[XHCI_MAX_DEVICES];
};

static struct xhci_state xhci;
_Static_assert(XHCI_MAX_DEVICES<=MOUSE_USB_SOURCES,"stable USB pointer source capacity");
static bool xhci_init_attempted,workspace_only;
static volatile bool xhci_input_probe_active;
static bool xhci_poll_worker_started;
/* Only the attended Air owner sets this. Keep the old slot pinned until
 * HCRST. The worker acknowledges retirement between complete poll passes. */
static struct {
    struct xhci_device *device;
    const struct xhci_device *deferred_lan;
    bool retire,stopping,parked;
} air_input;
/* No slot pointers survive HCRST for deferred devices. */
static bool air_recovered, air_had_lan;
static bool device_removed(struct xhci_device *device);
static bool poll_event(struct xhci_trb *event_out);
static void service_hub_changes(void);
static void quarantine_unsafe_tt(struct xhci_device *d);
static void hub_status_event(struct xhci_device *d,const struct xhci_trb *event);

static bool wifi_probe_enabled;
void xhci_set_wifi_probe_enabled(bool enabled) { wifi_probe_enabled = enabled; }
bool xhci_wifi_identity_ready(void) {
    unsigned found = 0;
    for (unsigned i = 0; i < XHCI_MAX_DEVICES; ++i) {
        const struct xhci_device *d = &xhci.devices[i];
        if (!d->present || d->slot_disabled || !d->wifi_probe_attempted) continue;
        if (!d->wifi_probe_ok || d->ep0_quarantined) return false;
        ++found;
    }
    return found != 0;
}
/* The reconnect owner currently requires one directly attached adapter.
 * Do not let a second matching slot silently receive the same firmware. */
bool xhci_wifi_home_ready(void) {
    unsigned found = 0;
    for (unsigned i = 0; i < XHCI_MAX_DEVICES; ++i) {
        const struct xhci_device *d = &xhci.devices[i];
        if (!d->present || d->slot_disabled || !d->wifi_probe_attempted) continue;
        if (!d->wifi_probe_ok || d->removed || d->retiring || d->parent_slot_id ||
            d->ep0_quarantined || d->control_failed || !d->firmware.configured ||
            d->firmware.failed) return false;
        ++found;
    }
    return found == 1;
}
static bool network_enabled;
static uint64_t network_count;
void xhci_set_network_enabled(bool enabled) { network_enabled=enabled; }
static bool storage_writable;
void xhci_set_storage_writable(bool writable) { storage_writable = writable; }
static bool trackpad_capture,trackpad_pointer_enabled,trackpad_gestures;
static bool vertical_study;
void xhci_set_vertical_study(bool enabled) { vertical_study=enabled; }
void xhci_set_trackpad_gestures(bool enabled) { trackpad_gestures=enabled; }
void xhci_set_trackpad_pointer(bool enabled) { trackpad_pointer_enabled=enabled; }
void xhci_set_trackpad_capture(bool enabled) { trackpad_capture=enabled; }
static bool wifi_mac_startup;
void xhci_set_wifi_mac_startup(bool enabled) { wifi_mac_startup=enabled; }
static bool wifi_firmware_enabled, firmware_command_exact, firmware_command_failed;
void xhci_set_wifi_firmware_enabled(bool enabled) { wifi_firmware_enabled=enabled; }
static bool configure_wifi_firmware(struct xhci_device *d);
static bool wifi_firmware_event(struct xhci_device *d,const struct xhci_trb *event);
static bool wifi_mcu_event(struct xhci_device *d,const struct xhci_trb *event);
static void wifi_mcu_observe_event(const struct xhci_trb *event);
static void wifi_mcu_loss_event(const struct xhci_trb *event,unsigned phase);
static bool wifi_rx_event(struct xhci_device *d,const struct xhci_trb *event);
static bool wifi_cal5_event(struct xhci_device *,const struct xhci_trb *);
static bool wifi_tx5_event(struct xhci_device *,const struct xhci_trb *);
static bool wifi_join5_event(struct xhci_device *,const struct xhci_trb *);
static bool wifi_wpa5_event(struct xhci_device *,const struct xhci_trb *);
static bool wifi_receive_event(struct xhci_device *,const struct xhci_trb *);
static bool wifi_receive_quiesced(struct xhci_device *);
static bool wifi_fence5_command_event(const struct xhci_trb *,uint64_t);
static bool wifi_fence5_stop_event(const struct xhci_trb *);
static bool wifi_nop5_event(struct xhci_device *,const struct xhci_trb *);
static bool wifi_stream5_event(struct xhci_device *,const struct xhci_trb *);
static bool wifi_fence5_sync_admitted(void);
static void wifi_fence5_stopping(void);
static bool wifi_fence5_reclaim_ready(void);
static void dispatch_transfer_event(const struct xhci_trb *event);
static uint64_t event_irq_save(void) {
#ifdef SRVROS_XHCI_TEST_MMIO
    return 0;
#else
    uint64_t flags; __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory"); return flags;
#endif
}
static void event_irq_restore(uint64_t flags) {
#ifdef SRVROS_XHCI_TEST_MMIO
    (void)flags;
#else
    if(flags & (1ull<<9)) __asm__ volatile("sti":::"memory");
#endif
}

void xhci_trackpad_snapshot(struct xhci_trackpad_capture *out) {
    if (!out) return;
    uint64_t flags=event_irq_save();
    *out=(struct xhci_trackpad_capture){.pointer_enabled=trackpad_pointer_enabled,
        .pointer_queue_overflows=mouse_overflow_count(),.gestures_enabled=trackpad_gestures};
    for (unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        struct xhci_device *d=&xhci.devices[i];
        struct xhci_trackpad_endpoint *t=&d->trackpad;
        if (!d->present || !t->candidate) continue;
        out->found=true; out->slot=d->slot_id; out->ready=t->ready; out->pending=t->pending;
        out->vendor_id=d->vendor_id; out->product_id=d->product_id;
        out->device_bcd=d->device_bcd; out->report_type=t->report_type;
        out->last_length=t->last_length; out->completion=t->last_completion;
        out->max_contacts=t->max_contacts; out->reports=t->reports;
        out->contact_reports=t->contact_reports; out->button_reports=t->button_reports;
        out->lifts=t->lifts; out->malformed=t->malformed; out->errors=t->errors;
        out->keyboard_reports=d->hid_reports;
        out->secondary_presses=t->secondary_presses;
        out->vertical_commits=t->vertical_commits;
        out->tap_pending_frames=t->tap_pending_frames;
        out->typing_two_frames=t->typing_two_frames;
        out->scroll_positive=t->scroll_positive;
        out->scroll_negative=t->scroll_negative;
        out->scroll_events=t->scroll_events; out->typing_suppressed=t->typing_suppressed;
        out->palm_suppressed=t->palm_suppressed;
        out->tap_primary=t->tap_primary;out->tap_secondary=t->tap_secondary;
        out->drag_frames=t->drag_frames;out->drag_rebases=t->drag_rebases;out->drag_handoffs=t->drag_handoffs;
        out->max_touch_major=t->max_touch_major; out->max_touch_minor=t->max_touch_minor;
        out->pointer_motion=t->pointer_motion; out->held_motion=t->held_motion;
        out->pointer_events=t->pointer_events; out->pointer_buttons=t->pointer_buttons;
        out->pointer_cancels=t->pointer_cancels;
        for (unsigned n=0;n<XHCI_TRACKPAD_SAMPLES;n++) out->samples[n]=t->samples[n];
        break;
    }
    event_irq_restore(flags);
}
void xhci_trackpad_reset_capture(void) {
    uint64_t flags=event_irq_save();
    for (unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        struct xhci_trackpad_endpoint *t=&xhci.devices[i].trackpad;
        t->vertical_commits=t->tap_pending_frames=t->typing_two_frames=0;
        t->secondary_presses=t->scroll_positive=t->scroll_negative=0;
        t->scroll_events=t->typing_suppressed=t->palm_suppressed=0;
        t->drag_frames=t->drag_rebases=t->drag_handoffs=t->tap_primary=t->tap_secondary=0;
        t->pointer.tap_rejections=(struct trackpad_tap_rejections){0};
        t->max_touch_major=t->max_touch_minor=0;
        t->held_motion=t->pointer_motion=t->pointer_events=t->pointer_buttons=t->pointer_cancels=0;
        t->reports=t->contact_reports=t->button_reports=t->lifts=t->malformed=0;
        t->max_contacts=0; t->frame=(struct apple_trackpad_frame){0};
        for (unsigned n=0;n<XHCI_TRACKPAD_SAMPLES;n++) t->samples[n].length=0;
    }
    event_irq_restore(flags);
}

static void trackpad_sample(struct xhci_trackpad_endpoint *t,unsigned category) {
    struct xhci_trackpad_sample *sample=&t->samples[category];
    if (sample->length || !t->last_length || t->last_length>apple_trackpad_request_bytes(t->report_type)) return;
    for (unsigned n=0;n<t->last_length;n++) sample->data[n]=t->buffer[n];
    sample->length=t->last_length;
}

static uint64_t rdtsc(void) {
    uint32_t low;
    uint32_t high;
    __asm__ volatile ("rdtsc" : "=a"(low), "=d"(high));
    return ((uint64_t)high << 32) | low;
}

static uint32_t mmio_read32(uint64_t offset) {
    #ifdef SRVROS_XHCI_TEST_MMIO
    return xhci_test_read32(offset);
#else
    return *(volatile uint32_t *)(xhci.mmio_virt + offset);
#endif
}

static void mmio_write32(uint64_t offset, uint32_t value) {
#ifdef SRVROS_XHCI_TEST_MMIO
    xhci_test_write32(offset, value);
#else
    *(volatile uint32_t *)(xhci.mmio_virt + offset) = value;
#endif
}

static void mmio_write64(uint64_t offset, uint64_t value) {
    mmio_write32(offset,(uint32_t)value);
    mmio_write32(offset+4,(uint32_t)(value>>32));
}

static uint8_t mmio_read8(uint64_t offset) {
    return *(volatile uint8_t *)(xhci.mmio_virt + offset);
}

static uint32_t op_read32(uint64_t offset) {
    return mmio_read32(xhci.op_base + offset);
}

static void op_write32(uint64_t offset, uint32_t value) {
    mmio_write32(xhci.op_base + offset, value);
}

static void op_write64(uint64_t offset, uint64_t value) {
    mmio_write64(xhci.op_base + offset, value);
}

static void rt_write32(uint64_t offset, uint32_t value) {
    mmio_write32(xhci.rt_base + offset, value);
}

static void rt_write64(uint64_t offset, uint64_t value) {
    mmio_write64(xhci.rt_base + offset, value);
}

static void db_write32(uint64_t index, uint32_t value) {
    __atomic_thread_fence(__ATOMIC_RELEASE);
    mmio_write32(xhci.db_base + index * 4, value);
}

static void zero_bytes(void *ptr, uint64_t size) {
    uint8_t *bytes = ptr;
    for (uint64_t i = 0; i < size; i++) {
        bytes[i] = 0;
    }
}

static void copy_trb(struct xhci_trb *dst, const struct xhci_trb *src) {
    dst->parameter_low = src->parameter_low;
    dst->parameter_high = src->parameter_high;
    dst->status = src->status;
    dst->control = src->control;
}

static void copy_bytes(uint8_t *dst, const uint8_t *src, uint64_t length) {
    for (uint64_t i = 0; i < length; i++) {
        dst[i] = src[i];
    }
}

static bool bytes_equal(const uint8_t *a, const uint8_t *b, uint64_t length) {
    for (uint64_t i = 0; i < length; i++) {
        if (a[i] != b[i]) {
            return false;
        }
    }
    return true;
}

static uint8_t context_size(void) {
    return (xhci.hcc_params1 & (1u << 2)) != 0 ? 64 : 32;
}

static uint32_t context_read32(const uint8_t *base, uint64_t context_index, uint64_t dword) {
    const uint32_t *words = (const uint32_t *)(base + context_index * context_size());
    return words[dword];
}

static void context_write32(uint8_t *base, uint64_t context_index, uint64_t dword, uint32_t value) {
    uint32_t *words = (uint32_t *)(base + context_index * context_size());
    words[dword] = value;
}

static void write_link_trb(struct xhci_trb *ring, uint64_t ring_phys, bool cycle) {
    ring[XHCI_TRB_COUNT - 1] = (struct xhci_trb) {
        .parameter_low = (uint32_t)ring_phys,
        .parameter_high = (uint32_t)(ring_phys >> 32),
        .control = (XHCI_TRB_TYPE_LINK << 10) | (1u << 1) | (cycle ? 1u : 0u),
    };
}

static uint32_t port_speed(uint32_t portsc) {
    return (portsc >> 10) & 0xfu;
}

static uint16_t default_ep0_packet_for_speed(uint8_t speed) {
    if (speed == 1 || speed == 2) {
        return 8;
    }
    if (speed == 4) {
        return 512;
    }
    return 64;
}

static void parse_supported_protocols(void) {
    uint64_t offset = ((uint64_t)(xhci.hcc_params1 >> 16) & 0xffffu) * 4;
    uint64_t limit = XHCI_MMIO_MAP_SIZE - 16;
    while (offset != 0 && offset < limit) {
        uint32_t header = mmio_read32(offset);
        uint8_t cap_id = header & 0xffu;
        uint8_t next = (header >> 8) & 0xffu;
        if (cap_id == XHCI_EXT_CAP_SUPPORTED_PROTOCOL && xhci.protocol_count < XHCI_MAX_PROTOCOLS) {
            uint32_t name = mmio_read32(offset + 4);
            uint32_t ports = mmio_read32(offset + 8);
            uint32_t slot = mmio_read32(offset + 12);
            struct xhci_protocol *protocol = &xhci.protocols[xhci.protocol_count];
            protocol->present = true;
            protocol->revision = (uint16_t)(header >> 16);
            protocol->name[0] = (char)(name & 0xffu);
            protocol->name[1] = (char)((name >> 8) & 0xffu);
            protocol->name[2] = (char)((name >> 16) & 0xffu);
            protocol->name[3] = (char)((name >> 24) & 0xffu);
            protocol->name[4] = '\0';
            protocol->first_port = ports & 0xffu;
            protocol->port_count = (ports >> 8) & 0xffu;
            protocol->slot_type = slot & 0x1fu;
            uint64_t protocol_index = xhci.protocol_count + 1;
            xhci.protocol_count++;

            for (uint64_t port = protocol->first_port;
                 port < (uint64_t)protocol->first_port + protocol->port_count &&
                 port != 0 &&
                 port <= XHCI_MAX_PORTS;
                 port++) {
                xhci.ports[port - 1].slot_type = protocol->slot_type;
                xhci.ports[port - 1].protocol_index = (uint8_t)protocol_index;
            }
            console_printf("xhci: protocol %s rev=%x ports=%u-%u slot_type=%u\n",
                protocol->name,
                (uint64_t)protocol->revision,
                (uint64_t)protocol->first_port,
                (uint64_t)(protocol->first_port + protocol->port_count - 1),
                (uint64_t)protocol->slot_type);
        }
        if (next == 0) {
            break;
        }
        offset += (uint64_t)next * 4;
    }
}

/* No reset or runtime register writes while firmware still owns the controller.
 * The polling budget is bounded, like the existing reset wait; it is not a
 * calibrated wall clock. A timeout leaves the controller untouched. */
static bool claim_firmware_ownership(void) {
    uint64_t offset = ((uint64_t)(xhci.hcc_params1 >> 16) & 0xffffu) * 4;
    xhci.handoff = "no-legacy-cap";
    while (offset != 0) {
        if (offset > XHCI_MMIO_MAP_SIZE - 8) {
            xhci.handoff = "invalid-cap";
            return false;
        }
        uint32_t header = mmio_read32(offset);
        if (header == 0xffffffffu) {
            xhci.handoff = "unreadable";
            return false;
        }
        if ((header & 0xffu) == XHCI_EXT_CAP_LEGACY) {
            mmio_write32(offset, header | XHCI_LEGACY_OS_OWNED);
            uint64_t attempts = XHCI_RESET_TIMEOUT;
            while ((mmio_read32(offset) & XHCI_LEGACY_BIOS_OWNED) != 0 && attempts-- != 0) {
                __asm__ volatile ("pause");
            }
            if ((mmio_read32(offset) & XHCI_LEGACY_BIOS_OWNED) != 0) {
                xhci.handoff = "BIOS-timeout";
                console_write("xhci: firmware ownership timeout; aborting initialization\n");
                return false;
            }
            uint32_t control = mmio_read32(offset + 4);
            mmio_write32(offset + 4, (control & XHCI_LEGACY_PRESERVE) | XHCI_LEGACY_EVENTS);
            xhci.handoff = "OS-owned";
        }
        uint8_t next = (header >> 8) & 0xffu;
        if (next == 0) {
            break;
        }
        offset += (uint64_t)next * 4;
    }
    console_printf("xhci: firmware handoff=%s\n", xhci.handoff);
    return true;
}

static uint8_t root_port_slot_type(uint8_t root_port) {
    if (root_port == 0 || root_port > XHCI_MAX_PORTS) {
        return 0;
    }
    return xhci.ports[root_port - 1].slot_type;
}

static uint8_t endpoint_dci(uint8_t endpoint_address) {
    uint8_t endpoint_number = endpoint_address & 0x0f;
    if (endpoint_number == 0) {
        return 1;
    }
    return (uint8_t)(endpoint_number * 2 + ((endpoint_address & USB_ENDPOINT_IN) != 0 ? 1 : 0));
}

static uint64_t bar_mmio_base(const struct pci_device *device) {
    uint64_t low = device->bar[0] & 0xfffffff0ull;
    if ((device->bar[0] & 0x6) == 0x4) {
        return low | ((uint64_t)device->bar[1] << 32);
    }
    return low;
}

static const struct pci_device *find_xhci_controller(void) {
    for (uint64_t i = 0; i < pci_device_count(); i++) {
        const struct pci_device *device = pci_device_at(i);
        if (device != 0 &&
            device->class_code == XHCI_CLASS_SERIAL_BUS &&
            device->subclass == XHCI_SUBCLASS_USB &&
            device->prog_if == XHCI_PROG_IF_XHCI) {
            return device;
        }
    }
    return 0;
}

static bool map_mmio(uint64_t physical) {
    uint64_t page_base = physical & ~0xfffull;
    uint64_t page_offset = physical - page_base;
    uint64_t virtual_base = XHCI_MMIO_VIRTUAL_BASE;

    for (uint64_t offset = 0; offset < XHCI_MMIO_MAP_SIZE; offset += 4096) {
        if (!vmm_map_page(virtual_base + offset,
                page_base + offset,
                VMM_PAGE_WRITABLE | VMM_PAGE_CACHE_DISABLE | VMM_PAGE_NO_EXECUTE)) {
            return false;
        }
    }

    xhci.mmio_virt = virtual_base + page_offset;
    return true;
}

static bool wait_status_set(uint32_t mask, bool set, uint64_t attempts) {
    for (uint64_t i = 0; i < attempts; i++) {
        uint32_t state=op_read32(XHCI_OP_USBSTS);
        if(state==UINT32_MAX)return false;
        bool value = (state & mask) != 0;
        if (value == set) {
            return true;
        }
    }
    return false;
}

static bool halt_controller(void) {
    uint32_t command=op_read32(XHCI_OP_USBCMD);
    if(command==UINT32_MAX)return false;
    op_write32(XHCI_OP_USBCMD,command&~(XHCI_USBCMD_RUN|XHCI_USBCMD_INTE));
    unsigned drained=0;
    for(uint64_t i=0;i<XHCI_HALT_TIMEOUT;i++) {
        uint32_t state=op_read32(XHCI_OP_USBSTS),readback=op_read32(XHCI_OP_USBCMD);
        if(state==UINT32_MAX || readback==UINT32_MAX)return false;
        if(!(readback&(XHCI_USBCMD_RUN|XHCI_USBCMD_HCRST|XHCI_USBCMD_INTE)) &&
           (state&XHCI_USBSTS_HCH) && !(state&XHCI_USBSTS_CNR))return true;
        /* A full event ring can prevent halt. Retire bounded events while
         * waiting, then let the owner retry if further progress is needed. */
        if(xhci.stopping && xhci.event_ring) {
            struct xhci_trb event;
            if(poll_event(&event)) {xhci.stop_events++;if(++drained==XHCI_EVENT_TRB_COUNT)return false;}
        }
    }
    return false;
}

static bool reset_halted_controller(bool rebuilding) {
    op_write32(XHCI_OP_USBCMD, op_read32(XHCI_OP_USBCMD) | XHCI_USBCMD_HCRST);
    if(rebuilding && xhci.pci->vendor_id==0x8086 && !timer_delay_us(1000))return false;
    for (uint64_t i = 0; i < XHCI_RESET_TIMEOUT; i++) {
        if ((op_read32(XHCI_OP_USBCMD) & XHCI_USBCMD_HCRST) == 0) {
            break;
        }
    }
    if ((op_read32(XHCI_OP_USBCMD) & XHCI_USBCMD_HCRST) != 0) {
        console_write("xhci: reset timeout\n");
        return false;
    }
    if (!wait_status_set(XHCI_USBSTS_CNR, false, XHCI_RESET_TIMEOUT)) {
        console_write("xhci: controller not ready timeout\n");
        return false;
    }
    return true;
}

static bool reset_controller(void) {
    /* Reset is a boot-only operation, never a shortcut around live owners or
     * terminal reclamation. Existing rings retain ambiguous DMA ownership. */
    if(xhci.stopping || xhci.reclaiming || xhci.reclaimed || xhci.command_ring || xhci.event_ring || xhci.dcbaa)return false;
    if (!halt_controller()) {
        console_write("xhci: halt timeout\n");
        return false;
    }

    return reset_halted_controller(false);
}

static void read_ports(void) {
    uint64_t count = xhci.port_count;
    if (count > XHCI_MAX_PORTS) {
        count = XHCI_MAX_PORTS;
    }

    for (uint64_t i = 0; i < count; i++) {
        xhci.ports[i].portsc = op_read32(XHCI_OP_PORTS + i * 0x10);
    }
}

static uint64_t port_offset(uint64_t index) {
    return XHCI_OP_PORTS + index * 0x10;
}

/* The storage-only S3 owner runs with interrupts masked and no USB
 * workers. Its single new slot gets four control and three bulk pages. */
enum { SLEEP_DISK_PAGES=7 };
static struct xhci_device *sleep_private;
static uint64_t sleep_pool;
static unsigned sleep_used;

/* MFINDEX advances in 125 us units while the controller runs. Unlike the
 * uncalibrated LAPIC tick, it supplies the USB reset recovery interval here. */
static bool wait_microframes(uint32_t count) {
    uint32_t start = mmio_read32(xhci.rt_base) & 0x3fffu;
    for (uint64_t i = 0; i < XHCI_RESET_TIMEOUT; i++) {
        uint32_t now = mmio_read32(xhci.rt_base) & 0x3fffu;
        if (((now - start) & 0x3fffu) >= count) {
            return true;
        }
        __asm__ volatile ("pause");
    }
    if(!sleep_private)console_write("xhci: microframe wait timed out\n");
    return false;
}

static uint32_t portsc_neutral(uint32_t state) {
    return state & (XHCI_PORTSC_RO | XHCI_PORTSC_RWS);
}

static bool sleep_link_valid(uint32_t port,uint8_t speed) {
    uint32_t required=XHCI_PORTSC_CCS|XHCI_PORTSC_PED|XHCI_PORTSC_PP;
    return (port&required)==required && port_speed(port)==speed &&
        !(port&(XHCI_PORTSC_PR|(XHCI_PORTSC_CHANGE_MASK&~XHCI_PORTSC_PLC)|(1u<<3)|(1u<<31)));
}

static bool sleep_port_valid(uint32_t port) { return sleep_link_valid(port,4); }

/* A link already enabled by SuperSpeed training bypasses reset_port_mode.
 * Its warm reset can leave both WRC and PRC latched. Only consume flags
 * seen at discovery, before the first slot can own this port. */
static bool workspace_port_check(uint64_t index,bool discovery) {
    struct xhci_port_state *port=&xhci.ports[index];
    uint32_t seen=port->portsc;
    uint8_t speed=port_speed(seen);
    if(!workspace_only || (speed!=4 && speed!=3))return true;
    uint64_t offset=port_offset(index);
    /* USB2 already acknowledged its explicit port reset. Never consume
     * a second reset here or accept a change in negotiated speed. */
    uint32_t live=op_read32(offset),ack=speed==4?seen&XHCI_PORTSC_RESET_CHANGES:0;
    bool ready=sleep_link_valid(seen&~ack,speed) && sleep_link_valid(live&~ack,speed) &&
        (live&XHCI_PORTSC_RESET_CHANGES)==ack && !(live&XHCI_PORTSC_PLS);
    if(ready && ack) {
        /* Keep PED, PR, WPR, LWS and all unrelated change strobes clear. */
        op_write32(offset,portsc_neutral(live)|ack);
        live=op_read32(offset);
        ready=sleep_port_valid(live) && !(live&XHCI_PORTSC_PLS);
    }
    if(discovery)console_printf("xhci: workspace-port=%u discovered=%x checked=%x ready=%u\n",
        index+1,(uint64_t)seen,(uint64_t)live,(uint64_t)ready);
    port->portsc=ready?live:(live&~XHCI_PORTSC_PED);
    return ready;
}

static bool workspace_port_prepare(uint64_t index) {return workspace_port_check(index,true);}

static bool reset_port_mode(uint64_t index,bool replacement) {
    struct xhci_port_state *port = &xhci.ports[index];
    uint64_t offset = port_offset(index);
    uint32_t state = op_read32(offset);
    port->reset_result = "disconnected";
    if (!(state & XHCI_PORTSC_CCS) || (replacement && (state & (XHCI_PORTSC_CSC | XHCI_PORTSC_PR)))) {
        if(replacement && (state & XHCI_PORTSC_CCS))port->reset_result="connect-changed";
        port->reset_portsc = state;
        port->portsc = state;
        return false;
    }

    /* A stale PRC must not satisfy the new reset. Flush its acknowledgement
     * before requesting reset; PR=0 alone does not establish completion. */
    op_write32(offset, portsc_neutral(state) | (state & XHCI_PORTSC_CHANGE_MASK));
    state = op_read32(offset);
    if(replacement && (state&(XHCI_PORTSC_CCS|XHCI_PORTSC_CSC|XHCI_PORTSC_PR))!=XHCI_PORTSC_CCS) {
        port->reset_result="connect-changed";
        port->reset_portsc=port->portsc=state;
        return false;
    }
    op_write32(offset, portsc_neutral(state) | XHCI_PORTSC_PR);
    port->reset_attempts++;
    xhci.ports_reset++;
    port->reset_result = "reset-timeout";
    for (uint32_t elapsed = 0; elapsed <= 500; elapsed++) {
        state = op_read32(offset);
        if (!replacement && !(state & XHCI_PORTSC_CCS)) {
            port->reset_result = "disconnected";
            break;
        }
        if ((state & XHCI_PORTSC_PRC) != 0 && (state & XHCI_PORTSC_PR) == 0) {
            /* A USB2 port can lose its connection indication during reset
             * and take time to regain it. CSC is sticky. If it is set once
             * connected, the replacement still needs a new stable reset. */
            if (state & XHCI_PORTSC_CCS) {
                port->reset_result = replacement && (state & XHCI_PORTSC_CSC) ? "connect-changed" :
                    (state & XHCI_PORTSC_PED) ? "ready" : "reset-disabled";
                break;
            }
            port->reset_result = "disconnected";
        }
        if (elapsed == 500) break;
        if (!wait_microframes(8)) { /* 1 ms, bounded even if MFINDEX stalls. */
            port->reset_result = "clock-stalled";
            break;
        }
    }
    port->reset_portsc = state; /* Keep completion/change bits for diagnostics. */
    op_write32(offset, portsc_neutral(state) | (state & XHCI_PORTSC_CHANGE_MASK));
    bool complete = (state & (XHCI_PORTSC_CCS | XHCI_PORTSC_PED | XHCI_PORTSC_PRC | XHCI_PORTSC_PR)) ==
        (XHCI_PORTSC_CCS | XHCI_PORTSC_PED | XHCI_PORTSC_PRC) &&
        (!replacement || !(state & XHCI_PORTSC_CSC));
    if (complete && !wait_microframes(80)) { /* USB reset recovery: 10 ms. */
        port->reset_result = "clock-stalled";
        complete = false;
    }
    port->portsc = op_read32(offset);
    if ((port->portsc & (XHCI_PORTSC_CCS | XHCI_PORTSC_PED)) !=
        (XHCI_PORTSC_CCS | XHCI_PORTSC_PED) || (replacement && (port->portsc & XHCI_PORTSC_CSC))) {
        if (complete) port->reset_result = "lost-after-reset";
        complete = false;
    }
    if (complete) {
        xhci.ports_enabled++;
    } else {
        /* Enumeration must not use an old/stale enabled state after failure. */
        port->portsc &= ~XHCI_PORTSC_PED;
    }
    return complete;
}

static bool reset_port(uint64_t index) {return reset_port_mode(index,false);}

static void reset_selected_ports(const struct xhci_device *unassigned,unsigned only_port) {
    uint64_t count = xhci.port_count < XHCI_MAX_PORTS ? xhci.port_count : XHCI_MAX_PORTS;
    uint8_t stable[XHCI_MAX_PORTS] = {0};
    bool handled[XHCI_MAX_PORTS] = {false};
    for (uint64_t i = 0; i < count; i++) {
        struct xhci_port_state *port = &xhci.ports[i];
        uint32_t state = op_read32(port_offset(i));
        if(only_port && only_port!=i+1) { handled[i]=true;continue; }
        port->initial_portsc = port->portsc = state;
        if(unassigned && i+1==unassigned->port_id) {
            /* No power, change-bit, address or reset writes to this link. */
            handled[i]=true;
            port->reset_result="unassigned";
            continue;
        }
        port->reset_result = "no-connect";
        /* Power root ports before waiting for devices to become visible. */
        op_write32(port_offset(i), portsc_neutral(state) | XHCI_PORTSC_PP |
            (state & XHCI_PORTSC_CSC));
    }
    /* HCRST may reconnect USB2 devices asynchronously. Observe for a full
     * second, requiring 100 ms of stable connection before reset. */
    for (uint32_t sample = 0; sample < 100; sample++) {
        if (!wait_microframes(80)) {
            for (uint64_t i = 0; i < count; i++) {
                if (!handled[i]) {
                    xhci.ports[i].reset_result = "clock-stalled";
                    xhci.ports[i].portsc &= ~XHCI_PORTSC_PED;
                }
            }
            break;
        }
        for (uint64_t i = 0; i < count; i++) {
            if (handled[i]) continue;
            struct xhci_port_state *port = &xhci.ports[i];
            uint32_t state = op_read32(port_offset(i));
            port->portsc = state & ~XHCI_PORTSC_PED;
            if ((state & XHCI_PORTSC_CSC) != 0) {
                stable[i] = 0;
                op_write32(port_offset(i), portsc_neutral(state) | XHCI_PORTSC_CSC);
            }
            if ((state & XHCI_PORTSC_CCS) == 0) {
                stable[i] = 0;
                port->reset_result = "no-connect";
                continue;
            }
            port->reset_result = "debouncing";
            if (stable[i]++ < 10) continue;
            handled[i] = true;
            /* USB2 needs a fresh default address even if firmware enabled it.
             * USB3 ports can already be enabled by link training. */
            if (port_speed(state) <= 3 || (state & XHCI_PORTSC_PED) == 0) {
                reset_port(i);
            } else {
                port->portsc = state;
                port->reset_result = "link-ready";
                xhci.ports_enabled++;
            }
        }
    }
}

static void reset_connected_ports_except(const struct xhci_device *unassigned) {
    reset_selected_ports(unassigned,0);
}

static void reset_connected_ports(void) {
    reset_connected_ports_except(NULL);
}

static bool alloc_frame_zero(uint64_t *phys_out, void **virt_out) {
    uint64_t physical;
    if (sleep_private && sleep_pool) {
        if (sleep_used>=SLEEP_DISK_PAGES) return false;
        physical=sleep_pool+PMM_FRAME_SIZE*sleep_used++;
    } else physical=pmm_alloc_frame_tagged(PMM_FRAME_DMA);
    if (physical == 0) {
        return false;
    }
    void *virt = pmm_phys_to_virt(physical);
    zero_bytes(virt, PMM_FRAME_SIZE);
    *phys_out = physical;
    *virt_out = virt;
    return true;
}

static uint16_t required_scratchpads(uint32_t hcs2) {
    return (uint16_t)((((hcs2 >> 21) & 0x1fu) << 5) | ((hcs2 >> 27) & 0x1fu));
}

static bool allocate_scratchpads(void) {
    xhci.scratchpad_count = required_scratchpads(xhci.hcs_params2);
    if ((xhci.page_size & 1u) == 0) {
        console_write("xhci: controller does not support 4 KiB pages\n");
        return false;
    }
    if (xhci.scratchpad_count == 0) {
        return true;
    }
    uint64_t pages = ((uint64_t)xhci.scratchpad_count * sizeof(uint64_t) + PMM_FRAME_SIZE - 1) / PMM_FRAME_SIZE;
    uint64_t array_phys = pmm_alloc_frames_tagged(pages, PMM_FRAME_DMA);
    if (array_phys == 0) {
        return false;
    }
    uint64_t *array = pmm_phys_to_virt(array_phys);
    zero_bytes(array, pages * PMM_FRAME_SIZE);
    for (uint16_t i = 0; i < xhci.scratchpad_count; i++) {
        void *buffer;
        if (!alloc_frame_zero(&array[i], &buffer)) {
            for (uint16_t j = 0; j < i; j++) {
                pmm_free_frame(array[j]);
            }
            pmm_free_frame_range(array_phys, pages);
            xhci.scratchpads_allocated = 0;
            return false;
        }
        xhci.scratchpads_allocated++;
    }
    xhci.scratchpad_array_phys=array_phys;xhci.scratchpad_array_pages=pages;
    xhci.dcbaa[0] = array_phys;
    console_printf("xhci: scratchpads allocated=%u array=%x\n",
        (uint64_t)xhci.scratchpads_allocated, array_phys);
    return true;
}

static bool allocate_runtime_structures(void) {
    void *virt = 0;
    if (!alloc_frame_zero(&xhci.dcbaa_phys, &virt)) {
        return false;
    }
    xhci.dcbaa = virt;
    if (!allocate_scratchpads()) {
        return false;
    }

    if (!alloc_frame_zero(&xhci.command_ring_phys, &virt)) {
        return false;
    }
    xhci.command_ring = virt;
    xhci.command_enqueue = 0;
    xhci.command_cycle = true;
    write_link_trb(xhci.command_ring, xhci.command_ring_phys, true);

    if (!alloc_frame_zero(&xhci.event_ring_phys, &virt)) {
        return false;
    }
    xhci.event_ring = virt;
    xhci.event_dequeue = 0;
    xhci.event_cycle = true;

    if (!alloc_frame_zero(&xhci.erst_phys, &virt)) {
        return false;
    }
    xhci.erst = virt;
    xhci.erst[0] = (struct xhci_erst_entry) {
        .ring_segment_base = xhci.event_ring_phys,
        .ring_segment_size = XHCI_EVENT_TRB_COUNT,
        .reserved = 0,
    };
    return true;
}

static void program_rings(void) {
    op_write32(XHCI_OP_CONFIG, xhci.max_slots);
    op_write64(XHCI_OP_DCBAAP, xhci.dcbaa_phys);
    op_write64(XHCI_OP_CRCR, xhci.command_ring_phys | 1u);

    uint64_t interrupter = XHCI_INTR0;
    rt_write32(interrupter + XHCI_INTR_IMAN, 0x1); /* Polling; IE stays clear. */
    rt_write32(interrupter + XHCI_INTR_IMOD, 0);
    rt_write32(interrupter + XHCI_INTR_ERSTSZ, 1);
    rt_write64(interrupter + XHCI_INTR_ERSTBA, xhci.erst_phys);
    rt_write64(interrupter + XHCI_INTR_ERDP, xhci.event_ring_phys | (1u << 3));
    op_write32(XHCI_OP_DNCTRL, 0);
}

static bool start_controller(void) {
    if(xhci.stopping || xhci.reclaiming || xhci.reclaimed ||
       !xhci.command_ring || !xhci.event_ring || !xhci.dcbaa || !xhci.erst)return false;
    uint32_t command=op_read32(XHCI_OP_USBCMD);
    if(command==UINT32_MAX || (command&XHCI_USBCMD_HCRST))return false;
    op_write32(XHCI_OP_USBSTS, XHCI_USBSTS_EINT);
    op_write32(XHCI_OP_USBCMD, (command & ~XHCI_USBCMD_INTE) | XHCI_USBCMD_RUN);
    for(uint64_t i=0;i<XHCI_RESET_TIMEOUT;i++) {
        uint32_t state=op_read32(XHCI_OP_USBSTS),readback=op_read32(XHCI_OP_USBCMD);
        if(state==UINT32_MAX || readback==UINT32_MAX)return false;
        if((readback&XHCI_USBCMD_RUN) && !(readback&(XHCI_USBCMD_HCRST|XHCI_USBCMD_INTE)) &&
           !(state&(XHCI_USBSTS_HCH|XHCI_USBSTS_CNR)))return true;
    }
    return false;
}

/* CPU0 synchronous BOT ownership supplies at most one timed request. Sample
 * every 256 actual ring checks; submission/dispatch close both ends. The largest
 * interval between these points conservatively bounds the unsampled checks too.
 * A clock read on every busy poll would perturb the diagnostic unnecessarily. */
static struct xhci_device *storage_timing_device;
static void storage_service_sample(struct xhci_device *d,uint64_t now,bool final) {
    struct usb_bulk_timing *t=&d->bulk_timing;
    if(now<d->bulk_service_at) { t->service_valid=false;return; }
    uint64_t gap=now-d->bulk_service_at;
    if(gap>t->service_gap_max_us)t->service_gap_max_us=gap;
    if(final)t->completion_gap_us=gap;
    d->bulk_service_at=now;
}
static bool storage_service_check(void) {
    struct xhci_device *d=storage_timing_device;
    if(!d)return false;
    struct usb_bulk_timing *t=&d->bulk_timing;
    if(t->service_checks==UINT64_MAX) { t->service_valid=false;return false; }
    if((t->service_checks++&255)==0) {
        if(t->service_samples==UINT64_MAX)t->service_valid=false;
        else t->service_samples++;
        storage_service_sample(d,timer_monotonic_us(),false);
        return true;
    }
    return false;
}
/* Classify the result of the original cycle-bit read, without another ring or
 * clock access. A sampled empty head establishes only that no event was visible
 * there after the existing sample clock; it is not a hardware completion time.
 * The saved owner must still be the one whose check was counted. */
static void storage_service_result(struct xhci_device *d,bool sampled,bool available) {
    if(!d)return;
    struct usb_bulk_timing *t=&d->bulk_timing;
    if(storage_timing_device!=d) {t->service_valid=false;return;}
    uint64_t *count=available?&t->event_checks:&t->empty_checks;
    if(*count==UINT64_MAX)t->service_valid=false;
    else (*count)++;
    if(!available && sampled && t->service_valid)t->last_empty_sample_us=d->bulk_service_at;
}
#ifdef SRVROS_PRO112_POINTER
#include "../../diagnostics/pro112_pointer.h"
static uint64_t ptr112_seen[XHCI_EVENT_TRB_COUNT],ptr112_polled;
static unsigned ptr112_depth[XHCI_EVENT_TRB_COUNT],ptr112_polled_depth;
static bool ptr112_servicing;
#endif
static bool poll_event(struct xhci_trb *event_out) {
    struct xhci_device *timed=storage_timing_device;
    bool sampled=storage_service_check();
    struct xhci_trb *event = &xhci.event_ring[xhci.event_dequeue];
    bool cycle = (((volatile struct xhci_trb *)event)->control & 1u) != 0;
    bool available=cycle==xhci.event_cycle;
    storage_service_result(timed,sampled,available);
    if (!available) {
        return false;
    }

    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    copy_trb(event_out, event);
#ifdef SRVROS_PRO112_POINTER
    ptr112_polled=ptr112_seen[xhci.event_dequeue];
    ptr112_polled_depth=ptr112_depth[xhci.event_dequeue];
    ptr112_seen[xhci.event_dequeue]=0;
    ptr112_depth[xhci.event_dequeue]=0;
#endif
    if(!sleep_private) wifi_mcu_loss_event(event_out,0);
    xhci.event_dequeue++;
    if (xhci.event_dequeue >= XHCI_EVENT_TRB_COUNT) {
        xhci.event_dequeue = 0;
        xhci.event_cycle = !xhci.event_cycle;
    }
    uint64_t erdp = xhci.event_ring_phys + xhci.event_dequeue * sizeof(struct xhci_trb);
    rt_write64(XHCI_INTR0 + XHCI_INTR_ERDP, erdp | (1u << 3));
    return true;
}

static bool sleep_notification(const struct xhci_trb *event) {
    unsigned port=event->parameter_low>>24;
    return ((event->control>>10)&63)==34 && (event->status>>24)==1 &&
        port && port<=xhci.port_count;
}

static bool wait_command_completion(uint64_t command_phys, uint64_t expected_type, uint64_t *slot_out) {
    for (uint64_t i = 0; i < XHCI_COMMAND_TIMEOUT; i++) {
        if(xhci.stopping)return false;
        struct xhci_trb event;
        if (!poll_event(&event)) {
            continue;
        }

        uint64_t type = (event.control >> 10) & 0x3f;
        if(sleep_private) {
            if(sleep_notification(&event))continue;
            if(type!=XHCI_TRB_TYPE_COMMAND_COMPLETION ||
               (expected_type!=XHCI_TRB_TYPE_ENABLE_SLOT && (event.control>>24)!=sleep_private->slot_id))return false;
        } else if(type==XHCI_TRB_TYPE_COMMAND_COMPLETION && wifi_fence5_command_event(&event,command_phys))continue;
        if (type != XHCI_TRB_TYPE_COMMAND_COMPLETION) {
            dispatch_transfer_event(&event);
            continue;
        }

        uint64_t pointer = (uint64_t)event.parameter_low | ((uint64_t)event.parameter_high << 32);
        uint64_t completion_code = (event.status >> 24) & 0xff;
        uint64_t slot_id = (event.control >> 24) & 0xff;
        xhci.command_events++;
        xhci.last_completion_code = completion_code;
        xhci.last_slot_id = slot_id;
        xhci.last_command_pointer = pointer;
        xhci.last_expected_command_pointer = command_phys;
        if(pointer!=command_phys) {
            if(sleep_private)return false;
            if(firmware_command_exact)continue;
            xhci.command_pointer_mismatches++;
            continue; /* A different TRB cannot complete this command. */
        }
        if (completion_code != 1) {
            if(!sleep_private)console_printf("xhci: command type=%u failed cc=%u slot=%u\n",
                expected_type,
                completion_code,
                slot_id);
            return false;
        }
        if (slot_out != 0) {
            *slot_out = slot_id;
        }
        return true;
    }

    xhci.command_failed=true; /* Progress is ambiguous; never recycle its TRB. */
    if(!sleep_private)console_printf("xhci: command type=%u timeout events=%u last_cc=%u last_ptr=%x expected=%x mismatches=%u\n",
        expected_type,
        xhci.command_events,
        xhci.last_completion_code,
        xhci.last_command_pointer,
        xhci.last_expected_command_pointer,
        xhci.command_pointer_mismatches);
    return false;
}

static bool submit_command_trb(const struct xhci_trb *source, uint64_t expected_type, uint64_t *slot_out) {
    if(!wifi_fence5_sync_admitted() || firmware_command_failed || xhci.stopping || xhci.sync_users==UINT64_MAX || !source || !xhci.command_ring || xhci.command_pending || xhci.command_failed)return false;
    uint64_t index=xhci.command_enqueue;
    if(index>=XHCI_TRB_COUNT-1) {xhci.command_failed=true;return false;}
    xhci.command_pending=true;xhci.sync_users++;

    uint64_t command_phys = xhci.command_ring_phys + index * sizeof(struct xhci_trb);
    struct xhci_trb trb = *source;
    trb.control = (trb.control & ~1u) | (xhci.command_cycle ? 1u : 0u);
    copy_trb(&xhci.command_ring[index], &trb);
    xhci.command_enqueue++;
    if (xhci.command_enqueue == XHCI_TRB_COUNT - 1) {
        write_link_trb(xhci.command_ring, xhci.command_ring_phys, xhci.command_cycle);
        xhci.command_enqueue = 0;
        xhci.command_cycle = !xhci.command_cycle;
    }

    db_write32(0, 0);
    uint64_t slot=0;
    bool ok=wait_command_completion(command_phys,expected_type,slot_out?&slot:NULL);
    xhci.sync_users--;
    if(!xhci.command_failed)xhci.command_pending=false;
    if(ok && !xhci.stopping && slot_out)*slot_out=slot;
    return ok && !xhci.stopping;
}

static bool submit_command(uint32_t type, uint32_t flags, uint64_t *slot_out) {
    struct xhci_trb trb = {
        .parameter_low = 0,
        .parameter_high = 0,
        .status = 0,
        .control = (type << 10) | flags,
    };
    return submit_command_trb(&trb, type, slot_out);
}

static uint64_t ring_push_owned(struct xhci_trb *ring,
    uint64_t ring_phys,
    uint64_t *enqueue,
    bool *cycle,
    const struct xhci_trb *source, bool defer) {
    uint64_t index = *enqueue;
    if (index >= XHCI_TRB_COUNT - 1) {
        index = 0;
        *enqueue = 0;
    }

    uint64_t trb_phys = ring_phys + index * sizeof(struct xhci_trb);
    struct xhci_trb trb = *source;
    trb.control = (trb.control & ~1u) | ((*cycle != defer) ? 1u : 0u);
    copy_trb(&ring[index], &trb);
    *enqueue = index + 1;
    if (*enqueue == XHCI_TRB_COUNT - 1) {
        write_link_trb(ring, ring_phys, *cycle);
        *enqueue = 0;
        *cycle = !*cycle;
    }
    return trb_phys;
}

static uint64_t ring_push(struct xhci_trb *ring, uint64_t ring_phys,
    uint64_t *enqueue, bool *cycle, const struct xhci_trb *source) {
    return ring_push_owned(ring, ring_phys, enqueue, cycle, source, false);
}

static void control_publish(struct xhci_device *device, uint64_t setup_phys, bool cycle) {
    struct xhci_trb *first = &device->ep0_ring[(setup_phys-device->ep0_ring_phys)/sizeof(struct xhci_trb)];
#ifdef SRVROS_XHCI_TEST_MMIO
    xhci_test_control_publish(device, setup_phys, cycle);
#endif
    /* Keep setup unavailable until every stage and its completion owner exist.
     * Preserve the starting cycle even when data/status cross the Link TRB. */
    __atomic_thread_fence(__ATOMIC_RELEASE);
    ((volatile struct xhci_trb *)first)->control = (first->control & ~1u) | (cycle ? 1u : 0u);
}

static bool control_transfer(struct xhci_device *,const struct usb_setup_packet *,uint64_t,uint32_t,bool);
/* One strict EP0 owner per controller. Every event consumer dispatches its
 * completions here, including the HID worker and storage waiters. Publication,
 * event consumption and retirement use the same local IRQ exclusion. */
static struct {
    struct xhci_device *device;
    uint64_t setup, data, status;
    uint32_t length;
    int actual;
    bool data_in, short_seen, done;
} strict_control;

static bool dispatch_strict_control(const struct xhci_trb *event) {
    if (!strict_control.device || (event->control >> 24) != strict_control.device->slot_id ||
        ((event->control >> 16) & 31) != 1) return false;
    uint64_t pointer = event->parameter_low | ((uint64_t)event->parameter_high << 32);
    if (strict_control.done || (pointer != strict_control.setup && (!strict_control.length || pointer != strict_control.data) &&
        pointer != strict_control.status)) return true;
    uint32_t cc = event->status >> 24, residue = event->status & 0xffffff;
    if (strict_control.device->firmware.active) {
        struct xhci_wifi_firmware *f=&strict_control.device->firmware;
        f->control_cc=cc;f->control_residue=residue;
        f->control_stage=pointer==strict_control.setup?1:pointer==strict_control.status?3:2;
    }
    if (!(event->control & 4) && strict_control.data_in && pointer == strict_control.data &&
        cc == 13 && residue <= strict_control.length && !strict_control.short_seen) {
        strict_control.actual = strict_control.length - residue;
        strict_control.short_seen = true;
        return true;
    }
    if ((event->control & 4) || pointer != strict_control.status || cc != 1 || residue) {
        strict_control.actual = -1;
        strict_control.device->ep0_quarantined = true;
    }
    strict_control.done = true;
    return true;
}

static int wait_control_exact(struct xhci_device *device) {
    bool timed=device->firmware.active || device->rtl8188cu_firmware_active || device->rtl8822bu_firmware_active;
    uint64_t start=timed?timer_monotonic_us():0,clock_at=start,stalled=0;
    for (uint64_t i = 0; timed || i < XHCI_TRANSFER_TIMEOUT; ++i) {
        uint64_t flags = event_irq_save();
        struct xhci_trb event;
        if (!strict_control.done && poll_event(&event)) dispatch_transfer_event(&event);
        if (strict_control.done) {
            int actual = strict_control.actual;
            strict_control.device = 0;
            event_irq_restore(flags);
            if(device->firmware.active)device->firmware.control_elapsed_us=timer_monotonic_us()-start;
            return actual;
        }
        event_irq_restore(flags);
        if(timed && (i&255)==0) {
            uint64_t now=timer_monotonic_us();
            if(device->firmware.active)device->firmware.control_elapsed_us=now-start;
            if(now-start>=300000)break;
            stalled=now==clock_at?stalled+256:0;clock_at=now;
            if(stalled>=XHCI_TRANSFER_TIMEOUT)break;
        }
        if(timed)__asm__ volatile("pause");
    }
    uint64_t flags = event_irq_save();
    device->ep0_quarantined = true;
    if (device->firmware.active) device->firmware.control_timeout=true;
    strict_control.device = 0;
    event_irq_restore(flags);
    return -1;
}

static bool firmware_immediate_data(const struct xhci_device *d,
    const struct usb_setup_packet *setup, uint64_t buffer_phys,
    uint32_t length, bool data_in, struct xhci_trb *trb) {
    if (d->firmware.mcu.mac_header_active || d->firmware.mcu.mac_address_active ||
        !d->firmware.active || !d->firmware.configured || !d->descriptor_buffer ||
        !buffer_phys || buffer_phys != d->descriptor_buffer_phys ||
        d->ep0_max_packet < 8 || data_in || length != 4 || setup->length != 4 ||
        setup->request_type != 0x40 || setup->request != 6) return false;
    uint32_t value=0;
    for(unsigned i=0;i<4;i++) value |= (uint32_t)d->descriptor_buffer[i] << (8*i);
    trb->parameter_low=value;
    trb->parameter_high=0;
    trb->control |= XHCI_TRB_IDT;
    return true;
}

static bool control_transfer_internal(struct xhci_device *device,
    const struct usb_setup_packet *setup,
    uint64_t buffer_phys,
    uint32_t length,
    bool data_in, int *actual) {
    if(!actual)return control_transfer(device,setup,buffer_phys,length,data_in);
    *actual = -1;
    if(!device || !setup || device_removed(device) || device->control_failed || device->control_pending || xhci.command_pending || xhci.command_failed || xhci.sync_users==UINT64_MAX)return false;
    if (actual && (((setup->request_type & 0x80) != 0) != data_in || (!length && data_in) || length > PMM_FRAME_SIZE || setup->length != length)) return false;
    uint64_t submit_flags = event_irq_save();
    if (device->ep0_quarantined || strict_control.device) {
        event_irq_restore(submit_flags);
        return false;
    }
    xhci.sync_users++;device->control_pending=true;
    uint64_t setup_value =
        (uint64_t)setup->request_type |
        ((uint64_t)setup->request << 8) |
        ((uint64_t)setup->value << 16) |
        ((uint64_t)setup->index << 32) |
        ((uint64_t)setup->length << 48);

    struct xhci_trb setup_trb = {
        .parameter_low = (uint32_t)setup_value,
        .parameter_high = (uint32_t)(setup_value >> 32),
        .status = 8,
        .control = (XHCI_TRB_TYPE_SETUP_STAGE << 10) |
            XHCI_TRB_IDT |
            (length == 0 ? XHCI_SETUP_TRT_NONE : (data_in ? XHCI_SETUP_TRT_IN : XHCI_SETUP_TRT_OUT)),
    };
    bool setup_cycle = device->ep0_cycle;
    uint64_t setup_phys = ring_push_owned(device->ep0_ring,
        device->ep0_ring_phys,
        &device->ep0_enqueue,
        &device->ep0_cycle,
        &setup_trb, true);

    bool data_idt = false;
    uint64_t data_phys = 0;
    if (length != 0) {
        struct xhci_trb data_trb = {
            .parameter_low = (uint32_t)buffer_phys,
            .parameter_high = (uint32_t)(buffer_phys >> 32),
            .status = length,
            .control = (XHCI_TRB_TYPE_DATA_STAGE << 10) |
                (data_in ? XHCI_DATA_DIR_IN : 0) | (actual && data_in ? XHCI_TRB_ISP : 0),
        };
        data_idt = firmware_immediate_data(device, setup, buffer_phys, length, data_in, &data_trb);
        data_phys = ring_push(device->ep0_ring,
            device->ep0_ring_phys,
            &device->ep0_enqueue,
            &device->ep0_cycle,
            &data_trb);
    }

    struct xhci_trb status_trb = {
        .parameter_low = 0,
        .parameter_high = 0,
        .status = 0,
        .control = (XHCI_TRB_TYPE_STATUS_STAGE << 10) |
            XHCI_TRB_IOC |
            (length == 0 || !data_in ? XHCI_STATUS_DIR_IN : 0),
    };
    uint64_t status_phys = ring_push(device->ep0_ring,
        device->ep0_ring_phys,
        &device->ep0_enqueue,
        &device->ep0_cycle,
        &status_trb);

    if (actual) {
        if(device->firmware.active) {
            device->firmware.control_idt=data_idt;
            device->firmware.control_setup=setup_phys;
            device->firmware.control_data=data_phys;
            device->firmware.control_status=status_phys;
        }
        strict_control.device = device;
        strict_control.setup = setup_phys; strict_control.data = data_phys;
        strict_control.status = status_phys; strict_control.length = length;
        strict_control.actual = length; strict_control.data_in = data_in;
        strict_control.short_seen = false; strict_control.done = false;
        control_publish(device, setup_phys, setup_cycle);
        db_write32(device->slot_id, 1);
        event_irq_restore(submit_flags);
        *actual = wait_control_exact(device);
        xhci.sync_users--;
        if(*actual<0 || device_removed(device)){device->control_failed=true;return false;}
        device->control_pending=false;
        device->control_success++;
        return true;
    }
    __builtin_unreachable();
}

/* Only the current TD's exact TRBs can retire EP0. Errors may identify
 * Setup or Data; a successful Data-stage event is not Status completion. */
static int control_event_result(struct xhci_device *d,const struct xhci_trb *event) {
    if(((event->control>>10)&63)!=XHCI_TRB_TYPE_TRANSFER_EVENT ||
       (event->control>>24)!=d->slot_id || ((event->control>>16)&31)!=1)return 0;
    uint64_t pointer=event->parameter_low|((uint64_t)event->parameter_high<<32);
    unsigned i;
    for(i=0;i<d->control_td_count;i++)if(d->control_td[i]==pointer)break;
    if(i==d->control_td_count)return 0;
    unsigned cc=event->status>>24;
    if(cc==13 && i+1<d->control_td_count) {d->control_short=true;return 0;}
    if(cc==1 && i+1<d->control_td_count)return 0;
    d->control_completion=cc;
    return cc==1 && !(event->status&0xffffff) && !d->control_short?1:-1;
}
static bool wait_transfer_completion(struct xhci_device *d,uint64_t *completion_out) {
    /* The poll cap expired in 0.84-0.91 s on the Air. Share one
     * five-second window across deferred boot descriptor reads. Keep
     * the ordinary cap for all other transfers and as a clock watchdog. */
    bool timed=d->retry_full_descriptor && d->addressed && d->control_success==1 &&
        !hotplug_enumerating && timer_reference_ready();
    uint64_t last=0,stalled=0;
    if(timed) {
        last=timer_monotonic_us();
        if(!xhci.boot_descriptor_deadline)xhci.boot_descriptor_deadline=last+5000000;
        timed=last<xhci.boot_descriptor_deadline;
    }
    for(uint64_t i=0;timed || i<XHCI_TRANSFER_TIMEOUT;i++) {
        if(xhci.stopping || device_removed(d))return false;
        if(timed) {
            if(i && !(i&63)) {
                uint64_t now=timer_monotonic_us();
                if(now<last || now>=xhci.boot_descriptor_deadline)return false;
                stalled=now==last?stalled+64:0;
                if(stalled>=XHCI_TRANSFER_TIMEOUT)return false;
                last=now;
            }
            __asm__ volatile("pause");
        }
        struct xhci_trb event;
        if(!poll_event(&event))continue;
        if(sleep_private) {
            if(sleep_notification(&event))continue;
            if(sleep_private!=d || (event.control&4))return false;
        }
        int result=control_event_result(d,&event);
        if(sleep_private && !result)return false;
        if(result) {
            xhci.transfer_events++;xhci.last_completion_code=d->control_completion;
            xhci.last_slot_id=d->slot_id;
            if(!sleep_private && result<0 && d->vendor_id==0x05ac && d->product_id==0x0262 && !d->configured)
                console_printf("xhci: topcase EP0 slot=%u port=%u stage=%s cc=%u short=%u residual=%u\n",
                    (uint64_t)d->slot_id,(uint64_t)d->port_id,d->stage?d->stage:"unknown",
                    (uint64_t)d->control_completion,(uint64_t)d->control_short,(uint64_t)(event.status&0xffffff));
            if(completion_out)*completion_out=d->control_completion;
            return result>0;
        }
        dispatch_transfer_event(&event);
    }
    return false;
}

static void queue_control_transfer(struct xhci_device *device,
    const struct usb_setup_packet *setup,
    uint64_t buffer_phys,
    uint32_t length,
    bool data_in) {
    device->control_pending=true;device->control_short=false;
    device->control_completion=0;device->control_td_count=0;
    uint64_t setup_value =
        (uint64_t)setup->request_type |
        ((uint64_t)setup->request << 8) |
        ((uint64_t)setup->value << 16) |
        ((uint64_t)setup->index << 32) |
        ((uint64_t)setup->length << 48);

    struct xhci_trb setup_trb = {
        .parameter_low = (uint32_t)setup_value,
        .parameter_high = (uint32_t)(setup_value >> 32),
        .status = 8,
        .control = (XHCI_TRB_TYPE_SETUP_STAGE << 10) |
            XHCI_TRB_IDT |
            (length == 0 ? XHCI_SETUP_TRT_NONE : (data_in ? XHCI_SETUP_TRT_IN : XHCI_SETUP_TRT_OUT)),
    };
    device->control_td[device->control_td_count++]=ring_push(device->ep0_ring,
        device->ep0_ring_phys,
        &device->ep0_enqueue,
        &device->ep0_cycle,
        &setup_trb);

    if (length != 0) {
        struct xhci_trb data_trb = {
            .parameter_low = (uint32_t)buffer_phys,
            .parameter_high = (uint32_t)(buffer_phys >> 32),
            .status = length,
            .control = (XHCI_TRB_TYPE_DATA_STAGE << 10) | XHCI_TRB_ISP |
                (data_in ? XHCI_DATA_DIR_IN : 0),
        };
        device->control_td[device->control_td_count++]=ring_push(device->ep0_ring,
            device->ep0_ring_phys,
            &device->ep0_enqueue,
            &device->ep0_cycle,
            &data_trb);
    }

    struct xhci_trb status_trb = {
        .parameter_low = 0,
        .parameter_high = 0,
        .status = 0,
        .control = (XHCI_TRB_TYPE_STATUS_STAGE << 10) |
            XHCI_TRB_IOC |
            (length == 0 || !data_in ? XHCI_STATUS_DIR_IN : 0),
    };
    device->control_td[device->control_td_count++]=ring_push(device->ep0_ring,
        device->ep0_ring_phys,
        &device->ep0_enqueue,
        &device->ep0_cycle,
        &status_trb);

    db_write32(device->slot_id, 1);
}
static bool control_transfer(struct xhci_device *device,const struct usb_setup_packet *setup,
    uint64_t buffer_phys,uint32_t length,bool data_in) {
    if(strict_control.device || device->ep0_quarantined || device_removed(device) || device->control_failed || device->control_pending ||
       xhci.command_pending || xhci.command_failed || xhci.sync_users==UINT64_MAX)return false;
    xhci.sync_users++;
    queue_control_transfer(device,setup,buffer_phys,length,data_in);
    uint64_t completion = 0;
    bool completed=wait_transfer_completion(device,&completion);
    xhci.sync_users--;
    if (!completed || device_removed(device)) {
        device->control_failed=true;
        if(completion)device->control_pending=false;
        if(!sleep_private)console_printf("xhci: control request=%u failed cc=%u\n",
            (uint64_t)setup->request,
            completion);
        return false;
    }
    device->control_pending=false;
    device->control_success++;
    return true;
}

static int wifi_read_identity(void *context, const uint8_t wire[8], uint8_t data[4]) {
    struct xhci_device *device = context;
    if (device->ep0_quarantined) return -1;
    struct usb_setup_packet setup = {
        .request_type = wire[0], .request = wire[1],
        .value = wire[2] | ((uint16_t)wire[3] << 8),
        .index = wire[4] | ((uint16_t)wire[5] << 8),
        .length = wire[6] | ((uint16_t)wire[7] << 8),
    };
    /* Keep this transport read-only even if a future caller passes bad setup. */
    if (setup.request_type != 0xc0 || setup.request != 7 || setup.value ||
        (setup.index != 0 && setup.index != 0x1000) || setup.length != 4) return -1;
    zero_bytes(device->descriptor_buffer, 4);
    int actual;
    if (!control_transfer_internal(device, &setup, device->descriptor_buffer_phys, 4, true, &actual)) return -1;
    for (int i = 0; i < actual; ++i) data[i] = device->descriptor_buffer[i];
    return actual;
}

static bool probe_wifi(struct xhci_device *device, size_t config_size,
                       const struct mt76_identity *expected) {
    if (!wifi_probe_enabled || device->vendor_id != 0x7392 || device->product_id != 0xa711 ||
        device->device_bcd != 0x0100 || device->speed != 3 || device->ep0_max_packet != 64 ||
        device->configuration_count != 1 ||
        !mt76_probe_config(device->descriptor_buffer, config_size)) return false;
    device->wifi_probe_attempted = true;
    device->stage = "wifi-identity";
    device->wifi_probe_ok = mt76_probe_identity(wifi_read_identity, device, &device->wifi_identity);
    if (expected && (device->wifi_identity.asic != expected->asic ||
                     device->wifi_identity.mac != expected->mac)) device->wifi_probe_ok = false;
    console_printf("xhci-wifi: identity=%s asic=%x mac=%x quarantined=%u (not a network provider)\n",
        device->wifi_probe_ok ? "read" : "failed", (uint64_t)device->wifi_identity.asic,
        (uint64_t)device->wifi_identity.mac, (uint64_t)device->ep0_quarantined);
    if (wifi_firmware_enabled && device->wifi_probe_ok && !configure_wifi_firmware(device)) {
        device->firmware.failed=true; device->stage="wifi-firmware-config-failed";
    }
    return true; /* Never fall through and reuse the probe's DMA buffer. */
}

static bool wifi_calibration_owned(const struct xhci_device *d) {
    return d->wifi_calibration_active && d->wifi_probe_ok && !d->ep0_quarantined &&
        d->wifi_identity.asic == 0x76100002 && d->wifi_identity.mac == 0x76502000;
}

static bool wifi_calibration_read(void *context, uint32_t address, uint32_t *value) {
    struct xhci_device *d = context;
    *value = 0;
    if (!wifi_calibration_owned(d) || address < 0x24 || address > 0x34 || (address & 3)) return false;
    struct usb_setup_packet setup = {.request_type=0xc0,.request=7,.index=(uint16_t)address,.length=4};
    zero_bytes(d->descriptor_buffer,4);
    int actual;
    if (!control_transfer_internal(d,&setup,d->descriptor_buffer_phys,4,true,&actual) || actual != 4) {
        d->ep0_quarantined = true;
        d->wifi_efuse_control_valid = false;
        return false;
    }
    for (unsigned i=0;i<4;++i) *value |= (uint32_t)d->descriptor_buffer[i] << (8*i);
    if (address == 0x24) {
        d->wifi_efuse_control = *value;
        d->wifi_efuse_control_valid = !(*value & (1u<<30));
    }
    return true;
}

static bool wifi_calibration_write(void *context, uint32_t address, uint32_t value) {
    struct xhci_device *d = context;
    uint32_t offset = (value >> 16) & 0x3ff;
    uint32_t expected = (d->wifi_efuse_control & ~((0x3ffu<<16)|(3u<<6))) |
        (offset<<16) | (1u<<30);
    if (!wifi_calibration_owned(d) || !d->wifi_efuse_control_valid || address != 0x24 ||
        offset >= MT76_EFUSE_BYTES || (offset & 15) || value != expected) return false;
    d->wifi_efuse_control_valid = false;
    for (unsigned i=0;i<4;++i) d->descriptor_buffer[i] = (uint8_t)(value >> (8*i));
    struct usb_setup_packet setup = {.request_type=0x40,.request=6,.index=0x24,.length=4};
    int actual;
    if (!control_transfer_internal(d,&setup,d->descriptor_buffer_phys,4,false,&actual) || actual != 4) {
        d->ep0_quarantined = true;
        return false;
    }
    return true;
}

static bool wifi_calibration_delay(void *context, uint32_t microseconds) {
    return wifi_calibration_owned(context) && microseconds <= 1000 && timer_delay_us(microseconds);
}

bool xhci_wifi_capture_calibration(void) {
    unsigned found = 0;
    bool success = true;
    for (unsigned i=0;i<XHCI_MAX_DEVICES;++i) {
        struct xhci_device *d = &xhci.devices[i];
        if (!d->present || !d->wifi_probe_attempted) continue;
        ++found;
        if (!d->wifi_probe_ok || d->ep0_quarantined || d->wifi_calibration_attempted) {
            success = false;
            continue;
        }
        d->wifi_calibration_attempted = true;
        d->wifi_calibration_active = true;
        struct mt76_register_io io = {d,wifi_calibration_read,wifi_calibration_write,wifi_calibration_delay};
        struct mt76_efuse_capture capture;
        enum mt76_capture_status result = mt76_capture_efuse(&io,&d->wifi_identity,&capture);
        d->wifi_calibration_active = false;
        d->wifi_efuse_control_valid = false;
        if (result != MT76_CAPTURE_OK) { d->ep0_quarantined = true; success = false; }
        console_printf("wifi-calibration: slot=%u result=%u unmapped=%x quarantined=%u mac_redacted=yes\n",
            (uint64_t)d->slot_id,(uint64_t)result,(uint64_t)capture.unmapped_blocks,(uint64_t)d->ep0_quarantined);
        /* A saved diagnostic may contain board calibration, but never expose
         * the per-device MAC in a portable fixture or ordinary log. */
        if (result == MT76_CAPTURE_OK) {
            for (unsigned n=4;n<10;++n) capture.bytes[n]=0;
            for (unsigned n=0;n<MT76_EFUSE_BYTES;n+=16) {
                uint32_t words[4]={0};
                for (unsigned b=0;b<16;++b) words[b/4] |= (uint32_t)capture.bytes[n+b] << (8*(b%4));
                console_printf("wifi-calibration-data: slot=%u offset=%u words=%x,%x,%x,%x\n",
                    (uint64_t)d->slot_id,(uint64_t)n,(uint64_t)words[0],(uint64_t)words[1],(uint64_t)words[2],(uint64_t)words[3]);
            }
        }
        zero_bytes(&capture,sizeof capture);
    }
    return found && success;
}

static bool get_descriptor(struct xhci_device *device,
    uint8_t type,
    uint8_t index,
    uint16_t language,
    uint16_t length) {
    struct usb_setup_packet setup = {
        .request_type = 0x80,
        .request = USB_REQ_GET_DESCRIPTOR,
        .value = (uint16_t)(((uint16_t)type << 8) | index),
        .index = language,
        .length = length,
    };
    return control_transfer(device, &setup, device->descriptor_buffer_phys, length, true);
}

static bool get_hub_descriptor(struct xhci_device *device, uint16_t length) {
    struct usb_setup_packet setup = {
        .request_type = 0xa0,
        .request = USB_REQ_GET_DESCRIPTOR,
        .value = (uint16_t)((device->speed==4 ? USB_DESC_SS_HUB : USB_DESC_HUB) << 8),
        .index = 0,
        .length = length,
    };
    return control_transfer(device, &setup, device->descriptor_buffer_phys, length, true);
}

static bool hub_set_port_feature(struct xhci_device *hub, uint8_t port, uint16_t feature) {
    struct usb_setup_packet setup = {
        .request_type = 0x23,
        .request = USB_REQ_SET_FEATURE,
        .value = feature,
        .index = port,
        .length = 0,
    };
    return control_transfer(hub, &setup, 0, 0, false);
}

static bool hub_clear_port_feature(struct xhci_device *hub, uint8_t port, uint16_t feature) {
    struct usb_setup_packet setup = {
        .request_type = 0x23,
        .request = USB_REQ_CLEAR_FEATURE,
        .value = feature,
        .index = port,
        .length = 0,
    };
    return control_transfer(hub, &setup, 0, 0, false);
}

static bool hub_get_port_status(struct xhci_device *hub, uint8_t port, uint32_t *status_out) {
    struct usb_setup_packet setup = {
        .request_type = 0xa3,
        .request = USB_REQ_GET_STATUS,
        .value = 0,
        .index = port,
        .length = 4,
    };
    if (!control_transfer(hub, &setup, hub->descriptor_buffer_phys, 4, true)) {
        return false;
    }
    *status_out =
        (uint32_t)hub->descriptor_buffer[0] |
        ((uint32_t)hub->descriptor_buffer[1] << 8) |
        ((uint32_t)hub->descriptor_buffer[2] << 16) |
        ((uint32_t)hub->descriptor_buffer[3] << 24);
    return true;
}

static void parse_device_descriptor(struct xhci_device *device) {
    device->device_class = device->descriptor_buffer[4];
    device->device_subclass = device->descriptor_buffer[5];
    device->device_protocol = device->descriptor_buffer[6];
    device->vendor_id =
        (uint16_t)device->descriptor_buffer[8] |
        ((uint16_t)device->descriptor_buffer[9] << 8);
    device->product_id =
        (uint16_t)device->descriptor_buffer[10] |
        ((uint16_t)device->descriptor_buffer[11] << 8);
    device->device_bcd =
        (uint16_t)device->descriptor_buffer[12] |
        ((uint16_t)device->descriptor_buffer[13] << 8);
    device->configuration_count = device->descriptor_buffer[17];
}

static bool set_configuration(struct xhci_device *device, uint8_t configuration) {
    struct usb_setup_packet setup = {
        .request_type = 0x00,
        .request = USB_REQ_SET_CONFIGURATION,
        .value = configuration,
        .index = 0,
        .length = 0,
    };
    return control_transfer(device, &setup, 0, 0, false);
}

static bool select_hid_protocol(struct xhci_device *device, uint16_t length) {
    if (device->hid_boot_mouse) {
        uint16_t n = hid_mouse_report_size(device->descriptor_buffer, length, device->interface_number);
        if (n && n <= 1024) {
            struct usb_setup_packet request = {
                .request_type = 0x81, .request = USB_REQ_GET_DESCRIPTOR,
                .value = 0x2200, .index = device->interface_number, .length = n,
            };
            if (!control_transfer(device, &request, device->descriptor_buffer_phys, n, true))
                return false;
            /* A complete but unsupported layout can still use boot mode.
             * A failed transfer above leaves EP0 quarantined. */
            hid_mouse_parse(device->descriptor_buffer, n, device->interrupt_max_packet,
                            &device->mouse_layout);
        }
    }
    struct usb_setup_packet setup = {
        .request_type = 0x21,
        .request = USB_REQ_SET_PROTOCOL,
        .value = device->mouse_layout.bytes ? 1 : 0,
        .index = device->interface_number,
        .length = 0,
    };
    return control_transfer(device, &setup, 0, 0, false);
}

static bool allocate_device_runtime(struct xhci_device *device) {
    void *virt = 0;
    if (!alloc_frame_zero(&device->input_context_phys, &virt)) {
        return false;
    }
    device->input_context = virt;

    if (!alloc_frame_zero(&device->output_context_phys, &virt)) {
        return false;
    }
    device->output_context = virt;

    if (!alloc_frame_zero(&device->ep0_ring_phys, &virt)) {
        return false;
    }
    device->ep0_ring = virt;
    device->ep0_cycle = true;
    write_link_trb(device->ep0_ring, device->ep0_ring_phys, true);

    if (!alloc_frame_zero(&device->descriptor_buffer_phys, &virt)) {
        return false;
    }
    device->descriptor_buffer = virt;
    return true;
}

static struct xhci_device *device_by_slot(uint8_t slot_id) {
    for (uint64_t i = 0; i < XHCI_MAX_DEVICES; i++) {
        if (slot_id && xhci.devices[i].present && !xhci.devices[i].slot_disabled && xhci.devices[i].slot_id == slot_id) {
            return &xhci.devices[i];
        }
    }
    return 0;
}

static uint8_t device_root_port(const struct xhci_device *device) {
    if (device->parent_slot_id != 0) {
        const struct xhci_device *parent = device_by_slot(device->parent_slot_id);
        if (parent != 0) {
            return parent->port_id;
        }
    }
    return device->port_id;
}

static uint32_t child_route_string(uint32_t parent_route, uint8_t hub_port_id) {
    if (hub_port_id == 0 || hub_port_id > 15) {
        return UINT32_MAX;
    }
    for (uint32_t shift = 0; shift < 20; shift += 4) {
        if (((parent_route >> shift) & 0xfu) == 0) {
            return parent_route | ((uint32_t)hub_port_id << shift);
        }
    }
    return UINT32_MAX; /* No sixth route nibble: never alias the parent. */
}

/* Resolve the actual high-speed boundary, not simply the immediate parent.
 * Validate the complete retained ancestry before exposing a context to hardware. */
static bool device_tt_context(const struct xhci_device *device,uint32_t *out) {
    if(!device || !out || !device->port_id || device->port_id>xhci.port_count ||
       device->speed<1 || device->speed>4)return false;
    const struct xhci_device *node=device;uint32_t visited=0,tt=0;
    bool slow=device->speed==1 || device->speed==2;
    while(node->parent_slot_id) {
        const struct xhci_device *parent=device_by_slot(node->parent_slot_id);
        if(!parent || parent->removed || parent->retiring || parent->control_failed || !parent->configured ||
           !parent->hub_ports || !node->hub_port_id || node->hub_port_id>parent->hub_ports ||
           node->hub_port_id>15 || parent->port_id!=device->port_id ||
           (parent->speed!=1 && parent->speed!=3 && parent->speed!=4) ||
           (parent->speed==4)!=(node->speed==4) ||
           (parent->speed==4 && node->route_string!=child_route_string(parent->route_string,node->hub_port_id)) ||
           (parent->speed==1 && node->speed>2))return false;
        unsigned index=parent-xhci.devices;
        if(visited&(1u<<index))return false;
        visited|=1u<<index;
        if(slow && !tt && parent->speed==3)tt=parent->slot_id|((uint32_t)node->hub_port_id<<8);
        node=parent;
    }
    *out=tt;return true;
}

static bool setup_address_input_context(struct xhci_device *device) {
    uint32_t slot2=0;
    if(!device_tt_context(device,&slot2))return false;
    zero_bytes(device->input_context, PMM_FRAME_SIZE);
    context_write32(device->input_context, 0, 1, (1u << 0) | (1u << 1));

    uint32_t slot0 = device->route_string | ((uint32_t)device->speed << 20) | (1u << 27);
    uint32_t slot1 = ((uint32_t)device_root_port(device) << 16);
    context_write32(device->input_context, 1, 0, slot0);
    context_write32(device->input_context, 1, 1, slot1);
    context_write32(device->input_context, 1, 2, slot2);

    uint32_t ep0_info = (3u << 1) | (4u << 3);
    uint32_t ep0_packet = ((uint32_t)device->ep0_max_packet << 16);
    context_write32(device->input_context, 2, 1, ep0_info | ep0_packet);
    context_write32(device->input_context, 2, 2, (uint32_t)(device->ep0_ring_phys | 1u));
    context_write32(device->input_context, 2, 3, (uint32_t)(device->ep0_ring_phys >> 32));
    context_write32(device->input_context, 2, 4, 8);
    return true;
}

static bool enable_device_slot(struct xhci_device *device) {
    uint32_t tt;
    if(!device_tt_context(device,&tt))return false;
    uint64_t slot = 0;
    uint32_t enable_flags = ((uint32_t)device->slot_type << 16);
    if (!submit_command(XHCI_TRB_TYPE_ENABLE_SLOT, enable_flags, &slot) || slot == 0 || slot > xhci.max_slots) {
        if(!sleep_private)console_printf("xhci: enable slot failed port=%u slot_type=%u flags=%x\n",
            (uint64_t)device->port_id,
            (uint64_t)device->slot_type,
            (uint64_t)enable_flags);
        return false;
    }
    /* A duplicate live slot must not overwrite another device's DCBAA entry. */
    if(device_by_slot((uint8_t)slot)) {xhci.command_failed=true;return false;}
    device->slot_id = (uint8_t)slot;
    xhci.enable_slot_completions++;
    xhci.last_slot_id = slot;
    xhci.dcbaa[device->slot_id] = device->output_context_phys;

    return true;
}

static bool send_address_command(struct xhci_device *device,bool block_set_address) {
    if(!setup_address_input_context(device))return false;
    /* After the address-zero read the first three TRBs are consumed.
     * Never point the controller back at the completed request. */
    if(device->ep0_enqueue) {
        uint64_t next=device->ep0_ring_phys+device->ep0_enqueue*sizeof(struct xhci_trb);
        context_write32(device->input_context,2,2,(uint32_t)next|device->ep0_cycle);
        context_write32(device->input_context,2,3,(uint32_t)(next>>32));
    }
    struct xhci_trb command = {
        .parameter_low = (uint32_t)device->input_context_phys,
        .parameter_high = (uint32_t)(device->input_context_phys >> 32),
        .status = 0,
        .control = (XHCI_TRB_TYPE_ADDRESS_DEVICE << 10) | ((uint32_t)device->slot_id << 24) |
                   (block_set_address?XHCI_ADDRESS_BSR:0),
    };
    if (!submit_command_trb(&command, XHCI_TRB_TYPE_ADDRESS_DEVICE, 0)) {
        return false;
    }
    if(block_set_address)return true;
    device->addressed = true;
    xhci.addressed_devices++;
    /* Address Device completes SET_ADDRESS, but the device still needs its
     * recovery interval before the first descriptor request. Linux hub.c also
     * allows 10 ms here. Use the controller clock before scheduler startup. */
    device->stage = "address-recovery";
    if (!wait_microframes(80)) {
        device->ep0_quarantined = true;
        if(!sleep_private)console_printf("xhci: address recovery clock stalled slot=%u\n", (uint64_t)device->slot_id);
        return false;
    }
    return true;
}

static bool address_device(struct xhci_device *device) {
    return enable_device_slot(device) && send_address_command(device,false);
}

/* Pro12,1 run 921394b7727d2164 verified Type 4 contacts and button frames.
 * Run 1c9da9f022eff3b5 confirmed basic pointing. Gestures require pointer mode. */
static bool pro121_trackpad_mode(void) {
    return trackpad_capture ? !trackpad_pointer_enabled && !trackpad_gestures : trackpad_pointer_enabled;
}

static bool parse_trackpad_config(struct xhci_device *device,uint16_t length) {
    bool air61=device->product_id==0x0290;
    bool pro121=device->product_id==0x0273;
    if (pro121 && (!pro121_trackpad_mode() ||
        device->device_bcd!=0x0622 || length!=141 || device->interface_count!=5 ||
        device->configuration_value!=1)) return false;
    if ((!trackpad_capture && !trackpad_pointer_enabled) || device->vendor_id!=0x05ac ||
        (!air61 && !pro121 && device->product_id!=0x0291 && device->product_id!=0x0262) ||
        device->speed!=1 || length<9 || length>PMM_FRAME_SIZE) return false;
    /* Air6,1 native Type 3 capture 77ab86681e27132d validated contact/button
     * reports. Keep admission bound to its observed revision/configuration;
     * pointer/gestures still require an explicit boot option above. */
    if (air61 && (device->device_bcd!=0x0171 || length!=84)) return false;
    bool pro=device->product_id==0x0262;
    bool interface=false,found=false;
    uint8_t interval=0;
    for (uint16_t offset=0;offset<length;) {
        const uint8_t *p=device->descriptor_buffer+offset;
        if (length-offset<2 || p[0]<2 || p[0]>length-offset) return false;
        if (p[1]==USB_DESC_INTERFACE) {
            if (p[0]<9) return false;
            interface=p[2]==(pro?1:2) && p[3]==0 && p[4]==1 && p[5]==USB_CLASS_HID &&
                p[6]==(pro?0:USB_HID_SUBCLASS_BOOT) && p[7]==(pro?0:USB_HID_PROTOCOL_MOUSE);
        } else if (p[1]==USB_DESC_ENDPOINT && interface) {
            if (p[0]<7 || found || p[2]!=(pro?0x81:0x83) || (p[3]&3)!=USB_ENDPOINT_INTERRUPT ||
                p[4]!=64 || p[5]!=0 || p[6]!=(pro?2:1)) return false;
            found=true; interval=p[6];
        }
        offset+=p[0];
    }
    if (!found) return false;
    device->trackpad.candidate=true;
    device->trackpad.report_type=pro?2:pro121?4:3;
    device->trackpad.dci=pro?3:7; device->trackpad.packet=64; device->trackpad.interval=interval;
    return true;
}

static bool parse_hid_input_config(struct xhci_device *device,
    uint16_t length,
    uint8_t *configuration_out) {
    uint64_t offset = 0;
    uint8_t current_priority = 0;
    uint8_t current_interface = 0;
    uint8_t current_class = 0;
    uint8_t current_subclass = 0;
    uint8_t current_protocol = 0;
    uint8_t best_priority = 0;
    uint8_t best_interface = 0;
    uint8_t best_dci = 0;
    uint8_t best_interval = 0;
    uint16_t best_packet = 0;
    bool best_keyboard = false;
    bool best_mouse = false;
    bool best_boot_keyboard = false;
    bool best_boot_mouse = false;
    bool best_absolute_pointer = false;
    *configuration_out = device->descriptor_buffer[5];
    device->configuration_value = device->descriptor_buffer[5];
    device->interface_count = device->descriptor_buffer[4];

    while (offset + 2 <= length) {
        uint8_t size = device->descriptor_buffer[offset];
        uint8_t type = device->descriptor_buffer[offset + 1];
        if (size < 2 || offset + size > length) {
            break;
        }
        if (type == USB_DESC_INTERFACE && size >= 9) {
            current_interface = device->descriptor_buffer[offset + 2];
            current_class = device->descriptor_buffer[offset + 5];
            current_subclass = device->descriptor_buffer[offset + 6];
            current_protocol = device->descriptor_buffer[offset + 7];
            if (!device->have_interface_descriptor) {
                device->have_interface_descriptor = true;
                device->first_interface_class = current_class;
                device->first_interface_subclass = current_subclass;
                device->first_interface_protocol = current_protocol;
            }
            bool keyboard_hid =
                current_class == USB_CLASS_HID &&
                current_protocol == USB_HID_PROTOCOL_KEYBOARD;
            bool boot_hid =
                current_class == USB_CLASS_HID &&
                current_subclass == USB_HID_SUBCLASS_BOOT &&
                (current_protocol == USB_HID_PROTOCOL_KEYBOARD ||
                    current_protocol == USB_HID_PROTOCOL_MOUSE);
            bool generic_pointer_candidate =
                current_class == USB_CLASS_HID &&
                current_subclass == 0 &&
                current_protocol == 0;
            current_priority = 0;
            if (keyboard_hid) {
                current_priority = 3;
            } else if (boot_hid) {
                current_priority = 2;
            } else if (generic_pointer_candidate) {
                current_priority = 1;
            }
        } else if (type == USB_DESC_ENDPOINT && size >= 7 && current_priority != 0) {
            uint8_t address = device->descriptor_buffer[offset + 2];
            uint8_t attributes = device->descriptor_buffer[offset + 3] & 0x03;
            if ((address & USB_ENDPOINT_IN) != 0 &&
                attributes == USB_ENDPOINT_INTERRUPT &&
                current_priority > best_priority) {
                best_priority = current_priority;
                best_interface = current_interface;
                best_dci = endpoint_dci(address);
                best_packet =
                    (uint16_t)device->descriptor_buffer[offset + 4] |
                    ((uint16_t)device->descriptor_buffer[offset + 5] << 8);
                best_interval = device->descriptor_buffer[offset + 6];
                best_keyboard = current_class == USB_CLASS_HID &&
                    current_protocol == USB_HID_PROTOCOL_KEYBOARD;
                best_mouse = current_class == USB_CLASS_HID &&
                    current_protocol == USB_HID_PROTOCOL_MOUSE;
                best_boot_keyboard = best_keyboard &&
                    current_subclass == USB_HID_SUBCLASS_BOOT;
                best_boot_mouse = best_mouse &&
                    current_subclass == USB_HID_SUBCLASS_BOOT;
                best_absolute_pointer = current_class == USB_CLASS_HID &&
                    current_subclass == 0 &&
                    current_protocol == 0;
            }
        }
        offset += size;
    }
    if (best_priority == 0) {
        return false;
    }
    device->interface_number = best_interface;
    device->interrupt_dci = best_dci;
    device->interrupt_max_packet = best_packet & 0x7ffu;
    device->interrupt_max_burst = device->speed == 3 ? (best_packet >> 11) & 3u : 0;
    device->interrupt_interval = best_interval;
    device->hid_keyboard = best_keyboard;
    device->hid_mouse = best_mouse || best_absolute_pointer;
    device->hid_boot_keyboard = best_boot_keyboard;
    device->hid_boot_mouse = best_boot_mouse;
    device->hid_absolute_pointer = best_absolute_pointer;
    return true;
}

static uint8_t interrupt_interval_exponent(uint8_t speed, uint8_t interval) {
    if (speed >= 3) {
        if (interval < 1) interval = 1;
        if (interval > 16) interval = 16;
        return interval - 1;
    }
    /* Full/low-speed interrupt bInterval is in frames, xHCI in 2^n microframes. */
    uint16_t microframes = (uint16_t)(interval != 0 ? interval : 1) * 8;
    uint8_t exponent = 0;
    while (microframes > 1) {
        microframes >>= 1;
        exponent++;
    }
    return exponent > 10 ? 10 : exponent;
}

static void setup_interrupt_input_context(struct xhci_device *device) {
    zero_bytes(device->input_context, PMM_FRAME_SIZE);
    context_write32(device->input_context, 0, 1, (1u << 0) | (1u << device->interrupt_dci));
    uint32_t slot0 = context_read32(device->output_context, 0, 0);
    slot0 = (slot0 & ~(0x1fu << 27)) | ((uint32_t)device->interrupt_dci << 27);
    context_write32(device->input_context, 1, 0, slot0);
    context_write32(device->input_context, 1, 1, context_read32(device->output_context, 0, 1));
    context_write32(device->input_context, 1, 2, context_read32(device->output_context, 0, 2));
    uint64_t ep = (uint64_t)device->interrupt_dci + 1;
    uint32_t interval = interrupt_interval_exponent(device->speed, device->interrupt_interval);
    uint32_t payload = (uint32_t)device->interrupt_max_packet * (device->interrupt_max_burst + 1u);
    context_write32(device->input_context, ep, 0, interval << 16);
    context_write32(device->input_context, ep, 1, (3u << 1) | (7u << 3) |
        ((uint32_t)device->interrupt_max_burst << 8) | ((uint32_t)device->interrupt_max_packet << 16));
    context_write32(device->input_context, ep, 2, (uint32_t)(device->interrupt_ring_phys | 1u));
    context_write32(device->input_context, ep, 3, (uint32_t)(device->interrupt_ring_phys >> 32));
    /* Average TRB Length and Max ESIT Payload are both required for periodic endpoints. */
    context_write32(device->input_context, ep, 4, payload | (payload << 16));
}

static bool configure_interrupt_endpoint(struct xhci_device *device) {
    void *virt = 0;
    if (!alloc_frame_zero(&device->interrupt_ring_phys, &virt)) {
        return false;
    }
    device->interrupt_ring = virt;
    device->interrupt_cycle = true;
    write_link_trb(device->interrupt_ring, device->interrupt_ring_phys, true);

    if (!alloc_frame_zero(&device->interrupt_buffer_phys, &virt)) {
        return false;
    }
    device->interrupt_buffer = virt;

    setup_interrupt_input_context(device);

    struct xhci_trb command = {
        .parameter_low = (uint32_t)device->input_context_phys,
        .parameter_high = (uint32_t)(device->input_context_phys >> 32),
        .status = 0,
        .control = (XHCI_TRB_TYPE_CONFIGURE_ENDPOINT << 10) | ((uint32_t)device->slot_id << 24),
    };
    return submit_command_trb(&command, XHCI_TRB_TYPE_CONFIGURE_ENDPOINT, 0);
}

static void setup_trackpad_input_context(struct xhci_device *device) {
    struct xhci_trackpad_endpoint *t=&device->trackpad;
    zero_bytes(device->input_context,PMM_FRAME_SIZE);
    /* Add only the new endpoint. Never drop/reconfigure the live keyboard. */
    context_write32(device->input_context,0,1,1u | (1u<<t->dci));
    uint32_t slot0=context_read32(device->output_context,0,0);
    uint32_t entries=(slot0>>27)&31;
    if (entries<t->dci) entries=t->dci;
    context_write32(device->input_context,1,0,(slot0&~(31u<<27))|(entries<<27));
    context_write32(device->input_context,1,1,context_read32(device->output_context,0,1));
    context_write32(device->input_context,1,2,context_read32(device->output_context,0,2));
    uint64_t ep=t->dci+1;
    context_write32(device->input_context,ep,0,(uint32_t)interrupt_interval_exponent(device->speed,t->interval)<<16);
    context_write32(device->input_context,ep,1,(3u<<1)|(7u<<3)|((uint32_t)t->packet<<16));
    context_write32(device->input_context,ep,2,(uint32_t)(t->ring_phys|1u));
    context_write32(device->input_context,ep,3,(uint32_t)(t->ring_phys>>32));
    /* USB packet/ESIT is 64 bytes; a report spans multiple transactions. */
    context_write32(device->input_context,ep,4,apple_trackpad_request_bytes(t->report_type)|((uint32_t)t->packet<<16));
}

/* Wellspring7 requires its documented eight-byte feature mode switch.
 * Read/modify/write preserves opaque bytes. Type3 has no mode switch. */
static bool enable_trackpad_mode(struct xhci_device *device) {
    if (device->trackpad.report_type==3) return true;
    if (device->trackpad.report_type==4) {
        if (!device->trackpad.candidate || device->vendor_id!=0x05ac ||
            device->product_id!=0x0273 || device->device_bcd!=0x0622 ||
            !pro121_trackpad_mode()) return false;
        /* Wellspring 9 feature report 2 belongs to interface 2. Preserve its ID. */
        struct usb_setup_packet mode={.request_type=0xa1,.request=1,.value=0x302,.index=2,.length=2};
        int actual;
        zero_bytes(device->descriptor_buffer,2);
        if (!control_transfer_internal(device,&mode,device->descriptor_buffer_phys,2,true,&actual) ||
            actual!=2 || device->descriptor_buffer[0]!=2) return false;
        device->descriptor_buffer[1]=1;
        mode.request_type=0x21; mode.request=9;
        return control_transfer_internal(device,&mode,device->descriptor_buffer_phys,2,false,&actual) && actual==2;
    }
    if (device->vendor_id!=0x05ac || device->product_id!=0x0262 ||
        !device->trackpad.candidate || device->trackpad.report_type!=2) return false;
    struct usb_setup_packet setup={.request_type=0xa1,.request=1,.value=0x300,.index=0,.length=8};
    zero_bytes(device->descriptor_buffer,8);
    if (!control_transfer(device,&setup,device->descriptor_buffer_phys,8,true)) return false;
    device->descriptor_buffer[0]=1;
    setup.request_type=0x21;setup.request=9;
    return control_transfer(device,&setup,device->descriptor_buffer_phys,8,false);
}

static bool configure_trackpad_endpoint(struct xhci_device *device) {
    struct xhci_trackpad_endpoint *t=&device->trackpad;
    void *virt;
    if (!alloc_frame_zero(&t->ring_phys,&virt)) return false;
    t->ring=virt; t->cycle=true;
    write_link_trb(t->ring,t->ring_phys,true);
    if (!alloc_frame_zero(&t->buffer_phys,&virt)) {
        pmm_free_frame(t->ring_phys); t->ring_phys=0; t->ring=0; return false;
    }
    t->buffer=virt;
    setup_trackpad_input_context(device);
    struct xhci_trb command={.parameter_low=(uint32_t)device->input_context_phys,
        .parameter_high=(uint32_t)(device->input_context_phys>>32),
        .control=(XHCI_TRB_TYPE_CONFIGURE_ENDPOINT<<10)|((uint32_t)device->slot_id<<24)};
    /* Keep DMA allocated on an ambiguous command timeout: the controller may
     * still own it. No doorbell is issued unless configuration succeeded. */
    t->ready=submit_command_trb(&command,XHCI_TRB_TYPE_CONFIGURE_ENDPOINT,0);
    return t->ready;
}

static void submit_trackpad_poll(struct xhci_device *device) {
    struct xhci_trackpad_endpoint *t=&device->trackpad;
    if (device_removed(device) || !t->ready || t->pending) return;
    zero_bytes(t->buffer,apple_trackpad_request_bytes(t->report_type));
    struct xhci_trb trb={.parameter_low=(uint32_t)t->buffer_phys,
        .parameter_high=(uint32_t)(t->buffer_phys>>32),.status=apple_trackpad_request_bytes(t->report_type),
        .control=(XHCI_TRB_TYPE_NORMAL<<10)|XHCI_TRB_IOC|XHCI_TRB_ISP};
    t->trb=ring_push(t->ring,t->ring_phys,&t->enqueue,&t->cycle,&trb);
    USB_OBSERVE(submits);
    t->pending=true;
    db_write32(device->slot_id,t->dci);
}

static bool configure_hub_context(struct xhci_device *hub) {
    zero_bytes(hub->input_context, PMM_FRAME_SIZE);
    context_write32(hub->input_context, 0, 1, 1u << 0);
    uint32_t slot0 = context_read32(hub->output_context, 0, 0) | (1u << 26);
    if(hub->speed>=3)slot0&=~(1u<<25); /* Default single-TT interface only. */
    uint32_t slot1 = context_read32(hub->output_context, 0, 1);
    slot1 &= ~(0xffu << 24);
    slot1 |= ((uint32_t)hub->hub_ports << 24);
    context_write32(hub->input_context, 1, 0, slot0);
    context_write32(hub->input_context, 1, 1, slot1);
    uint32_t slot2=context_read32(hub->output_context,0,2)&~(3u<<16);
    if(hub->speed==3)slot2|=(uint32_t)hub->hub_tt_think_time<<16;
    context_write32(hub->input_context,1,2,slot2);

    struct xhci_trb command = {
        .parameter_low = (uint32_t)hub->input_context_phys,
        .parameter_high = (uint32_t)(hub->input_context_phys >> 32),
        .status = 0,
        .control = (XHCI_TRB_TYPE_CONFIGURE_ENDPOINT << 10) | ((uint32_t)hub->slot_id << 24),
    };
    return submit_command_trb(&command, XHCI_TRB_TYPE_CONFIGURE_ENDPOINT, 0);
}

static void handle_hid_report(struct xhci_device *device) {
    uint8_t *report = device->interrupt_buffer;
    if (bytes_equal(report, device->previous_report, 8)) {
        return;
    }
    if (trackpad_gestures && device->trackpad.candidate && !(report[0]&0xdd)) {
        for (unsigned i=2;i<8;i++) {
            if (report[i]<4 || report[i]>0x38) continue;
            bool held=false;
            for (unsigned j=2;j<8;j++) held |= device->previous_report[j]==report[i];
            if (!held) { device->trackpad.typing_until=timer_monotonic_us()+300000; break; }
        }
    }
    keyboard_inject_hid_report(report, &device->keyboard_state);
    copy_bytes(device->previous_report, report, 8);
    device->hid_reports++;
}

static unsigned mouse_source(const struct xhci_device *d) {
    uintptr_t address=(uintptr_t)d,base=(uintptr_t)xhci.devices;
    if(address<base || address>=base+sizeof(xhci.devices) || (address-base)%sizeof(*d))return MOUSE_USB_SOURCES;
    return (address-base)/sizeof(*d);
}
static void handle_hid_mouse_report(struct xhci_device *device,uint64_t length) {
    uint8_t *report = device->interrupt_buffer;
    const struct hid_mouse_layout *layout = &device->mouse_layout;
    uint8_t buttons = report[0] & 7;
    int32_t wx = 0, wy = 0;
    if (length > sizeof device->previous_report && !layout->bytes)
        length = sizeof device->previous_report;
    /* Equal relative deltas are additional motion, not duplicate state. */
    if (device->hid_absolute_pointer && bytes_equal(report, device->previous_report, length)) {
        return;
    }

    int32_t dx = 0;
    int32_t dy = 0;
    if (device->hid_absolute_pointer) {
        if (length < 5) {
            return;
        }
        uint16_t x = (uint16_t)report[1] | ((uint16_t)report[2] << 8);
        uint16_t y = (uint16_t)report[3] | ((uint16_t)report[4] << 8);
        if (device->hid_have_absolute) {
            int32_t raw_dx = (int32_t)x - (int32_t)device->previous_absolute_x;
            int32_t raw_dy = (int32_t)y - (int32_t)device->previous_absolute_y;
            dx = raw_dx / 256;
            dy = raw_dy / 256;
            if (dx == 0 && raw_dx != 0) {
                dx = raw_dx > 0 ? 1 : -1;
            }
            if (dy == 0 && raw_dy != 0) {
                dy = raw_dy > 0 ? 1 : -1;
            }
        }
        device->previous_absolute_x = x;
        device->previous_absolute_y = y;
        device->hid_have_absolute = true;
    } else if (layout->bytes) {
        if (length < layout->bytes || (layout->id && report[0] != layout->id)) return;
        if (layout->id) report++;
        buttons = hid_mouse_bits(report, layout->buttons, layout->button_count);
        dx = hid_mouse_delta(report, layout->x, layout->width);
        dy = hid_mouse_delta(report, layout->y, layout->width);
        /* HID wheel positive is up. The desktop scrolls positive down. */
        wx = hid_wheel_delta(report, layout->pan) * MOUSE_WHEEL_PIXELS;
        wy = -hid_wheel_delta(report, layout->wheel) * MOUSE_WHEEL_PIXELS;
    } else {
        if (length < 3) {
            return;
        }
        dx = (int8_t)report[1];
        dy = (int8_t)report[2];
    }
    mouse_inject_usb(mouse_source(device),dx,dy,wx,wy,buttons);
    device->wheel_directions |= (wy < 0) | ((wy > 0) << 1);
    device->mouse_directions |= (dx < 0) | ((dx > 0) << 1) | ((dy < 0) << 2) | ((dy > 0) << 3);
    if (!layout->bytes) copy_bytes(device->previous_report, report, length);
    device->mouse_reports++;
}

static void submit_interrupt_poll(struct xhci_device *device) {
    if (device_removed(device) || device->interrupt_failed || !device->interrupt_ready || device->interrupt_pending || (!device->hid_keyboard && !device->hid_mouse)) {
        return;
    }

    uint64_t length = device->interrupt_max_packet;
    if (length == 0 || length > PMM_FRAME_SIZE) {
        length = 8;
    }
    zero_bytes(device->interrupt_buffer, length);
    struct xhci_trb trb = {
        .parameter_low = (uint32_t)device->interrupt_buffer_phys,
        .parameter_high = (uint32_t)(device->interrupt_buffer_phys >> 32),
        .status = (uint32_t)length,
        .control = (XHCI_TRB_TYPE_NORMAL << 10) | XHCI_TRB_IOC | XHCI_TRB_ISP,
    };
    device->interrupt_trb = ring_push(device->interrupt_ring,
        device->interrupt_ring_phys,
        &device->interrupt_enqueue,
        &device->interrupt_cycle,
        &trb);
    USB_OBSERVE(submits);
    device->interrupt_pending = true;
    db_write32(device->slot_id, device->interrupt_dci);
}

static void cancel_trackpad_pointer(struct xhci_trackpad_endpoint *t) {
    if (!trackpad_pointer_enabled) return;
    struct trackpad_motion motion;
    if (trackpad_pointer_cancel(&t->pointer,&motion)) mouse_cancel_trackpad();
    t->pointer_cancels++;
}

#include "xhci_network.inc"

static void cancel_hid_input(struct xhci_device *d) {
    if(d->hid_mouse) {
        mouse_cancel_usb(mouse_source(d));d->hid_have_absolute=false;
        zero_bytes(d->previous_report,sizeof(d->previous_report));
    }
    if(d->hid_keyboard) {
        const uint8_t released[8]={0};
        keyboard_inject_hid_report(released,&d->keyboard_state);
        d->keyboard_state.repeat_usage=0;
        zero_bytes(d->previous_report,sizeof(d->previous_report));
    }
}

/* A connection change invalidates the boot-enumerated slot even if CCS is
 * already set again. Keep every identity/allocation pinned: no slot teardown or
 * re-enumeration is safe until endpoint/provider references are retired. */
static bool device_removed(struct xhci_device *d) {
    if(d->removed)return true;
    if(!d->retiring) {
        if(!d->present)return xhci.stopping;
        if(!xhci.stopping && (!d->port_id || d->port_id>xhci.port_count))return false;
        uint32_t state=xhci.stopping?0:op_read32(XHCI_OP_PORTS+(d->port_id-1)*16);
        if((state&XHCI_PORTSC_CCS) && !(state&XHCI_PORTSC_CSC) &&
           (!workspace_only || d->speed<3 || sleep_link_valid(state,d->speed)))return false;
    }
    if(d==sleep_private) {d->removed=true;return true;}
    d->removed=true;d->configured=false;d->interrupt_ready=false;
    d->stage="removed-quarantined";
    cancel_hid_input(d);
    if(d->trackpad.ready) {
        d->trackpad.ready=false;d->trackpad.errors++;
        cancel_trackpad_pointer(&d->trackpad);
    }
    if(d->bulk_ep[0].dci || d->bulk_pending || d->storage.block) {
        d->bulk_failed=true;scheduler_wake_all(&d->bulk_wait);
    }
    if(d->storage.block) { d->storage.failed=true;block_invalidate(d->storage.block); }
    if(d->network)network_fail(d,"removed");
    if(d->control_pending || d->control_failed || d->bulk_pending || d->bulk_failed || d->network)
        quarantine_unsafe_tt(d);
    return true;
}


/* A hub status loss invalidates its subtree. Stable records prevent rebinding. */
static void quarantine_subtree(struct xhci_device *root) {
    root->retiring=true;(void)device_removed(root);
    for(unsigned pass=0;pass<XHCI_MAX_DEVICES;pass++) {
        bool changed=false;
        for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
            struct xhci_device *d=&xhci.devices[i];
            if(!d->present || d->removed || !d->parent_slot_id)continue;
            struct xhci_device *parent=device_by_slot(d->parent_slot_id);
            if(parent && parent->removed) {d->retiring=true;(void)device_removed(d);changed=true;}
        }
        if(!changed)break;
    }
}
/* Only 5 Gb/s is supported. U1 and U2 are idle link states, not
 * disconnects. Reject loss of power, reset, overcurrent and deeper states. */
static bool hub_port_live(const struct xhci_device *hub,uint32_t status) {
    if((status&3)!=3 || (status&(USB_HUB_PORT_OVERCURRENT|USB_HUB_PORT_RESET)))return false;
    if(hub->speed!=4)return !(status&(0xffff0000u|4u));
    return (status&USB_SS_PORT_POWER) && !(status&USB_SS_PORT_SPEED) &&
        (status&USB_SS_PORT_LINK_STATE)<=0x40 &&
        !(status&(0xffff0000u & ~USB_SS_CHANGE_LINK_STATE));
}

static void apply_hub_port_status(struct xhci_device *hub,uint8_t port,uint32_t status) {
    if(port && port<=XHCI_MAX_HUB_PORTS) {
        uint16_t bit=1u<<port;
        bool changed=status&(1u<<USB_FEATURE_C_PORT_CONNECTION);
        bool powered=status&(hub->speed==4?USB_SS_PORT_POWER:USB_HUB_PORT_POWER);
        bool arrived=(hub->hub_empty_ports&bit) && powered &&
                     !(status&(USB_HUB_PORT_RESET|USB_HUB_PORT_OVERCURRENT));
        /* Remember a confirmed absence until the next connection, even
         * if the hub no longer has C_PORT_CONNECTION set. A steady CCS
         * alone must never reset an ejected or failed device. */
        if(!(status&USB_HUB_PORT_CONNECTION)) {
            hub->hub_empty_ports|=bit;
            hub->hub_insertions&=~bit;
        } else if(hotplug_enabled && (changed || arrived)) {
            if(!hub->hub_insertions)hub->hub_insert_after=timer_monotonic_us()+100000;
            hub->hub_insertions|=bit;
        }
    }
    /* Replacement can already have CCS set again. Any change, reset, suspend,
     * overcurrent or lost enable quarantines that port's old descendants. */
    bool unchanged=hub_port_live(hub,status);
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        struct xhci_device *d=&xhci.devices[i];
        if(!d->present || d->removed || d->retiring || d->slot_disabled ||
           d->parent_slot_id!=hub->slot_id || d->hub_port_id!=port)continue;
        d->hub_port_status=status;
        if(!unchanged)quarantine_subtree(d);
    }
}

/* Admit a high-speed leaf through one high-speed root-attached USB2 hub.
 * The status is set only by the matching port observer's completed GET_STATUS.
 * A connection-change latch retires the old leaf even when CCS is set again. */
static bool wifi_hub_route_present(const struct xhci_device *d) {
    if(!xhci.operational || xhci.stopping || !d->addressed || d->removed || d->retiring ||
       device_by_slot(d->slot_id)!=d || d->speed!=3 || !d->port_id || d->port_id>xhci.port_count ||
       !d->hub_port_id || d->hub_ports)return false;
    const struct xhci_device *hub=device_by_slot(d->parent_slot_id);
    if(!hub || !hub->addressed || !hub->configured || hub->removed || hub->retiring ||
       hub->control_failed || hub->ep0_quarantined || hub->speed!=3 || hub->parent_slot_id ||
       hub->hub_port_id || hub->route_string || hub->port_id!=d->port_id ||
       d->hub_port_id>hub->hub_ports || d->route_string!=child_route_string(0,d->hub_port_id))return false;
    uint32_t state=op_read32(port_offset(d->port_id-1));
    return state!=UINT32_MAX && (state&(XHCI_PORTSC_CCS|XHCI_PORTSC_PED))==(XHCI_PORTSC_CCS|XHCI_PORTSC_PED) &&
        !(state&(XHCI_PORTSC_CSC|XHCI_PORTSC_PR));
}

static bool wifi_hub_path_present(const struct xhci_device *d) {
    const uint32_t required=USB_HUB_PORT_CONNECTION|USB_HUB_PORT_ENABLE|USB_HUB_PORT_POWER|USB_HUB_PORT_HIGH_SPEED;
    return (d->hub_port_status&required)==required &&
        !(d->hub_port_status&(0xffff0000u|USB_HUB_PORT_LOW_SPEED|0x1cu)) && wifi_hub_route_present(d);
}

/* Captured 0bda:8176 rev 0200, configuration 1, interface 0 alt 0.
 * Compare the endpoint descriptors before granting even vendor reads. */
static bool rtl8188cu_config_matches(const uint8_t *actual) {
    static const uint8_t configuration[] = {
        9, USB_DESC_CONFIGURATION, 46, 0, 1, 1, 0, 0x80, 250,
        9, USB_DESC_INTERFACE, 0, 0, 4, 0xff, 0xff, 0xff, 0,
        7, USB_DESC_ENDPOINT, 0x81, 2, 0, 2, 0,
        7, USB_DESC_ENDPOINT, 0x02, 2, 0, 2, 0,
        7, USB_DESC_ENDPOINT, 0x03, 2, 0, 2, 0,
        7, USB_DESC_ENDPOINT, 0x84, 3, 64, 0, 1,
    };
    for (size_t i=0; i<sizeof configuration; i++)
        if (actual[i]!=configuration[i]) return false;
    return true;
}

enum rtl8188cu_register {
    RTL8188CU_ISOLATION = 0x00,
    RTL8188CU_SYS_FUNC = 0x02,
    RTL8188CU_POWER = 0x04,
    RTL8188CU_BOOT_SOURCE = 0x0a,
    RTL8188CU_SWITCH_REGULATOR = 0x11,
    RTL8188CU_REG_CONTROL = 0x1c,
    RTL8188CU_RF_CONTROL = 0x1f,
    RTL8188CU_LDO = 0x21,
    RTL8188CU_MCU_STATUS = 0x80,
    RTL8188CU_MCU_PAGE = 0x82,
    RTL8188CU_SYS_CFG = 0xf0,
    RTL8188CU_MAC_CONTROL = 0x100,
};

static bool rtl8188cu_read(struct xhci_device *d,uint16_t reg,uint16_t length,uint32_t *value) {
    if(length!=1 && length!=2 && length!=4)return false;
    const struct usb_setup_packet setup={.request_type=0xc0,.request=5,.value=reg,.length=length};
    int actual;
    if(!control_transfer_internal(d,&setup,d->descriptor_buffer_phys,length,true,&actual) ||
       actual!=length)return false;
    *value=0;
    for(unsigned i=0;i<length;i++)*value|=(uint32_t)d->descriptor_buffer[i]<<(8*i);
    return true;
}

/* IRQs are excluded. The desktop can arrive after the USB worker has
 * queued GET_STATUS on the shared hub EP0. Let the normal event owner
 * retire that TD before issuing another request to the hub. */
static bool wifi_hub_status_idle(struct xhci_device *hub) {
    if(!hub->control_pending)return !hub->hub_status_pending;
    if(!hub->hub_status_pending || hub->tt_cleanup_owner || xhci.sync_users ||
       xhci.poll_users || xhci.command_pending || strict_control.device ||
       !timer_reference_ready())return false;
    uint64_t started=timer_monotonic_us();
    for(unsigned i=0;i<65536 && hub->hub_status_pending;i++) {
        struct xhci_trb event;
        if(poll_event(&event))dispatch_transfer_event(&event);
        if(timer_monotonic_us()-started>=10000)break;
        __asm__ volatile("pause");
    }
    return !hub->hub_status_pending && !hub->control_pending && !hub->control_failed;
}

static bool rtl8188cu_hub_idle(struct xhci_device *d,struct xhci_device *hub) {
    if(!hub->control_pending)return !hub->hub_status_pending;
    return wifi_hub_path_present(d) && wifi_hub_status_idle(hub) && wifi_hub_path_present(d);
}

static bool wifi_hub_check_port(struct xhci_device *d,struct xhci_device *hub) {
    uint64_t flags=event_irq_save();
    uint32_t status;
    bool read=rtl8188cu_hub_idle(d,hub) && hub_get_port_status(hub,d->hub_port_id,&status);
    if(read)apply_hub_port_status(hub,d->hub_port_id,status);
    bool present=read && wifi_hub_path_present(d);
    event_irq_restore(flags);
    return present;
}

static const char *rtl8188cu_probe(struct xhci_device *d,struct xhci_device *hub) {
    if(!wifi_hub_check_port(d,hub))return "port";
    zero_bytes(d->descriptor_buffer,46);
    if(!get_descriptor(d,USB_DESC_CONFIGURATION,0,0,46) ||
       !rtl8188cu_config_matches(d->descriptor_buffer))return "descriptor";
    if(!set_configuration(d,1))return "configuration";

    uint32_t sys_cfg=0,boot=0,mcu=0;
    if(!rtl8188cu_read(d,RTL8188CU_SYS_CFG,4,&sys_cfg))return "sys-cfg";
    /* Linux uses these three bits for test silicon, 92C and UMC. This
     * probe only admits the normal TSMC 88C observed in Ubuntu. */
    if(!sys_cfg || (sys_cfg&((1u<<23)|(1u<<27)|(1u<<19)))) {
        console_printf("rtl8188cu-identity: unsupported sys_cfg=%x\n",(uint64_t)sys_cfg);
        return "silicon";
    }
    if(!rtl8188cu_read(d,RTL8188CU_BOOT_SOURCE,1,&boot))return "boot-source";
    if(!rtl8188cu_read(d,RTL8188CU_MCU_STATUS,1,&mcu))return "mcu-status";
    if(!wifi_hub_check_port(d,hub))return "port-after";
    console_printf("rtl8188cu-identity: slot=%u parent=%u port=%u sys_cfg=%x boot=%x mcu_status=%x\n",
        (uint64_t)d->slot_id,(uint64_t)hub->slot_id,(uint64_t)d->hub_port_id,
        (uint64_t)sys_cfg,(uint64_t)boot,(uint64_t)mcu);
    return NULL;
}

bool xhci_rtl8188cu_capture_identity(void) {
    struct xhci_device *target=NULL;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        struct xhci_device *d=&xhci.devices[i];
        if(!d->present || d->removed || d->slot_disabled ||
           d->vendor_id!=0x0bda || d->product_id!=0x8176)continue;
        if(target) {
            console_write("rtl8188cu-probe: result=ambiguous\n");
            return false;
        }
        target=d;
    }
    const char *failure="absent";
    if(target) {
        uint64_t flags=event_irq_save();
        struct xhci_device *hub=device_by_slot(target->parent_slot_id);
        failure="admission";
        if(hub && hub->vendor_id==0x05e3 && hub->product_id==0x0608 && hub->hub_ports==4 &&
           target->hub_port_id==1 && target->device_bcd==0x0200 && target->configuration_count==1 &&
           target->ep0_max_packet==64 && target->descriptor_buffer && target->descriptor_buffer_phys &&
           !target->configured && !target->control_failed && !target->control_pending &&
           !target->ep0_quarantined && !target->rtl8188cu_probe_attempted && !hub->control_pending &&
           !xhci.sync_users && wifi_hub_route_present(target)) {
            target->rtl8188cu_probe_attempted=true;
            failure=rtl8188cu_probe(target,hub);
            target->rtl8188cu_identified=!failure;
        }
        event_irq_restore(flags);
    }
    console_printf("rtl8188cu-probe: result=%s register_writes=0 firmware=0 rf=0\n",
        failure?failure:"identified");
    return !failure;
}

static const char *rtl8822bu_probe(struct xhci_device *d,struct xhci_device *hub) {
    /* The A6150's captured high-speed, configuration 1, interface 0 descriptor. */
    static const uint8_t configuration[]={
        9,USB_DESC_CONFIGURATION,53,0,1,1,0,0x80,250,
        9,USB_DESC_INTERFACE,0,0,5,0xff,0xff,0xff,2,
        7,USB_DESC_ENDPOINT,0x84,2,0,2,0,
        7,USB_DESC_ENDPOINT,0x05,2,0,2,0,
        7,USB_DESC_ENDPOINT,0x06,2,0,2,0,
        7,USB_DESC_ENDPOINT,0x87,3,64,0,3,
        7,USB_DESC_ENDPOINT,0x08,2,0,2,0,
    };
    if(!wifi_hub_check_port(d,hub))return "port";
    zero_bytes(d->descriptor_buffer,sizeof configuration);
    if(!get_descriptor(d,USB_DESC_CONFIGURATION,0,0,sizeof configuration) ||
       !bytes_equal(d->descriptor_buffer,configuration,sizeof configuration))return "descriptor";
    if(!set_configuration(d,1))return "configuration";

    /* One read from the always-on identity register. The Linux driver
     * follows these reads with a vendor write during regular operation. */
    const struct usb_setup_packet setup={.request_type=0xc0,.request=5,.value=0xf0,.length=4};
    int actual;
    if(!control_transfer_internal(d,&setup,d->descriptor_buffer_phys,4,true,&actual) || actual!=4)
        return "sys-cfg1";
    uint32_t sys_cfg1=0;
    for(unsigned i=0;i<4;i++)sys_cfg1|=(uint32_t)d->descriptor_buffer[i]<<(8*i);
    unsigned cut=(sys_cfg1>>12)&15,chains=(sys_cfg1&(1u<<27))?2:1;
    if(!wifi_hub_check_port(d,hub))return "port-after";
    console_printf("rtl8822bu-identity: slot=%u parent=%u port=%u sys_cfg1=%x cut=%u rf_chains=%u\n",
        (uint64_t)d->slot_id,(uint64_t)hub->slot_id,(uint64_t)d->hub_port_id,
        (uint64_t)sys_cfg1,(uint64_t)cut,(uint64_t)chains);
    return (sys_cfg1&(1u<<23)) || cut!=3 || chains!=2?"silicon":NULL;
}

static const char *rtl8822bu_identify(struct xhci_device *d,struct xhci_device *hub) {
    if(!hub || hub->vendor_id!=0x05e3 || hub->product_id!=0x0608 || hub->hub_ports!=4 ||
       d->vendor_id!=0x0846 || d->product_id!=0x9055 ||
       d->hub_port_id!=4 || d->device_bcd!=0x0210 || d->configuration_count!=1 ||
       d->ep0_max_packet!=64 || !d->descriptor_buffer || !d->descriptor_buffer_phys ||
       d->configured || d->control_failed || d->control_pending || d->ep0_quarantined ||
       d->rtl8822bu_probe_attempted || hub->control_pending ||
       xhci.sync_users || strict_control.device || !wifi_hub_route_present(d))return "admission";
    d->rtl8822bu_probe_attempted=true;
    const char *failure=rtl8822bu_probe(d,hub);
    d->rtl8822bu_identified=!failure;
    return failure;
}

bool xhci_rtl8822bu_capture_identity(void) {
    const char *failure="absent";
    struct xhci_device *target=NULL;
    uint64_t flags=event_irq_save();
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        struct xhci_device *d=&xhci.devices[i];
        if(!d->present || d->removed || d->slot_disabled ||
           d->vendor_id!=0x0846 || d->product_id!=0x9055)continue;
        if(target){failure="ambiguous";target=NULL;break;}
        target=d;
    }
    if(target)failure=rtl8822bu_identify(target,device_by_slot(target->parent_slot_id));
    event_irq_restore(flags);
    console_printf("rtl8822bu-probe: result=%s register_writes=0 firmware=0 rf=0\n",
        failure?failure:"identified");
    return !failure;
}

#define RTL8188CU_IMAGE_SIZE 16126u
#define RTL8188CU_HEADER_SIZE 32u
#define RTL8188CU_PAGE_SIZE 4096u
#define RTL8188CU_BLOCK_SIZE 64u
#define RTL8188CU_WINDOW 0x1000u
enum rtl8188cu_firmware_bits {
    RTL8188CU_DL_ENABLE=1u,RTL8188CU_DL_READY=2u,RTL8188CU_CHECKSUM=4u,
    RTL8188CU_INT_READY=0x40u,RTL8188CU_RAM_SELECTED=0x80u,
    RTL8188CU_CPU_ENABLE=1u<<10,RTL8188CU_AUTOLOAD=1u<<1,RTL8188CU_MAC_ON=1u<<8,
    RTL8188CU_TX_DMA_ENABLE=(1u<<0)|(1u<<2),
    RTL8188CU_TX_ENABLE=RTL8188CU_TX_DMA_ENABLE|(1u<<6),RTL8188CU_RF_ENABLE=7u,
};

static bool rtl8188cu_image_matches(const uint8_t *image,uint64_t size) {
    static const uint8_t expected[]={
        0xc0,0x83,0xf2,0xdb,0x36,0xef,0x33,0xd0,0xff,0xff,0xc9,0x79,0xab,0xa1,0xd4,0x0f,
        0x55,0xfa,0x9d,0xc3,0x8d,0xce,0x50,0xf2,0x6e,0x01,0x08,0xa2,0x1c,0x08,0x02,0x86,
    };
    if(!image || size!=RTL8188CU_IMAGE_SIZE)return false;
    uint8_t digest[sizeof expected];
    sha256_digest(image,size,digest);
    for(unsigned i=0;i<sizeof digest;i++)if(digest[i]!=expected[i])return false;
    return true;
}

static bool rtl8188cu_write(struct xhci_device *d,uint16_t reg,const uint8_t *data,uint16_t length) {
    if(!length || length>RTL8188CU_BLOCK_SIZE || d->control_pending || d->ep0_quarantined)return false;
    const struct usb_setup_packet setup={.request_type=0x40,.request=5,.value=reg,.length=length};
    for(unsigned i=0;i<length;i++)d->descriptor_buffer[i]=data[i];
    int actual;
    return control_transfer_internal(d,&setup,d->descriptor_buffer_phys,length,false,&actual) && actual==length;
}

static bool rtl8188cu_write_value(struct xhci_device *d,uint16_t reg,uint16_t length,uint32_t value) {
    uint8_t data[4];
    for(unsigned i=0;i<length;i++)data[i]=(uint8_t)(value>>(8*i));
    return rtl8188cu_write(d,reg,data,length);
}

static bool rtl8188cu_update(struct xhci_device *d,uint16_t reg,uint16_t length,uint32_t clear,uint32_t set) {
    uint32_t value;
    return rtl8188cu_read(d,reg,length,&value) && rtl8188cu_write_value(d,reg,length,(value&~clear)|set);
}

static bool rtl8188cu_poll(struct xhci_device *d,uint16_t reg,uint16_t length,uint32_t mask,
                          uint32_t expected,unsigned attempts,uint32_t *last) {
    const uint64_t start=timer_monotonic_us();
    for(unsigned i=0;i<attempts;i++) {
        if(timer_monotonic_us()-start>=500000)return false;
        if(!rtl8188cu_read(d,reg,length,last))return false;
        if((*last&mask)==expected)return true;
        if(!timer_delay_us(1000))return false;
    }
    return false;
}

static bool rtl8188cu_power_sample(struct xhci_device *d,enum rtl8188cu_power_phase phase) {
    uint32_t iso,aps;
    if(!rtl8188cu_read(d,RTL8188CU_ISOLATION,2,&iso) || !rtl8188cu_read(d,RTL8188CU_POWER,2,&aps))
        return false;
    d->rtl8188cu_power_samples[phase]=(iso<<16)|aps;
    d->rtl8188cu_power_valid|=1u<<phase;
    return true;
}

static void rtl8188cu_power_log(const struct xhci_device *d,const char *stage) {
    if(!d || !d->rtl8188cu_power_valid)return;
    console_printf("rtl8188cu-power-chain: %s %u",stage,(uint64_t)d->rtl8188cu_power_valid);
    for(unsigned i=0;i<RTL8188CU_POWER_PHASE_COUNT;i++) {
        if(d->rtl8188cu_power_valid&(1u<<i))
            console_printf(" %x",((uint64_t)i<<32)|d->rtl8188cu_power_samples[i]);
    }
    console_write("\n");
}

static bool rtl8188cu_clear_cold_isolation_byte(struct xhci_device *d) {
    /* The cold CU Linux trace writes a zero byte to SYS_ISO_CTRL before
     * MAC auto-on. Match that access and verify the retained high byte. */
    uint32_t iso=d->rtl8188cu_power_samples[RTL8188CU_POWER_BEFORE_REGULATOR]>>16;
    if(iso!=0x82f8 && iso!=0x8200)return false;
    return (iso==0x8200 || rtl8188cu_write_value(d,RTL8188CU_ISOLATION,1,0)) &&
        rtl8188cu_power_sample(d,RTL8188CU_POWER_AFTER_ISO_CLEAR) &&
        (d->rtl8188cu_power_samples[RTL8188CU_POWER_AFTER_ISO_CLEAR]>>16)==0x8200;
}

/* Bring up only digital power. Leave RF isolation, radio, and TX gates off. */
static bool rtl8188cu_digital_power(struct xhci_device *d) {
    uint32_t value;
    if(!rtl8188cu_poll(d,RTL8188CU_POWER,1,RTL8188CU_AUTOLOAD,RTL8188CU_AUTOLOAD,32,&value) ||
       !rtl8188cu_power_sample(d,RTL8188CU_POWER_BEFORE_REGULATOR) ||
       !rtl8188cu_clear_cold_isolation_byte(d) ||
       !rtl8188cu_write_value(d,RTL8188CU_REG_CONTROL,1,0) ||
       !rtl8188cu_write_value(d,RTL8188CU_SWITCH_REGULATOR,1,0x2b) ||
       !timer_delay_us(100) || !rtl8188cu_read(d,RTL8188CU_LDO,1,&value))return false;
    if(!(value&1) && (!rtl8188cu_write_value(d,RTL8188CU_LDO,1,value|1) ||
       !timer_delay_us(100) || !rtl8188cu_update(d,RTL8188CU_ISOLATION,1,1,0)))return false;
    return rtl8188cu_power_sample(d,RTL8188CU_POWER_BEFORE_AUTO_ON) &&
        rtl8188cu_update(d,RTL8188CU_POWER,2,0,RTL8188CU_MAC_ON) &&
        rtl8188cu_poll(d,RTL8188CU_POWER,2,RTL8188CU_MAC_ON,0,64,&value) &&
        rtl8188cu_power_sample(d,RTL8188CU_POWER_AFTER_AUTO_ON);
}

static bool rtl8188cu_rf_off(struct xhci_device *d) {
    uint32_t rf;
    return rtl8188cu_read(d,RTL8188CU_RF_CONTROL,1,&rf) && !(rf&RTL8188CU_RF_ENABLE);
}

static bool rtl8188cu_radio_parked(struct xhci_device *d) {
    uint32_t mac;
    return rtl8188cu_rf_off(d) && rtl8188cu_read(d,RTL8188CU_MAC_CONTROL,1,&mac) && !(mac&RTL8188CU_TX_ENABLE);
}

static bool rtl8188cu_setup_read(struct xhci_device *d,const char *step,uint16_t reg,
                               uint16_t length,uint32_t *value) {
    bool ok=rtl8188cu_read(d,reg,length,value);
    console_printf("rtl8188cu-fw-setup: step=%s direction=read reg=%x width=%u ok=%u value=%x\n",
        step,(uint64_t)reg,(uint64_t)length,(uint64_t)ok,ok?(uint64_t)*value:0);
    return ok;
}

static bool rtl8188cu_setup_write(struct xhci_device *d,const char *step,uint16_t reg,
                                uint16_t length,uint32_t value) {
    bool ok=rtl8188cu_write_value(d,reg,length,value);
    console_printf("rtl8188cu-fw-setup: step=%s direction=write reg=%x width=%u ok=%u value=%x\n",
        step,(uint64_t)reg,(uint64_t)length,(uint64_t)ok,(uint64_t)value);
    return ok;
}

static bool rtl8188cu_select_page(struct xhci_device *d,unsigned page) {
    uint32_t value,check;
    return rtl8188cu_setup_read(d,"page-before",RTL8188CU_MCU_PAGE,1,&value) &&
        rtl8188cu_setup_write(d,"page-write",RTL8188CU_MCU_PAGE,1,(value&~7u)|page) &&
        rtl8188cu_setup_read(d,"page-readback",RTL8188CU_MCU_PAGE,1,&check) && (check&7)==page;
}

static const char *rtl_cu_prepare_passive_start(struct xhci_device *d,struct xhci_device *hub);
static bool rtl_cu_rx_held(struct xhci_device *d);
static void rtl_cu_park(struct xhci_device *d,struct xhci_device *hub);

static const char *rtl8188cu_upload(struct xhci_device *d,struct xhci_device *hub,
                                  const uint8_t *image,unsigned *bytes,uint32_t *status,
                                  bool *download_touched,bool passive) {
    const unsigned body=RTL8188CU_IMAGE_SIZE-RTL8188CU_HEADER_SIZE;
    if(!wifi_hub_check_port(d,hub))return "port";
    uint32_t sys_cfg,boot;
    if(!rtl8188cu_read(d,RTL8188CU_SYS_CFG,4,&sys_cfg) || (sys_cfg&~3u)!=0x04400734 ||
       !rtl8188cu_read(d,RTL8188CU_BOOT_SOURCE,1,&boot) || (boot&0x30)!=0x20 ||
       !rtl8188cu_read(d,RTL8188CU_MCU_STATUS,1,status) ||
       (*status&(RTL8188CU_DL_READY|RTL8188CU_INT_READY|RTL8188CU_RAM_SELECTED)))return "cold-state";
    if(!rtl8188cu_digital_power(d))return "power";
    if(!rtl8188cu_radio_parked(d))return "rf-baseline";
    if(passive) {
        const char *failure=rtl_cu_prepare_passive_start(d,hub);
        if(failure)return failure;
    }
    if(!rtl8188cu_update(d,RTL8188CU_SYS_FUNC,2,0,RTL8188CU_CPU_ENABLE))return "cpu-enable";
    const uint32_t running=RTL8188CU_DL_READY|RTL8188CU_INT_READY|RTL8188CU_RAM_SELECTED;
    if(!rtl8188cu_setup_read(d,"enable-before",RTL8188CU_MCU_STATUS,4,status) ||
       (*status&running))return "download-arm";
    *download_touched=true;
    /* This CU follows the captured Linux dword enable and byte page select.
     * The pre-upload checksum bit is not a readiness or freshness test. */
    if(!rtl8188cu_setup_write(d,"enable-write",RTL8188CU_MCU_STATUS,4,*status|RTL8188CU_DL_ENABLE) ||
       !rtl8188cu_setup_read(d,"enable-readback",RTL8188CU_MCU_STATUS,4,status) ||
       (*status&(RTL8188CU_DL_ENABLE|running))!=RTL8188CU_DL_ENABLE)return "download-arm";
    console_write("rtl8188cu-firmware-progress: digital ready; loading four MCU pages\n");
    uint64_t start=timer_monotonic_us();
    while(*bytes<body) {
        unsigned offset=*bytes%RTL8188CU_PAGE_SIZE;
        if(!offset && (!wifi_hub_check_port(d,hub) ||
           !rtl8188cu_select_page(d,*bytes/RTL8188CU_PAGE_SIZE)))return "page";
        unsigned remaining=body-*bytes;
        unsigned n=remaining>=RTL8188CU_BLOCK_SIZE?RTL8188CU_BLOCK_SIZE:remaining>=8?8:1;
        if(passive && !*bytes)d->rtl8188cu_download_started_us=timer_monotonic_us();
        if(timer_monotonic_us()-start>=3000000 ||
           !rtl8188cu_write(d,RTL8188CU_WINDOW+offset,image+RTL8188CU_HEADER_SIZE+*bytes,n))return "image-write";
        *bytes+=n;
    }
    if(!wifi_hub_check_port(d,hub))return "port-before-start";
    if(!rtl8188cu_setup_read(d,"disable-before",RTL8188CU_MCU_STATUS,4,status) ||
       !rtl8188cu_setup_write(d,"disable-write",RTL8188CU_MCU_STATUS,4,*status&~RTL8188CU_DL_ENABLE))
        return "download-disable";
    bool checksum=rtl8188cu_poll(d,RTL8188CU_MCU_STATUS,4,RTL8188CU_CHECKSUM|RTL8188CU_DL_ENABLE,
                                RTL8188CU_CHECKSUM,96,status);
    console_printf("rtl8188cu-fw-setup: step=checksum-after-upload ok=%u value=%x\n",
        (uint64_t)checksum,(uint64_t)*status);
    if(!checksum)
        return "checksum";
    /* The Linux CU path hands execution to the MCU with the ready write
     * alone. Require a transition from a non-running state after upload. */
    if((*status&running) || !rtl8188cu_setup_write(d,"ready-write",RTL8188CU_MCU_STATUS,4,
        *status|RTL8188CU_DL_READY))return "start";
    if(!rtl8188cu_poll(d,RTL8188CU_MCU_STATUS,4,running|RTL8188CU_DL_ENABLE,running,192,status))return "ready";
    if(!wifi_hub_check_port(d,hub) ||
       (passive?(!rtl8188cu_rf_off(d) || !rtl_cu_rx_held(d)):!rtl8188cu_radio_parked(d)))return "final-gates";
    if(!rtl8188cu_power_sample(d,RTL8188CU_POWER_FIRMWARE_READY))return "power-sample";
    return NULL;
}

static bool rtl8188cu_capture_firmware(const uint8_t *image,uint64_t size,bool passive) {
    struct xhci_device *d=NULL;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++)
        if(xhci.devices[i].rtl8188cu_identified){d=&xhci.devices[i];break;}
    const char *failure="identity";
    unsigned bytes=0;
    uint32_t status=0;
    bool touched=false,disabled=false;
    if(d) {
        uint64_t flags=event_irq_save();
        struct xhci_device *hub=device_by_slot(d->parent_slot_id);
        failure="admission";
        bool hub_pending=hub && hub->hub_status_pending;
        bool path=wifi_hub_path_present(d),clock=timer_reference_ready();
        bool admitted=hub && !d->control_pending && !d->control_failed && !d->ep0_quarantined &&
           !d->rtl8188cu_firmware_attempted && !xhci.sync_users && !strict_control.device &&
           path && clock && rtl8188cu_hub_idle(d,hub);
        if(hub_pending || !admitted)
            console_printf("rtl8188cu-firmware-admission: admitted=%u path=%u clock=%u hub_status_pending=%u hub_control_pending=%u child_control_pending=%u child_control_failed=%u attempted=%u sync=%u strict=%u\n",
                (uint64_t)admitted,(uint64_t)path,(uint64_t)clock,(uint64_t)hub_pending,
                (uint64_t)(hub && hub->control_pending),(uint64_t)d->control_pending,
                (uint64_t)d->control_failed,(uint64_t)d->rtl8188cu_firmware_attempted,
                xhci.sync_users,(uint64_t)(strict_control.device!=NULL));
        if(admitted) {
            d->rtl8188cu_firmware_attempted=true;
            failure="image";
            if(rtl8188cu_image_matches(image,size)) {
                d->rtl8188cu_firmware_active=true;
                failure=rtl8188cu_upload(d,hub,image,&bytes,&status,&touched,passive);
                if(failure && touched && !d->ep0_quarantined && !d->control_failed && !d->control_pending &&
                   wifi_hub_check_port(d,hub)) {
                    uint32_t check;
                    const uint32_t clear=RTL8188CU_DL_ENABLE|RTL8188CU_DL_READY;
                    disabled=rtl8188cu_setup_read(d,"cleanup-before",RTL8188CU_MCU_STATUS,4,&check) &&
                        rtl8188cu_setup_write(d,"cleanup-write",RTL8188CU_MCU_STATUS,4,check&~clear) &&
                        rtl8188cu_setup_read(d,"cleanup-readback",RTL8188CU_MCU_STATUS,4,&check) &&
                        !(check&clear);
                }
                if(failure && passive)rtl_cu_park(d,hub);
                d->rtl8188cu_firmware_active=false;
                d->rtl8188cu_firmware_ready=!failure;
            }
        }
        event_irq_restore(flags);
    }
    console_printf("rtl8188cu-firmware: result=%s bytes=%u status=%x download_touched=%u cleanup_disabled=%u ep0_quarantined=%u\n",
        failure?failure:"ready",(uint64_t)bytes,(uint64_t)status,(uint64_t)touched,(uint64_t)disabled,
        (uint64_t)(d && d->ep0_quarantined));
    rtl8188cu_power_log(d,"firmware");
    return !failure;
}

bool xhci_rtl8188cu_capture_firmware(const uint8_t *image,uint64_t size) {
    return rtl8188cu_capture_firmware(image,size,false);
}

#include "xhci_rtl8188cu_passive.inc"
static struct xhci_device *allocate_device_record(void);
static bool read_device_descriptors(struct xhci_device *,uint16_t *);
static bool reset_connected_hub_port(struct xhci_device *,uint8_t,uint32_t,uint32_t *,uint64_t);
static uint8_t hub_status_speed(uint32_t);
#include "xhci_rtl8822bu_firmware.inc"

#ifdef SRVROS_AIR71_CPU_WAKE
/* This Air's internal Bluetooth hub only. All access is under the event
 * IRQ lock. A completion can be drained by someone other than the worker. */
static bool air71_internal_hub(const struct xhci_device *d) {
    return air71_counting && d->vendor_id==0x0a5c && d->product_id==0x4500 &&
        d->port_id==3 && !d->parent_slot_id && !d->route_string && d->hub_ports==3;
}

static void air71_hub_reply(const struct xhci_device *d,uint32_t status) {
    if (!air71_internal_hub(d)) return;
    struct hub_counts *h=&air71_wakes.hub;
    if (!d->hub_poll_port || d->hub_poll_port>3) { h->errors++; return; }
    unsigned port=d->hub_poll_port-1;
    uint64_t bit=1u<<port;
    h->replies++;
    h->flagged+=(status>>16)!=0;
    if (h->seen & bit) {
        uint32_t delta=h->status[port]^status;
        h->changed+=delta!=0;
        h->connection+=(delta & USB_HUB_PORT_CONNECTION)!=0;
    }
    h->status[port]=status;
    h->seen|=bit;
}

/* Restrict only new asynchronous status requests. Never delay draining,
 * port handling, synchronous checks, or the outstanding TD timeout. */
static bool air71_defer_hub(const struct xhci_device *d,uint64_t now) {
    if (!air71_internal_hub(d)) return false;
    struct hub_counts *h=&air71_wakes.hub;
    uint64_t tick=timer_ticks();
    uint64_t age=now-h->start_us;
    if (worker_pass && age>=60000000 && age<95000000 && h->seen==7 &&
        !h->changed && !h->errors && !h->timeouts && !d->hub_insertions) {
        if (tick-h->last_tick<5) { h->deferred++; return true; }
        h->slowed++;
    }
    h->last_tick=tick;
    h->requests++;
    return false;
}
#endif

static void hub_status_event(struct xhci_device *d,const struct xhci_trb *event) {
    if(event->control&4)return;
    int result=control_event_result(d,event);
    if(!result)return;
    d->hub_status_pending=d->control_pending=false;
#ifdef SRVROS_AIR71_CPU_WAKE
    if (result<0 && air71_internal_hub(d)) air71_wakes.hub.errors++;
#endif
    if(result<0) {d->control_failed=true;quarantine_subtree(d);return;}
    uint32_t status=(uint32_t)d->descriptor_buffer[0]|((uint32_t)d->descriptor_buffer[1]<<8)|
        ((uint32_t)d->descriptor_buffer[2]<<16)|((uint32_t)d->descriptor_buffer[3]<<24);
#ifdef SRVROS_AIR71_CPU_WAKE
    air71_hub_reply(d,status);
#endif
    apply_hub_port_status(d,d->hub_poll_port,status);
    if(++d->hub_poll_port>d->hub_ports)d->hub_poll_port=1;
}
static void service_hub_changes(void) {
    if(!xhci.operational || xhci.stopping)return;
    uint64_t now=timer_monotonic_us();
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        struct xhci_device *d=&xhci.devices[i];
        if(d->hub_status_pending && now-d->hub_status_since>=2000000) {
#ifdef SRVROS_AIR71_CPU_WAKE
            if (!d->control_failed && air71_internal_hub(d)) air71_wakes.hub.timeouts++;
#endif
            /* An unanswered TD is not reusable. Stop admission to all children. */
            d->control_failed=true;quarantine_subtree(d);
        }
    }
    if(xhci.sync_users || xhci.command_pending || xhci.command_failed)return;
    for(unsigned n=0;n<XHCI_MAX_DEVICES;n++) {
        unsigned i=xhci.hub_poll_cursor++%XHCI_MAX_DEVICES;
        struct xhci_device *d=&xhci.devices[i];
        if(!d->present || !d->configured || !d->hub_ports || device_removed(d) ||
           d->control_failed || d->control_pending || d->tt_cleanup_owner ||
           d->hub_powering || (d->hub_insertions && now>=d->hub_insert_after))continue;
#ifdef SRVROS_AIR71_CPU_WAKE
        if (air71_defer_hub(d,now)) continue;
#endif
        if(!d->hub_poll_port)d->hub_poll_port=1;
        struct usb_setup_packet setup={.request_type=0xa3,.request=USB_REQ_GET_STATUS,
            .index=d->hub_poll_port,.length=4};
        USB_OBSERVE(hub_requests);
        d->hub_status_pending=true;d->hub_status_since=now;
        queue_control_transfer(d,&setup,d->descriptor_buffer_phys,4,true);
        break; /* One asynchronous request per worker turn; no busy wait. */
    }
}

/* The driver selects single-TT alternate zero. Lease the owner's EP0 while
 * clearing both control directions; never reset an entire shared translator. */
struct tt_cleanup_plan {struct xhci_device *device,*hub;uint32_t context;uint8_t address;};
static bool plan_tt_cleanup(struct xhci_device *d,struct tt_cleanup_plan *out) {
    uint32_t tt=0;
    if(!device_tt_context(d,&tt) || !d->output_context ||
       (context_read32(d->output_context,0,2)&0xffff)!=tt)return false;
    struct tt_cleanup_plan plan={.device=d,.context=tt};
    if(tt) {
        struct xhci_device *hub=device_by_slot(tt&255);
        uint32_t info=context_read32(d->output_context,0,3);
        unsigned address=info&255,slot_state=info>>27;
        if(!hub || !hub->output_context || !d->addressed || slot_state<2 || slot_state>3 ||
           (context_read32(hub->output_context,0,3)>>27)!=3 || !address || address>127 || hub->control_failed ||
           hub->control_pending || hub->tt_cleanup_owner || hub->tt_cleanup_failed ||
           !(context_read32(hub->output_context,0,0)&(1u<<26)) ||
           (context_read32(hub->output_context,0,0)&(1u<<25)) ||
           (context_read32(d->output_context,0,0)&(1u<<25)))return false;
        plan.hub=hub;plan.address=address;
    }
    *out=plan;return true;
}
static bool tt_cleanup_current(const struct tt_cleanup_plan *plan) {
    uint32_t tt=0;struct xhci_device *d=plan->device,*hub=plan->hub;
    if(device_removed(d) || !device_tt_context(d,&tt) || tt!=plan->context ||
       (context_read32(d->output_context,0,2)&0xffff)!=tt)return false;
    if(!hub)return !tt;
    return device_by_slot(tt&255)==hub && !device_removed(hub) && !hub->control_failed &&
        !hub->tt_cleanup_failed && hub->tt_cleanup_owner==d->slot_id &&
        d->addressed && (context_read32(d->output_context,0,3)>>27)>=2 &&
        (context_read32(d->output_context,0,3)>>27)<=3 && (context_read32(hub->output_context,0,3)>>27)==3 &&
        (context_read32(d->output_context,0,3)&255)==plan->address &&
        !(context_read32(d->output_context,0,0)&(1u<<25)) &&
        !(context_read32(hub->output_context,0,0)&(1u<<25));
}
static void fail_tt_cleanup(struct xhci_device *hub) {
    hub->tt_cleanup_failed=true;
    if(hub->control_failed || device_removed(hub)) {quarantine_subtree(hub);return;}
    /* Single TT: close only its dependent slow-speed branches if hub EP0 is
     * still trustworthy; unrelated high-speed siblings can keep running. */
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        uint32_t tt=0;struct xhci_device *d=&xhci.devices[i];
        if(d->present && !d->removed && device_tt_context(d,&tt) && (tt&255)==hub->slot_id)
            quarantine_subtree(d);
    }
}
/* Lost non-periodic ownership cannot authorize a shared TT reset or replay.
 * Quarantine dependents and retain DMA until explicit controller retirement. */
static void quarantine_unsafe_tt(struct xhci_device *d) {
    uint32_t tt=0;
    if(device_tt_context(d,&tt) && tt) {
        struct xhci_device *hub=device_by_slot(tt&255);
        if(hub && !hub->tt_cleanup_failed)fail_tt_cleanup(hub);
    }
}
static bool clear_control_tt(const struct tt_cleanup_plan *plan) {
    for(unsigned in=0;in<2;in++) {
        if(!tt_cleanup_current(plan))return false;
        struct usb_setup_packet setup={.request_type=0x23,.request=8,
            .value=((uint16_t)plan->address<<4)|(in?0x8000:0),.index=1};
        if(!control_transfer(plan->hub,&setup,0,0,false) || !tt_cleanup_current(plan))return false;
    }
    return true;
}

/* Shared fresh-ring transaction. Admission/class policy belongs to callers.
 * A stage allocation is tracked before any command; old/staged DMA stays pinned
 * on every failure. Device-side halt is cleared before dequeue publication. */
static bool recover_endpoint_ring(struct xhci_device *d,uint8_t dci,bool clear_halt,bool stopped,
    uint64_t *physical,struct xhci_trb **ring,uint64_t *retired,bool *attempted,
    const struct tt_cleanup_plan *tt_plan) {
    uint64_t fresh_phys=0;void *fresh=NULL;
    if(!tt_cleanup_current(tt_plan) || *attempted || *retired || !*physical || !*ring ||
       (context_read32(d->output_context,dci,0)&7)!=(stopped?3u:2u) ||
       !alloc_frame_zero(&fresh_phys,&fresh))return false;
    *attempted=true;*retired=fresh_phys;
    write_link_trb(fresh,fresh_phys,true);
    uint32_t target=((uint32_t)d->slot_id<<24)|((uint32_t)dci<<16);
    uint64_t completed=UINT64_MAX;
    bool tt_clean=dci!=1 || stopped || !tt_plan->hub;
    if(!stopped && (!submit_command(XHCI_TRB_TYPE_RESET_ENDPOINT,target,&completed) || completed!=d->slot_id ||
       device_removed(d) || (context_read32(d->output_context,dci,0)&7)!=3))goto failed;
    if(!tt_clean) {
        if(!clear_control_tt(tt_plan))goto failed;
        tt_clean=true;
    }
    if(clear_halt && !stopped) {
        struct usb_setup_packet setup={.request_type=0x02,.request=USB_REQ_CLEAR_FEATURE,
            .value=0,.index=(dci>>1)|((dci&1)?0x80:0)};
        if(!control_transfer(d,&setup,0,0,false))return false;
    }
    struct xhci_trb command={.parameter_low=(uint32_t)fresh_phys|1u,.parameter_high=fresh_phys>>32,
        .control=(XHCI_TRB_TYPE_SET_DEQUEUE<<10)|target};
    completed=UINT64_MAX;
    if(!submit_command_trb(&command,XHCI_TRB_TYPE_SET_DEQUEUE,&completed) || completed!=d->slot_id ||
       !tt_cleanup_current(tt_plan) || (context_read32(d->output_context,dci,0)&7)!=3 ||
       (context_read32(d->output_context,dci,2)|((uint64_t)context_read32(d->output_context,dci,3)<<32))!=(fresh_phys|1u))goto failed;
    *retired=*physical;*physical=fresh_phys;*ring=fresh;
    return true;
failed:
    if(!tt_clean)fail_tt_cleanup(tt_plan->hub);
    if(completed!=UINT64_MAX && completed!=d->slot_id)xhci.command_failed=true;
    return false;
}
static bool endpoint_recovery_admitted(struct xhci_device *d) {
    if(d && d->ep0_quarantined)return false;
    uint64_t kernel=vmm_kernel_address_space();
    return kernel && vmm_current_address_space()==kernel && xhci.operational && xhci.controller_owned &&
        !xhci.stopping && !xhci.command_pending && !xhci.command_failed && !xhci.sync_users &&
        !xhci.poll_users && !xhci.diagnostic_users && d && !device_removed(d) &&
        !d->storage.block && !d->bulk_failed && !d->network && d->output_context;
}
bool xhci_recover_control(uint8_t slot) {
    uint64_t flags=event_irq_save();struct xhci_device *d=device_by_slot(slot);
    struct tt_cleanup_plan plan;
    bool ok=endpoint_recovery_admitted(d) && d->control_failed && !d->control_pending &&
        d->control_completion==6 && plan_tt_cleanup(d,&plan);
    if(ok) {
        if(plan.hub)plan.hub->tt_cleanup_owner=slot;
        ok=recover_endpoint_ring(d,1,false,false,&d->ep0_ring_phys,&d->ep0_ring,
            &d->retired_ep0_ring_phys,&d->control_recovery_attempted,&plan);
        if(plan.hub)plan.hub->tt_cleanup_owner=0;
    }
    if(ok) {
        d->ep0_enqueue=0;d->ep0_cycle=true;d->control_td_count=0;d->control_failed=false;
        d->stage="ep0-recovered";
    }
    event_irq_restore(flags);return ok;
}
bool xhci_recover_endpoint(uint8_t slot,uint8_t dci) {
    if(dci==1)return xhci_recover_control(slot);
    uint64_t flags=event_irq_save();struct xhci_device *d=device_by_slot(slot);
    struct tt_cleanup_plan plan;
    bool ok=dci>1 && dci<32 && endpoint_recovery_admitted(d) && (d->hid_keyboard || d->hid_mouse) &&
        d->interrupt_dci==dci && d->interrupt_failed && !d->interrupt_pending &&
        (d->last_interrupt_completion==6 || d->interrupt_stop_verified) && !d->control_failed && !d->control_pending &&
        plan_tt_cleanup(d,&plan);
    if(ok) {
        if(plan.hub)plan.hub->tt_cleanup_owner=slot;
        ok=recover_endpoint_ring(d,dci,true,d->interrupt_stop_verified,&d->interrupt_ring_phys,&d->interrupt_ring,
            &d->retired_interrupt_ring_phys,&d->interrupt_recovery_attempted,&plan);
        if(plan.hub)plan.hub->tt_cleanup_owner=0;
    }
    if(ok) {
        d->interrupt_enqueue=0;d->interrupt_cycle=true;d->interrupt_failed=false;d->interrupt_ready=true;d->interrupt_stop_verified=false;
        d->stage="interrupt-recovered";submit_interrupt_poll(d);
    }
    event_irq_restore(flags);return ok;
}
/* Explicit input-only stop/rebase diagnostic. Stop completion, command identity
 * and Stopped context prove quiescence even if no TD was active on the bus. */
bool xhci_test_endpoint_recovery(uint8_t slot) {
    uint64_t flags=event_irq_save();struct xhci_device *d=device_by_slot(slot);
    if(!endpoint_recovery_admitted(d) || !(d->hid_keyboard || d->hid_mouse) ||
       !d->interrupt_ready || !d->interrupt_pending || d->interrupt_recovery_attempted ||
       d->interrupt_failed || d->control_failed || d->control_pending) {event_irq_restore(flags);return false;}
    struct tt_cleanup_plan plan;
    if(!plan_tt_cleanup(d,&plan)) {event_irq_restore(flags);return false;}
    uint8_t dci=d->interrupt_dci;
    d->interrupt_failed=true;d->interrupt_ready=false;cancel_hid_input(d);
    uint64_t completed=UINT64_MAX;
    bool ok=submit_command(XHCI_TRB_TYPE_STOP_ENDPOINT,((uint32_t)slot<<24)|((uint32_t)dci<<16),&completed) &&
        completed==slot && !device_removed(d) && (context_read32(d->output_context,dci,0)&7)==3;
    if(ok) {
        d->interrupt_stop_verified=true;d->interrupt_pending=false;
        ok=xhci_recover_endpoint(slot,dci);
    } else if(completed!=UINT64_MAX && completed!=slot)xhci.command_failed=true;
    event_irq_restore(flags);return ok;
}

/* Attended diagnostic used by disposable-VM regression: a read-only invalid
 * descriptor request induces a protocol STALL, then verifies a fresh descriptor. */
bool xhci_test_control_recovery(uint8_t slot) {
    uint64_t flags=event_irq_save(),kernel=vmm_kernel_address_space();
    struct xhci_device *d=device_by_slot(slot);
    if(!kernel || vmm_current_address_space()!=kernel || !xhci.operational || !xhci.controller_owned ||
       !d || !(d->hid_keyboard || d->hid_mouse) || d->control_failed ||
       d->storage.block || d->control_recovery_attempted || xhci.sync_users ||
       xhci.poll_users || xhci.diagnostic_users) {event_irq_restore(flags);return false;}
    struct tt_cleanup_plan plan;
    if(!endpoint_recovery_admitted(d) || !plan_tt_cleanup(d,&plan)) {event_irq_restore(flags);return false;}
    bool failed=!get_descriptor(d,0xff,0,0,8);
    bool ok=failed && xhci_recover_control(slot) && get_descriptor(d,USB_DESC_DEVICE,0,0,8) &&
        d->descriptor_buffer[0]==18 && d->descriptor_buffer[1]==USB_DESC_DEVICE;
    event_irq_restore(flags);return ok;
}

/* Explicit retirement closes providers before Disable Slot. Retain records
 * and DMA even after completion: published identities and old events do not
 * authorize ring reuse or runtime re-enumeration. */
bool xhci_retire_slot(uint8_t slot) {
    uint64_t flags=event_irq_save(),kernel=vmm_kernel_address_space();
    if(!slot || !kernel || vmm_current_address_space()!=kernel || !xhci.operational ||
       xhci.stopping || !xhci.controller_owned) {event_irq_restore(flags);return false;}
    struct xhci_device *root=device_by_slot(slot);
    if(!root) {
        bool retained=false;
        for(unsigned i=0;i<XHCI_MAX_DEVICES;i++)
            if(xhci.devices[i].present && xhci.devices[i].slot_disabled &&
               xhci.devices[i].slot_id==slot) {retained=true;break;}
        event_irq_restore(flags);return retained;
    }
    bool selected[XHCI_MAX_DEVICES]={false};
    selected[root-xhci.devices]=true;
    /* Close the whole subtree before yielding to any provider callback. */
    for(unsigned pass=0;pass<XHCI_MAX_DEVICES;pass++) {
        bool changed=false;
        for(unsigned i=0;i<XHCI_MAX_DEVICES;i++)if(selected[i])
            for(unsigned j=0;j<XHCI_MAX_DEVICES;j++)
                if(!selected[j] && xhci.devices[j].present && !xhci.devices[j].slot_disabled &&
                   xhci.devices[j].parent_slot_id==xhci.devices[i].slot_id) {
                    selected[j]=true;changed=true;
                }
        if(!changed)break;
    }
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++)if(selected[i]) {
        xhci.devices[i].retiring=true;(void)device_removed(&xhci.devices[i]);
    }
    if(xhci.sync_users || xhci.poll_users || xhci.diagnostic_users) {event_irq_restore(flags);return false;}
    bool released=true;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++)if(selected[i]) {
        struct xhci_device *d=&xhci.devices[i];
        if(d->network && d->network->registered) {
            struct net_device_ops identity={.context=d,.send=network_send};
            if(net_device_retire(&identity))d->network->registered=false;
            else released=false;
        }
        if(!usb_storage_retire(&d->storage))released=false;
    }
    if(!released) {event_irq_restore(flags);return false;}
    /* At most one Disable Slot per call bounds command waits. Retrying false
     * continues leaf-first progress without recycling any record or ring. */
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++)if(selected[i] && !xhci.devices[i].slot_disabled) {
        struct xhci_device *d=&xhci.devices[i];bool children=false;
        for(unsigned j=0;j<XHCI_MAX_DEVICES;j++)
            if(selected[j] && !xhci.devices[j].slot_disabled && xhci.devices[j].parent_slot_id==d->slot_id)children=true;
        if(children)continue;
        uint64_t completed_slot=0;
        if(!submit_command(XHCI_TRB_TYPE_DISABLE_SLOT,(uint32_t)d->slot_id<<24,&completed_slot)) {
            event_irq_restore(flags);return false;
        }
        if(completed_slot!=d->slot_id) {
            xhci.command_failed=true;event_irq_restore(flags);return false;
        }
        d->slot_disabled=true;d->stage="slot-disabled-retained";
        if(xhci.dcbaa)xhci.dcbaa[d->slot_id]=0;
        bool done=root->slot_disabled;
        event_irq_restore(flags);return done;
    }
    event_irq_restore(flags);return false;
}


bool xhci_stop(void) {
    uint64_t flags=event_irq_save();
    uint64_t kernel=vmm_kernel_address_space();
    if(!kernel || vmm_current_address_space()!=kernel || !xhci.present || !xhci.controller_owned || !xhci.mmio_virt) {
        event_irq_restore(flags);return false;
    }
    if(xhci.stopped) {event_irq_restore(flags);return true;}
    xhci.stopping=true;xhci.operational=false;xhci.stage="stop-wait-owners";
    wifi_fence5_stopping();
    bool released=true;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        struct xhci_device *d=&xhci.devices[i];
        if(d->present)(void)device_removed(d);
        if(d->network && d->network->registered) {
            struct net_device_ops identity={.context=d,.send=network_send};
            if(net_device_retire(&identity))d->network->registered=false;
            else released=false;
        }
    }
    if(xhci.sync_users || xhci.poll_users || !released) {event_irq_restore(flags);return false;}
    if(!halt_controller()) {xhci.stage="stop-halt-unproven";event_irq_restore(flags);return false;}
    if(xhci.event_ring) {
        struct xhci_trb event;
        for(unsigned i=0;i<XHCI_EVENT_TRB_COUNT && poll_event(&event);i++)xhci.stop_events++;
        bool cycle=(((volatile struct xhci_trb *)xhci.event_ring)[xhci.event_dequeue].control&1u)!=0;
        if(cycle==xhci.event_cycle) {
            xhci.stage="stop-drain-unproven";event_irq_restore(flags);return false;
        }
    }
    /* Registry/worker/block diagnostic identities still exist. No DMA is freed,
     * and this terminal halt cannot be resumed through boot initialization. */
    xhci.stopped=true;xhci.stage="stopped-retained";
    event_irq_restore(flags);return true;
}


static bool reclaim_page(uint64_t *physical,unsigned *budget) {
    if(*physical && *budget) {
        pmm_free_frame(*physical);*physical=0;(*budget)--;xhci.reclaimed_frames++;
    }
    return *physical!=0;
}
/* Only after terminal controller shutdown or a proven Disable Slot with
 * no class owners left. Keep one inventory for both retirement paths. */
static bool reclaim_device_pages(struct xhci_device *d,unsigned *budget) {
    bool pending=false;
#define RELEASE(field,pointer) do {pending|=reclaim_page(&d->field,budget);if(!d->field)d->pointer=NULL;} while(0)
    RELEASE(input_context_phys,input_context);RELEASE(output_context_phys,output_context);
    RELEASE(ep0_ring_phys,ep0_ring);RELEASE(descriptor_buffer_phys,descriptor_buffer);
    pending|=reclaim_page(&d->retired_ep0_ring_phys,budget);
    pending|=reclaim_page(&d->retired_interrupt_ring_phys,budget);
    RELEASE(interrupt_ring_phys,interrupt_ring);RELEASE(interrupt_buffer_phys,interrupt_buffer);
    RELEASE(bulk_buffer_phys,bulk_buffer);
#undef RELEASE
    for(unsigned ep=0;ep<2;ep++) {
        pending|=reclaim_page(&d->bulk_ep[ep].ring_phys,budget);
        if(!d->bulk_ep[ep].ring_phys)d->bulk_ep[ep].ring=NULL;
    }
    pending|=reclaim_page(&d->trackpad.ring_phys,budget);
    pending|=reclaim_page(&d->trackpad.buffer_phys,budget);
    if(!d->trackpad.ring_phys)d->trackpad.ring=NULL;
    if(!d->trackpad.buffer_phys)d->trackpad.buffer=NULL;
    d->interrupt_pending=d->trackpad.pending=d->bulk_pending=false;
    return pending;
}

bool xhci_reclaim(void) {
    uint64_t flags=event_irq_save();
    if(!xhci_stop()) {event_irq_restore(flags);return false;}
    if(xhci.reclaimed) {event_irq_restore(flags);return true;}
    if(!wifi_fence5_reclaim_ready()) {xhci.stage="reclaim-wait-wifi-fence";event_irq_restore(flags);return false;}
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++)if(xhci.devices[i].firmware.attempted){xhci.stage="reclaim-wait-wifi-diagnostic";event_irq_restore(flags);return false;}
    if(xhci.sync_users || xhci.poll_users || xhci.diagnostic_users ||
       (xhci_poll_worker_started && !xhci.worker_retired)) {
        xhci.stage="reclaim-wait-references";event_irq_restore(flags);return false;
    }
    if(!xhci_poll_worker_started)xhci.worker_retired=true;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        if(!usb_storage_retire(&xhci.devices[i].storage)) {
            xhci.stage="reclaim-wait-storage";event_irq_restore(flags);return false;
        }
    }
    {
        if(!xhci.pci) {event_irq_restore(flags);return false;}
        uint16_t command=pci_read_config16(xhci.pci,4);
        if(command==UINT16_MAX) {event_irq_restore(flags);return false;}
        xhci.bus_master_disabled=false;
        if(command&4)pci_write_config16(xhci.pci,4,command&~4u);
        if(pci_read_config16(xhci.pci,4)&4) {
            xhci.stage="reclaim-bus-master-unproven";event_irq_restore(flags);return false;
        }
        xhci.bus_master_disabled=true;
    }
    xhci.reclaiming=true;xhci.stage="reclaim-in-progress";
    unsigned budget=16;bool pending=false;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        struct xhci_device *d=&xhci.devices[i];
        pending|=reclaim_device_pages(d,&budget);
        if(d->network)for(unsigned ep=0;ep<3;ep++) {
            struct xhci_network_endpoint *e=&d->network->ep[ep];
            pending|=reclaim_page(&e->hw.ring_phys,&budget);
            pending|=reclaim_page(&e->buffer_phys,&budget);
            if(!e->hw.ring_phys)e->hw.ring=NULL;
            if(!e->buffer_phys)e->buffer=NULL;
            e->pending=e->done=false;
        }
    }
    if(xhci.scratchpad_array_phys) {
        uint64_t *array=pmm_phys_to_virt(xhci.scratchpad_array_phys);
        while(budget && xhci.scratchpads_allocated) {
            uint64_t index=--xhci.scratchpads_allocated;
            (void)reclaim_page(&array[index],&budget);
        }
        if(!xhci.scratchpads_allocated && budget>=xhci.scratchpad_array_pages) {
            pmm_free_frame_range(xhci.scratchpad_array_phys,xhci.scratchpad_array_pages);
            budget-=xhci.scratchpad_array_pages;xhci.reclaimed_frames+=xhci.scratchpad_array_pages;
            xhci.scratchpad_array_phys=xhci.scratchpad_array_pages=0;
        }
        pending|=xhci.scratchpad_array_phys!=0;
    }
#define RELEASE(field,pointer) do {pending|=reclaim_page(&xhci.field,&budget);if(!xhci.field)xhci.pointer=NULL;} while(0)
    /* DCBAA can go only after its scratchpad array has been retired. */
    if(!xhci.scratchpad_array_phys)RELEASE(dcbaa_phys,dcbaa);
    RELEASE(command_ring_phys,command_ring);RELEASE(event_ring_phys,event_ring);RELEASE(erst_phys,erst);
#undef RELEASE
    if(!pending) {xhci.reclaimed=true;xhci.reclaiming=false;xhci.stage="reclaimed-tombstones";}
    event_irq_restore(flags);return xhci.reclaimed;
}


/* Every event-ring consumer routes unrelated transfers here. All callers
 * hold IRQs disabled, including the keyboard service running during disk I/O. */
static void dispatch_transfer_event(const struct xhci_trb *event) {
    wifi_mcu_loss_event(event,1);
    wifi_mcu_observe_event(event);
    if(wifi_fence5_command_event(event,0) || wifi_fence5_stop_event(event))return;
    if (((event->control >> 10) & 0x3f) != XHCI_TRB_TYPE_TRANSFER_EVENT) return;
    uint8_t slot = event->control >> 24, dci = (event->control >> 16) & 31;
    uint8_t completion = event->status >> 24;
    uint32_t remaining = event->status & 0xffffff;
    uint64_t pointer = event->parameter_low | ((uint64_t)event->parameter_high << 32);
    xhci.transfer_events++;
    xhci.last_completion_code = completion;
    xhci.last_slot_id = slot;
    if (dispatch_strict_control(event)) return;
    struct xhci_device *device = device_by_slot(slot);
    if(bu_rx_event(device,dci,pointer,completion,remaining,(event->control&4)!=0))return;
    if(rtl8188cu_passive_event(device,dci,pointer,completion,remaining,(event->control&4)!=0))return;
    if(rtl_cu_station_event(device,dci,pointer,completion,remaining,(event->control&4)!=0))return;
    if(wifi_stream5_event(device,event)) return;
    if(wifi_nop5_event(device,event)) return;
    if(wifi_wpa5_event(device,event)) return;
    if(wifi_join5_event(device,event)) return;
    if(wifi_cal5_event(device,event)) return;
    if (!device) return;
    if(wifi_tx5_event(device,event)) return;
    if(wifi_receive_event(device,event)) return;
    if(wifi_rx_event(device,event)) return;
    if(wifi_mcu_event(device,event)) return;
    if(wifi_firmware_event(device,event)) return;
    if (!device || device_removed(device)) return;
    /* Stop Endpoint can deliver a final transfer before command
     * completion. Neither publish that report nor ring a new doorbell. */
    if(air_input.stopping && device==air_input.device &&
       (dci==device->interrupt_dci || dci==device->trackpad.dci))return;
    if(dci==1 && device->hub_status_pending) {USB_OBSERVE(hub);hub_status_event(device,event);return;}
    if(network_event(device,dci,pointer,completion,remaining)) return;
    struct xhci_trackpad_endpoint *t=&device->trackpad;
    if (t->pending && dci==t->dci && pointer==t->trb) {
        USB_OBSERVE(pad);
        t->pending=false; t->last_completion=completion;
        if (!t->ready) return; /* Late completion after endpoint shutdown. */
        if ((completion!=1 && completion!=13) || remaining>apple_trackpad_request_bytes(t->report_type)) {
            t->errors++; t->ready=false; cancel_trackpad_pointer(t); return;
        }
        uint64_t dispatch_us=timer_monotonic_us();
#ifdef SRVROS_PRO112_POINTER
        uint64_t observed=ptr112_polled;
#endif
        t->last_length=apple_trackpad_request_bytes(t->report_type)-remaining;
        uint8_t previous_contacts=t->frame.count;
        int decoded=apple_trackpad_decode_type(t->report_type,t->buffer,t->last_length,&t->frame);
        if(decoded>0 && t->frame.count) {
            input_timing_add(&t->contact_gap,t->last_contact_us,dispatch_us);
            t->last_contact_us=dispatch_us;
        } else t->last_contact_us=0;
        if (decoded<0) { t->malformed++; trackpad_sample(t,4); cancel_trackpad_pointer(t); }
        if (decoded>0) {
            t->reports++;
            if (trackpad_pointer_enabled) {
                struct trackpad_motion motion;
                uint8_t buttons=t->pointer.buttons;
                unsigned speed,options;mouse_trackpad_get_settings(&speed,&options);
                uint64_t sample_us=timer_monotonic_us();
                bool typing=sample_us<t->typing_until ||
                    (device->keyboard_state.repeat_usage && !(device->keyboard_state.previous_report[0]&0xdd));
                t->pointer.vertical_study=vertical_study;
                bool changed=trackpad_pointer_configured(&t->pointer,&t->frame,trackpad_gestures,typing,
                    sample_us,speed,options,&motion);
#ifdef SRVROS_PRO112_POINTER
                /* Bits 25..30 retain the sample offset from dispatch in us.
                 * 63 is saturated. Bit 31 marks a departure from the trial
                 * profile (for example after changing Settings). */
                uint64_t offset=sample_us-dispatch_us;
                unsigned timing=(unsigned)(offset<63?offset:63)<<25;
                if (speed!=3 || !(options&SRV_POINTER_ACCELERATION)) timing|=1u<<31;
                const struct apple_trackpad_contact *first=t->frame.contacts;
                ptr112_record(1,dispatch_us,observed,
                    t->frame.count?ptr112_xy(first->x,first->y):0,ptr112_xy(motion.dx,motion.dy),
                    t->frame.count | (motion.buttons<<8) | (changed<<16) |
                    (motion.palm_suppressed<<17) | (motion.typing_suppressed<<18) |
                    (motion.drag_rebased<<19) | (motion.drag_handoff<<20) |
                    (ptr112_servicing<<21) | (ptr112_polled_depth<<22) | timing);
#endif
                air61_delivery_report(dispatch_us,changed);
                t->vertical_commits+=motion.vertical_commit;
                t->tap_pending_frames+=t->frame.count==2 && t->pointer.tap_armed;
                t->typing_two_frames+=t->frame.count==2 && motion.typing_suppressed;
                t->typing_suppressed+=motion.typing_suppressed;
                t->palm_suppressed+=motion.palm_suppressed;
                t->drag_frames+=motion.two_finger_drag;t->drag_rebases+=motion.drag_rebased;
                t->drag_handoffs+=motion.drag_handoff;
                if (changed) {
                    if(buttons && motion.palm_suppressed) {
                        mouse_cancel_trackpad();t->pointer_cancels++;
                    } else mouse_inject_trackpad_scroll(motion.dx,motion.dy,motion.wheel_x,motion.wheel_y,motion.buttons);
                    if(motion.tap_buttons) {
                        mouse_inject_trackpad_tap(motion.tap_buttons);
                        t->tap_primary+=motion.tap_buttons==1;t->tap_secondary+=motion.tap_buttons==2;
                    }
                    if (motion.wheel_x || motion.wheel_y) t->scroll_events++;
                    if (motion.wheel_y>0) t->scroll_positive++;
                    if (motion.wheel_y<0) t->scroll_negative++;
                    t->pointer_events++;
                    if (motion.dx || motion.dy) {
                        t->pointer_motion++;
                        if (buttons & motion.buttons & 1u) t->held_motion++;
                    }
                    if (!buttons && motion.buttons==2) t->secondary_presses++;
                    if (buttons!=motion.buttons) t->pointer_buttons++;
                }
            }
            for (unsigned i=0;i<t->frame.count;i++) {
                const struct apple_trackpad_contact *c=&t->frame.contacts[i];
                if (c->touch_major>(int32_t)t->max_touch_major) t->max_touch_major=c->touch_major;
                if (c->touch_minor>(int32_t)t->max_touch_minor) t->max_touch_minor=c->touch_minor;
            }
            trackpad_sample(t,0);
            if (t->frame.count) { t->contact_reports++; trackpad_sample(t,1); }
            if (t->frame.count>1) trackpad_sample(t,2);
            if (t->frame.button) { t->button_reports++; trackpad_sample(t,3); }
            if (previous_contacts && !t->frame.count) t->lifts++;
            if (t->max_contacts<t->frame.count) t->max_contacts=t->frame.count;
        }
        submit_trackpad_poll(device);
        input_timing_add(&t->rearm_time,dispatch_us,timer_monotonic_us());
        return;
    }
    if (device->bulk_pending && dci == device->bulk_dci && pointer == device->bulk_trb) {
        if(device->uvc_candidate && (event->control & 4)) {
            device->bulk_failed=true;
            return;
        }
#ifdef SRVROS_AIR71_CPU_WAKE
        if (xhci.storage_sync_owner==device) USB_OBSERVE(storage);
#endif
        device->bulk_completion = completion;
        device->bulk_remaining = remaining;
        if(device->bulk_timed) {
            device->bulk_timing.observed=timer_monotonic_us();
            storage_service_sample(device,device->bulk_timing.observed,true);
            if(storage_timing_device==device)storage_timing_device=NULL;
        }
        device->bulk_done = true;
        device->bulk_pending = false;
        scheduler_wake_all(&device->bulk_wait);
        return;
    }
    if (device->interrupt_failed || !device->interrupt_pending || dci != device->interrupt_dci || pointer != device->interrupt_trb) return;
    USB_OBSERVE(hid);
    device->interrupt_pending = false;
    device->last_interrupt_completion = completion;
    device->last_interrupt_remaining = remaining;
    if ((completion == 1 || completion == 13) && remaining <= device->interrupt_max_packet) {
        device->interrupt_success++;
        uint64_t actual=device->interrupt_max_packet-remaining;
        unsigned minimum=device->hid_keyboard?8:device->hid_absolute_pointer?5:
            device->mouse_layout.bytes?device->mouse_layout.bytes:3;
        if(actual<minimum) {
            /* USB completed, but the class report is incomplete. Cancel held
             * input, never parse the zero-filled tail, and keep healthy polling. */
            device->interrupt_errors++;cancel_hid_input(device);
        } else if(device->hid_keyboard)handle_hid_report(device);
        else if(device->hid_mouse)handle_hid_mouse_report(device,actual);
        /* Keep the endpoint supplied even when disk I/O or another runnable
         * application delays the next worker turn. The report was consumed
         * above; only now may submission clear/reuse its DMA buffer. */
        submit_interrupt_poll(device);
    } else {
        /* A halted/error endpoint needs explicit recovery, not another TD. */
        device->interrupt_errors++;device->interrupt_failed=true;device->interrupt_ready=false;
        device->stage="interrupt-quarantined";cancel_hid_input(device);
    }
}

/* Count existing dequeues without another MMIO read. A pass without
 * events can still rearm endpoints, service hubs or repeat a key. */
static struct poll_audit {
    uint64_t began,passes,empty,events,transfers,repeat_armed;
    bool active;
} poll_audit;

void xhci_pro121_poll_audit(bool start) {
    uint64_t flags=event_irq_save(),now=timer_monotonic_us();
    struct poll_audit a=poll_audit;
    poll_audit=(struct poll_audit){.active=start,.began=now};
    event_irq_restore(flags);
    if(!start && a.active && now>=a.began)
        console_printf("pro121-usb: us=%u passes=%u empty=%u events=%u transfers=%u repeat_armed=%u\n",
            now-a.began,a.passes,a.empty,a.events,a.transfers,a.repeat_armed);
}

static void poll_hid_events_once(void) {
    uint64_t flags = event_irq_save();
    if(xhci.stopping) {event_irq_restore(flags);return;}
    xhci.poll_users++;
    for (uint64_t i = 0; i < XHCI_MAX_DEVICES; i++) {
        submit_interrupt_poll(&xhci.devices[i]);
        submit_trackpad_poll(&xhci.devices[i]);
    }
    struct xhci_trb event;
    /* Bound work even if a malfunctioning device floods events. */
    unsigned events=0,transfers=0;
    for (; events<XHCI_EVENT_TRB_COUNT && poll_event(&event); events++) {
        if(((event.control>>10)&0x3f)==XHCI_TRB_TYPE_TRANSFER_EVENT) transfers++;
        dispatch_transfer_event(&event);
    }
#ifdef SRVROS_AIR71_CPU_WAKE
    if (worker_pass) {
        worker_pass->events=events;
        worker_pass->transfers=transfers;
        worker_pass->guarded=network_count || xhci.sync_users || xhci.storage_sync_owner ||
            xhci.command_pending || xhci.stopping;
    }
#endif
    if(poll_audit.active) {
        poll_audit.passes++;
        poll_audit.empty+=!events;
        poll_audit.events+=events;
        poll_audit.transfers+=transfers;
    }
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) if(xhci.devices[i].network) network_service(&xhci.devices[i]);
    service_hub_changes();
    xhci.poll_users--;event_irq_restore(flags);
}

static bool xhci_io_service_ready(void *arg) {
    (void)arg;
    return (xhci.stopping && !xhci.worker_retired) || (xhci.operational && !xhci_input_probe_active);
}

static bool retire_poll_worker(void) {
    uint64_t flags=event_irq_save();
    bool done=xhci.stopping || air_input.retire;
    if(done) {
        if(xhci.stopping)xhci.worker_retired=true;
        xhci_poll_worker_started=false;
    }
    event_irq_restore(flags);return done;
}
static bool input_poll_due(void *arg) { return timer_ticks()>=*(uint64_t *)arg; }

#ifdef SRVROS_AIR71_CPU_WAKE
bool air71_usb_wait(bool (*condition)(void *)) { return condition==input_poll_due; }

static bool quiet_worker_pass(const struct usb_counts *p) {
    return !p->events && !p->submits && !p->hub_requests && !p->repeat_armed && !p->guarded;
}

/* Called with interrupts masked. Do not push a hub check past its fifth
 * tick. The first input after a quiet pass can wait one additional tick. */
static bool air71_extend_wait(const struct usb_counts *p,uint64_t tick,uint64_t now) {
    const struct hub_counts *h=&air71_wakes.hub;
    uint64_t age=now-h->start_us;
    if (!air71_counting || age<60000000 || age>=95000000 || !quiet_worker_pass(p) ||
        h->seen!=7 || !h->slowed || h->changed || h->errors || h->timeouts ||
        tick-h->last_tick>=4 || !xhci.operational || xhci.stopping || xhci_input_probe_active ||
        xhci.hubs_seen!=1 || xhci.sync_users || xhci.storage_sync_owner || network_count ||
        xhci.command_pending || xhci.command_failed || xhci.diagnostic_users) return false;
    bool found=false;
    for (unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        const struct xhci_device *d=&xhci.devices[i];
        if (!d->present || d->removed) continue;
        if (d->bulk_pending || d->control_pending || d->hub_status_pending || d->hub_insertions ||
            d->keyboard_state.repeat_usage || d->trackpad.frame.count || d->network) return false;
        if (air71_internal_hub(d) && d->configured && !d->control_failed) found=true;
    }
    return found;
}

static void record_worker_pass(const struct usb_counts *p) {
    uint64_t flags=event_irq_save();
    if (air71_counting) {
        struct usb_counts *u=&air71_wakes.usb;
        u->passes++;
        u->quiet+=quiet_worker_pass(p);
        u->events+=p->events;
        u->transfers+=p->transfers;
        u->hid+=p->hid;
        u->pad+=p->pad;
        u->storage+=p->storage;
        u->hub+=p->hub;
        u->submits+=p->submits;
        u->hub_requests+=p->hub_requests;
        u->repeat_armed+=p->repeat_armed;
        u->repeat_due+=p->repeat_due;
        u->guarded+=p->guarded;
    }
    event_irq_restore(flags);
}
#endif

static void xhci_poll_worker(void *arg) {
    (void)arg;
    struct scheduler_wait_queue wake={0};
    for (;;) {
        if(retire_poll_worker())return;
#ifdef SRVROS_AIR71_CPU_WAKE
        struct usb_counts pass={.guarded=1};
#endif
        if (xhci.operational && !xhci_input_probe_active && (hotplug_enabled || xhci.hid_keyboards != 0 || xhci.hid_mice != 0 || network_count || xhci.hubs_seen)) {
#ifdef SRVROS_AIR71_CPU_WAKE
            pass=(struct usb_counts){0};
            uint64_t poll_flags=event_irq_save();
            worker_pass=&pass;
#endif
            poll_hid_events_once();
#ifdef SRVROS_AIR71_CPU_WAKE
            worker_pass=NULL;
            event_irq_restore(poll_flags);
#endif
            uint64_t now = timer_monotonic_us();
            latency_input_poll(now);
            for (uint64_t i = 0; i < XHCI_MAX_DEVICES; i++) {
                struct xhci_device *d = &xhci.devices[i];
                if (d->present && d->interrupt_ready && d->hid_keyboard) {
                    uint32_t portsc = op_read32(XHCI_OP_PORTS + (d->port_id - 1) * 0x10);
                    if (portsc & XHCI_PORTSC_CCS) {
                        if(poll_audit.active && d->keyboard_state.repeat_usage) poll_audit.repeat_armed++;
#ifdef SRVROS_AIR71_CPU_WAKE
                        uint64_t before=d->keyboard_state.repeat_due_us;
                        pass.repeat_armed+=d->keyboard_state.repeat_usage!=0;
#endif
                        keyboard_repeat_hid(&d->keyboard_state, now);
#ifdef SRVROS_AIR71_CPU_WAKE
                        pass.repeat_due+=before!=d->keyboard_state.repeat_due_us;
#endif
                    }
                    else {
#ifdef SRVROS_AIR71_CPU_WAKE
                        pass.guarded=1;
#endif
                        d->keyboard_state.repeat_usage = 0;
                        uint64_t flags=event_irq_save();
                        if (d->trackpad.ready) {
                            d->trackpad.ready=false; d->trackpad.errors++;
                            cancel_trackpad_pointer(&d->trackpad);
                        }
                        event_irq_restore(flags);
                    }
                }
            }
#ifdef SRVROS_AIR71_CPU_WAKE
            record_worker_pass(&pass);
#endif
        }
        /* Storage callers independently bound their own waits to one tick. */
#ifdef SRVROS_AIR71_CPU_WAKE
        uint64_t flags=event_irq_save(),tick=timer_ticks();
        bool extended=air71_counting && air71_extend_wait(&pass,tick,timer_monotonic_us());
        /* One explicit two-tick timeout at startup. Never move a pending
         * deadline. A refusal leaves the normal one-tick wait intact. */
        bool paired=air71_pair.request && !air71_counting && !air71_pair.target &&
            !pass.guarded && !pass.repeat_armed && !network_count && !xhci.sync_users &&
            !xhci.storage_sync_owner && !xhci.command_pending && !xhci.stopping &&
            !xhci_input_probe_active && !xhci.diagnostic_users;
        uint64_t due=tick+((paired || extended)?2:1);
        if (paired) {
            air71_pair.request=0;
            air71_pair.target=due;
        }
        if (extended) air71_wakes.waits.extended++;
        event_irq_restore(flags);
#else
        uint64_t due=timer_ticks()+1;
#endif
        if(!scheduler_wait_timeout(&wake,input_poll_due,&due,due)) scheduler_yield();
#ifdef SRVROS_AIR71_CPU_WAKE
        if (paired) {
            flags=event_irq_save();
            air71_pair_return(timer_ticks());
            event_irq_restore(flags);
        }
        if (extended) {
            flags=event_irq_save();
            uint64_t returned=timer_ticks();
            if (air71_counting) {
                if (returned==due) air71_wakes.waits.on_time++;
                else if (returned>due) air71_wakes.waits.late++;
                else air71_wakes.waits.early++;
            }
            event_irq_restore(flags);
        }
#endif
    }
}

static struct xhci_device *allocate_device_record(void) {
    /* Address/configure failure can leave the slot and DMA controller-owned.
     * Successful-address counters do not identify unused software records. */
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++)
        if(!xhci.devices[i].present)return &xhci.devices[i];
    xhci.device_record_full++;
    return 0;
}

static uint8_t hub_status_speed(uint32_t port_status) {
    if ((port_status & USB_HUB_PORT_HIGH_SPEED) != 0) {
        return 3;
    }
    if ((port_status & USB_HUB_PORT_LOW_SPEED) != 0) {
        return 2;
    }
    return 1;
}

static bool clear_hub_port_changes(struct xhci_device *hub, uint8_t port, uint32_t status) {
    if ((status & (1u << USB_FEATURE_C_PORT_CONNECTION)) != 0) {
        if(!hub_clear_port_feature(hub, port, USB_FEATURE_C_PORT_CONNECTION))return false;
    }
    if((status&(1u<<USB_FEATURE_C_PORT_OVER_CURRENT)) &&
       !hub_clear_port_feature(hub,port,USB_FEATURE_C_PORT_OVER_CURRENT))return false;
    if(hub->speed==4) {
        if((status&USB_SS_CHANGE_BH_RESET) &&
           !hub_clear_port_feature(hub,port,USB_FEATURE_C_BH_PORT_RESET))return false;
        if((status&USB_SS_CHANGE_LINK_STATE) &&
           !hub_clear_port_feature(hub,port,USB_FEATURE_C_PORT_LINK_STATE))return false;
        if((status&USB_SS_CHANGE_CONFIG_ERROR) &&
           !hub_clear_port_feature(hub,port,USB_FEATURE_C_PORT_CONFIG_ERROR))return false;
    } else if ((status & (1u << USB_FEATURE_C_PORT_ENABLE)) != 0) {
        if(!hub_clear_port_feature(hub, port, USB_FEATURE_C_PORT_ENABLE))return false;
    }
    if ((status & (1u << USB_FEATURE_C_PORT_RESET)) != 0) {
        if(!hub_clear_port_feature(hub, port, USB_FEATURE_C_PORT_RESET))return false;
    }
    return true;
}

static bool reset_connected_hub_port(struct xhci_device *hub,uint8_t port,
                                     uint32_t status,uint32_t *status_out,uint64_t deadline) {
    if((status&USB_HUB_PORT_OVERCURRENT) ||
       (hub->speed==4 && !(status&USB_SS_PORT_POWER)) ||
       !clear_hub_port_changes(hub,port,status))return false;
    if (!hub_set_port_feature(hub, port, USB_FEATURE_PORT_RESET)) {
        return false;
    }
    /* One millisecond between polls also bounds the number of EP0
     * round trips on a stuck port before the scheduler clock is live. */
    for (unsigned i=0;i<=500;i++) {
        if(i && !wait_microframes(8))return false;
        if(deadline && timer_monotonic_us()>=deadline)return false;
        if (!hub_get_port_status(hub, port, &status)) {
            return false;
        }
        if(!(status&USB_HUB_PORT_CONNECTION) ||
           (status&(USB_HUB_PORT_OVERCURRENT|(1u<<USB_FEATURE_C_PORT_CONNECTION))))return false;
        if ((status & USB_HUB_PORT_ENABLE) != 0 && (status & (1u << USB_FEATURE_PORT_RESET)) == 0 &&
            (status&(1u<<USB_FEATURE_C_PORT_RESET))) {
            break;
        }
    }
    if((status&(USB_HUB_PORT_CONNECTION|USB_HUB_PORT_ENABLE|(1u<<USB_FEATURE_PORT_RESET)|(1u<<USB_FEATURE_C_PORT_RESET)))!=
       (USB_HUB_PORT_CONNECTION|USB_HUB_PORT_ENABLE|(1u<<USB_FEATURE_C_PORT_RESET)) ||
       !clear_hub_port_changes(hub,port,status))return false;
    xhci.hub_ports_reset++;
    *status_out = status;
    return (status & USB_HUB_PORT_ENABLE) != 0;
}

static bool enumerate_device(struct xhci_device *device);

/* A timed-out first descriptor still owns its TD. Only an unpublished
 * high-speed child (no transaction translator) may be retired here.
 * Disable Slot must drain the old transfers before any DMA is reused. */
static bool retire_unanswered_prefix(struct xhci_device *child) {
    if(hotplug_enumerating || child->speed!=3 || !child->addressed ||
       child->control_success || !child->control_failed || !child->control_pending ||
       child->control_completion || child->control_short || child->ep0_quarantined ||
       device_removed(child) || !xhci_retire_slot(child->slot_id))return false;
    unsigned budget=4; /* input, output, EP0 and descriptor */
    if(reclaim_device_pages(child,&budget))return false;
    xhci.addressed_devices--;
    xhci.routed_devices--;
    zero_bytes(child,sizeof *child);
    return true;
}

/* Check from the root outwards before touching a deferred port. A
 * still-connected replacement also sets the connection change latch. */
static bool boot_hub_path_live(struct xhci_device *hub) {
    uint32_t tt;
    if(!hub->present || !hub->configured || hub->control_failed || hub->speed!=3 ||
       device_removed(hub) || !device_tt_context(hub,&tt) || tt)return false;
    if(!hub->parent_slot_id)return true;
    struct xhci_device *parent=device_by_slot(hub->parent_slot_id);
    uint32_t status;
    if(!parent || !boot_hub_path_live(parent))return false;
    if(!hub_get_port_status(parent,hub->hub_port_id,&status)) {
        if(parent->control_failed)quarantine_subtree(parent);
        return false;
    }
    apply_hub_port_status(parent,hub->hub_port_id,status);
    return hub_port_live(parent,status) && (status&USB_HUB_PORT_POWER) &&
        hub_status_speed(status)==3 && !hub->removed;
}

static bool probe_hub_port(struct xhci_device *hub,uint8_t port,bool retry) {
    uint32_t route=child_route_string(hub->route_string,port),status;
    if(route==UINT32_MAX || !hub_get_port_status(hub,port,&status))return false;
    /* Seed the observer during discovery and consume a queued transition
     * only after the worker has sampled the actual port again. */
    if(status&USB_HUB_PORT_CONNECTION)hub->hub_empty_ports&=~(1u<<port);
    else hub->hub_empty_ports|=1u<<port;
    if(retry) {
        if(!hub_port_live(hub,status) || !(status&USB_HUB_PORT_POWER) ||
           hub_status_speed(status)!=3)return false;
        console_printf("xhci: retry descriptor root=%u hub=%u port=%u route=%x status=%x at_us=%u\n",
            (uint64_t)hub->port_id,(uint64_t)hub->slot_id,(uint64_t)port,(uint64_t)route,
            (uint64_t)status,timer_monotonic_us());
    } else if(!(status&USB_HUB_PORT_CONNECTION)) {
        clear_hub_port_changes(hub,port,status);
        return false;
    }
    struct xhci_device *child=allocate_device_record();
    if(!child || !reset_connected_hub_port(hub,port,status,&status,0) ||
       !wait_microframes(retry?800:80) || !hub_get_port_status(hub,port,&status) ||
       !hub_port_live(hub,status))return false;

    uint8_t speed=hub->speed==4 ? 4 : hub_status_speed(status);
    if(retry && (speed!=3 || !(status&USB_HUB_PORT_POWER)))return false;
    *child=(struct xhci_device){
        .present=true,.port_id=hub->port_id,.parent_slot_id=hub->slot_id,
        .hub_port_id=port,.hub_port_status=status,.speed=speed,
        .retry_full_descriptor=retry,
        .ep0_max_packet=default_ep0_packet_for_speed(speed),
        .route_string=route,.slot_type=root_port_slot_type(hub->port_id),
    };
    xhci.routed_devices++;
    if(enumerate_device(child))return true;
    /* Retire immediately. Only the parent and port survive the first
     * scan. Other disks can use the old software record and slot. */
    if(!retry && retire_unanswered_prefix(child))hub->boot_retry_ports|=1u<<port;
    if(retry && !child->addressed) {
        /* A default-address child must not answer another port's setup.
         * Disable only the unchanged downstream connection, never power.
         * Leave changed ports to the hotplug worker. */
        if(boot_hub_path_live(hub) && hub_get_port_status(hub,port,&status) &&
           status==child->hub_port_status)
            (void)hub_clear_port_feature(hub,port,USB_FEATURE_PORT_ENABLE);
        if(child->slot_id && !xhci_retire_slot(child->slot_id))return false;
        unsigned budget=4;
        if(!reclaim_device_pages(child,&budget)) {
            xhci.routed_devices--;
            zero_bytes(child,sizeof *child);
        }
    }
    return false;
}

static bool enumerate_hub_port(struct xhci_device *hub,uint8_t port) {
    return probe_hub_port(hub,port,false);
}

/* Finish before boot media selection and the runtime polling worker.
 * A recovered hub can expose more children, but routes have at most
 * five levels. Consume each pending bit once, even on refusal. */
static void retry_boot_hub_ports(void) {
    for(unsigned pass=0;pass<5;pass++) {
        bool work=false;
        for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
            struct xhci_device *hub=&xhci.devices[i];
            uint16_t ports=hub->boot_retry_ports;
            if(!ports)continue;
            hub->boot_retry_ports=0;
            work=true;
            for(uint8_t port=1;port<=hub->hub_ports;port++) {
                if(!(ports&(1u<<port)))continue;
                if(!boot_hub_path_live(hub))break;
                (void)probe_hub_port(hub,port,true);
                if(hub->control_failed) {
                    quarantine_subtree(hub);
                    break;
                }
            }
        }
        if(!work)break;
    }
}

static bool setup_hub(struct xhci_device *hub,uint8_t configuration,uint32_t *settle_ms) {
    bool ss=hub->speed==4;
    if(!configuration || (ss && (hub->device_class!=USB_CLASS_HUB || hub->device_protocol!=3 ||
       hub->first_interface_class!=USB_CLASS_HUB)))return false;
    unsigned depth=0;
    for(uint32_t route=hub->route_string;route;route>>=4) {
        if(!(route&15) || ++depth>=5)return false;
    }
    if(!set_configuration(hub,configuration) || !get_hub_descriptor(hub,ss?12:8))return false;
    const uint8_t *b=hub->descriptor_buffer;
    if(ss ? (b[0]!=12 || b[1]!=USB_DESC_SS_HUB) : (b[0]<9 || b[1]!=USB_DESC_HUB))return false;
    uint8_t ports=b[2];
    if(!ports || ports>XHCI_MAX_HUB_PORTS)return false;
    hub->hub_tt_think_time=hub->speed==3?(b[3]>>5)&3:0;
    *settle_ms=2u*b[5]+100; /* Power-good in 2 ms units, then connection debounce. */
    if(ss) {
        struct usb_setup_packet setup={.request_type=0x20,.request=USB_REQ_SET_HUB_DEPTH,.value=depth};
        if(!control_transfer(hub,&setup,0,0,false))return false;
    }
    hub->hub_ports=ports;
    if(!configure_hub_context(hub)) {
        hub->hub_ports=0;
        return false;
    }
    return true;
}

static bool scan_boot_hub(struct xhci_device *hub,bool deferred) {
    for(uint8_t port=1;port<=hub->hub_ports;port++) {
        if(deferred && !boot_hub_path_live(hub))return false;
        (void)enumerate_hub_port(hub,port);
        if(hub->control_failed) {
            quarantine_subtree(hub);
            return false;
        }
    }
    return true;
}

static bool enumerate_hub(struct xhci_device *hub,uint8_t configuration) {
    uint32_t settle_ms;
    hub->stage="hub-setup";
    if(!setup_hub(hub,configuration,&settle_ms))return false;
    uint16_t powered=0;
    for(uint8_t port=1;port<=hub->hub_ports;port++) {
        if(!hub_set_port_feature(hub,port,USB_FEATURE_PORT_POWER)) {
            hub->hub_ports=0;
            return false;
        }
        xhci.hub_ports_powered++;
        powered|=1u<<port;
    }
    if(!hotplug_enumerating && !wait_microframes(settle_ms*8)) {
        hub->hub_ports=0;
        return false;
    }
    hub->configuration_counted=hub->configured=true;
    hub->stage="hub-ready";
    xhci.configured_devices++;
    xhci.hubs_seen++;
    console_printf("xhci: hub slot=%u root_port=%u ports=%u route=%x speed=%u\n",
        (uint64_t)hub->slot_id,(uint64_t)hub->port_id,(uint64_t)hub->hub_ports,
        (uint64_t)hub->route_string,(uint64_t)hub->speed);
    if(hotplug_enumerating) {
        /* Never spin through power-good or recursively enumerate a whole
         * newly attached tree on one hotplug worker turn. */
        hub->hub_insert_after=timer_monotonic_us()+settle_ms*1000;
        hub->hub_powering=true;
        hub->hub_insertions=powered;
    } else if(xhci.scanning_boot_roots && hub->parent_slot_id && hub->speed==3) {
        /* Leave the downstream devices at power-on until the other
         * roots and direct siblings have completed discovery. */
        hub->boot_scan_pending=true;
    } else return scan_boot_hub(hub,false);
    return true;
}

/* Select one complete alternate-zero SCSI/BOT interface. Require both bulk
 * endpoints and, at SuperSpeed, their immediately following companions. */
static bool parse_storage_config(struct xhci_device *device, uint16_t length) {
    const uint8_t *b=device->descriptor_buffer;
    if(length<9 || b[0]!=9 || b[1]!=2 || (b[2]|(uint16_t)b[3]<<8)!=length || !b[5]) return false;
    bool selected=false;
    unsigned found=0;
    struct xhci_bulk_endpoint ep[2]={0};
    for(unsigned off=9;off<length;) {
        unsigned n=b[off], type=off+1<length?b[off+1]:0;
        if(n<2 || n>length-off) return false;
        if(type==4) {
            if(selected) break;
            if(n<9) return false;
            selected=b[off+3]==0 && b[off+4]==2 && b[off+5]==8 && b[off+6]==6 && b[off+7]==0x50;
            if(selected) device->interface_number=b[off+2];
        } else if(selected && type==5) {
            if(n<7 || (b[off+3]&3)!=2 || (b[off+2]&0x70) || !(b[off+2]&15)) return false;
            unsigned in=b[off+2]>>7;
            if(ep[in].dci) return false;
            ep[in].dci=endpoint_dci(b[off+2]);
            ep[in].packet=b[off+4]|(uint16_t)b[off+5]<<8;
            if(device->speed==2 || !ep[in].packet ||
                (device->speed==1 && ep[in].packet!=8 && ep[in].packet!=16 && ep[in].packet!=32 && ep[in].packet!=64) ||
                (device->speed==3 && ep[in].packet!=512) || (device->speed>=4 && ep[in].packet!=1024)) return false;
            if(device->speed>=4) {
                unsigned c=off+n;
                if(c+6>length || b[c]!=6 || b[c+1]!=0x30 || b[c+2]>15 || b[c+3] || b[c+4] || b[c+5]) return false;
                ep[in].burst=b[c+2];
            }
            found++;
        }
        off+=n;
    }
    if(found!=2) return false;
    device->bulk_ep[0]=ep[0]; device->bulk_ep[1]=ep[1];
    device->configuration_value=b[5];
    return true;
}
static void setup_bulk_input_context(struct xhci_device *d) {
    zero_bytes(d->input_context,PMM_FRAME_SIZE);
    uint8_t max=d->bulk_ep[0].dci>d->bulk_ep[1].dci?d->bulk_ep[0].dci:d->bulk_ep[1].dci;
    context_write32(d->input_context,0,1,1u|(1u<<d->bulk_ep[0].dci)|(1u<<d->bulk_ep[1].dci));
    uint32_t slot0=context_read32(d->output_context,0,0);
    context_write32(d->input_context,1,0,(slot0&~(31u<<27))|((uint32_t)max<<27));
    for(unsigned i=1;i<3;i++) context_write32(d->input_context,1,i,context_read32(d->output_context,0,i));
    for(unsigned in=0;in<2;in++) {
        struct xhci_bulk_endpoint *ep=&d->bulk_ep[in];
        uint64_t idx=ep->dci+1;
        context_write32(d->input_context,idx,1,(3u<<1)|((in?6u:2u)<<3)|((uint32_t)ep->burst<<8)|((uint32_t)ep->packet<<16));
        context_write32(d->input_context,idx,2,(uint32_t)(ep->ring_phys|1));
        context_write32(d->input_context,idx,3,(uint32_t)(ep->ring_phys>>32));
        context_write32(d->input_context,idx,4,4096); /* Average TRB length; no ESIT. */
    }
}
static bool configure_bulk_endpoints(struct xhci_device *d) {
    void *virt;
    for(unsigned in=0;in<2;in++) {
        struct xhci_bulk_endpoint *ep=&d->bulk_ep[in];
        if(!alloc_frame_zero(&ep->ring_phys,&virt)) return false;
        ep->ring=virt; ep->cycle=true;
        write_link_trb(ep->ring,ep->ring_phys,true);
    }
    if(!alloc_frame_zero(&d->bulk_buffer_phys,&virt)) return false;
    d->bulk_buffer=virt;
    setup_bulk_input_context(d);
    struct xhci_trb cmd={.parameter_low=(uint32_t)d->input_context_phys,
        .parameter_high=(uint32_t)(d->input_context_phys>>32),
        .control=(XHCI_TRB_TYPE_CONFIGURE_ENDPOINT<<10)|((uint32_t)d->slot_id<<24)};
    return submit_command_trb(&cmd,XHCI_TRB_TYPE_CONFIGURE_ENDPOINT,0);
}
/* Diagnostic caller holds the IRQ-masked I/O gate. Zero selects polling. */
static uint64_t storage_poll_us=20000;
bool xhci_storage_wait_policy(uint64_t poll_us,uint64_t *previous) {
    if(!previous || !scheduler_io_active() || scheduler_io_busy() ||
       (poll_us!=0 && poll_us!=4000 && poll_us!=20000))return false;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++)
        if(xhci.devices[i].bulk_pending || xhci.devices[i].bulk_failed)return false;
    *previous=storage_poll_us;storage_poll_us=poll_us;return true;
}
static bool storage_bulk_ready(void *context) {
    const struct xhci_device *d=context;
    return d->bulk_done || d->bulk_failed || d->removed || xhci.stopping;
}
/* The isolated generation cannot dispatch against a retained slot, wake
 * a waiter or invoke a class handler. Only the one outstanding TD counts. */
static bool sleep_bulk_event(struct xhci_device *d,const struct xhci_trb *event) {
    if(sleep_notification(event))return true;
    uint64_t pointer=event->parameter_low|((uint64_t)event->parameter_high<<32);
    if(d!=sleep_private || !d->bulk_pending || d->bulk_done || (event->control&4) ||
       ((event->control>>10)&63)!=XHCI_TRB_TYPE_TRANSFER_EVENT ||
       (event->control>>24)!=d->slot_id || ((event->control>>16)&31)!=d->bulk_dci ||
       pointer!=d->bulk_trb)return false;
    d->bulk_completion=event->status>>24;
    d->bulk_remaining=event->status&0xffffff;
    d->bulk_pending=false;
    d->bulk_done=true;
    return true;
}

static bool storage_bulk_transfer(void *context,bool in,void *buffer,uint32_t length,uint32_t *actual) {
    struct xhci_device *d=context;
    if(device_removed(d) || d->bulk_failed || d->bulk_pending || !length || length>PMM_FRAME_SIZE || xhci.sync_users==UINT64_MAX) return false;
#ifdef SRVROS_PRO121_ORDER
    unsigned order_token=pro121_order_bulk(in,length);
#endif
    bool tracked=!xhci.sync_users && !xhci.storage_sync_owner;
    xhci.sync_users++;
    if(tracked)xhci.storage_sync_owner=d;
    d->bulk_timing=(struct usb_bulk_timing){0};
    d->bulk_timed=!sleep_private && usb_storage_timing_enabled();
    struct xhci_bulk_endpoint *ep=&d->bulk_ep[in?1:0];
    d->bulk_reason="pending"; d->bulk_length=length; d->bulk_elapsed_us=0; d->bulk_spins=0;
    d->bulk_completion=0; d->bulk_remaining=0;
    if(!in) copy_bytes(d->bulk_buffer,buffer,length);
    struct xhci_trb trb={.parameter_low=(uint32_t)d->bulk_buffer_phys,
        .parameter_high=(uint32_t)(d->bulk_buffer_phys>>32),.status=length,
        .control=(XHCI_TRB_TYPE_NORMAL<<10)|XHCI_TRB_IOC|XHCI_TRB_ISP};
    d->bulk_trb=ring_push(ep->ring,ep->ring_phys,&ep->enqueue,&ep->cycle,&trb);
    d->bulk_dci=ep->dci; d->bulk_done=false; d->bulk_pending=true;
    if(d->bulk_timed) {
        d->bulk_timing.submitted=timer_monotonic_us();
        d->bulk_service_at=d->bulk_timing.submitted;
        d->bulk_timing.service_valid=true;
        storage_timing_device=d;
    }
    db_write32(d->slot_id,ep->dci);
    uint64_t start=timer_monotonic_us(), last=start, clock_at=start;
#ifdef SRVROS_PRO121_ORDER
    struct pro121_usb_span span;
    pro121_usb_start(&span,in,length);
#endif
    uint64_t spins=0, stalled_spins=0;
    for(;;spins++) {
        if(device_removed(d) || d->bulk_failed) { d->bulk_reason="removed-or-cancelled";break; }
        struct xhci_trb event;
        if(poll_event(&event)) {
            if(!sleep_private)dispatch_transfer_event(&event);
            else if(!sleep_bulk_event(d,&event)) {d->bulk_reason="unexpected-event";break;}
        }
        if(d->bulk_done) {
            if(d->bulk_timed) {
                d->bulk_timing.resumed=timer_monotonic_us();
                d->bulk_timing.seen=true;
            }
            if(d->bulk_completion!=1 && d->bulk_completion!=13) { d->bulk_reason="completion-code"; break; }
            if(d->bulk_remaining>length) { d->bulk_reason="invalid-residue"; break; }
            d->bulk_reason="completed";
            *actual=length-d->bulk_remaining;
            if(in) copy_bytes(buffer,d->bulk_buffer,*actual);
            if(tracked)xhci.storage_sync_owner=NULL;
#ifdef SRVROS_PRO121_ORDER
            pro121_usb_finish(&span,d->bulk_timed?d->bulk_timing.observed:0);
            pro121_order_done(order_token);
#endif
            xhci.sync_users--;return true;
        }
        if((spins&255)==0) {
            uint64_t now=timer_monotonic_us();
            if(now-start>=2000000) { d->bulk_reason="deadline"; break; }
            /* A fast CPU can exhaust the old total iteration limit well
             * before two seconds. Bound a stopped/unavailable clock instead;
             * every observed clock advance renews that fallback budget. */
            stalled_spins=now==clock_at ? stalled_spins+256 : 0;
            clock_at=now;
            if(stalled_spins>=XHCI_TRANSFER_TIMEOUT) { d->bulk_reason="clock-stalled"; break; }
            if(!sleep_private && now-last>=1000 && scheduler_io_active()) {
                /* Keep ordinary sub-20ms completions on the fast path. Slow
                 * commands retain their DMA/gate while eligible services and
                 * idle run. A matching completion wakes early; one tick bounds
                 * re-polling even without a HID worker. The original transfer
                 * deadline and stalled-clock budget are never restarted. */
                uint64_t tick=timer_ticks();
#ifdef SRVROS_PRO121_ORDER
                pro121_usb_leave(&span,in,length,start,now,spins);
#endif
                bool waited=storage_poll_us && now-start>=storage_poll_us && tick!=UINT64_MAX &&
                    scheduler_io_wait_timeout(&d->bulk_wait,storage_bulk_ready,d,tick+1);
                if(waited) {
                    uint64_t returned=timer_monotonic_us();
                    d->bulk_wait_calls++;
                    if(returned>=now)d->bulk_wait_us+=returned-now;
                } else scheduler_io_yield();
#ifdef SRVROS_PRO121_ORDER
                pro121_usb_resume(&span,waited);
#endif
                last=now;
            }
        }
        __asm__ volatile("pause");
    }
    if(storage_timing_device==d)storage_timing_device=NULL;
    /* Never reuse the buffer/rings: a timed-out DMA may still be active. */
    d->bulk_elapsed_us=timer_monotonic_us()-start; d->bulk_spins=spins;
    if(tracked)xhci.storage_sync_owner=NULL;
    xhci.sync_users--;
    d->bulk_failed=true; d->stage="storage-quarantined";
    quarantine_unsafe_tt(d);
    if(!sleep_private)console_printf("xhci: bulk failed slot=%u dci=%u cc=%u done=%u\n",(uint64_t)d->slot_id,
        (uint64_t)ep->dci,(uint64_t)d->bulk_completion,(uint64_t)d->bulk_done);
    return false;
}
static void storage_bulk_timing(void *context,struct usb_bulk_timing *out) {
    *out=((struct xhci_device *)context)->bulk_timing;
}
static void storage_bulk_diagnostics(void *context) {
    struct xhci_device *d=context;
    console_printf("xhci-storage: reason=%s slot=%u dci=%u cc=%u done=%u pending=%u\n",
        d->bulk_reason?d->bulk_reason:"none",(uint64_t)d->slot_id,(uint64_t)d->bulk_dci,
        (uint64_t)d->bulk_completion,(uint64_t)d->bulk_done,(uint64_t)d->bulk_pending);
    console_printf("xhci-storage: requested=%u remaining=%u failure-us=%u spins=%u\n",
        (uint64_t)d->bulk_length,(uint64_t)d->bulk_remaining,d->bulk_elapsed_us,d->bulk_spins);
}
static bool enumerate_storage(struct xhci_device *d) {
    d->stage="bulk-endpoints";
    if(!set_configuration(d,d->configuration_value) || !configure_bulk_endpoints(d)) return false;
    d->configured=true; xhci.configured_devices++;
    d->stage="storage-probe";
    d->storage.diagnose=storage_bulk_diagnostics;
    d->storage.check_udisk_sync=d->vendor_id==0xabcd && d->product_id==0x1234;
    d->storage.transfer_timing=storage_bulk_timing;
    bool ready=usb_storage_attach(&d->storage,d,storage_bulk_transfer,!hotplug_enumerating && storage_writable);
    d->media_pending=ready && hotplug_enumerating;
    d->boot_media=ready && !hotplug_enumerating && !storage_writable;
    d->configuration_counted=true;
    d->stage=ready?"storage-ready":(d->bulk_failed?"storage-quarantined":"storage-no-media-or-unsupported");
    if(workspace_only && ready)
        console_printf("xhci-media: port=%u speed=%u packet=%u/%u\n",(uint64_t)d->port_id,
            (uint64_t)d->speed,(uint64_t)d->bulk_ep[0].packet,(uint64_t)d->bulk_ep[1].packet);
    console_printf("xhci: storage slot=%u vendor=%x product=%x stage=%s\n",(uint64_t)d->slot_id,
        (uint64_t)d->vendor_id,(uint64_t)d->product_id,d->stage);
    return true;
}

#include "xhci_uvc.inc"

/* Read only the first eight descriptor bytes before choosing EP0's packet
 * size. In particular, full-speed Apple 0262 uses eight, not sixty-four.
 * Update the controller's live context before any multi-packet request. */
static bool update_ep0_packet(struct xhci_device *device) {
    const uint8_t *header = device->descriptor_buffer;
    uint16_t packet = header[7];
    if (header[0] != 18 || header[1] != USB_DESC_DEVICE) return false;
    if (device->speed == 4) {
        if (packet != 9) return false; /* SuperSpeed encodes log2(512). */
        packet = 512;
    } else if (device->speed == 3) {
        if (packet != 64) return false;
    } else if (device->speed == 2) {
        if (packet != 8) return false;
    } else if (device->speed == 1) {
        if (packet != 8 && packet != 16 && packet != 32 && packet != 64) return false;
    } else return false;
    if (packet == device->ep0_max_packet) return true;
    zero_bytes(device->input_context, PMM_FRAME_SIZE);
    context_write32(device->input_context, 0, 1, 1u << 1);
    copy_bytes(device->input_context + 2 * context_size(),
        device->output_context + context_size(), context_size());
    context_write32(device->input_context, 2, 0,
        context_read32(device->input_context, 2, 0) & ~7u);
    context_write32(device->input_context, 2, 1,
        (context_read32(device->input_context, 2, 1) & 0xffffu) | ((uint32_t)packet << 16));
    struct xhci_trb command = {
        .parameter_low = (uint32_t)device->input_context_phys,
        .parameter_high = (uint32_t)(device->input_context_phys >> 32),
        .control = (XHCI_TRB_TYPE_EVALUATE_CONTEXT << 10) | ((uint32_t)device->slot_id << 24),
    };
    if (!submit_command_trb(&command, XHCI_TRB_TYPE_EVALUATE_CONTEXT, 0)) return false;
    device->ep0_max_packet = packet;
    return true;
}

/* Only the deferred boot pass runs this sequence, with all other
 * enumeration stopped. BSR creates EP0 without sending SET_ADDRESS.
 * Ask for one high-speed packet and require a complete device descriptor
 * plus a successful Status stage. Check the path again before resetting. */
static bool retry_address_device(struct xhci_device *d,uint8_t identity[18]) {
    struct xhci_device *hub=device_by_slot(d->parent_slot_id);
    if(hotplug_enumerating || d->speed!=3 || d->ep0_max_packet!=64 || !hub ||
       !enable_device_slot(d))return false;
    d->stage="default-descriptor";
    struct usb_setup_packet request={.request_type=0x80,.request=USB_REQ_GET_DESCRIPTOR,
        .value=USB_DESC_DEVICE<<8,.length=64};
    int actual=-1;
    uint64_t start=timer_monotonic_us();
    bool setup=send_address_command(d,true);
    bool read=setup &&
        control_transfer_internal(d,&request,d->descriptor_buffer_phys,64,true,&actual);
    const uint8_t *b=d->descriptor_buffer;
    bool valid=read && actual==18 && b[0]==18 && b[1]==USB_DESC_DEVICE && b[7]==64;
    console_printf("xhci: default descriptor slot=%u route=%x bytes=%u valid=%u elapsed_us=%u setup=%u completed=%u pending=%u\n",
        (uint64_t)d->slot_id,(uint64_t)d->route_string,(uint64_t)(read?actual:0),
        (uint64_t)valid,timer_monotonic_us()-start,(uint64_t)setup,(uint64_t)read,
        (uint64_t)d->control_pending);
    if(!valid)return false;
    copy_bytes(identity,b,18);
    uint32_t status;
    uint8_t port=d->hub_port_id;
    d->stage="default-reset";
    if(!boot_hub_path_live(hub) || !hub_get_port_status(hub,port,&status) ||
       !hub_port_live(hub,status) || status!=d->hub_port_status ||
       !reset_connected_hub_port(hub,port,status,&status,0) || !wait_microframes(80) ||
       !boot_hub_path_live(hub) || !hub_get_port_status(hub,port,&status) ||
       status!=d->hub_port_status || device_removed(d))return false;
    return send_address_command(d,false);
}

static bool read_device_descriptors(struct xhci_device *device,uint16_t *config_length) {
    if (device == 0) {
        return false;
    }

    if (xhci.addressed_devices >= XHCI_MAX_DEVICES) {
        return false;
    }

    device->stage = "address";
    uint8_t identity[18]={0};
    if (!allocate_device_runtime(device) || !(device->retry_full_descriptor ?
        retry_address_device(device,identity) : address_device(device))) {
        if(!sleep_private)console_printf("xhci: enumerate port%u route=%x address failed\n",
            (uint64_t)device->port_id,
            (uint64_t)device->route_string);
        return false;
    }

    /* Only the second attempt behind a high-speed hub can skip the
     * prefix. The whole device descriptor fits the known 64-byte EP0.
     * Never change the packet size based on an unverified full read. */
    if(device->retry_full_descriptor && (device->speed!=3 || device->ep0_max_packet!=64 ||
        !device->parent_slot_id || hotplug_enumerating))return false;
    uint16_t first=device->retry_full_descriptor?18:8;
    device->stage = first==8?"device-descriptor-prefix":"device-descriptor-retry";
    zero_bytes(device->descriptor_buffer, 18);
    uint64_t started=!sleep_private && timer_reference_ready()?timer_monotonic_us():0;
    if (!get_descriptor(device, USB_DESC_DEVICE, 0, 0, first)) {
        if(sleep_private)return false;
        uint64_t ended=started?timer_monotonic_us():0;
        uint32_t ep0=context_read32(device->output_context,1,0)&7;
        uint64_t dequeue=(context_read32(device->output_context,1,2)&~15u) |
            ((uint64_t)context_read32(device->output_context,1,3)<<32);
        /* Report a ring index, never a physical address. The controller
         * may cache its cursor, so this is diagnostic only. */
        uint64_t index=(dequeue-device->ep0_ring_phys)/sizeof(struct xhci_trb);
        console_printf("xhci: first descriptor failed slot=%u root=%u hub=%u port=%u route=%x speed=%u bytes=%u pending=%u removed=%u ep0=%u cursor=%u at_us=%u elapsed_us=%u\n",
            (uint64_t)device->slot_id,(uint64_t)device->port_id,(uint64_t)device->parent_slot_id,
            (uint64_t)device->hub_port_id,(uint64_t)device->route_string,(uint64_t)device->speed,
            (uint64_t)first,(uint64_t)device->control_pending,(uint64_t)device->removed,
            (uint64_t)ep0,index<XHCI_TRB_COUNT?index:UINT64_MAX,started,ended>=started?ended-started:0);
        return false;
    }
    if(first==8) {
        device->stage = "ep0-packet";
        if (!update_ep0_packet(device)) return false;
        device->stage = "device-descriptor";
        zero_bytes(device->descriptor_buffer, 18);
        if (!get_descriptor(device, USB_DESC_DEVICE, 0, 0, 18)) {
            if(!sleep_private)console_printf("xhci: slot=%u device descriptor failed\n", (uint64_t)device->slot_id);
            return false;
        }
    }
    /* Refuse a changed/malformed size instead of changing an active endpoint
     * again after a potentially truncated full descriptor. */
    uint16_t encoded = device->speed == 4 ? 9 : device->ep0_max_packet;
    if (device->descriptor_buffer[0] != 18 || device->descriptor_buffer[1] != USB_DESC_DEVICE ||
        device->descriptor_buffer[7] != encoded) return false;
    if(device->retry_full_descriptor && !bytes_equal(identity,device->descriptor_buffer,18)) {
        console_printf("xhci: descriptor changed after address slot=%u\n",(uint64_t)device->slot_id);
        return false;
    }
    parse_device_descriptor(device);
    if(workspace_only)copy_bytes(device->workspace_descriptor,device->descriptor_buffer,18);
    if(device->retry_full_descriptor) {
        uint64_t ended=started?timer_monotonic_us():0;
        console_printf("xhci: full descriptor recovered slot=%u route=%x vendor=%x product=%x elapsed_us=%u\n",
            (uint64_t)device->slot_id,(uint64_t)device->route_string,
            (uint64_t)device->vendor_id,(uint64_t)device->product_id,ended>=started?ended-started:0);
    }

    device->stage = "config-descriptor";
    if (!get_descriptor(device, USB_DESC_CONFIGURATION, 0, 0, 9)) {
        if(!sleep_private)console_printf("xhci: slot=%u config header failed\n", (uint64_t)device->slot_id);
        return false;
    }
    uint16_t total_length =
        (uint16_t)device->descriptor_buffer[2] |
        ((uint16_t)device->descriptor_buffer[3] << 8);
    if (total_length < 9 || total_length > PMM_FRAME_SIZE) return false;
    if (!get_descriptor(device, USB_DESC_CONFIGURATION, 0, 0, total_length)) {
        if(!sleep_private && device->vendor_id==0x05ac && device->product_id==0x0262)
            console_printf("xhci: topcase config bytes=%u removed=%u pending=%u short=%u\n",
                (uint64_t)total_length,(uint64_t)device->removed,(uint64_t)device->control_pending,
                (uint64_t)device->control_short);
        if(!sleep_private)console_printf("xhci: slot=%u config descriptor failed\n", (uint64_t)device->slot_id);
        return false;
    }

    if(workspace_only)device->workspace_config_length=total_length;
    *config_length=total_length;
    return true;
}

static bool configure_hid_device(struct xhci_device *device,uint16_t total_length,uint8_t configuration) {
    if (device->hid_keyboard) parse_trackpad_config(device,total_length);
    device->stage = "set-config";
    if (!set_configuration(device, configuration)) {
        return false;
    }
    device->configuration_counted=device->configured=true;
    xhci.configured_devices++;
    if (device->hid_boot_keyboard || device->hid_boot_mouse) {
        device->stage = "hid-protocol";
        if (!select_hid_protocol(device, total_length)) {
            console_printf("xhci: slot=%u HID protocol rejected\n", (uint64_t)device->slot_id);
            return false;
        }
    }

    device->stage = "interrupt-endpoint";
    if (!configure_interrupt_endpoint(device)) {
        console_printf("xhci: slot=%u interrupt endpoint config failed\n", (uint64_t)device->slot_id);
        return false;
    }
    device->interrupt_ready = true;
    if (device->trackpad.candidate) {
        bool ready=enable_trackpad_mode(device) && configure_trackpad_endpoint(device);
        console_printf("xhci: trackpad slot=%u dci=%u ready=%s request=%u pointer=%s\n",
            (uint64_t)device->slot_id,(uint64_t)device->trackpad.dci,ready?"yes":"no",(uint64_t)apple_trackpad_request_bytes(device->trackpad.report_type),trackpad_pointer_enabled?"yes":"no");
    }
    device->stage = "ready";
    device->hid_counted=true;
    if (device->hid_keyboard) {
        xhci.hid_keyboards++;
    } else if (device->hid_mouse) {
        xhci.hid_mice++;
    }
    console_printf("xhci: hid %s slot=%u port=%u parent=%u hub_port=%u route=%x dci=%u packet=%u interval=%u\n",
        device->hid_mouse ? (device->hid_absolute_pointer ? "tablet" : "mouse") : "keyboard",
        (uint64_t)device->slot_id,
        (uint64_t)device->port_id,
        (uint64_t)device->parent_slot_id,
        (uint64_t)device->hub_port_id,
        (uint64_t)device->route_string,
        (uint64_t)device->interrupt_dci,
        (uint64_t)device->interrupt_max_packet,
        (uint64_t)device->interrupt_interval);
    return true;
}

static bool enumerate_device(struct xhci_device *device) {
    uint16_t total_length=0;
    device->hotplug_managed=true;
    if(!read_device_descriptors(device,&total_length))return false;
    if(workspace_only) {
        /* No asynchronous TDs, downstream hub discovery or built-in SD reader. */
        if(!(device->vendor_id==0x05ac && device->product_id==0x8406) &&
           parse_storage_config(device,total_length))return enumerate_storage(device);
        device->stage="class-deferred";
        return true;
    }
    device->stage = "select-interface";
    if(!hotplug_enumerating && xhci_uvc_admit(device,total_length))return true;
    uint8_t configuration = 0;
    if (!parse_hid_input_config(device, total_length, &configuration)) {
        if (parse_storage_config(device, total_length)) return enumerate_storage(device);
        bool hub_like =
            device->device_class == USB_CLASS_HUB ||
            device->first_interface_class == USB_CLASS_HUB;
        if(hotplug_enumerating && !hub_like) {
            device->stage="unsupported-runtime-interface";
            return false;
        }
        if (!hub_like && probe_wifi(device,total_length,NULL)) return true;
        if (!hub_like && network_enabled && enumerate_network(device,total_length)) return true;
        if (hub_like) {
            return enumerate_hub(device, configuration);
        } else {
            xhci.unsupported_devices++;
        }
        console_printf("xhci: slot=%u no boot HID class=%x/%x/%x iface=%x/%x/%x vendor=%x product=%x configs=%u interfaces=%u%s\n",
            (uint64_t)device->slot_id,
            (uint64_t)device->device_class,
            (uint64_t)device->device_subclass,
            (uint64_t)device->device_protocol,
            (uint64_t)device->first_interface_class,
            (uint64_t)device->first_interface_subclass,
            (uint64_t)device->first_interface_protocol,
            (uint64_t)device->vendor_id,
            (uint64_t)device->product_id,
            (uint64_t)device->configuration_count,
            (uint64_t)device->interface_count,
            hub_like ? " hub" : "");
        return true;
    }
    return configure_hid_device(device,total_length,configuration);
}

static bool enumerate_port(uint64_t port_index) {
    if(xhci.stopping || port_index>=xhci.port_count || port_index>=XHCI_MAX_PORTS)return false;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++)
        if(xhci.devices[i].present && xhci.devices[i].port_id==port_index+1)return false;
    uint32_t portsc = xhci.ports[port_index].portsc;
    if ((portsc & XHCI_PORTSC_CCS) == 0 || (portsc & XHCI_PORTSC_PED) == 0 ||
        !workspace_port_prepare(port_index)) {
        return false;
    }

    struct xhci_device *device = allocate_device_record();
    if (device == 0) {
        return false;
    }
    uint8_t speed = (uint8_t)port_speed(portsc);
    *device = (struct xhci_device) {
        .present = true,
        .port_id = (uint8_t)(port_index + 1),
        .speed = speed,
        .ep0_max_packet = default_ep0_packet_for_speed(speed),
        .route_string = 0,
        .slot_type = root_port_slot_type((uint8_t)(port_index + 1)),
    };
    return enumerate_device(device);
}

enum wifi_root_reattach_phase {
    WIFI_ROOT_WAIT_REMOVAL,WIFI_ROOT_DISABLE_SLOT,WIFI_ROOT_WAIT_INSERTION,
    WIFI_ROOT_READY,WIFI_ROOT_FAILED,
};

struct wifi_root_reattach {
    struct xhci_device *previous,*replacement;
    enum wifi_root_reattach_phase phase;
    uint64_t stable_at;
    unsigned resets;
    bool stable;
};

#define WIFI_ROOT_REATTACH_RESETS 3u

/* Called by the Wi-Fi owner after all of its software users have retired.
 * A single root-port replacement gets a fresh record. The retired record and
 * its DMA addresses remain reserved even if the controller returns its ID. */
static bool wifi_root_reattach_begin(struct wifi_root_reattach *trial,struct xhci_device *old) {
    if(trial->previous || !old || !old->slot_id || old->slot_disabled || device_by_slot(old->slot_id)!=old ||
       old->parent_slot_id || old->hub_port_id || old->route_string || old->hub_ports ||
       !old->port_id || old->port_id>xhci.port_count || old->port_id>XHCI_MAX_PORTS ||
       old->speed!=3 || !old->addressed || !old->wifi_probe_ok || old->control_pending || old->control_failed ||
       old->ep0_quarantined || old->network || old->storage.block || old->hid_keyboard || old->hid_mouse ||
       mt76_probe_bands(old->vendor_id,old->product_id,old->device_bcd)!=MT76_BAND_5GHZ)return false;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        const struct xhci_device *d=&xhci.devices[i];
        if(d!=old && d->present && !d->slot_disabled &&
           (d->port_id==old->port_id || d->parent_slot_id==old->slot_id))return false;
    }
    trial->previous=old;
    trial->phase=WIFI_ROOT_WAIT_REMOVAL;
    return true;
}

/* The caller has proved a stable high-speed reset on this one port. A new
 * failure after allocating a record is terminal and retains all new DMA. */
static const char *wifi_root_reattach_enumerate(struct wifi_root_reattach *trial) {
    const struct xhci_device *old=trial->previous;
    struct xhci_device *device=allocate_device_record();
    if(!device)return "record-unavailable";
    *device=(struct xhci_device){.present=true,.port_id=old->port_id,.speed=old->speed,
        .ep0_max_packet=default_ep0_packet_for_speed(old->speed),.slot_type=root_port_slot_type(old->port_id)};
    trial->replacement=device;
    uint16_t length=0;
    if(!read_device_descriptors(device,&length))return "descriptors";
    if(!probe_wifi(device,length,&old->wifi_identity) || !device->wifi_probe_ok)return "identity";
    if(wifi_firmware_enabled && !device->firmware.configured)return "firmware-endpoint";
    if(device_removed(device))return "removed-after-enumeration";
    device->stage="wifi-root-reattached";
    return NULL;
}

/* Drain the common interrupter before an Enable Slot can reuse an ID.
 * A continuously busy event ring defers admission to another service turn. */
static bool drain_replacement_events(void) {
    struct xhci_trb event;
    for(unsigned i=0;i<XHCI_EVENT_TRB_COUNT;i++) {
        if(!poll_event(&event))return true;
        dispatch_transfer_event(&event);
    }
    return false;
}

static enum wifi_root_reattach_phase wifi_root_reattach_step(struct wifi_root_reattach *trial) {
    uint64_t flags=event_irq_save();
    struct xhci_device *old=trial->previous;
    const char *failure="controller";
    if(!old || trial->phase>=WIFI_ROOT_READY)goto done;
    if(!xhci.operational || !xhci.controller_owned || xhci.stopping || !xhci.dcbaa ||
       xhci.command_failed || firmware_command_failed)goto failed;
    uint64_t index=old->port_id-1;
    uint64_t offset=port_offset(index);
    uint32_t state=op_read32(offset);
    failure="port-read";
    if(state==UINT32_MAX)goto failed;
    if(trial->phase==WIFI_ROOT_WAIT_REMOVAL) {
        if(state&XHCI_PORTSC_CCS)goto done;
        if(!device_removed(old))goto done;
        trial->phase=WIFI_ROOT_DISABLE_SLOT;
        console_printf("wifi-root-reattach: removed=1 port=%u slot=%u\n",(uint64_t)old->port_id,(uint64_t)old->slot_id);
    }
    if(xhci.sync_users || xhci.poll_users || xhci.diagnostic_users || xhci.command_pending ||
       strict_control.device || scheduler_io_active())goto done;
    if(trial->phase==WIFI_ROOT_DISABLE_SLOT) {
        if(!scheduler_io_begin())goto done;
        bool disabled=xhci_retire_slot(old->slot_id);
        scheduler_io_end();
        failure="disable-slot";
        if(!disabled || !old->slot_disabled || xhci.dcbaa[old->slot_id])goto failed;
        old->wifi_replaced=true;
        trial->phase=WIFI_ROOT_WAIT_INSERTION;
        console_printf("wifi-root-reattach: disabled=1 port=%u slot=%u\n",(uint64_t)old->port_id,(uint64_t)old->slot_id);
        goto done;
    }
    if(state&XHCI_PORTSC_CSC) {
        op_write32(offset,portsc_neutral(state)|XHCI_PORTSC_CSC);
        trial->stable=false;
        goto done;
    }
    if(!(state&XHCI_PORTSC_CCS) || (state&XHCI_PORTSC_PR)) {
        trial->stable=false;
        goto done;
    }
    uint64_t now=timer_monotonic_us();
    if(!trial->stable) {
        trial->stable_at=now;
        trial->stable=true;
        goto done;
    }
    failure="clock";
    if(now<trial->stable_at)goto failed;
    if(now-trial->stable_at<100000)goto done;
    if(!scheduler_io_begin())goto done;
    if(!drain_replacement_events()) {scheduler_io_end();goto done;}
    state=op_read32(offset);
    if((state&(XHCI_PORTSC_CCS|XHCI_PORTSC_CSC|XHCI_PORTSC_PR))!=XHCI_PORTSC_CCS) {
        scheduler_io_end();trial->stable=false;goto done;
    }
    trial->resets++;
    const struct xhci_port_state *port=&xhci.ports[index];
    bool reset=reset_port_mode(index,true);
    uint32_t after=op_read32(offset);
    bool ready=reset && port_speed(after)==old->speed &&
        (after&(XHCI_PORTSC_CCS|XHCI_PORTSC_PED|XHCI_PORTSC_CSC|XHCI_PORTSC_PR))==(XHCI_PORTSC_CCS|XHCI_PORTSC_PED);
    console_printf("wifi-root-reattach-reset: attempt=%u result=%s ready=%u before=%x completion=%x after=%x speed=%u\n",
        (uint64_t)trial->resets,port->reset_result,(uint64_t)ready,(uint64_t)state,
        (uint64_t)port->reset_portsc,(uint64_t)after,(uint64_t)port_speed(after));
    if(!ready) {
        scheduler_io_end();
        trial->stable=false;
        failure="reset";
        /* No replacement slot has been allocated. A transient attach or
         * wrong negotiated speed can be retried after another debounce.
         * An in-progress reset or unreadable port cannot accept a new PR. */
        if(trial->resets<WIFI_ROOT_REATTACH_RESETS && after!=UINT32_MAX && !(after&XHCI_PORTSC_PR))goto done;
        goto failed;
    }
    failure=wifi_root_reattach_enumerate(trial);
    scheduler_io_end();
    if(failure)goto failed;
    trial->phase=WIFI_ROOT_READY;
    console_printf("wifi-root-reattach: enumerated=1 port=%u old_slot=%u slot=%u\n",
        (uint64_t)old->port_id,(uint64_t)old->slot_id,(uint64_t)trial->replacement->slot_id);
    goto done;
failed:
    trial->phase=WIFI_ROOT_FAILED;
    console_printf("wifi-root-reattach: failed=1 port=%u old_disabled=%u new_record=%u reason=%s resets=%u\n",
        (uint64_t)old->port_id,(uint64_t)old->slot_disabled,(uint64_t)(trial->replacement!=NULL),failure,(uint64_t)trial->resets);
done:
    event_irq_restore(flags);
    return trial->phase;
}

/* Drain queued hubs once, before descriptor retries or boot media
 * selection. A deeper hub discovered here is scanned synchronously. */
static void scan_nested_boot_hubs(void) {
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        struct xhci_device *hub=&xhci.devices[i];
        if(!hub->boot_scan_pending)continue;
        hub->boot_scan_pending=false;
        console_printf("xhci: nested scan root=%u hub=%u route=%x at_us=%u\n",
            (uint64_t)hub->port_id,(uint64_t)hub->slot_id,
            (uint64_t)hub->route_string,timer_monotonic_us());
        (void)scan_boot_hub(hub,true);
    }
}

static void enumerate_boot_tree(void) {
    xhci.scanning_boot_roots=true;
    uint64_t count = xhci.port_count;
    if (count > XHCI_MAX_PORTS) {
        count = XHCI_MAX_PORTS;
    }
    for (uint64_t i = 0; i < count; i++) {
        (void)enumerate_port(i);
    }
    xhci.scanning_boot_roots=false;
    if(workspace_only)return;
    scan_nested_boot_hubs();
    retry_boot_hub_ports();
}

static void enumerate_connected_ports(void) {
    enumerate_boot_tree();
    if(workspace_only)return;
    if (xhci.hid_keyboards != 0 || xhci.hid_mice != 0 || network_count || xhci.hubs_seen) {
        xhci_poll_worker_started=scheduler_spawn_io_service("xhci-hid", xhci_poll_worker, 0, xhci_io_service_ready);
        if (!xhci_poll_worker_started) {
            console_write("xhci: hid poll worker failed\n");
        }
    }
}

static bool bringup_command_path(void) {
    xhci.stage = "firmware-handoff";
    if (!claim_firmware_ownership()) {
        return false;
    }
    xhci.controller_owned=true;
    xhci.stage = "controller-ready";
    if (!wait_status_set(XHCI_USBSTS_CNR, false, XHCI_RESET_TIMEOUT)) {
        return false;
    }
    xhci.stage = "reset";
    if (!reset_controller()) {
        return false;
    }
    xhci.stage = "dma-allocation";
    if (!allocate_runtime_structures()) {
        console_write("xhci: DMA allocation failed\n");
        return false;
    }
    xhci.stage = "start";
    program_rings();
    if (!start_controller()) {
        console_write("xhci: run timeout\n");
        return false;
    }

    xhci.stage = "command-test";
    if (submit_command(XHCI_TRB_TYPE_NOOP, 0, 0)) {
        xhci.noop_completions++;
    } else {
        return false;
    }
    return true;
}

/* The ordinary storage-only path has no asynchronous endpoints. The
 * attended Air may also retain one configured top case, but only while
 * both endpoints are stopped and no worker can refill their rings. */
static bool air_input_stopped(const struct xhci_device *d) {
    return air_input.parked && air_input.stopping && air_input.retire && d==air_input.device &&
        d->present && d->addressed && !d->removed && !d->slot_disabled && d->configured &&
        d->port_id==5 && !d->parent_slot_id && d->speed==1 && d->vendor_id==0x05ac &&
        d->product_id==0x0291 && d->hid_keyboard && !d->storage.block && d->output_context &&
        d->interrupt_dci==5 && d->trackpad.dci==7 && !d->interrupt_ready && !d->trackpad.ready &&
        !d->interrupt_pending && !d->trackpad.pending &&
        (context_read32(d->output_context,5,0)&7)==3 && (context_read32(d->output_context,7,0)&7)==3;
}

static bool sleep_idle_check(struct block_device *parent,const struct xhci_device *retired,
                             const struct block_device *mounted) {
    if(!workspace_only || !parent || !parent->used || parent->offline || parent->backing ||
       (mounted ? (retired || mounted!=parent || !parent->write || !parent->flush) :
                  (parent->write || parent->flush)) ||
       !xhci.present || !xhci.controller_owned || !xhci.pci ||
       !xhci.mmio_virt || !xhci.command_ring || !xhci.event_ring || !xhci.erst || !xhci.dcbaa ||
       xhci.port_count>XHCI_MAX_PORTS || xhci.stopping || xhci.stopped || xhci.reclaiming ||
       xhci.reclaimed || xhci.bus_master_disabled || xhci_poll_worker_started || hotplug_enabled ||
       hotplug_enumerating || xhci_input_probe_active || scheduler_io_active() || xhci.sync_users ||
       xhci.poll_users || xhci.diagnostic_users || xhci.storage_sync_owner || storage_timing_device ||
       strict_control.device || xhci.command_pending || xhci.command_failed || xhci.command_pointer_mismatches ||
       !vmm_kernel_address_space() || vmm_current_address_space()!=vmm_kernel_address_space())return false;
    const struct pci_device *p=xhci.pci;
    if(!(p->vendor_id==0x8086 && p->device_id==0x9cb1 && !p->bus && p->device==20 && !p->function) &&
       !(p->vendor_id==0x1b36 && p->device_id==0x000d))return false;
    unsigned disks=0,slots=0,parked=0;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        struct xhci_device *d=&xhci.devices[i];
        if(!d->present)continue;
        if(d==retired) {
            if(!d->retiring || !d->removed || !d->slot_disabled || d->storage.block)return false;
            continue;
        }
        if(!d->addressed || !d->slot_id || d->slot_id>xhci.max_slots || d->parent_slot_id ||
           !d->port_id || d->port_id>xhci.port_count || !d->ep0_ring || !d->output_context ||
           xhci.dcbaa[d->slot_id]!=d->output_context_phys || d->removed || d->retiring ||
           d->slot_disabled || d->ep0_quarantined || d->control_pending || d->control_failed ||
           d->hub_status_pending || d->bulk_pending || d->bulk_failed || d->interrupt_pending ||
           d->trackpad.pending || d->network)return false;
        uint32_t port=op_read32(port_offset(d->port_id-1));
        if((port&(XHCI_PORTSC_CCS|XHCI_PORTSC_PED|XHCI_PORTSC_PR|XHCI_PORTSC_CSC))!=
           (XHCI_PORTSC_CCS|XHCI_PORTSC_PED))return false;
        slots++;
        if(d==air_input.device) {
            if(!air_input_stopped(d))return false;
            parked++;
            continue;
        }
        if(!d->configured && !d->storage.block)continue;
        struct usb_storage *s=&d->storage;
        if(!d->configured || s->block!=parent || (mounted && parent->private_data!=s) || s->busy || s->failed || s->retiring ||
           s->retired || s->initializing || s->diagnostic_users)return false;
        disks++;
    }
    /* Address and enable completions are cumulative. */
    return disks==1 && parked==(air_input.device!=NULL) &&
        xhci.configured_devices==1+parked && slots+(retired!=NULL)==xhci.addressed_devices &&
        xhci.addressed_devices==xhci.enable_slot_completions;
}

static bool sleep_idle_except(struct block_device *parent,const struct xhci_device *retired) {
    return sleep_idle_check(parent,retired,NULL);
}

static bool sleep_idle(struct block_device *parent) {
    return sleep_idle_except(parent,NULL);
}

static bool sleep_registers(uint16_t pci,uint32_t command) {
    if(pci_read_config16(xhci.pci,4)!=pci || op_read32(XHCI_OP_USBCMD)!=command)return false;
    uint32_t status=op_read32(XHCI_OP_USBSTS);
    /* HSE, save/restore in progress, save/restore error, CNR or HCE. */
    if(status&0x1f04u || !!(status&XHCI_USBSTS_HCH)==!!(command&XHCI_USBCMD_RUN))return false;
    uint64_t table=xhci.rt_base+XHCI_INTR0+XHCI_INTR_ERSTBA;
    return (op_read32(XHCI_OP_CONFIG)&255)==xhci.max_slots &&
        op_read32(XHCI_OP_DCBAAP)==(uint32_t)xhci.dcbaa_phys &&
        op_read32(XHCI_OP_DCBAAP+4)==(uint32_t)(xhci.dcbaa_phys>>32) &&
        mmio_read32(table)==(uint32_t)xhci.erst_phys && mmio_read32(table+4)==(uint32_t)(xhci.erst_phys>>32);
}

static bool sleep_port_at(const struct xhci_device *d,uint32_t target) {
    uint32_t port=op_read32(port_offset(d->port_id-1));
    return sleep_link_valid(port,d->speed) && (port&XHCI_PORTSC_PLS)==target;
}

/* xHCI 4.15.2.2. USB2 requires host resume signaling before U0. */
static bool sleep_set_link(uint64_t offset,uint32_t target,uint8_t speed) {
    uint32_t port=op_read32(offset),from=target?0:XHCI_PORTSC_U3;
    if(!sleep_link_valid(port,speed) || (port&XHCI_PORTSC_PLS)!=from)return false;
    /* Acknowledge only an earlier link notification. Never clear a
     * disconnect or reset while requesting a power state change. */
    if(port&XHCI_PORTSC_PLC) {
        op_write32(offset,portsc_neutral(port)|XHCI_PORTSC_PLC);
        port=op_read32(offset);
        if(!sleep_link_valid(port,speed) || (port&(XHCI_PORTSC_PLS|XHCI_PORTSC_PLC))!=from)return false;
    }
    if(!target && speed<4) {
        op_write32(offset,(portsc_neutral(port)&~XHCI_PORTSC_PLS)|XHCI_PORTSC_LWS|XHCI_PORTSC_PLS);
        port=op_read32(offset);
        if(!sleep_link_valid(port,speed) || (port&XHCI_PORTSC_PLS)!=XHCI_PORTSC_PLS ||
           !wait_microframes(161))return false;
        port=op_read32(offset);
        if(!sleep_link_valid(port,speed) || (port&XHCI_PORTSC_PLS)!=XHCI_PORTSC_PLS)return false;
    }
    op_write32(offset,(portsc_neutral(port)&~XHCI_PORTSC_PLS)|XHCI_PORTSC_LWS|target);
    for(unsigned ms=0;ms<100;ms++) {
        port=op_read32(offset);
        if(!sleep_link_valid(port,speed))return false;
        if((port&XHCI_PORTSC_PLS)==target && (target || (port&XHCI_PORTSC_PLC))) {
            if(port&XHCI_PORTSC_PLC)op_write32(offset,portsc_neutral(port)|XHCI_PORTSC_PLC);
            /* Let resume recovery finish before ringing any endpoint. */
            if(!wait_microframes(target?9:81))return false;
            port=op_read32(offset);
            return sleep_link_valid(port,speed) && (port&XHCI_PORTSC_PLS)==target;
        }
        if(!wait_microframes(8))return false;
    }
    return false;
}

static bool sleep_stop_endpoint(struct xhci_device *d,uint8_t dci) {
    uint64_t slot=UINT64_MAX;
    uint32_t flags=((uint32_t)d->slot_id<<24)|((uint32_t)dci<<16)|XHCI_STOP_SUSPEND;
    if(!submit_command(XHCI_TRB_TYPE_STOP_ENDPOINT,flags,&slot) || slot!=d->slot_id ||
       (context_read32(d->output_context,dci,0)&7)!=3) {
        console_printf("xhci-sleep: stop dci=%u slot=%u cc=%u state=%u\n",(uint64_t)dci,slot,
            xhci.last_completion_code,(uint64_t)(context_read32(d->output_context,dci,0)&7));
        return false;
    }
    return true;
}

/* The same external receptacle can train on either protocol at boot.
 * Bind the workspace to the original root port and speed for this entire
 * transaction. A switch to the companion port during resume is removal. */
static bool sleep_air_disk(const struct xhci_device *d) {
    if(d->vendor_id!=0x13fe || d->product_id!=0x6700 || d->parent_slot_id ||
       !d->port_id || d->port_id>xhci.port_count)return false;
    const struct xhci_port_state *port=&xhci.ports[d->port_id-1];
    if(!port->protocol_index || port->protocol_index>xhci.protocol_count ||
       port->protocol_index>XHCI_MAX_PROTOCOLS)return false;
    const struct xhci_protocol *protocol=&xhci.protocols[port->protocol_index-1];
    if(!protocol->present)return false;
    if(d->speed==3) {
        return (d->port_id==1 || d->port_id==2) && protocol->revision==0x200 &&
            protocol->first_port==1 && protocol->port_count==11 && port->reset_attempts==1 &&
            (port->reset_portsc&XHCI_PORTSC_PRC) && sleep_link_valid(port->portsc,3) &&
            d->bulk_ep[0].packet==512 && d->bulk_ep[1].packet==512;
    }
    return d->speed==4 && (d->port_id==12 || d->port_id==13) && protocol->revision==0x300 &&
        protocol->first_port==12 && protocol->port_count==4 &&
        d->bulk_ep[0].packet==1024 && d->bulk_ep[1].packet==1024;
}

static bool sleep_inactive_reader(const struct xhci_device *old) {
    return workspace_only && xhci.port_count==15 && old && old->addressed && !old->parent_slot_id &&
        old->slot_disabled && old->port_id==14 && old->speed==4 &&
        old->vendor_id==0x05ac && old->product_id==0x8406 && !old->configured &&
        !old->storage.block && !old->control_pending && old->descriptor_buffer;
}

/* After HCRST the Air's unused internal reader has no slot or DMA
 * context. Link training can run independently of workspace recovery.
 * Reject inaccessible registers, active resets, port errors, overcurrent
 * and a different connected speed. Never use these samples to bind it. */
static bool sleep_unassigned_port(uint32_t state) {
    uint32_t faults=(1u<<31)|(1u<<23)|(1u<<20)|XHCI_PORTSC_PR|(1u<<3);
    if(state&faults)return false;
    if(!(state&XHCI_PORTSC_CCS))return !(state&XHCI_PORTSC_PED);
    return (state&XHCI_PORTSC_PP) && port_speed(state)==4;
}

/* A root port can still be training when the other slots have returned.
 * Observe only. Never clear a change flag, restart a reset, or let a disk
 * disconnect disappear behind a subsequent good sample. */
static const char *sleep_rebuild_links(const struct xhci_device *disk,const char *phase) {
    if(!disk || !disk->present || !disk->addressed || disk->slot_disabled ||
       !disk->port_id || disk->port_id>xhci.port_count || disk->port_id==14 ||
       xhci.port_count!=15 || !xhci.operational || !workspace_only)return "reset-disk-record";
    const struct xhci_port_state *reader=&xhci.ports[13];
    unsigned stable=0,polls=0;
    uint32_t first=0,state=0,live=0,training=0;
    const char *failure=NULL;
    for(;;) {
        uint32_t previous=state;
        state=op_read32(port_offset(13));
        live=op_read32(port_offset(disk->port_id-1));
        if(!polls++)first=state;
        if(!sleep_link_valid(live,disk->speed) || (live&XHCI_PORTSC_PLS)) {
            failure="reset-disk-link";
            break;
        }
        if(reader->reset_attempts) {
            failure="reset-reader-write";
            break;
        }
        if(state&((1u<<23)|(1u<<20)|(1u<<3))) {
            failure="reset-reader-fault";
            break;
        }
        if((state&XHCI_PORTSC_CCS) && port_speed(state) && port_speed(state)!=4) {
            failure="reset-reader-speed";
            break;
        }
        if(!sleep_unassigned_port(state))stable=0;
        else if(!stable || state!=previous)stable=1;
        else if(++stable==5)break;
        /* Only a powered, connected SuperSpeed reader with PR set
         * and PED clear can earn extra time. No port writes, new
         * slots or changes to disk continuity and final stability. */
        if(polls==251 && (state&0x80003e1bu)==0x1211u)training=state;
        if(polls==(training?1001u:251u)) {
            failure="reset-reader-timeout";
            break;
        }
        if(!wait_microframes(8)) {
            failure="reset-link-clock";
            break;
        }
    }
    console_printf("xhci: resume-links phase=%s disk=%u speed=%u live=%x first=%x reader=%x attempts=%u polls=%u stable=%u",
        phase,(uint64_t)disk->port_id,(uint64_t)disk->speed,(uint64_t)live,(uint64_t)first,
        (uint64_t)state,(uint64_t)reader->reset_attempts,(uint64_t)polls,(uint64_t)stable);
    if(training)console_printf(" training=%x",(uint64_t)training);
    console_write("\n");
    if(!failure && !disk->configured)
        console_printf("xhci: isolated-reader port=14 portsc=%x attempts=%u slot=0\n",
            (uint64_t)state,(uint64_t)reader->reset_attempts);
    return failure;
}

/* The attended image may leave the reference AX88179 on the other
 * SuperSpeed receptacle. There is no Ethernet class owner. Pin the
 * original EP0-only record until the controller reset retires all slots. */
static bool sleep_deferred_lan(const struct xhci_device *d,const struct xhci_device *disk) {
    const uint8_t *cfg=d->descriptor_buffer;
    return workspace_only && disk && disk->port_id==13 && disk->speed==4 &&
        d->present && d->addressed && !d->parent_slot_id && d->port_id==12 && d->speed==4 &&
        xhci.ports[11].protocol_index==xhci.ports[12].protocol_index &&
        d->vendor_id==0x0b95 && d->product_id==0x1790 && d->device_bcd==0x0200 &&
        d->configuration_count==3 && !d->device_class && cfg && d->workspace_config_length==70 &&
        cfg[0]==9 && cfg[1]==USB_DESC_CONFIGURATION && cfg[2]==70 && !cfg[3] &&
        cfg[4]==1 && cfg[5]==1 && cfg[9]==9 && cfg[10]==4 && cfg[13]==4 && cfg[14]==0xff &&
        !d->configured && !d->configuration_counted && !d->storage.block && !d->network &&
        !d->control_short && !d->control_pending && !d->control_failed && !d->ep0_quarantined &&
        !d->interrupt_ring && !d->bulk_ep[0].ring && !d->bulk_ep[1].ring &&
        !d->removed && !d->retiring && !d->slot_disabled;
}

/* The storage-only boot addresses the other root devices but leaves
 * them unconfigured. Their only running endpoint is the default pipe. */
static bool sleep_topology_except(struct xhci_device *disk,enum xhci_sleep_mode mode,uint32_t target,
                                  const struct xhci_device *retired,const struct xhci_device *offline) {
    if(offline && (mode!=XHCI_SLEEP_AIR72 || retired || target || offline->present ||
       !sleep_inactive_reader(offline) || xhci.ports[13].reset_attempts))return false;
    if(mode==XHCI_SLEEP_LINK)return sleep_port_at(disk,target);
    bool air=mode==XHCI_SLEEP_AIR72;
    const struct xhci_device *lan=air_input.deferred_lan;
    bool repeat=air && air_recovered;
    if(repeat && (retired || offline || lan || !disk || !air_input.device ||
       !air_input_stopped(air_input.device) || disk==air_input.device ||
       xhci.addressed_devices!=2 || !disk->slot_id || disk->slot_id>xhci.max_slots ||
       !air_input.device->slot_id || air_input.device->slot_id>xhci.max_slots ||
       disk->slot_id==air_input.device->slot_id))return false;
    if(lan && (!air || retired || offline || !sleep_deferred_lan(lan,disk)))return false;
    if(air) {
        if(xhci.pci->vendor_id!=0x8086 || xhci.hci_version!=0x100 || xhci.port_count!=15 ||
           xhci.max_slots!=32 || xhci.scratchpad_count!=16 || xhci.scratchpads_allocated!=16 ||
           !xhci.scratchpad_array_phys || xhci.dcbaa[0]!=xhci.scratchpad_array_phys)return false;
    } else if(mode!=XHCI_SLEEP_Q35 || xhci.pci->vendor_id!=0x1b36)return false;
    uint32_t ports=0;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        struct xhci_device *d=&xhci.devices[i];
        if(!d->present || d==retired)continue;
        if(!d->port_id || d->port_id>xhci.port_count || d->port_id>32)return false;
        uint32_t bit=1u<<(d->port_id-1);
        if(ports&bit)return false;
        ports|=bit;
        uint32_t p=op_read32(port_offset(d->port_id-1));
        if(!sleep_link_valid(p,d->speed) || (p&XHCI_PORTSC_PLS)!=target)return false;
        if(!air) {
            if(d!=disk)return false;
        } else if(d==disk) {
            if(!sleep_air_disk(d))return false;
        } else if(d==lan) {
            if(target==XHCI_PORTSC_U3 && (!d->output_context ||
               (context_read32(d->output_context,1,0)&7)!=3))return false;
        } else if(!((d->port_id==3 && d->speed==1 && d->vendor_id==0x0a5c && d->product_id==0x4500) ||
                    (d->port_id==5 && d->speed==1 && d->vendor_id==0x05ac && d->product_id==0x0291) ||
                    (d->port_id==14 && d->speed==4 && d->vendor_id==0x05ac && d->product_id==0x8406)))return false;
    }
    for(unsigned i=0;i<xhci.port_count;i++) {
        if(ports&(1u<<i))continue;
        uint32_t state=op_read32(port_offset(i));
        if(repeat && (i==13 || (i==11 && air_had_lan))) {
            if(!sleep_unassigned_port(state))return false;
        } else if(repeat && i==2) {
            /* Integrated Bluetooth hub, still unaddressed. */
            if((state&((1u<<3)|XHCI_PORTSC_PR)) ||
               ((state&XHCI_PORTSC_CCS) && (!(state&XHCI_PORTSC_PP) || port_speed(state)!=1)))return false;
        } else if(offline && i+1==offline->port_id) {
            if(!sleep_unassigned_port(state))return false;
        } else if(state&XHCI_PORTSC_CCS)return false;
    }
    if(repeat) {
        if(!disk->port_id || disk->port_id>15 ||
           ports!=((1u<<(disk->port_id-1))|(1u<<4)))return false;
        for(unsigned slot=1;slot<=xhci.max_slots;slot++) {
            uint64_t expected=slot==disk->slot_id ? disk->output_context_phys :
                slot==air_input.device->slot_id ? air_input.device->output_context_phys : 0;
            if(xhci.dcbaa[slot]!=expected)return false;
        }
        return true;
    }
    if(offline && (!disk->port_id || disk->port_id>xhci.port_count ||
       ports!=((1u<<(disk->port_id-1))|(1u<<2)|(1u<<4))))return false;
    if(lan && ports!=((1u<<2)|(1u<<4)|(1u<<11)|(1u<<12)|(1u<<13)))return false;
    return xhci.addressed_devices==(air?4u:1u)+(lan!=NULL)+(retired!=NULL)-(offline!=NULL);
}

static bool sleep_topology(struct xhci_device *disk,enum xhci_sleep_mode mode,uint32_t target) {
    return sleep_topology_except(disk,mode,target,NULL,NULL);
}

/* A connection change on resume invalidates the reader's old address,
 * even if SuperSpeed training has already returned the link to U0.
 * Only the Air's unconfigured reader can be replaced in this test. */
static bool sleep_reader_change(uint32_t p) {
    uint32_t faults=XHCI_PORTSC_PR|(1u<<3)|(1u<<31)|
        (XHCI_PORTSC_CHANGE_MASK&~(XHCI_PORTSC_CSC|XHCI_PORTSC_PLC));
    return (p&XHCI_PORTSC_PP) && !(p&faults) &&
        ((p&XHCI_PORTSC_CCS)?port_speed(p)==4:
            (p&XHCI_PORTSC_PLS)==(5u<<5) || (p&XHCI_PORTSC_PLS)==(7u<<5));
}

static bool sleep_reader_train(uint64_t offset) {
    /* A fresh USB3 connection trains automatically. No reset strobes,
     * no PED write and no acknowledgement of errors on any port. */
    unsigned stable=0;
    for(unsigned ms=0;ms<2000;ms++) {
        uint32_t p=op_read32(offset);
        if(!sleep_reader_change(p))return false;
        if(p&XHCI_PORTSC_CSC) {
            op_write32(offset,portsc_neutral(p)|XHCI_PORTSC_CSC);
            stable=0;
        } else if(sleep_port_valid(p) && !(p&XHCI_PORTSC_PLS)) {
            if(++stable==101)return true;
        } else stable=0;
        if(!wait_microframes(9))return false;
    }
    return false;
}

static const char *sleep_reader_replace(struct xhci_device *old,struct xhci_device *disk) {
    uint64_t offset=port_offset(old->port_id-1);
    uint32_t p=op_read32(offset);
    if(!workspace_only || old->port_id!=14 || old->speed!=4 || old->vendor_id!=0x05ac ||
       old->product_id!=0x8406 || old->configured || old->storage.block || old->control_pending ||
       !old->descriptor_buffer || (context_read32(old->output_context,1,0)&7)!=3 ||
       !(p&XHCI_PORTSC_CSC) || !sleep_reader_change(p) || !sleep_port_at(disk,0))return "link";
    if(!xhci_retire_slot(old->slot_id) || !old->slot_disabled || !old->storage.retired ||
       xhci.dcbaa[old->slot_id])return "disable";
    if(!sleep_reader_train(offset))return "training";
    if(!drain_replacement_events() || !sleep_port_at(disk,0) ||
       !sleep_port_at(old,0))return "drain";

    /* Retain the old record and DMA. A reused slot ID still gets fresh
     * contexts and rings. Never configure or bind a storage provider. */
    struct xhci_device *fresh=allocate_device_record();
    if(!fresh)return "record";
    *fresh=(struct xhci_device){.present=true,.hotplug_managed=true,.port_id=old->port_id,
        .speed=4,.ep0_max_packet=default_ep0_packet_for_speed(4),.slot_type=root_port_slot_type(old->port_id)};
    uint16_t length=0;
    if(!read_device_descriptors(fresh,&length))return "descriptors";
    if(fresh->vendor_id!=old->vendor_id || fresh->product_id!=old->product_id ||
       !bytes_equal(fresh->workspace_descriptor,old->workspace_descriptor,18) ||
       length!=old->workspace_config_length || fresh->descriptor_buffer[0]!=9 ||
       fresh->descriptor_buffer[1]!=USB_DESC_CONFIGURATION ||
       length!=(fresh->descriptor_buffer[2]|(fresh->descriptor_buffer[3]<<8)) ||
       !bytes_equal(fresh->descriptor_buffer,old->descriptor_buffer,length))return "identity";
    if(!sleep_port_at(fresh,0) || !sleep_port_at(disk,0))return "changed";
    fresh->stage="class-deferred";
    return NULL;
}

static bool sleep_peer_links(struct xhci_device *disk,uint32_t target,struct xhci_device **retired) {
    struct xhci_device *reader=NULL;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        struct xhci_device *d=&xhci.devices[i];
        if(!d->present || d==disk)continue;
        uint64_t offset=port_offset(d->port_id-1);
        if(!sleep_set_link(offset,target,d->speed)) {
            if(!target && retired && d->port_id==14 && (op_read32(offset)&XHCI_PORTSC_CSC)) {
                reader=d;
                continue;
            }
            console_printf("xhci-state: link failed port=%u portsc=%x\n",
                (uint64_t)d->port_id,(uint64_t)op_read32(offset));
            return false;
        }
        if(!target)db_write32(d->slot_id,1);
    }
    if(reader) {
        /* The fresh command No Op completed. Allow synchronous retirement
         * with IRQs masked, no worker and the disk endpoints still stopped. */
        xhci.operational=true;
        const char *failure=sleep_reader_replace(reader,disk);
        xhci.operational=false;
        if(failure) {
            console_printf("xhci-reader: failed=%s portsc=%x\n",failure,
                (uint64_t)op_read32(port_offset(reader->port_id-1)));
            return false;
        }
        *retired=reader;
    }
    return true;
}

/* xHCI 4.23.2. This owner uses one polling interrupter and no VTIO.
 * Keep every DMA page in place. CSS and CRS run halted, with PCI DMA
 * enabled. MFINDEX cannot be used as a timeout while halted. */
#define XHCI_USBCMD_CSS (1u<<8)
#define XHCI_USBCMD_CRS (1u<<9)
#define XHCI_USBSTS_SSS (1u<<8)
#define XHCI_USBSTS_RSS (1u<<9)
struct sleep_register_image {
    uint32_t command,dnctrl,config,size,iman,imod;
    uint64_t dcbaa,erst,erdp;
};

static uint64_t sleep_read_pair(uint64_t offset) {
    uint64_t low=mmio_read32(offset);
    return low|((uint64_t)mmio_read32(offset+4)<<32);
}

static bool sleep_capture(struct sleep_register_image *image) {
    uint64_t intr=xhci.rt_base+XHCI_INTR0;
    image->command=op_read32(XHCI_OP_USBCMD);
    image->dnctrl=op_read32(XHCI_OP_DNCTRL);
    image->dcbaa=sleep_read_pair(xhci.op_base+XHCI_OP_DCBAAP);
    image->config=op_read32(XHCI_OP_CONFIG);
    image->size=mmio_read32(intr+XHCI_INTR_ERSTSZ);
    image->erst=sleep_read_pair(intr+XHCI_INTR_ERSTBA);
    image->erdp=sleep_read_pair(intr+XHCI_INTR_ERDP);
    image->iman=mmio_read32(intr+XHCI_INTR_IMAN);
    image->imod=mmio_read32(intr+XHCI_INTR_IMOD);
    return !image->command && !image->dnctrl && image->dcbaa==xhci.dcbaa_phys &&
        image->config==xhci.max_slots && image->size==1 && image->erst==xhci.erst_phys &&
        xhci.event_dequeue<XHCI_EVENT_TRB_COUNT && !(image->iman&~1u) && !image->imod &&
        (image->erdp&~8ull)==xhci.event_ring_phys+xhci.event_dequeue*sizeof(struct xhci_trb) &&
        xhci.erst->ring_segment_base==xhci.event_ring_phys && xhci.erst->ring_segment_size==XHCI_EVENT_TRB_COUNT;
}

static bool sleep_state_command(uint32_t request,uint16_t pci) {
    if(!sleep_registers(pci,0))return false;
    uint32_t busy=request==XHCI_USBCMD_CSS?XHCI_USBSTS_SSS:XHCI_USBSTS_RSS;
    op_write32(XHCI_OP_USBCMD,request);
    for(uint64_t i=0;i<XHCI_RESET_TIMEOUT;i++) {
        uint32_t status=op_read32(XHCI_OP_USBSTS);
        if((status&(0x1f04u|XHCI_USBSTS_HCH)&~busy)!=XHCI_USBSTS_HCH)return false;
        if(!(status&busy))return sleep_registers(pci,0);
        __asm__ volatile("pause");
    }
    return false;
}

static bool sleep_restore(const struct sleep_register_image *image,uint16_t pci,enum xhci_sleep_mode mode) {
    struct sleep_register_image check;
    if(!sleep_capture(&check) || !sleep_registers(pci,0))return false;
    if(mode==XHCI_SLEEP_AIR72) {
        op_write32(XHCI_OP_DNCTRL,image->dnctrl);
        op_write64(XHCI_OP_DCBAAP,image->dcbaa);
        op_write32(XHCI_OP_CONFIG,image->config);
        rt_write32(XHCI_INTR0+XHCI_INTR_ERSTSZ,image->size);
        rt_write64(XHCI_INTR0+XHCI_INTR_ERSTBA,image->erst);
        rt_write64(XHCI_INTR0+XHCI_INTR_ERDP,image->erdp&~8ull);
        rt_write32(XHCI_INTR0+XHCI_INTR_IMAN,image->iman&~1u);
        rt_write32(XHCI_INTR0+XHCI_INTR_IMOD,image->imod);
        if(!sleep_capture(&check) || !sleep_state_command(XHCI_USBCMD_CRS,pci))return false;
    }
    /* QEMU reports SRE on every CRS. On that controller only, use the
     * powered restart allowed after CSS and report that no CRS ran. */
    if(!sleep_registers(pci,0) || !sleep_capture(&check) || (op_read32(XHCI_OP_CRCR)&8u) ||
       !xhci.command_ring_phys || (xhci.command_ring_phys&63))return false;
    zero_bytes(xhci.command_ring,XHCI_TRB_COUNT*sizeof(struct xhci_trb));
    xhci.command_enqueue=0;
    xhci.command_cycle=true;
    write_link_trb(xhci.command_ring,xhci.command_ring_phys,true);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    op_write64(XHCI_OP_CRCR,xhci.command_ring_phys|1u);
    return sleep_registers(pci,0);
}

/* The configuration still belongs to the old device record. String
 * transfers use the same DMA page. Preserve the bytes they can overwrite. */
struct sleep_serial {uint8_t data[256];};

static bool sleep_serial_equal(const struct sleep_serial *a,const struct sleep_serial *b) {
    unsigned n=a->data[0];
    return n>=4 && !(n&1) && a->data[1]==3 && bytes_equal(a->data,b->data,n);
}

static __attribute__((noinline)) bool sleep_read_serial(struct xhci_device *d,struct sleep_serial *serial) {
    uint8_t index=d->workspace_descriptor[16],saved[256],*buf=d->descriptor_buffer;
    if(!index || !buf)return false;
    copy_bytes(saved,buf,sizeof(saved));
    bool ok=get_descriptor(d,3,0,0,4) && buf[0]>=4 && !(buf[0]&1) && buf[1]==3;
    uint16_t lang=buf[2]|(buf[3]<<8);
    ok=ok && lang && get_descriptor(d,3,index,lang,2);
    uint8_t length=buf[0];
    ok=ok && length>=4 && !(length&1) && buf[1]==3 && get_descriptor(d,3,index,lang,length) &&
        buf[0]==length && buf[1]==3;
    if(ok)copy_bytes(serial->data,buf,length);
    copy_bytes(buf,saved,sizeof(saved));
    return ok;
}

static bool sleep_same_device(const struct xhci_device *old,const struct xhci_device *fresh) {
    unsigned n=old->workspace_config_length;
    return n>=9 && n<=PMM_FRAME_SIZE && n==fresh->workspace_config_length &&
        old->descriptor_buffer && fresh->descriptor_buffer && old->port_id==fresh->port_id &&
        old->speed==fresh->speed && bytes_equal(old->workspace_descriptor,fresh->workspace_descriptor,18) &&
        bytes_equal(old->descriptor_buffer,fresh->descriptor_buffer,n);
}

/* Only asynchronous port notifications can precede the exact completion.
 * Do not route a single event through the normal USB dispatcher. */
static bool sleep_fresh_noop(void) {
    if (!xhci.command_ring || !xhci.event_ring || xhci.command_enqueue || xhci.event_dequeue ||
        !xhci.command_cycle || !xhci.event_cycle || xhci.command_ring[0].control) return false;
    xhci.command_ring[0].control=(XHCI_TRB_TYPE_NOOP<<10)|1;
    xhci.command_enqueue=1;
    db_write32(0,0);
    for (unsigned spin=0;spin<XHCI_COMMAND_TIMEOUT && xhci.event_dequeue<XHCI_EVENT_TRB_COUNT-1;spin++) {
        const volatile struct xhci_trb *e=&xhci.event_ring[xhci.event_dequeue];
        uint32_t control=e->control;
        if (!(control&1)) {
            if (!(spin&1023) && (op_read32(XHCI_OP_USBSTS)&0x1f05u)) return false;
            __asm__ volatile ("pause");
            continue;
        }
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        uint64_t pointer=e->parameter_low|((uint64_t)e->parameter_high<<32);
        unsigned type=(control>>10)&63;
        if ((e->status>>24)!=1) return false;
        if (type==34) {
            unsigned port=(pointer>>24)&255;
            if (!port || port>xhci.port_count) return false;
        } else if (type!=XHCI_TRB_TYPE_COMMAND_COMPLETION || (control>>24) ||
                   pointer!=xhci.command_ring_phys) return false;
        xhci.event_dequeue++;
        rt_write64(XHCI_INTR0+XHCI_INTR_ERDP,(xhci.event_ring_phys+16*xhci.event_dequeue)|8);
        if (type==XHCI_TRB_TYPE_COMMAND_COMPLETION) return true;
    }
    return false;
}

#include "xhci_sleep_disk.inc"

/* One-shot, workspace-only rehearsal. HCRST invalidates ALL slot IDs.
 * Pin the previous DMA allocations until reboot. No old ring, slot or
 * endpoint doorbell may be used to recover the new controller. */
static __attribute__((noinline)) const char *sleep_cold_resume(struct xhci_device **disk,
        uint16_t pci,const struct sleep_serial *serial,const uint8_t *before,bool lost,
        const struct xhci_device **offline) {
    struct xhci_device *prior[XHCI_MAX_PORTS]={0},*new_disk=NULL;
    unsigned count=0;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        struct xhci_device *d=&xhci.devices[i];
        if(d->slot_disabled)return "reset-repeat";
        if(!d->present)continue;
        prior[d->port_id-1]=d;
        count++;
    }
    uint16_t paused=pci&~4u;
    if(!workspace_only || xhci.operational || count*2>XHCI_MAX_DEVICES ||
       (!lost && !sleep_registers(paused,0)) || !reset_halted_controller(true))return "hcrst";
    if(pci_read_config16(xhci.pci,4)!=paused || op_read32(XHCI_OP_USBCMD) ||
       (op_read32(XHCI_OP_USBSTS)&(0x1f04u|XHCI_USBSTS_HCH))!=XHCI_USBSTS_HCH ||
       (op_read32(XHCI_OP_CONFIG)&255) || (op_read32(XHCI_OP_CRCR)&8u) ||
       sleep_read_pair(xhci.op_base+XHCI_OP_DCBAAP) ||
       sleep_read_pair(xhci.rt_base+XHCI_INTR0+XHCI_INTR_ERSTBA))return "reset-state";

    for(unsigned i=0;i<xhci.port_count;i++) {
        if(prior[i])prior[i]->slot_disabled=true;
        xhci.ports[i].reset_attempts=0;
    }
    xhci.dcbaa=NULL;
    xhci.erst=NULL;
    xhci.command_ring=xhci.event_ring=NULL;
    xhci.scratchpad_count=xhci.scratchpads_allocated=0;
    xhci.scratchpad_array_phys=xhci.scratchpad_array_pages=0;
    xhci.configured_devices=xhci.addressed_devices=xhci.enable_slot_completions=0;
    xhci.ports_reset=xhci.ports_enabled=0;
    if(!allocate_runtime_structures())return "reset-memory";
    /* ERSTBA can trigger a table fetch immediately, even before Run.
     * Restore DMA only after HCRST cleared the old register bindings. */
    __atomic_thread_fence(__ATOMIC_RELEASE);
    pci_write_config16(xhci.pci,4,pci);
    if(pci_read_config16(xhci.pci,4)!=pci)return "reset-master";
    program_rings();
    if(!sleep_registers(pci,0))return "reset-rings";
    if(!start_controller() || !sleep_registers(pci,XHCI_USBCMD_RUN))return "reset-start";
    if(lost) {
        if(!sleep_fresh_noop())return "reset-noop";
        console_write("xhci-reset-command: fresh=1 completion=1 dispatch=0\n");
        if(count!=1 || xhci.pci->vendor_id!=0x1b36)return "reset-private-owner";
        struct xhci_device *fresh=NULL;
        enum xhci_air72_command_result result=sleep_recover_disk(&sleep_source,0,&fresh);
        console_printf("xhci-reset-read: result=%u workspace=%u\n",(uint64_t)result,(uint64_t)(result==XHCI_AIR_DONE));
        if(result!=XHCI_AIR_DONE)return "reset-private-read";
        if(!sleep_adopt_disk(fresh))return "reset-adopt";
        *disk=fresh;
        console_printf("xhci-reset: halted=1 cleared=1 fresh=1 devices=%u port=%u speed=%u serial=1 descriptors=1 geometry=1 sector=1\n",
            xhci.addressed_devices,(uint64_t)fresh->port_id,(uint64_t)fresh->speed);
        return NULL;
    } else if(!submit_command(XHCI_TRB_TYPE_NOOP,0,NULL))return "reset-start";
    xhci.operational=true;
    /* The pre-halt Air topology requires this exact reader. HCRST
     * invalidated its old slot. Never enumerate it in this generation.
     * The live controller restore and ordinary hotplug paths are separate. */
    if(xhci.pci->vendor_id==0x8086) {
        if(!sleep_inactive_reader(prior[13]) || prior[13]==*disk)return "reset-reader-owner";
        *offline=prior[13];
    }
    reset_connected_ports_except(*offline);
    for(unsigned i=0;i<xhci.port_count;i++) {
        struct xhci_device *old=prior[i];
        if(!old) {
            if(op_read32(port_offset(i))&XHCI_PORTSC_CCS)return "reset-extra";
            continue;
        }
        struct xhci_port_state *port=&xhci.ports[i];
        if(old==*offline)continue;
        bool ready=(port->portsc&XHCI_PORTSC_PED) && port_speed(port->portsc)==old->speed &&
            (port->reset_attempts || reset_port(i)) && workspace_port_check(i,false) && sleep_port_at(old,0);
        if(!ready) {
            console_printf("xhci: rebuild port=%u portsc=%x reset=%x attempts=%u\n",
                (uint64_t)i+1,(uint64_t)op_read32(port_offset(i)),(uint64_t)port->reset_portsc,
                (uint64_t)port->reset_attempts);
            return "reset-link";
        }
        struct xhci_device *fresh=allocate_device_record();
        if(!fresh)return "reset-record";
        *fresh=(struct xhci_device){.present=true,.hotplug_managed=true,.port_id=old->port_id,
            .speed=old->speed,.ep0_max_packet=default_ep0_packet_for_speed(old->speed),
            .slot_type=root_port_slot_type(old->port_id)};
        uint16_t length=0;
        if(!read_device_descriptors(fresh,&length))return "reset-descriptors";
        if(!sleep_same_device(old,fresh))return "reset-identity";
        if(old==*disk)new_disk=fresh;
        else fresh->stage="class-deferred";
    }
    if(*offline) {
        const char *failure=sleep_rebuild_links(new_disk,"address");
        if(failure)return failure;
    }
    if(!new_disk || !parse_storage_config(new_disk,new_disk->workspace_config_length))return "reset-bulk";
    struct sleep_serial check;
    if(!sleep_read_serial(new_disk,&check) || !sleep_serial_equal(serial,&check))return "reset-serial";
    if(!set_configuration(new_disk,new_disk->configuration_value) ||
       !configure_bulk_endpoints(new_disk))return "reset-endpoints";
    new_disk->configured=new_disk->configuration_counted=true;
    xhci.configured_devices++;
    new_disk->storage.diagnose=storage_bulk_diagnostics;
    new_disk->storage.transfer_timing=storage_bulk_timing;
    if(!usb_storage_resume_readonly(&(*disk)->storage,&new_disk->storage,new_disk,
                                    storage_bulk_transfer,before))return "reset-media";
    for(unsigned i=0;i<xhci.port_count;i++)if(prior[i])prior[i]->present=false;
    *disk=new_disk;
    new_disk->stage="storage-ready";
    console_printf("xhci-reset: halted=1 cleared=1 fresh=1 devices=%u port=%u speed=%u serial=1 descriptors=1 geometry=1 sector=1\n",
        xhci.addressed_devices,(uint64_t)new_disk->port_id,(uint64_t)new_disk->speed);
    return NULL;
}

/* These capability fields are read before any operational register.
 * The cold Q35 path requires an exact match before rebuilding state. */
static bool sleep_layout_matches(void) {
    return mmio_read8(0)==xhci.cap_length && (mmio_read32(0)>>16)==xhci.hci_version &&
        mmio_read32(4)==xhci.hcs_params1 && mmio_read32(8)==xhci.hcs_params2 &&
        mmio_read32(12)==xhci.hcs_params3 && mmio_read32(16)==xhci.hcc_params1 &&
        (mmio_read32(20)&~3u)==xhci.db_off && (mmio_read32(24)&~31u)==xhci.rts_off;
}

/* Compare capability DWORDs only after the controller becomes ready.
 * CAPLENGTH and the saved slot/port geometry qualify the fixed status
 * and command offsets. Never follow a live doorbell or runtime pointer. */
struct air72_caps {
    uint32_t header, hcs1, hcs2, hcs3, hcc, db, rt;
};

static bool air72_usb_owner(const struct pci_device *p,bool running) {
    return workspace_only && xhci.present && xhci.controller_owned && xhci.mmio_virt &&
        xhci.operational==running && p && p==xhci.pci && !p->bus && p->device==20 && !p->function &&
        xhci.mmio_phys==0xc1600000 && xhci.op_base==xhci.cap_length &&
        xhci.cap_length>=0x20 && !(xhci.cap_length&3) && xhci.hci_version==0x100 &&
        xhci.port_count==15 && xhci.max_slots==32 &&
        pci_read_config32(p,0)==0x9cb18086 && pci_read_config32(p,16)==0xc1600004 &&
        !pci_read_config32(p,20) && (pci_read_config16(p,4)&~0x400u)==(running?6u:2u);
}

static enum xhci_air72_result air72_header(uint32_t header,uint32_t hcs1) {
    if (!header || header==UINT32_MAX || !hcs1 || hcs1==UINT32_MAX) return XHCI_AIR_ABSENT;
    if ((header&255)!=xhci.cap_length || header>>16!=xhci.hci_version ||
        (hcs1&255)!=xhci.max_slots || hcs1>>24!=xhci.port_count) return XHCI_AIR_HEADER;
    return XHCI_AIR_MATCH;
}

static struct air72_caps air72_caps_read(void) {
    struct air72_caps c;
    c.header=mmio_read32(0);
    c.hcs1=mmio_read32(4);
    c.hcs2=mmio_read32(8);
    c.hcs3=mmio_read32(12);
    c.hcc=mmio_read32(16);
    c.db=mmio_read32(20);
    c.rt=mmio_read32(24);
    return c;
}

static enum xhci_air72_result air72_caps_compare(const struct air72_caps *a,const struct air72_caps *b) {
    if (a->header!=b->header || a->hcs1!=b->hcs1 || a->hcs2!=b->hcs2 || a->hcs3!=b->hcs3 ||
        a->hcc!=b->hcc || a->db!=b->db || a->rt!=b->rt) return XHCI_AIR_STATUS;
    enum xhci_air72_result header=air72_header(a->header,a->hcs1);
    if (header!=XHCI_AIR_MATCH) return header;
    if (a->hcs2==UINT32_MAX || a->hcs3==UINT32_MAX || a->hcc==UINT32_MAX ||
        a->db==UINT32_MAX || a->rt==UINT32_MAX) return XHCI_AIR_ABSENT;
    if (a->hcs1!=xhci.hcs_params1 || a->hcs2!=xhci.hcs_params2 || a->hcc!=xhci.hcc_params1 ||
        (a->db&~3u)!=xhci.db_off || (a->rt&~31u)!=xhci.rts_off) return XHCI_AIR_CHANGED;
    return a->hcs3==xhci.hcs_params3 ? XHCI_AIR_MATCH : XHCI_AIR_LATENCY;
}

/* Match the legacy semaphore to the exact extended capability observed
 * before sleep. Only walk the Air's one verified extended register page. */
static uint32_t air72_legacy_offset,air72_legacy_id;
static bool air72_reset_armed,air72_reset_attempted,air72_reset_clean;

static uint32_t air72_legacy_find(void) {
    uint32_t off=(xhci.hcc_params1>>16)*4;
    if (off!=0x8000) return 0;
    for (unsigned n=0;n<32 && off<=0x8ff8;n++) {
        uint32_t cap=mmio_read32(off);
        if (!cap || cap==UINT32_MAX) return 0;
        unsigned next=(cap>>8)&255;
        if ((cap&255)==XHCI_EXT_CAP_LEGACY) return next==1 ? 0 : off;
        if (!next) return 0;
        off+=next*4;
    }
    return 0;
}

static bool air72_legacy_owned(void) {
    uint32_t cap=mmio_read32(air72_legacy_offset);
    return (cap&0xffff)==air72_legacy_id &&
        (cap&(XHCI_LEGACY_OS_OWNED|XHCI_LEGACY_BIOS_OWNED))==XHCI_LEGACY_OS_OWNED;
}

static bool air72_legacy_quiet(void) {
    uint32_t ctl=mmio_read32(air72_legacy_offset+4);
    return !(ctl&(~XHCI_LEGACY_PRESERVE&0xffffu)) && air72_legacy_owned();
}

bool xhci_air72_baseline(void) {
    air72_reset_armed=false;
    if (!air72_usb_owner(xhci.pci,true)) return false;
    struct air72_caps a=air72_caps_read(),b=air72_caps_read();
    bool matched=air72_caps_compare(&a,&b)==XHCI_AIR_MATCH && air72_usb_owner(xhci.pci,true);
    console_printf("air72-usb-base: match=%u header=%x hcs1=%x hcs2=%x hcs3=%x hcc=%x db=%x rt=%x\n",
        (uint64_t)matched,(uint64_t)a.header,(uint64_t)a.hcs1,(uint64_t)a.hcs2,(uint64_t)a.hcs3,
        (uint64_t)a.hcc,(uint64_t)a.db,(uint64_t)a.rt);
    if (!matched || air72_reset_attempted || xhci.page_size!=1 || a.header!=0x01000080 ||
        a.db!=0x3000 || a.rt!=0x2000 ||
        xhci.hcs_params1!=0x0f000820 || xhci.hcs_params2!=0x84000054 ||
        xhci.hcc_params1!=0x200077c1 || xhci.db_off!=0x3000 ||
        xhci.rts_off!=0x2000 || xhci.rt_base!=xhci.rts_off) return false;
    air72_legacy_offset=air72_legacy_find();
    if (!air72_legacy_offset) return false;
    air72_legacy_id=mmio_read32(air72_legacy_offset)&0xffff;
    if ((air72_legacy_id&255)!=XHCI_EXT_CAP_LEGACY || !air72_legacy_quiet()) return false;
    console_printf("air72-usb-legacy: offset=%x id=%x owned=1 quiet=1\n",
        (uint64_t)air72_legacy_offset,(uint64_t)air72_legacy_id);
    air72_reset_armed=true;
    return true;
}

enum xhci_air72_result xhci_air72_wake(const struct pci_device *p) {
    /* Bounded settling after decode. Retry a blank response or CNR,
     * never a different controller. Revalidate DMA exclusion each time. */
    for (unsigned i=0;;i++) {
        if (!air72_usb_owner(p,false)) return XHCI_AIR_OWNER;
        uint32_t header=mmio_read32(0);
        enum xhci_air72_result state=air72_header(header,mmio_read32(4));
        if (state==XHCI_AIR_HEADER) return state;
        if (state==XHCI_AIR_MATCH) {
            uint32_t status=op_read32(XHCI_OP_USBSTS);
            if (status==UINT32_MAX) state=XHCI_AIR_ABSENT;
            else if (status&XHCI_USBSTS_CNR) state=XHCI_AIR_NOT_READY;
            else break;
        }
        if (i==10 || !timer_delay_us(10000)) return state;
    }
    struct air72_caps a=air72_caps_read();
    enum xhci_air72_result header=air72_header(a.header,a.hcs1);
    if (header!=XHCI_AIR_MATCH) return header;
    if (op_read32(XHCI_OP_USBCMD)!=0) return XHCI_AIR_COMMAND;
    uint32_t status=op_read32(XHCI_OP_USBSTS);
    if ((status&(0x1f04u|XHCI_USBSTS_HCH))!=XHCI_USBSTS_HCH) return XHCI_AIR_STATUS;
    struct air72_caps b=air72_caps_read();
    if (!air72_usb_owner(p,false)) return XHCI_AIR_OWNER;
    if (op_read32(XHCI_OP_USBCMD)!=0 ||
        (op_read32(XHCI_OP_USBSTS)&(0x1f04u|XHCI_USBSTS_HCH))!=XHCI_USBSTS_HCH) return XHCI_AIR_STATUS;
    return air72_caps_compare(&a,&b);
}

/* No console, allocation, event polling or old ring access here.
 * The pre-sleep buffers remain pinned until the platform reset. */
static bool air72_bindings_clear(void) {
    uint64_t intr=xhci.rt_base+XHCI_INTR0;
    return !(op_read32(XHCI_OP_CONFIG)&255) &&
        !(sleep_read_pair(xhci.op_base+XHCI_OP_CRCR)&~1ull) &&
        !sleep_read_pair(xhci.op_base+XHCI_OP_DCBAAP) &&
        !(mmio_read32(intr+XHCI_INTR_IMAN)&2) &&
        !(mmio_read32(intr+XHCI_INTR_ERSTSZ)&0xffff) &&
        !sleep_read_pair(intr+XHCI_INTR_ERSTBA) &&
        !(sleep_read_pair(intr+XHCI_INTR_ERDP)&~15ull);
}

/* The Air's SSDT6 XHC1._PS0 names CLK2, AX15, SWAI and SAIP. Read only
 * the corresponding words under the verified BAR and DMA fence. These
 * fields describe the firmware return and never authorize a write. */
static bool air72_reset_sample(const struct pci_device *p,uint32_t *power,uint32_t *reader) {
    uint32_t clk=mmio_read32(0x8154),ax=mmio_read32(0x80e0);
    uint32_t swai=pci_read_config32(p,0x40),saip=pci_read_config32(p,0x44);
    *power=(clk>>31) | (((ax>>15)&1)<<1) | (((swai>>11)&1)<<2) | (((saip>>12)&3)<<3);
    *reader=op_read32(port_offset(13));
    return clk!=UINT32_MAX && ax!=UINT32_MAX && swai!=UINT32_MAX &&
        saip!=UINT32_MAX && *reader!=UINT32_MAX;
}

enum xhci_air72_reset_result xhci_air72_reset(const struct pci_device *p,
                                             bool retained_wake, struct xhci_air72_reset_report *report) {
    if (!air72_reset_armed || air72_reset_attempted) return XHCI_AIR_RESET_REFUSED;
    air72_reset_attempted=true;
    if (!air72_legacy_offset || xhci.rt_base!=0x2000 ||
        xhci_air72_wake(p)!=XHCI_AIR_MATCH) return XHCI_AIR_RESET_REFUSED;
    uint32_t off=air72_legacy_find();
    if (off!=air72_legacy_offset) return XHCI_AIR_LEGACY;
    uint32_t cap=mmio_read32(off);
    if ((cap&0xffff)!=air72_legacy_id || !air72_usb_owner(p,false)) return XHCI_AIR_LEGACY;
    /* Request OS ownership without ever forcing the BIOS semaphore low. */
    if (!(cap&XHCI_LEGACY_OS_OWNED)) mmio_write32(off,cap|XHCI_LEGACY_OS_OWNED);
    for (unsigned i=0;!air72_legacy_owned();i++) {
        if (i==100 || !timer_delay_us(10000) || !air72_usb_owner(p,false) ||
            (mmio_read32(off)&0xffff)!=air72_legacy_id) return XHCI_AIR_BIOS;
    }
    uint32_t ctl=mmio_read32(off+4);
    if (ctl==UINT32_MAX || !air72_usb_owner(p,false) || !air72_legacy_owned()) return XHCI_AIR_SMI;
    if (ctl&(~XHCI_LEGACY_PRESERVE&0xffffu))
        mmio_write32(off+4,(ctl&XHCI_LEGACY_PRESERVE)|XHCI_LEGACY_EVENTS);
    if (!air72_legacy_quiet() || xhci_air72_wake(p)!=XHCI_AIR_MATCH ||
        !air72_legacy_quiet() || !air72_usb_owner(p,false)) return XHCI_AIR_SMI;

    if (report) {
        uint32_t power,reader;
        bool valid=air72_reset_sample(p,&power,&reader);
        if (!air72_usb_owner(p,false) || !air72_legacy_quiet()) return XHCI_AIR_SMI;
        report->stable=air72_reset_sample(p,&report->power,&report->reader) &&
            valid && power==report->power && reader==report->reader;
        if (xhci_air72_wake(p)!=XHCI_AIR_MATCH || !air72_legacy_quiet() ||
            !air72_usb_owner(p,false)) return XHCI_AIR_SMI;
    }

    /* Intel requires a quiet interval after HCRST. Never issue a second
     * reset, even on a timer failure or an inaccessible command. */
    op_write32(XHCI_OP_USBCMD,XHCI_USBCMD_HCRST);
    if (!timer_delay_us(1000)) return XHCI_AIR_QUIET_DELAY;
    /* Only an unchanged HCRST with DMA still off may use the extra
     * time on repeat wake. Keep first wake and awake rollback at 1 s. */
    const unsigned limit=retained_wake ? 1000 : 100;
    unsigned i=0;
    for (;;i++) {
        if (!air72_usb_owner(p,false)) return XHCI_AIR_POST_RESET;
        uint32_t cmd=op_read32(XHCI_OP_USBCMD);
        if (!cmd) break;
        if (cmd==UINT32_MAX) return XHCI_AIR_CMD_ABSENT;
        if (cmd!=XHCI_USBCMD_HCRST) return XHCI_AIR_CMD_CHANGED;
        if (i==limit) return XHCI_AIR_TIMEOUT;
        if (!timer_delay_us(10000)) return XHCI_AIR_POLL_DELAY;
    }
    if (xhci_air72_wake(p)!=XHCI_AIR_MATCH || !air72_legacy_quiet() ||
        op_read32(XHCI_OP_PAGESIZE)!=xhci.page_size) return XHCI_AIR_POST_RESET;
    if (!air72_bindings_clear() || !air72_bindings_clear()) return XHCI_AIR_STALE;
    if (!air72_usb_owner(p,false) || !air72_legacy_quiet()) return XHCI_AIR_POST_RESET;
    if (report) report->waits=i;
    air72_reset_clean=true;
    return XHCI_AIR_RESET_OK;
}

#include "xhci_air72_command.inc"
#include "xhci_resume_input.inc"

/* After actual sleep, a stale slot table and missing link state are
 * expected. Only read MMIO after the platform recovered the exact BAR
 * and left both decode and DMA disabled. Revalidate the register layout
 * before touching any operational register. */
static bool sleep_q35_decode(uint16_t paused) {
    const struct pci_device *p=xhci.pci;
    if(!p || p->bus || p->device!=2 || p->function || p->vendor_id!=0x1b36 || p->device_id!=0x000d ||
       (paused&6)!=2 || (pci_read_config16(p,4)&6) || pci_read_config32(p,0)!=0x000d1b36 ||
       pci_read_config32(p,0x10)!=p->bar[0] || pci_read_config32(p,0x14)!=p->bar[1] ||
       bar_mmio_base(p)!=xhci.mmio_phys)return false;
    pci_write_config16(p,4,paused);
    if(pci_read_config16(p,4)!=paused || !sleep_layout_matches())return false;
    return wait_status_set(XHCI_USBSTS_CNR,false,XHCI_RESET_TIMEOUT) &&
        !op_read32(XHCI_OP_USBCMD) && (op_read32(XHCI_OP_USBSTS)&(0x1f04u|XHCI_USBSTS_HCH))==XHCI_USBSTS_HCH &&
        !(op_read32(XHCI_OP_CONFIG)&255) && !sleep_read_pair(xhci.op_base+XHCI_OP_DCBAAP) &&
        !sleep_read_pair(xhci.rt_base+XHCI_INTR0+XHCI_INTR_ERSTBA);
}

static bool sleep_cycle(struct block_device *parent,void (*while_halted)(void),enum xhci_sleep_mode mode,
                        bool (*suspend)(void)) {
    uint64_t flags=event_irq_save();
    bool ok=false;
    const char *stage="idle";
    struct xhci_device *disk=NULL;
    uint64_t offset=0;
    uint8_t before[512],after[512];
    struct sleep_serial serial;
    bool cold=mode==XHCI_SLEEP_RESET;
    if(cold)mode=xhci.pci && xhci.pci->vendor_id==0x8086 ? XHCI_SLEEP_AIR72 : XHCI_SLEEP_Q35;
    if(!xhci.operational || !sleep_idle(parent))goto done;
    if(suspend && (!cold || mode!=XHCI_SLEEP_Q35 || while_halted))goto done;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++)
        if(xhci.devices[i].present && xhci.devices[i].storage.block==parent)disk=&xhci.devices[i];
    stage="disk";
    if(!disk)goto done;
    offset=port_offset(disk->port_id-1);
    if((disk->speed!=4 && !(mode==XHCI_SLEEP_AIR72 && disk->speed==3)) || !parent->read || parent->block_size!=sizeof(before) ||
       parent->private_data!=&disk->storage || !disk->bulk_ep[0].ring || !disk->bulk_ep[1].ring)goto done;
    uint8_t out=disk->bulk_ep[0].dci,in=disk->bulk_ep[1].dci;
    if(out<2 || out>30 || (out&1) || in<3 || in>31 || !(in&1))goto done;
    bool state=mode!=XHCI_SLEEP_LINK;
    struct sleep_register_image image;
    stage="topology";
    if(!sleep_topology(disk,mode,0))goto done;
    uint16_t pci=pci_read_config16(xhci.pci,4),paused=pci&~4u;
    uint32_t run=op_read32(XHCI_OP_USBCMD),halt=run&~XHCI_USBCMD_RUN;
    stage="running";
    if(pci==UINT16_MAX || (pci&6)!=6 || run!=XHCI_USBCMD_RUN || !sleep_registers(pci,run))goto done;
    /* Bypass the block cache on both sides of the halt. The command ring
     * alone cannot establish that the device accepts bulk traffic. */
    stage="baseline-read";
    if(!parent->read(parent,0,before,sizeof(before)) || !sleep_idle(parent) || !sleep_port_at(disk,0))goto done;
    stage="disk-serial";
    if(cold && (!sleep_read_serial(disk,&serial) || !sleep_idle(parent)))goto done;
    if(suspend || air_arena) {
        stage="disk-identity";
        if(!cold || !sleep_capture_disk(disk,&serial,before))goto done;
        /* An active top case saved its descriptor before class setup. */
        if(air_arena && !air_input.device && !sleep_capture_input())goto done;
    }
    stage="stop-endpoints";
    if(!sleep_stop_endpoint(disk,out) || !sleep_stop_endpoint(disk,in) ||
       !sleep_stop_endpoint(disk,1) || !sleep_idle(parent))goto done;
    if(state)for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        struct xhci_device *d=&xhci.devices[i];
        if(d->present && d!=disk && !sleep_stop_endpoint(d,1))goto done;
    }
    stage="enter-u3";
    if(!sleep_set_link(offset,XHCI_PORTSC_U3,disk->speed) || (state && !sleep_peer_links(disk,XHCI_PORTSC_U3,NULL)))goto done;
    stage="drain";
    if(!submit_command(XHCI_TRB_TYPE_NOOP,0,NULL) || !sleep_idle(parent) ||
       !sleep_topology(disk,mode,XHCI_PORTSC_U3))goto done;
    /* Remain powered throughout the rehearsal. */
    xhci.operational=false;
    stage="halt";
    if(!halt_controller() || !sleep_registers(pci,halt))goto done;
    if(state) {
        stage="capture";
        if(!sleep_capture(&image))goto done;
        stage="save";
        if(!sleep_state_command(XHCI_USBCMD_CSS,pci))goto done;
    }
    stage="master-off";
    pci_write_config16(xhci.pci,4,paused);
    if(!sleep_registers(paused,halt) || !sleep_idle(parent) || !sleep_topology(disk,mode,XHCI_PORTSC_U3))goto done;
    if(state)console_printf("xhci-state: ports=%u stopped=%u saved=1\n",
        xhci.addressed_devices,xhci.addressed_devices+2);
    console_write("xhci-sleep: idle=1 halted=1 master_off=1 stopped=3 u3=1\n");
    if(suspend) {
        offset=0;
        stage="suspend";
        if(!suspend())goto done;
        stage="wake-decode";
        if(!sleep_q35_decode(paused))goto done;
        console_write("q35-s3-usb: decode=1 master_off=1 halted=1 state_lost=1\n");
    } else {
        if(while_halted)while_halted();
        if(xhci.operational) {
            /* A physical wake has already reset the controller. Never
             * replay CSS or touch endpoints from the old generation. */
            stage="wake-handoff";
            struct usb_storage *storage=parent->private_data;
            if(!cold || mode!=XHCI_SLEEP_AIR72 || !air_arena || !storage ||
               !disk->slot_disabled || disk->present || !sleep_idle(parent))goto done;
            disk=NULL;
            for(unsigned i=0;i<XHCI_MAX_DEVICES;i++)
                if(xhci.devices[i].present && &xhci.devices[i].storage==storage)disk=&xhci.devices[i];
            if(!disk || !sleep_air_disk(disk) || !air72_usb_owner(xhci.pci,true))goto done;
            offset=0;
            uint8_t sector[512];
            stage="wake-io";
            if(!parent->read(parent,0,sector,sizeof sector) || !bytes_equal(sector,before,sizeof sector) ||
               !sleep_idle(parent) || !air72_usb_owner(xhci.pci,true) ||
               !air72_bound(pci_read_config16(xhci.pci,4),XHCI_USBCMD_RUN))goto done;
            ok=true;
            goto done;
        }
        stage="held";
        if(!sleep_registers(paused,halt) || !sleep_idle(parent) || !sleep_topology(disk,mode,XHCI_PORTSC_U3))goto done;
    }
    struct xhci_device *retired=NULL;
    const struct xhci_device *offline=NULL;
    if(cold) {
        offset=0; /* No port reads if reset fails to complete. */
        stage=sleep_cold_resume(&disk,pci,&serial,before,suspend!=NULL,&offline);
        if(stage)goto done;
        offset=port_offset(disk->port_id-1);
        goto resumed;
    }
    stage="master-on";
    pci_write_config16(xhci.pci,4,pci);
    if(!sleep_registers(pci,halt))goto done;
    stage="restore";
    if(state && !sleep_restore(&image,pci,mode))goto done;
    stage="restart";
    if(!start_controller() || !sleep_registers(pci,run))goto done;
    stage="completion";
    if(!submit_command(XHCI_TRB_TYPE_NOOP,0,NULL) || !sleep_registers(pci,run) || !sleep_idle(parent))goto done;
    stage="exit-u3";
    if(!sleep_topology(disk,mode,XHCI_PORTSC_U3) || !sleep_set_link(offset,0,disk->speed) ||
       (state && !sleep_peer_links(disk,0,mode==XHCI_SLEEP_AIR72?&retired:NULL)) ||
       !sleep_idle_except(parent,retired) || !sleep_topology_except(disk,mode,0,retired,offline) ||
       !sleep_registers(pci,run))goto done;
    if(mode==XHCI_SLEEP_AIR72)console_printf("xhci-reader: port=14 readdressed=%u\n",(uint64_t)(retired!=NULL));
    db_write32(disk->slot_id,1);
    db_write32(disk->slot_id,out);
    db_write32(disk->slot_id,in);
    xhci.operational=true;
resumed:
    stage="resume-read";
    if(!parent->read(parent,0,after,sizeof(after)))goto done;
    if(offline) {
        stage=sleep_rebuild_links(disk,"read");
        if(stage)goto done;
    }
    stage="resume-topology";
    if(!sleep_idle_except(parent,retired) || !sleep_topology_except(disk,mode,0,retired,offline) ||
       !sleep_registers(pci,run))goto done;
    stage="sector-changed";
    for(unsigned i=0;i<sizeof(before);i++)if(before[i]!=after[i])goto done;
    ok=true;
    if(state)console_printf("xhci-state: restored=%u command_ring=1 resumed=%u\n",
        (uint64_t)(!cold && mode==XHCI_SLEEP_AIR72),xhci.addressed_devices-(retired!=NULL));
    console_write("xhci-sleep: held=1 master_restored=1 running=1 noop=1 u0=1 sector_match=1\n");
done:
    sleep_source.old=NULL;
    if(!ok) {
        if(workspace_only)xhci.operational=false;
        if(offset)console_printf("xhci-sleep: failed=%s disk_port=%u speed=%u disk_portsc=%x\n",stage,
            (uint64_t)disk->port_id,(uint64_t)disk->speed,(uint64_t)op_read32(offset));
        else console_printf("xhci-sleep: failed=%s disk_port=%u speed=%u disk_portsc=unavailable\n",stage,
            (uint64_t)(disk?disk->port_id:0),(uint64_t)(disk?disk->speed:0));
        if(disk && disk->bulk_failed)storage_bulk_diagnostics(disk);
    }
    event_irq_restore(flags);
    return ok;
}

bool xhci_sleep_rehearse(struct block_device *parent,void (*while_halted)(void),enum xhci_sleep_mode mode) {
    return sleep_cycle(parent,while_halted,mode,NULL);
}

bool xhci_sleep_q35(struct block_device *parent,bool (*suspend)(void),struct xhci_sleep_ops ops) {
    if(!suspend || !ops.inspect || !ops.record || sleep_source.ops.inspect)return false;
    sleep_source.ops=ops;
    return sleep_cycle(parent,NULL,XHCI_SLEEP_RESET,suspend);
}

void xhci_init_workspace_only(void) {
    if(xhci_init_attempted)return;
    workspace_only=true;
    xhci_init();
}

void xhci_init(void) {
    /* Live/uncertain DMA and the polling worker retain these records. Boot
     * discovery is one-shot; recovery requires a separate quiescence proof. */
    if(xhci_init_attempted)return;
    xhci_init_attempted=true;
    xhci = (struct xhci_state) { .stage = "find-controller", .handoff = "not-attempted" };
    xhci.pci = find_xhci_controller();
    if (xhci.pci == 0) {
        console_write("xhci: no controller\n");
        return;
    }

    uint16_t command = pci_read_config16(xhci.pci, 0x04);
    command |= 0x0006;
    pci_write_config16(xhci.pci, 0x04, command);

    xhci.stage = "map-mmio";
    xhci.mmio_phys = bar_mmio_base(xhci.pci);
    if (xhci.mmio_phys == 0 || !map_mmio(xhci.mmio_phys)) {
        console_printf("xhci: mmio map failed bar0=%x\n", xhci.mmio_phys);
        return;
    }

    xhci.cap_length = mmio_read8(0x00);
    xhci.hci_version = (uint16_t)(mmio_read32(0x00) >> 16);
    xhci.hcs_params1 = mmio_read32(0x04);
    xhci.hcs_params2 = mmio_read32(0x08);
    xhci.hcs_params3 = mmio_read32(0x0c);
    xhci.hcc_params1 = mmio_read32(0x10);
    xhci.db_off = mmio_read32(0x14) & ~0x3u;
    xhci.rts_off = mmio_read32(0x18) & ~0x1fu;
    xhci.op_base = xhci.cap_length;
    xhci.db_base = xhci.db_off;
    xhci.rt_base = xhci.rts_off;
    xhci.max_slots = xhci.hcs_params1 & 0xff;
    xhci.port_count = (xhci.hcs_params1 >> 24) & 0xff;
    xhci.page_size = op_read32(XHCI_OP_PAGESIZE);
    parse_supported_protocols();
    xhci.present = true;
    xhci.operational = bringup_command_path();
    if (xhci.operational) {
        xhci.stage = "enumeration";
        reset_connected_ports();
        enumerate_connected_ports();
        xhci.stage = "enumeration-complete";
    }
    read_ports();

    console_printf("xhci: bus=%u dev=%u fn=%u vendor=%x device=%x mmio=%x version=%x ports=%u slots=%u op=%s\n",
        (uint64_t)xhci.pci->bus,
        (uint64_t)xhci.pci->device,
        (uint64_t)xhci.pci->function,
        (uint64_t)xhci.pci->vendor_id,
        (uint64_t)xhci.pci->device_id,
        xhci.mmio_phys,
        (uint64_t)xhci.hci_version,
        (uint64_t)xhci.port_count,
        (uint64_t)xhci.max_slots,
        xhci.operational ? "yes" : "no");
}

bool xhci_is_present(void) {
    return xhci.present;
}

/* A Bluetooth mouse or an external keyboard cannot establish that the
 * integrated Pro11,2 top case was configured. Snapshot one slot atomically. */
bool xhci_pro112_trial_input_ready(void) {
    uint64_t flags=event_irq_save();
    bool ready=false;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        const struct xhci_device *d=&xhci.devices[i];
        if(!d->present || d->port_id!=12 || d->parent_slot_id ||
           d->vendor_id!=0x05ac || d->product_id!=0x0262)continue;
        ready=!xhci.stopping && d->addressed && d->configured && !d->removed &&
            !d->retiring && !d->slot_disabled && !d->ep0_quarantined && !d->control_failed &&
            d->hid_keyboard && d->interrupt_dci==7 && d->interrupt_ready && !d->interrupt_failed &&
            d->trackpad.candidate && d->trackpad.ready && d->trackpad.dci==3 &&
            d->trackpad.report_type==2 && trackpad_pointer_enabled && trackpad_gestures;
        break;
    }
    event_irq_restore(flags);
    return ready;
}

#ifdef SRVROS_PRO112_POINTER
#include "../../diagnostics/pro112_ring.inc"
#endif

uint64_t xhci_keyboard_count(void) {
    return xhci.hid_keyboards;
}

uint64_t xhci_mouse_count(void) {
    return xhci.hid_mice;
}

uint64_t xhci_device_count(void) {
    return xhci.addressed_devices;
}

uint64_t xhci_hub_count(void) {
    return xhci.hubs_seen;
}

void xhci_probe_input(uint64_t wait_ticks) {
    uint64_t flags=event_irq_save();
    if(xhci.stopping) {event_irq_restore(flags);return;}
    xhci.diagnostic_users++;event_irq_restore(flags);
    uint64_t start = timer_ticks();
    uint64_t start_tsc = rdtsc();
    uint64_t wait_seconds = (wait_ticks + XHCI_INPUT_PROBE_TICKS_PER_SECOND - 1) /
        XHCI_INPUT_PROBE_TICKS_PER_SECOND;
    if (wait_seconds == 0) {
        wait_seconds = 1;
    }
    uint64_t tsc_wait = wait_seconds * XHCI_INPUT_PROBE_TSC_PER_SECOND;
    uint64_t spins = 0;
    xhci_input_probe_active = true;
    console_printf("input-probe: hold/type keys now wait_ticks=%u seconds=%u start_ticks=%u max_spins=%u\n",
        wait_ticks,
        wait_seconds,
        start,
        XHCI_INPUT_PROBE_SPIN_LIMIT);
    while (!xhci.stopping && timer_ticks() - start < wait_ticks &&
           rdtsc() - start_tsc < tsc_wait &&
           spins < XHCI_INPUT_PROBE_SPIN_LIMIT) {
        if (xhci.operational && (xhci.hid_keyboards != 0 || xhci.hid_mice != 0 || network_count || xhci.hubs_seen)) {
            poll_hid_events_once();
        }
        for (uint64_t i = 0; i < 5000; i++) {
            __asm__ volatile ("pause");
        }
        spins++;
    }
    console_printf("input-probe: done ticks=%u spins=%u ps2_irq=%u ps2_scancodes=%u ps2_last=%x keybuf=%u pushed=%u dropped=%u\n",
        timer_ticks() - start,
        spins,
        keyboard_irq_count(),
        keyboard_scancode_count(),
        keyboard_last_scancode(),
        keyboard_buffered_count(),
        keyboard_pushed_count(),
        keyboard_dropped_count());
    xhci_input_probe_active = false;
    flags=event_irq_save();xhci.diagnostic_users--;event_irq_restore(flags);
}

static void print_input_timing(const char *name,const struct input_timing *s) {
    console_printf("input-timing: %s count=%u mean_us=%u max_us=%u\n",name,
        s->count,s->count?s->total_us/s->count:0,s->max_us);
}

static void print_trackpad_capture(const struct xhci_device *device) {
    const struct xhci_trackpad_endpoint *t=&device->trackpad;
    if (!device->present || !t->candidate) return;
    console_printf("trackpad-capture: slot=%u ready=%u pending=%u dci=%u packet=%u request=%u last=%u cc=%u\n",
        (uint64_t)device->slot_id,(uint64_t)t->ready,(uint64_t)t->pending,(uint64_t)t->dci,
        (uint64_t)t->packet,(uint64_t)apple_trackpad_request_bytes(t->report_type),(uint64_t)t->last_length,(uint64_t)t->last_completion);
    console_printf("trackpad-capture: reports=%u contact_reports=%u button_reports=%u malformed=%u errors=%u\n",
        t->reports,t->contact_reports,t->button_reports,t->malformed,t->errors);
    uint64_t flags=event_irq_save();
    struct input_timing gap=t->contact_gap,rearm=t->rearm_time;
    struct trackpad_tap_rejections rejected=t->pointer.tap_rejections;
    event_irq_restore(flags);
    print_input_timing("contact-dispatch-gap",&gap);
    print_input_timing("dispatch-to-rearm",&rearm);
    console_printf("trackpad-gesture: policy=taps-v3 frames=%u rebases=%u handoffs=%u scroll=%u typing=%u palm=%u cancels=%u tap_primary=%u tap_secondary=%u\n",
        t->drag_frames,t->drag_rebases,t->drag_handoffs,t->scroll_events,t->typing_suppressed,t->palm_suppressed,t->pointer_cancels,t->tap_primary,t->tap_secondary);
    static const char *const reasons[TAP_REJECT_COUNT]={"policy","physical","palm","typing",
        "contacts","clock","duration","lift","join","recontact","movement","short",
        "secondary-off","cancel"};
    for(unsigned i=0;i<TAP_REJECT_COUNT;i++) if(rejected.count[i])
        console_printf("trackpad-tap-reject: reason=%s count=%u two_finger=%u max_age_us=%u max_travel=%u\n",
            reasons[i],rejected.count[i],rejected.two_finger[i],rejected.max_age_us[i],(uint64_t)rejected.max_travel[i]);
    console_printf("trackpad-capture: current contacts=%u button=%u x=%d y=%d origin=%u\n",
        (uint64_t)t->frame.count,(uint64_t)t->frame.button,(int64_t)t->frame.contacts[0].x,
        (int64_t)t->frame.contacts[0].y,(uint64_t)t->frame.contacts[0].origin);
}

void xhci_print_input_summary(void) {
    struct input_timing oldest,latest;mouse_queue_timing(&oldest,&latest);
    print_input_timing("queue-oldest",&oldest);
    print_input_timing("queue-latest",&latest);
    if (!xhci.present) {
        console_write("input-usb: xhci=none\n");
        return;
    }
    console_printf("input-usb: op=%s devices=%u keyboards=%u mice=%u hubs=%u transfers=%u last_cc=%u keybuf=%u pushed=%u dropped=%u\n",
        xhci.operational ? "yes" : "no",
        xhci.addressed_devices,
        xhci.hid_keyboards,
        xhci.hid_mice,
        xhci.hubs_seen,
        xhci.transfer_events,
        xhci.last_completion_code,
        keyboard_buffered_count(),
        keyboard_pushed_count(),
        keyboard_dropped_count());
    for (uint64_t i = 0; i < XHCI_MAX_DEVICES; i++) {
        const struct xhci_device *device = &xhci.devices[i];
        print_trackpad_capture(device);
        if (!device->present || (!device->hid_keyboard && !device->hid_mouse)) {
            continue;
        }
        console_printf("input-usb: dev slot=%u keyboard=%u mouse=%u iface=%u dci=%u pkt=%u pending=%u ok=%u err=%u last_cc=%u rem=%u reports=%u prev=%x %x %x %x %x %x %x %x\n",
            (uint64_t)device->slot_id,
            (uint64_t)device->hid_keyboard,
            (uint64_t)device->hid_mouse,
            (uint64_t)device->interface_number,
            (uint64_t)device->interrupt_dci,
            (uint64_t)device->interrupt_max_packet,
            (uint64_t)device->interrupt_pending,
            device->interrupt_success,
            device->interrupt_errors,
            device->last_interrupt_completion,
            device->last_interrupt_remaining,
            device->hid_reports,
            (uint64_t)device->previous_report[0],
            (uint64_t)device->previous_report[1],
            (uint64_t)device->previous_report[2],
            (uint64_t)device->previous_report[3],
            (uint64_t)device->previous_report[4],
            (uint64_t)device->previous_report[5],
            (uint64_t)device->previous_report[6],
            (uint64_t)device->previous_report[7]);
    }
}

void xhci_print_status(void) {
    if (!xhci.present) {
        console_write("xhci: no controller detected\n");
        return;
    }
    read_ports();

    console_printf("xhci: vendor=%x device=%x bus=%u dev=%u fn=%u irq=%u pin=%u op=%s\n",
        (uint64_t)xhci.pci->vendor_id,
        (uint64_t)xhci.pci->device_id,
        (uint64_t)xhci.pci->bus,
        (uint64_t)xhci.pci->device,
        (uint64_t)xhci.pci->function,
        (uint64_t)xhci.pci->interrupt_line,
        (uint64_t)xhci.pci->interrupt_pin,
        xhci.operational ? "yes" : "no");
    console_printf("xhci: lifecycle=%s owners=%u drained=%u metadata=retained\n",
        xhci.stage?xhci.stage:"none",xhci.sync_users,xhci.stop_events);
    console_printf("xhci: reclaim frames=%u worker_retired=%u poll_owners=%u diagnostics=%u\n",
        xhci.reclaimed_frames,(uint64_t)xhci.worker_retired,xhci.poll_users,xhci.diagnostic_users);
    console_printf("xhci: mmio_phys=%x mmio_virt=%x caplen=%u version=%x pagesize=%x dboff=%x rtsoff=%x\n",
        xhci.mmio_phys,
        xhci.mmio_virt,
        (uint64_t)xhci.cap_length,
        (uint64_t)xhci.hci_version,
        (uint64_t)xhci.page_size,
        (uint64_t)xhci.db_off,
        (uint64_t)xhci.rts_off);
    console_printf("xhci: hcs1=%x hcs2=%x hcs3=%x hcc1=%x slots=%u ports=%u scratchpads=%u protocols=%u\n",
        (uint64_t)xhci.hcs_params1,
        (uint64_t)xhci.hcs_params2,
        (uint64_t)xhci.hcs_params3,
        (uint64_t)xhci.hcc_params1,
        (uint64_t)(xhci.hcs_params1 & 0xff),
        (uint64_t)((xhci.hcs_params1 >> 24) & 0xff),
        (uint64_t)required_scratchpads(xhci.hcs_params2),
        xhci.protocol_count);
    console_printf("xhci: rings dcbaa=%x cr=%x er=%x erst=%x cmd_events=%u noop=%u enable_slot=%u last_cc=%u last_slot=%u cmd_ptr=%x expected=%x mismatches=%u\n",
        xhci.dcbaa_phys,
        xhci.command_ring_phys,
        xhci.event_ring_phys,
        xhci.erst_phys,
        xhci.command_events,
        xhci.noop_completions,
        xhci.enable_slot_completions,
        xhci.last_completion_code,
        xhci.last_slot_id,
        xhci.last_command_pointer,
        xhci.last_expected_command_pointer,
        xhci.command_pointer_mismatches);
    console_printf("xhci: ports_reset=%u ports_enabled=%u\n",
        xhci.ports_reset,
        xhci.ports_enabled);
    console_printf("xhci: usb addressed=%u configured=%u hid_keyboards=%u hid_mice=%u hubs=%u hub_power=%u hub_reset=%u routed=%u unsupported=%u full=%u transfer_events=%u\n",
        xhci.addressed_devices,
        xhci.configured_devices,
        xhci.hid_keyboards,
        xhci.hid_mice,
        xhci.hubs_seen,
        xhci.hub_ports_powered,
        xhci.hub_ports_reset,
        xhci.routed_devices,
        xhci.unsupported_devices,
        xhci.device_record_full,
        xhci.transfer_events);
    uint64_t count = xhci.port_count;
    if (count > XHCI_MAX_PORTS) {
        count = XHCI_MAX_PORTS;
    }
    for (uint64_t i = 0; i < count; i++) {
        uint32_t portsc = xhci.ports[i].portsc;
        console_printf("xhci: port%u sc=%x connected=%u enabled=%u reset=%u power=%u speed=%u pls=%u slot_type=%u proto=%u changes=%x\n",
            i + 1,
            (uint64_t)portsc,
            (uint64_t)(portsc & 1u),
            (uint64_t)((portsc >> 1) & 1u),
            (uint64_t)((portsc >> 4) & 1u),
            (uint64_t)((portsc >> 9) & 1u),
            (uint64_t)((portsc >> 10) & 0xfu),
            (uint64_t)((portsc >> 5) & 0xfu),
            (uint64_t)xhci.ports[i].slot_type,
            (uint64_t)xhci.ports[i].protocol_index,
            (uint64_t)((portsc >> 17) & 0x7fu));
    }
    for (uint64_t i = 0; i < XHCI_MAX_DEVICES; i++) {
        const struct xhci_device *device = &xhci.devices[i];
        if (!device->present) {
            continue;
        }
        if (device->wifi_probe_attempted) {
            console_printf("xhci-wifi: slot=%u identity=%s asic=%x mac=%x quarantined=%u\n",
                (uint64_t)device->slot_id, device->wifi_probe_ok ? "read" : "failed",
                (uint64_t)device->wifi_identity.asic, (uint64_t)device->wifi_identity.mac,
                (uint64_t)device->ep0_quarantined);
            if(device->parent_slot_id)console_printf("xhci-wifi-hub: slot=%u parent=%u port=%u status=%x admitted=%u\n",
                (uint64_t)device->slot_id,(uint64_t)device->parent_slot_id,(uint64_t)device->hub_port_id,
                (uint64_t)device->hub_port_status,(uint64_t)wifi_hub_path_present(device));
        }
        if(device->network) {
            const struct xhci_network *n=device->network;
            console_printf("xhci-network: slot=%u ready=%u link=%s tx=%u rx=%u drops=%u errors=%u notifications=%u queued=%u\n",
                (uint64_t)device->slot_id,(uint64_t)n->ready,n->link.known?(n->link.up?"up":"down"):"unknown",
                n->tx_packets,n->rx_packets,n->drops,n->errors,n->notifications,(uint64_t)n->count);
        }
        if (device->bulk_ep[0].dci) {
            const struct usb_storage *s=&device->storage;
            console_printf("xhci: storage slot=%u stage=%s disk=%s out=%u in=%u packet=%u/%u burst=%u/%u commands=%u errors=%u offline=%u wait_calls=%u wait_us=%u\n",
                (uint64_t)device->slot_id,device->stage,s->block?s->name:"none",
                (uint64_t)device->bulk_ep[0].dci,(uint64_t)device->bulk_ep[1].dci,
                (uint64_t)device->bulk_ep[0].packet,(uint64_t)device->bulk_ep[1].packet,
                (uint64_t)device->bulk_ep[0].burst,(uint64_t)device->bulk_ep[1].burst,
                s->commands,s->errors,(uint64_t)(s->failed || device->bulk_failed),
                device->bulk_wait_calls,device->bulk_wait_us);
        }
        console_printf("xhci: device slot=%u port=%u parent=%u hub_port=%u route=%x slot_type=%u addressed=%u configured=%u class=%x/%x/%x iface=%x/%x/%x vendor=%x product=%x keyboard=%u mouse=%u absolute=%u dci=%u control=%u intr=%u reports=%u mouse_reports=%u\n",
            (uint64_t)device->slot_id,
            (uint64_t)device->port_id,
            (uint64_t)device->parent_slot_id,
            (uint64_t)device->hub_port_id,
            (uint64_t)device->route_string,
            (uint64_t)device->slot_type,
            (uint64_t)device->addressed,
            (uint64_t)device->configured,
            (uint64_t)device->device_class,
            (uint64_t)device->device_subclass,
            (uint64_t)device->device_protocol,
            (uint64_t)device->first_interface_class,
            (uint64_t)device->first_interface_subclass,
            (uint64_t)device->first_interface_protocol,
            (uint64_t)device->vendor_id,
            (uint64_t)device->product_id,
            (uint64_t)device->hid_keyboard,
            (uint64_t)device->hid_mouse,
            (uint64_t)device->hid_absolute_pointer,
            (uint64_t)device->interrupt_dci,
            device->control_success,
            device->interrupt_success,
            device->hid_reports,
            device->mouse_reports);
        print_trackpad_capture(device);
    }
}

void xhci_print_boot_diagnostic(void) {
    console_write("USB INPUT DIAGNOSTIC - photograph this screen if keys do not work\n");
    console_printf("stage=%s handoff=%s operational=%s\n",
        xhci.stage != 0 ? xhci.stage : "none",
        xhci.handoff != 0 ? xhci.handoff : "none", xhci.operational ? "yes" : "no");
    if (!xhci.present) {
        return;
    }
    console_printf("scratch=%u/%u noop=%u addressed=%u keyboards=%u last_cc=%u\n",
        (uint64_t)xhci.scratchpads_allocated, (uint64_t)required_scratchpads(xhci.hcs_params2),
        xhci.noop_completions, xhci.addressed_devices, xhci.hid_keyboards, xhci.last_completion_code);
    uint64_t count = xhci.port_count < XHCI_MAX_PORTS ? xhci.port_count : XHCI_MAX_PORTS;
    for (uint64_t i = 0; i < count; i++) {
        uint32_t state = op_read32(port_offset(i));
        if ((state & XHCI_PORTSC_CCS) != 0 || i == 4) {
            const struct xhci_port_state *p = &xhci.ports[i];
            console_printf("port %u: c=%u e=%u speed=%u reset=%s attempts=%u\n",
                i + 1, (uint64_t)(state & XHCI_PORTSC_CCS),
                (uint64_t)((state & XHCI_PORTSC_PED) != 0), (uint64_t)port_speed(state),
                p->reset_result != 0 ? p->reset_result : "not-run", (uint64_t)p->reset_attempts);
            console_printf("  initial=%x reset-end=%x now=%x\n",
                (uint64_t)p->initial_portsc, (uint64_t)p->reset_portsc, (uint64_t)state);
        }
    }
    for (uint64_t i = 0; i < XHCI_MAX_DEVICES; i++) {
        const struct xhci_device *d = &xhci.devices[i];
        if (!d->present) continue;
        console_printf("device port=%u slot=%u id=%x:%x\n", (uint64_t)d->port_id,
            (uint64_t)d->slot_id, (uint64_t)d->vendor_id, (uint64_t)d->product_id);
        console_printf("  stage=%s iface=%u dci=%u packet=%u\n",
            d->stage != 0 ? d->stage : "none", (uint64_t)d->interface_number,
            (uint64_t)d->interrupt_dci, (uint64_t)d->interrupt_max_packet);
        console_printf("  polls=%u reports=%u errors=%u\n",
            d->interrupt_success, d->hid_reports, d->interrupt_errors);
    }
    console_write("Match vendor/product, port, interface and endpoint against this machine's captured descriptors.\n");
}


static bool wifi_desktop5_driver_bound(const struct xhci_device *d);

int64_t xhci_device_snapshot(uint64_t index,struct srv_device_info *out) {
    if(!out) return -1;
    uint64_t flags=event_irq_save();
    for(uint64_t i=index;i<XHCI_MAX_DEVICES;i++) {
        const struct xhci_device *d=&xhci.devices[i];
        if(!d->present || d->wifi_replaced) continue;
        unsigned bound=SRV_DEVICE_PRESENT;
        if(d->configured) bound|=SRV_DEVICE_CONFIGURED;
        if(d->interrupt_ready && d->hid_keyboard) bound|=SRV_DEVICE_KEYBOARD;
        if(d->interrupt_ready && d->hid_mouse) bound|=SRV_DEVICE_POINTER;
        if(d->trackpad.ready) bound|=SRV_DEVICE_TRACKPAD;
        if(d->storage.block) bound|=SRV_DEVICE_STORAGE;
        if(d->hub_ports) bound|=SRV_DEVICE_HUB;
        if(d->network && d->network->ready) bound|=SRV_DEVICE_NETWORK;
        if(wifi_desktop5_driver_bound(d)) bound|=SRV_DEVICE_WIFI;
#if BU_DESKTOP_SUPPORT
        if(bu_desktop_driver_bound(d)) bound|=SRV_DEVICE_WIFI;
#endif
#if RTL_CU_DESKTOP_SUPPORT
        if(rtl_cu_desktop_driver_bound(d)) bound|=SRV_DEVICE_WIFI;
#endif
        if(d->ep0_quarantined || d->removed || d->control_failed || d->interrupt_failed || d->storage.failed || d->bulk_failed || (d->network && d->network->failed)) bound|=SRV_DEVICE_FAILED;
        *out=(struct srv_device_info){.version=SRV_DEVICE_VERSION,.size=sizeof(*out),.bus_kind=SRV_DEVICE_USB,
            .index=i,.vendor_id=d->vendor_id,.product_id=d->product_id,.revision=d->device_bcd,
            .class_code=d->device_class?d->device_class:d->first_interface_class,
            .subclass=d->device_class?d->device_subclass:d->first_interface_subclass,
            .protocol=d->device_class?d->device_protocol:d->first_interface_protocol,
            .device=d->slot_id,.port=d->port_id,.parent=d->parent_slot_id,.function=d->hub_port_id,.flags=bound,
            .reports=d->hid_reports+d->mouse_reports+d->trackpad.reports+(d->network?d->network->rx_packets:0),
            .errors=d->interrupt_errors+d->trackpad.errors+d->storage.errors+(d->network?d->network->errors:0)};
        event_irq_restore(flags);return (int64_t)i+1;
    }
    event_irq_restore(flags);return 0;
}

#include "xhci_wifi_firmware.inc"
static bool wifi_scan_diagnosis_requested;
#define SRVROS_XHCI_FULL_DRIVER
#include <srvros/xhci_wifi_radio_bank.h>
#include "xhci_wifi_mcu.inc"

#include "xhci_wifi_fence5.inc"
#include "xhci_wifi_nop5.inc"

#include "xhci_wifi_stream5.inc"

#include "pro121_dma_audit.h"
/* Mirror the boot controller's retained allocation fields, including
 * retired transfer rings. Never walk transfer descriptors or device links. */
bool pro121_xhci_pages(pro121_dma_visit visit) {
    uint64_t flags=event_irq_save();
    bool ok=visit && xhci.operational && xhci.controller_owned && !xhci.stopping &&
        !xhci.stopped && xhci.pci && xhci.pci->vendor_id==0x8086 && xhci.pci->device_id==0x9cb1 &&
        !xhci.pci->bus && xhci.pci->device==20 && !xhci.pci->function &&
        xhci.scratchpad_count==16 && xhci.scratchpads_allocated==16 && xhci.scratchpad_array_pages==1 &&
        visit(xhci.dcbaa_phys,1) && visit(xhci.command_ring_phys,1) &&
        visit(xhci.event_ring_phys,1) && visit(xhci.erst_phys,1) && visit(xhci.scratchpad_array_phys,1);
    if(ok) {
        const volatile uint64_t *array=pmm_phys_to_virt(xhci.scratchpad_array_phys);
        ok=array!=NULL;
        for(unsigned i=0;ok && i<16;i++) ok=visit(array[i],1);
    }
    for(unsigned i=0;ok && i<XHCI_MAX_DEVICES;i++) {
        const struct xhci_device *d=&xhci.devices[i];
        if(d->network || d->firmware.attempted) {ok=false;break;}
        const uint64_t pages[]={
            d->input_context_phys,d->output_context_phys,d->ep0_ring_phys,d->descriptor_buffer_phys,
            d->retired_ep0_ring_phys,d->retired_interrupt_ring_phys,d->interrupt_ring_phys,
            d->interrupt_buffer_phys,d->bulk_buffer_phys,d->bulk_ep[0].ring_phys,d->bulk_ep[1].ring_phys,
            d->trackpad.ring_phys,d->trackpad.buffer_phys
        };
        for(unsigned j=0;ok && j<sizeof pages/sizeof pages[0];j++)
            if(pages[j]) ok=visit(pages[j],1);
    }
    event_irq_restore(flags);
    return ok;
}
#include "xhci_hotplug.inc"

#if defined(SRVROS_AIR62_PRESENT) || defined(SRVROS_AIR71_INPUT) || defined(SRVROS_AIR72_INPUT)
#include "../../diagnostics/air62_input.inc"
#endif
