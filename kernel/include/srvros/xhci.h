#ifndef SRVROS_XHCI_H
#define SRVROS_XHCI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <srvros/apple_trackpad.h>

/* Enable before xhci_init; single root high-speed UVC1.1 MJPEG bulk camera.
 * Capture retires the entire camera slot and retains its DMA. HELD means
 * retirement failed; do not reclaim or assume that DMA stopped. */
enum xhci_uvc_status { XHCI_UVC_ABSENT, XHCI_UVC_READY, XHCI_UVC_AMBIGUOUS, XHCI_UVC_FINISHED, XHCI_UVC_HELD };
bool xhci_uvc_probe_enable(void);
enum xhci_uvc_status xhci_uvc_status(void);
bool xhci_uvc_capture_once(uint8_t *frame,size_t capacity,unsigned max_payloads,size_t *actual);

struct srv_device_info;
int64_t xhci_device_snapshot(uint64_t index,struct srv_device_info *out);

#define XHCI_TRACKPAD_SAMPLES 5
struct xhci_trackpad_sample {
    uint32_t length;
    uint8_t data[APPLE_TRACKPAD_TYPE4_MAX];
};
struct xhci_trackpad_capture {
    bool found, ready, pending, pointer_enabled, gestures_enabled;
    uint64_t vertical_commits, tap_pending_frames, typing_two_frames;
    uint64_t scroll_positive, scroll_negative, secondary_presses;
    uint64_t scroll_events, typing_suppressed, palm_suppressed;
    uint64_t drag_frames, drag_rebases, drag_handoffs, tap_primary, tap_secondary;
    uint64_t pointer_queue_overflows, pointer_motion, pointer_events, pointer_buttons, pointer_cancels, held_motion;
    uint8_t slot, report_type;
    uint16_t vendor_id, product_id, device_bcd;
    uint32_t last_length, completion, max_contacts, max_touch_major, max_touch_minor;
    uint64_t reports, contact_reports, button_reports, lifts, malformed, errors, keyboard_reports;
    /* First frame, first touch, first multiple-touch, first button, first malformed. */
    struct xhci_trackpad_sample samples[XHCI_TRACKPAD_SAMPLES];
};
void xhci_trackpad_snapshot(struct xhci_trackpad_capture *out);
void xhci_trackpad_reset_capture(void);

bool xhci_wifi_identity_ready(void);
bool xhci_wifi_home_ready(void);
bool xhci_wifi_home_firmware(const uint8_t *image,uint64_t size);
bool xhci_wifi_home_replug(void *context,bool (*begin)(void *),bool (*running)(void *),
                           bool (*checkpoint)(void),void (*prompt)(void),const uint8_t pmk[32]);
bool xhci_wifi_home_run(void *context,bool (*begin)(void *),bool (*running)(void *),
                        bool (*checkpoint)(void),void (*prompt)(void),const uint8_t pmk[32]);
bool xhci_rtl8188cu_capture_identity(void);
bool xhci_rtl8822bu_capture_identity(void);
bool xhci_rtl8822bu_capture_firmware(const uint8_t *image,uint64_t size,bool *return_safe);
bool xhci_rtl8822bu_capture_board(const uint8_t *image,uint64_t size,bool *return_safe);
bool xhci_rtl8822bu_capture_phy(const uint8_t *image,uint64_t size,const uint8_t *phy,uint64_t phy_size,bool *return_safe);
bool xhci_rtl8822bu_capture_passive(const uint8_t *image,uint64_t size,const uint8_t *phy,uint64_t phy_size,bool *return_safe);
bool xhci_rtl8822bu_capture_wpa2(const uint8_t *image,uint64_t size,const uint8_t *phy,uint64_t phy_size,
                                const uint8_t *record,uint64_t record_size,bool *return_safe);
bool xhci_rtl8822bu_run_desktop(const uint8_t *image,uint64_t size,const uint8_t *phy,uint64_t phy_size,
    const uint8_t *record,uint64_t record_size,void *context,bool (*begin)(void *),bool (*running)(void *),
    bool replug,bool (*check_replug)(void),bool *return_safe);
bool xhci_rtl8188cu_capture_firmware(const uint8_t *image,uint64_t size);
bool xhci_rtl8188cu_capture_passive(const uint8_t *image,uint64_t image_size,
                                    const uint8_t *profile,uint64_t profile_size);
bool xhci_rtl8188cu_capture_ip(const uint8_t *image,uint64_t image_size,
    const uint8_t *profile,uint64_t profile_size,const uint8_t *credential,uint64_t credential_size);
bool xhci_rtl8188cu_run_desktop(const uint8_t *image,uint64_t image_size,
    const uint8_t *profile,uint64_t profile_size,const uint8_t *credential,uint64_t credential_size,
    void *context,bool (*begin)(void *),bool (*running)(void *));
bool xhci_rtl8188cu_desktop_return_safe(void);
bool xhci_rtl8188cu_capture_wpa2(const uint8_t *image,uint64_t image_size,
                                const uint8_t *profile,uint64_t profile_size,
                                const uint8_t *credential,uint64_t credential_size);
/* Call only in the explicit capture after logging and timer initialization. */
bool xhci_wifi_capture_calibration(void);
void xhci_set_wifi_probe_enabled(bool enabled);
void xhci_set_wifi_firmware_enabled(bool enabled);
void xhci_set_wifi_mac_startup(bool enabled);
bool xhci_wifi_capture_firmware(const uint8_t *image, uint64_t size);
/* One-shot read-only MCU transport diagnostic after successful firmware capture.
 * Success validates the captured identity-read reply and disabled MAC only;
 * it does not validate other MCU operations or RF functionality. */
bool xhci_wifi_capture_mcu(void);
/* Opt-in MAC/BBP reset followed by strict MCU identity-read capture. */
bool xhci_wifi_capture_radio_reset(void);
bool xhci_wifi_capture_write_probe(void);
bool xhci_wifi_capture_pair_probe(void);
bool xhci_wifi_capture_timing_probe(void);
bool xhci_wifi_capture_mac_basics(void);
bool xhci_wifi_capture_mac_format(void);
bool xhci_wifi_capture_bbp_ready(void);
bool xhci_wifi_capture_bbp_core(void);
bool xhci_wifi_capture_bbp_front(void);
bool xhci_wifi_capture_bbp_agc(void);
bool xhci_wifi_capture_bbp_batch(void);
bool xhci_wifi_capture_compact(void);
bool xhci_wifi_capture_agc_more(void);
bool xhci_wifi_capture_agc_next(void);
bool xhci_wifi_capture_agc_tail(void);
bool xhci_wifi_capture_rxc_start(void);
bool xhci_wifi_capture_rxc_tail(void);
bool xhci_wifi_capture_txbe_start(void);
bool xhci_wifi_capture_txbe_next(void);
bool xhci_wifi_capture_txbe_observe(void);
bool xhci_wifi_capture_txbe_first(void);
bool xhci_wifi_capture_txbe_second(void);
bool xhci_wifi_capture_txbe_access(void);
bool xhci_wifi_capture_txbe_direct(void);
bool xhci_wifi_capture_clock(void);
bool xhci_wifi_capture_clock_direct(void);
bool xhci_wifi_capture_clock_pair(void);
bool xhci_wifi_capture_bbp_table(void);
bool xhci_wifi_capture_mac_snapshot(void);
bool xhci_wifi_capture_mac_raw(void);
bool xhci_wifi_capture_mac_route(void);
bool xhci_wifi_capture_mac_policy(void);
bool xhci_wifi_capture_mac_policy_observe(void);
bool xhci_wifi_capture_mac_policy_validate(void);
bool xhci_wifi_capture_mac_protect(void);
bool xhci_wifi_capture_mac_contention(void);
bool xhci_wifi_capture_mac_txsw(void);
bool xhci_wifi_capture_mac_beacon(void);
bool xhci_wifi_capture_mac_vht(void);
bool xhci_wifi_capture_mac_buffer(void);
bool xhci_wifi_capture_mac_fce(void);
bool xhci_wifi_capture_mac_fce_validate(void);
bool xhci_wifi_capture_mac_ampdu(void);
bool xhci_wifi_capture_bbp_after_mac(void);
bool xhci_wifi_capture_bbp_switch(void);
bool xhci_wifi_capture_dcoc(void);
bool xhci_wifi_capture_skey(void);
bool xhci_wifi_capture_wcid(void);
bool xhci_wifi_capture_mac_tail(void);
bool xhci_wifi_capture_mac_fixed(void);
bool xhci_wifi_capture_efuse_map(void);
bool xhci_wifi_capture_mac_address(void);
bool xhci_wifi_capture_mac_address_validate(void);
bool xhci_wifi_capture_mac_board(void);
bool xhci_wifi_capture_ant_snapshot(void);
bool xhci_wifi_capture_ant_init(void);
bool xhci_wifi_capture_rf_probe(void);
bool xhci_wifi_capture_rf_central(void);
bool xhci_wifi_capture_rf_six(void);
bool xhci_wifi_capture_rf_csr(void);
bool xhci_wifi_capture_rf_write(void);
bool xhci_wifi_capture_rf_state(void);
bool xhci_wifi_capture_rf_table(void);
bool xhci_wifi_capture_rf_bank5(void);
bool xhci_wifi_capture_rf_bank6(void);
bool xhci_wifi_capture_rf_vga(void);
bool xhci_wifi_capture_5ghz_prereq(void);
bool xhci_wifi_capture_5ghz_band(void);
bool xhci_wifi_capture_5ghz_channel(void);
bool xhci_wifi_capture_a20_inventory(void);
bool xhci_wifi_capture_a20_cycle(void);
bool xhci_wifi_capture_frontend(void);
bool xhci_wifi_capture_pa5_cycle(void);
bool xhci_wifi_capture_bbp5_cycle(void);
bool xhci_wifi_capture_held_channel(void);
bool xhci_wifi_capture_trim5_channel(void);
bool xhci_wifi_capture_channel_vco5(void);
/* Explicit stack-regression option; allocates retained cleanup RX before MAC entry. */
bool xhci_wifi_cal5_cleanup_enable(void);
bool xhci_wifi_cal5_prime_enable(void);
bool xhci_wifi_cal5_survey_enable(void);
/* Explicit first-AUTH observation; no ordinary startup enablement. */
bool xhci_wifi_join5_radio_enable(void);
bool xhci_wifi_capture_cal5(void);
bool xhci_wifi_capture_early5(void);
bool xhci_wifi_capture_rx_compare5_early(void);
bool xhci_wifi_capture_rx_compare5_late(void);
bool xhci_wifi_capture_discovery5(void);
bool xhci_wifi_capture_power5(void);
bool xhci_wifi_capture_handoff5(void);
bool xhci_wifi_capture_peer5(void);
bool xhci_wifi_capture_tx5(void);
bool xhci_wifi_capture_join5(void);
bool xhci_wifi_capture_eapol5(void);
bool xhci_wifi_capture_wpa5(void);
bool xhci_wifi_capture_data5(void);
bool xhci_wifi_capture_provider5(void);
bool xhci_wifi_capture_reuse5(void);
bool xhci_wifi_capture_nop5(void);
bool xhci_wifi_capture_stream5(void);
bool xhci_wifi_capture_stream5_dhcp(void);
/* Explicit software-qualified provider binding;not an ordinary boot profile.
 * Caller registers no other selected stack first and supplies a bounded
 * production exercise inside the original secured window. Callback must return
 * with queue/TX idle;all key/hardware/parent/ledger proof precedes detach. */
struct mt76_net5;
bool xhci_wifi_capture_stack5(bool (*exercise)(void *,struct mt76_net5 *),void *context);
/* Explicit Event Data transport with the same bounded workload contract. */
bool xhci_wifi_capture_stack5_paired(bool (*exercise)(void *,struct mt76_net5 *),void *context);
/* Runs one explicit desktop connection on the verified 5 GHz peer. The
 * caller starts the desktop via begin and reports its lifetime via running.
 * A returned success proves the desktop connection and its complete close. */
bool xhci_wifi_capture_desktop5(void *context,bool (*begin)(void *),bool (*running)(void *));
bool xhci_wifi_capture_desktop_reconnect5(void *context,bool (*begin)(void *),bool (*running)(void *));
bool xhci_wifi_capture_desktop_reattach5(void *context,bool (*begin)(void *),bool (*running)(void *));
bool xhci_wifi_capture_desktop_replug5(void *context,bool (*begin)(void *),bool (*running)(void *),
                                      bool (*checkpoint)(void));
bool xhci_wifi_capture_desktop_active_remove5(void *context,bool (*begin)(void *),bool (*running)(void *));
bool xhci_wifi_desktop5_return_safe(void);
void xhci_wifi_desktop5_print_hold(void);
/* Explicit v137 production DHCP/DNS/64 exact ICMP workload and saved receipts. */
bool xhci_wifi_capture_stack5_probe(void);
/* Explicit two fresh native connection lifetimes under one adapter parent. */
bool xhci_wifi_capture_reconnect5_probe(void);
/* Explicit v139: prepare before RF/key/provider ownership; finish retires an
 * unrun child/worker before any disk save. Uncertain callback never returns to
 * legacy unconditional key erasure. Native source/IO are retained statically. */
bool xhci_wifi_http_reconnect5_prepare(void);
bool xhci_wifi_capture_http_reconnect5(void);
bool xhci_wifi_http_reconnect5_finish_capture(bool parent_complete);
bool xhci_wifi_http5_prepare(void);
bool xhci_wifi_capture_http5(void);
bool xhci_wifi_http5_finish_capture(bool parent_complete);
bool xhci_wifi_capture_vco5(void);
bool xhci_wifi_capture_dac5(void);
bool xhci_wifi_capture_rf_g20(void);
bool xhci_wifi_capture_rf_trim(void);
bool xhci_wifi_capture_rf_cal(void);
bool xhci_wifi_capture_rf_wait(void);
bool xhci_wifi_capture_path(void);
bool xhci_wifi_capture_channel_state(void);
bool xhci_wifi_capture_channel_observe(void);
bool xhci_wifi_capture_vco_ready(void);
bool xhci_wifi_capture_usb_cycle(void);
bool xhci_wifi_capture_bw_observe(void);
bool xhci_wifi_capture_bbp20(void);
bool xhci_wifi_capture_channel_probe(void);
bool xhci_wifi_capture_band2g(void);
bool xhci_wifi_capture_synth1(void);
bool xhci_wifi_capture_post(void);
bool xhci_wifi_capture_gain(void);
bool xhci_wifi_capture_channel_bbp(void);
bool xhci_wifi_capture_post_vco(void);
bool xhci_wifi_capture_agc_state(void);
bool xhci_wifi_capture_rx_lifecycle(void);
bool xhci_wifi_capture_mac_cycle(void);
bool xhci_wifi_capture_cal_probe(void);
bool xhci_wifi_capture_poweron(void);
bool xhci_wifi_capture_passive(void);
bool xhci_wifi_capture_window(void);
bool xhci_wifi_capture_window_long(void);
bool xhci_wifi_capture_discovery(void);
bool xhci_wifi_capture_channel_preview(void);
bool xhci_wifi_capture_channel_tune(void);
bool xhci_wifi_capture_channel_receive(void);
bool xhci_wifi_capture_scan(void);
bool xhci_wifi_capture_scan_retry(void);
bool xhci_wifi_capture_scan_batch(void);
bool xhci_wifi_capture_scan_channel_diagnosis(void);
/* Diagnostic-only: IRQ-masked I/O owner, no outstanding/failed bulk DMA.
 * Select 0 (poll), 4000 or 20000 us; restore previous after the capture. */
bool xhci_storage_wait_policy(uint64_t poll_us,uint64_t *previous);
void xhci_set_network_enabled(bool enabled);
void xhci_set_storage_writable(bool writable);
void xhci_set_trackpad_capture(bool enabled);
void xhci_set_trackpad_pointer(bool enabled);
void xhci_set_vertical_study(bool enabled);
void xhci_set_trackpad_gestures(bool enabled);
/* Exclusive boot-owner entry: repeated calls preserve existing DMA records. */
void xhci_init(void);
/* Boot-only, direct USB storage. Caller owns the unmounted workspace,
 * with writes revoked, on CPU0. A failed rehearsal forbids reopening. */
struct block_device;
void xhci_init_workspace_only(void);
enum xhci_sleep_mode { XHCI_SLEEP_LINK, XHCI_SLEEP_AIR72, XHCI_SLEEP_Q35, XHCI_SLEEP_RESET };
/* Synchronous read-only inspection while the hot-plug worker is offline. */
struct xhci_sleep_ops {
    bool (*inspect)(struct block_device *);
    bool (*record)(struct block_device *);
};
/* Disposable Q35 guest. The callback must complete a vector wake and
 * recover the PCI BAR with memory decoding and bus mastering still off. */
bool xhci_sleep_q35(struct block_device *parent, bool (*suspend)(void), struct xhci_sleep_ops ops);
struct pci_device;
/* Air S3 terminal pilot. Only MATCH admits a legacy handoff and
 * halted reset. No outcome authorizes transfers or restoring DMA. */
enum xhci_air72_result {
    XHCI_AIR_OWNER, XHCI_AIR_ABSENT, XHCI_AIR_HEADER, XHCI_AIR_NOT_READY,
    XHCI_AIR_COMMAND, XHCI_AIR_STATUS, XHCI_AIR_LATENCY, XHCI_AIR_CHANGED, XHCI_AIR_MATCH
};
/* One fresh keyboard after the verified workspace handoff. Air7,2
 * requires its original combined keyboard and trackpad on port 5. */
bool xhci_resume_input(void);
/* The caller pins the recovered Home mount while attaching the top case. */
/* Single attended Air transition. The caller pins the mounted workspace
 * during attachment and freezes Home before retiring the poll worker. */
bool xhci_air72_start_input(void);
bool xhci_air72_park_input(void);
bool xhci_resume_home_input(struct block_device *mounted_parent);
bool xhci_air72_baseline(void);
enum xhci_air72_result xhci_air72_wake(const struct pci_device *device);
enum xhci_air72_reset_result {
    XHCI_AIR_RESET_REFUSED, XHCI_AIR_LEGACY, XHCI_AIR_BIOS, XHCI_AIR_SMI,
    XHCI_AIR_TIMEOUT, XHCI_AIR_POST_RESET, XHCI_AIR_STALE, XHCI_AIR_RESET_OK,
    XHCI_AIR_QUIET_DELAY, XHCI_AIR_POLL_DELAY, XHCI_AIR_CMD_ABSENT, XHCI_AIR_CMD_CHANGED
};
/* Two reads before the one HCRST. Only successful resets publish waits
 * in 10 ms units, excluding the initial quiet time. Awake rollback uses
 * no report and never participates in a firmware-wake comparison. */
struct xhci_air72_reset_report {
    unsigned waits;
    uint32_t power,reader;
    bool stable;
};
enum xhci_air72_reset_result xhci_air72_reset(const struct pci_device *device,
                                             bool retained_wake, struct xhci_air72_reset_report *report);
bool xhci_air72_reserve(struct xhci_sleep_ops ops);
enum xhci_air72_command_result {
    XHCI_AIR_BIND, XHCI_AIR_RUN, XHCI_AIR_COMPLETION, XHCI_AIR_STOP, XHCI_AIR_DONE,
    XHCI_AIR_LINK, XHCI_AIR_DESCRIPTOR, XHCI_AIR_SERIAL, XHCI_AIR_ENDPOINTS,
    XHCI_AIR_MEDIA, XHCI_AIR_FINAL, XHCI_AIR_WORKSPACE, XHCI_AIR_RECEIPT
};
enum xhci_air72_command_result xhci_air72_command(const struct pci_device *device, bool (*dma_ready)(void));
bool xhci_sleep_rehearse(struct block_device *parent, void (*while_halted)(void), enum xhci_sleep_mode mode);
bool xhci_hotplug_start(void);
bool xhci_hotplug_finish(void);
/* Terminal CPU0/kernel-CR3 shutdown. Blocks admission immediately; retry false
 * after synchronous callers/provider callbacks unwind or unproven hardware halt.
 * True verifies R/S clear, halted controller and drained software event ring.
 * No reset/restart or DMA/record free: block/worker/diagnostic references remain. */
bool xhci_stop(void);
/* Explicit subtree retirement: close admission, retire providers, disable children
 * before their parent, at most one command per call. Retry false for progress,
 * active owners or unproven commands.
 * True retains all DMA/identity tombstones; no slot reuse or re-enumeration. */
bool xhci_retire_slot(uint8_t slot);
/* One explicit EP0 protocol-STALL recovery per slot: verified reset/fresh
 * dequeue, with leased single-TT control cleanup where needed. No storage revival. */
bool xhci_recover_control(uint8_t slot);
/* Shared endpoint recovery entry; currently EP0 and HID STALL only.
 * Non-control recovery clears the device halt before fresh dequeue publication. */
bool xhci_recover_endpoint(uint8_t slot,uint8_t dci);
bool xhci_test_endpoint_recovery(uint8_t slot);
/* Explicit diagnostic: induce protocol STALL on a HID slot and verify recovery. */
bool xhci_test_control_recovery(uint8_t slot);
/* Terminal DMA reclaim after stop, storage/worker/diagnostic reference drain
 * and PCI bus-master disable readback. At most 16 frames per call; retry false
 * for pending owners, unproven hardware or progress. Metadata stays offline and
 * stable; no record, MMIO mapping, block descriptor or network metadata free. */
bool xhci_reclaim(void);
bool xhci_is_present(void);
uint64_t xhci_keyboard_count(void);
uint64_t xhci_mouse_count(void);
uint64_t xhci_device_count(void);
uint64_t xhci_hub_count(void);
void xhci_probe_input(uint64_t wait_ticks);
void xhci_pro121_poll_audit(bool start);
void xhci_print_input_summary(void);
void xhci_print_status(void);
void xhci_print_boot_diagnostic(void);

#endif
