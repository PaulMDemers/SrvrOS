#ifndef SRVROS_SMC_FAN_TRIAL_H
#define SRVROS_SMC_FAN_TRIAL_H
#include <stdbool.h>
#include <stdint.h>
/* Backend runs exclusively under the SMC worker's controller ownership.
 * Values are raw big-endian-decoded SMC words, with fpe2 fan speeds.
 * Callbacks return false for any failure, including an ambiguous write. */
enum smc_fan_word { SMC_FAN_MODE, SMC_FAN_TARGET, SMC_FAN_MINIMUM, SMC_FAN_MAXIMUM };
struct smc_fan_trial_backend {
    void *context;
    bool (*read)(void *,enum smc_fan_word,unsigned,uint16_t *);
    bool (*write)(void *,enum smc_fan_word,unsigned,uint16_t);
};
/* Supplied only by a machine-specific adapter after matching exact firmware,
 * key metadata and control semantics. No native binding is currently admitted. */
struct smc_fan_trial_binding {
    bool exact_identity, metadata_verified, control_semantics_verified;
    unsigned fan_count;
};
enum smc_fan_trial_outcome {
    SMC_FAN_TRIAL_REFUSED, SMC_FAN_TRIAL_RESTORED,
    SMC_FAN_TRIAL_RESTORED_AFTER_ERROR, SMC_FAN_TRIAL_UNCERTAIN
};
struct smc_fan_trial_result {
    enum smc_fan_trial_outcome outcome;
    uint16_t original_mode, original_target, minimum, maximum;
    unsigned reads, writes, errors;
    bool captured, mutation_attempted, restoration_verified;
};
/* Executes one bounded change/readback/restore. No wait, arbitrary keys,
 * persistent manual mode or keyboard writes are offered. */
struct smc_fan_trial_result smc_fan_trial_run(const struct smc_fan_trial_binding *,
    const struct smc_fan_trial_backend *,bool opt_in,unsigned fan,uint16_t target);
#endif
