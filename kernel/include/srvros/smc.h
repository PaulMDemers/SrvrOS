#ifndef SRVROS_SMC_H
#define SRVROS_SMC_H
#include <stdbool.h>
#include <stdint.h>
#include <srvros/smc_abi.h>
#include <srvros/smc_keyboard_trial.h>
#include <srvros/smc_fan_trial.h>
#include <stdbool.h>
/* Optional one-shot discovery runs on the existing serialized worker. A request
 * may quarantine the service if the hardware fails a transaction. */
enum smc_probe_kind { SMC_PROBE_ALS = 1, SMC_PROBE_KEYBOARD, SMC_PROBE_FAN_MODE, SMC_PROBE_FAN_TARGET, SMC_PROBE_FAN_MIN, SMC_PROBE_FAN_MAX };
enum smc_probe_state { SMC_PROBE_NONE, SMC_PROBE_PENDING, SMC_PROBE_DONE, SMC_PROBE_REFUSED, SMC_PROBE_FAULT };
struct smc_probe_result {
    enum smc_probe_kind kind; enum smc_probe_state state;
    unsigned fan, length; unsigned char metadata[6], value[10]; unsigned error;
    /* Valid only for a completed, metadata-matched ALV0 read. Raw units. */
    uint32_t alv0_raw_level; uint64_t sampled_us; bool als_valid;
};
enum smc_keyboard_trial_state { SMC_KEYBOARD_IDLE, SMC_KEYBOARD_PENDING, SMC_KEYBOARD_COMPLETE, SMC_KEYBOARD_LOCKED };
struct smc_keyboard_trial_status { enum smc_keyboard_trial_state state; struct smc_keyboard_trial_result result; };
/* Only the disposable fixture build admits a trial. Other builds refuse. */
bool smc_keyboard_trial_request(unsigned level);
void smc_keyboard_trial_status(struct smc_keyboard_trial_status *out);
enum smc_fan_trial_state { SMC_FAN_IDLE, SMC_FAN_PENDING, SMC_FAN_COMPLETE, SMC_FAN_LOCKED };
struct smc_fan_trial_status { enum smc_fan_trial_state state; struct smc_fan_trial_result result; };
bool smc_fan_trial_request(unsigned fan, unsigned target);
void smc_fan_trial_status(struct smc_fan_trial_status *out);
bool smc_probe_request(enum smc_probe_kind kind, unsigned fan);
void smc_probe_status(struct smc_probe_result *out);
void smc_init(void);
void smc_air61_keys_init(void);
void smc_air71_keys_init(bool range);
bool smc_air71_light_finish(void);
void smc_battery_init(void);
/* The lid probe establishes exclusive ownership before the desktop
 * enables the cooperative fan/battery worker on the same transport. */
bool smc_desktop_start(void);
bool smc_desktop_hold(void);
void smc_desktop_release(bool woke);
struct smc_power_trace {
    unsigned ac_samples, battery_samples, phase, fault_key, fault_code;
    unsigned keyboard_checked, keyboard_match, keyboard_attributes;
    unsigned light_baseline,light_up,light_down,light_peak,light_level;
    unsigned light_errors,light_refused,light_auto_off,light_off;
    unsigned light_slider,light_limits,light_merged,light_unready,light_busy,light_first;
};
bool smc_air62_battery_init(void);
bool smc_air72_battery_init(void);
bool smc_air72_home_init(bool lid);
/* Storage-only S3 trial. One synchronous owner for the write-only keyboard light. */
bool smc_air72_signal_start(void);
bool smc_air72_signal_release(void);
/* Repeat one pair of counts (1..4), 21 with a detail pair (1..6, 1..4),
 * or a retained PCI access refusal. The latter starts with 5 for a match
 * to the first pre-fence image or 6 for a difference, then three counts
 * in 1..5 identifying the root and newly enabled command bits. */
bool smc_air72_signal_finish(unsigned code);
struct air72_lid_status {
    uint64_t samples, sampled_us;
    bool valid, closed, stable, light_busy;
};
bool smc_air72_lid_status(struct air72_lid_status *out);
bool smc_air62_sensors_init(void);
bool smc_air62_light_init(void);
bool smc_air62_range_init(bool attended);
int smc_air62_slider(int level);
int smc_air62_light_key(bool raise);
void smc_power_trace_read(struct smc_power_trace *out);
bool smc_pro121_power_init(bool read_light, bool keyboard);
/* Read-only MSLD probe. The shared Pro8,1 worker must yield before a read. */
bool smc_lid_probe_start(void);
bool smc_lid_probe_read(uint8_t *closed);
/* CPU0, IRQs masked. Request or consume one Pro11,2 worker sample.
 * Lid returns 0 open, 1 closed, -2 busy, -1 unavailable. */
int smc_pro112_lid(void);
/* Synchronous reads only while the scheduler and SMC worker are parked. */
int smc_pro112_lid_parked(void);
bool smc_pro112_keyboard_sleep(bool dark);
struct battery_service_status;
void smc_battery_status(struct battery_service_status *);
bool smc_quiesce(void); /* Stop admitting reads and drain any in-flight transaction. */
void smc_status(struct srv_smc_status *);
void smc_print_status(void);
#endif
