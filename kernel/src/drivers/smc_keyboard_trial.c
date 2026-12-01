#include <srvros/smc_keyboard_trial.h>
struct smc_keyboard_trial_result smc_keyboard_trial_run(
    const struct smc_keyboard_trial_binding *binding,const struct smc_keyboard_trial_original *original,
    const struct smc_keyboard_trial_backend *backend,bool opt_in,uint8_t level) {
    struct smc_keyboard_trial_result r={.outcome=SMC_KEYBOARD_TRIAL_REFUSED};
    if(!binding || !original || !backend || !backend->write_lksb || !opt_in ||
       !binding->exact_identity || !binding->metadata_verified || !binding->control_semantics_verified ||
       !original->proven_and_current || binding->minimum>binding->maximum ||
       original->bytes[0]<binding->minimum || original->bytes[0]>binding->maximum ||
       level<binding->minimum || level>binding->maximum)return r;
    uint8_t trial[2]={level,original->bytes[1]};
    r.mutation_attempted=true;r.writes++;
    bool changed=backend->write_lksb(backend->context,trial);
    if(!changed)r.errors++;
    /* Failure can be ambiguous. Attempt the saved command in either case. */
    r.writes++;
    if(!backend->write_lksb(backend->context,original->bytes)) {
        r.errors++;r.outcome=SMC_KEYBOARD_TRIAL_UNCERTAIN;return r;
    }
    r.restore_transaction_completed=true;
    r.outcome=changed?SMC_KEYBOARD_TRIAL_RESTORE_COMPLETED:
        SMC_KEYBOARD_TRIAL_RESTORE_COMPLETED_AFTER_ERROR;
    return r;
}
