#ifndef SRVROS_SMC_KEYBOARD_TRIAL_H
#define SRVROS_SMC_KEYBOARD_TRIAL_H
#include <stdbool.h>
#include <stdint.h>
/* Exact matched metadata and machine-specific accepted range are supplied by
 * an adapter. No native binding is currently admitted. */
struct smc_keyboard_trial_binding {
    bool exact_identity, metadata_verified, control_semantics_verified;
    uint8_t minimum, maximum;
};
/* Original bytes must come from a previously accepted command state whose
 * continuity is established by the owner, not from LKSB readback. */
struct smc_keyboard_trial_original { bool proven_and_current; uint8_t bytes[2]; };
struct smc_keyboard_trial_backend {
    void *context;
    bool (*write_lksb)(void *,const uint8_t bytes[2]);
};
enum smc_keyboard_trial_outcome {
    SMC_KEYBOARD_TRIAL_REFUSED, SMC_KEYBOARD_TRIAL_RESTORE_COMPLETED,
    SMC_KEYBOARD_TRIAL_RESTORE_COMPLETED_AFTER_ERROR, SMC_KEYBOARD_TRIAL_UNCERTAIN
};
struct smc_keyboard_trial_result {
    enum smc_keyboard_trial_outcome outcome;
    unsigned writes, errors;
    bool mutation_attempted, restore_transaction_completed;
};
/* Completion means the backend accepted the restore transaction. LKSB has
 * no readback here and visual or physical restoration is not established. */
struct smc_keyboard_trial_result smc_keyboard_trial_run(
    const struct smc_keyboard_trial_binding *,const struct smc_keyboard_trial_original *,
    const struct smc_keyboard_trial_backend *,bool opt_in,uint8_t level);
#endif
