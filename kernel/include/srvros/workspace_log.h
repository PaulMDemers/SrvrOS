#ifndef SRVROS_WORKSPACE_LOG_H
#define SRVROS_WORKSPACE_LOG_H
#include <stdbool.h>
#include <stdint.h>
bool workspace_log_start(void);
bool workspace_log_start_pro121_events(void);
/* Only routine background snapshots can wait. The predicate has static
 * lifetime, reads cached state and must never block or initiate I/O. */
bool workspace_log_start_home(bool (*recent_frame)(void));
/* Rolling desktop history. Coalesce due saves until presentation is idle. */
bool workspace_log_start_present_home(bool (*recent_frame)(void));
/* Timed diagnostics still force a checkpoint after four seconds. */
bool workspace_log_start_present_capture(bool (*recent_frame)(void));
/* Firmware bring-up only: retain a larger startup proof. Refuse lost prefix. */
bool workspace_log_start_capture(void);
/* Explicit full RF-table receipt capture, 256KiB; same lost-prefix refusal. */
bool workspace_log_start_large_capture(void);
/* Explicit larger RF prerequisite profile only; retain the full startup prefix. */
bool workspace_log_start_full_capture(void);
bool workspace_log_start_sound_trial(void);
bool workspace_log_start_extended_capture(void);
/* Boot and exit snapshots only, without launching a periodic writer. */
bool workspace_log_start_pro112_home(void);
bool workspace_log_start_radio_capture(void);
/* Separate fixed capture for all calibration cleanup rounds; ordinary limits unchanged. */
bool workspace_log_start_cal5_capture(void);
/* Wi-Fi attended profile only: quiesce extended capture, persist its complete
 * prefix in wifi-scan.log, then resume bounded rolling desktop tail in the same
 * directory. Failed quiescence retains ownership; no GUI may start on failure. */
bool workspace_log_begin_wifi_desktop(void);
/* Explicit isolated Wi-Fi capture only: bounded writer drain and boundary save,
 * retain the complete RAM prefix without periodic I/O until desktop handoff or
 * final stop. A generic pause does not grant this handoff ownership. */
bool workspace_log_begin_wifi_capture(void);
/* Explicit desktop diagnostic: retain at most32 periodic snapshots, never wrap. */
bool workspace_log_start_checkpoints(void);
/* Explicit diagnostic only; pauses logging and uses a fresh session file. */
bool workspace_storage_wait_capture(void);
struct block_device;
/* Quiesced one-shot S3 report. The source is the current boot session,
 * or the existing checkpoint on the disposable Q35 fixture. */
bool workspace_log_s3_prepare(bool fixture);
bool workspace_log_s3_check(struct block_device *parent);
uint64_t workspace_log_s3_save(struct block_device *parent);
/* Ordered, immutable continuations of the verified wake receipt. */
enum workspace_s3_stage { S3_WORKSPACE_RETURN, S3_WORKSPACE_PCI, S3_WORKSPACE_PANEL, S3_WORKSPACE_INPUT,
                          S3_WORKSPACE_SERVICES, S3_WORKSPACE_LINK };
bool workspace_log_s3_checkpoint(enum workspace_s3_stage stage);
bool workspace_log_stop(void);
/* Stop periodic admission and wait at most timeout_ms for its current write.
 * False retains the write and its resources; caller must keep the mount held.
 * Does not write exit.log. Call stop only after successful quiescence. */
bool workspace_log_quiesce(uint64_t timeout_ms);
bool workspace_log_active(void);
/* Drain the logger and persist a nonfinal checkpoint; stop can save exit.log
 * in the same directory after a later remount. */
bool workspace_log_pause(void);
bool workspace_log_connected_home(void);
bool workspace_log_wifi_replug_checkpoint(void);
/* Isolated capture only: caller first quiesces the periodic logger. */
const char *workspace_log_directory(void);
bool workspace_log_ecam_snapshot(void);
bool workspace_log_window_snapshot(void);
/* Paused Intel park capture only, after the probe has returned. */
bool workspace_log_park_timing_snapshot(void);
/* Paused capture only, at most32 small readback/flush checkpoints. The caller
 * must have no live diagnostic MMIO alias. Does not overwrite prerequisite logs. */
bool workspace_log_stolen_progress(const char *data,uint64_t length);
#endif
