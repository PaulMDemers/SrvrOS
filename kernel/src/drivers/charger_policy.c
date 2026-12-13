#include <srvros/charger_policy.h>

bool charger_policy_configure(struct charger_policy *policy, unsigned resume, unsigned hold) {
    if (resume >= hold || hold > 100)
        return false;
    *policy = (struct charger_policy){
        .resume_percent = resume,
        .hold_percent = hold,
        .enabled = true,
    };
    return true;
}

enum charger_policy_reason charger_policy_update(struct charger_policy *policy,
    const struct battery_service_status *status) {
    if (!policy->enabled) {
        policy->hold = false;
        return CHARGER_POLICY_OFF;
    }
    if (status->epoch != policy->epoch) {
        policy->hold = false;
        policy->epoch = status->epoch;
    }
    const uint32_t required = BATTERY_CACHE_VALID | BATTERY_CACHE_FRESH;
    if (status->state != BATTERY_SERVICE_ACTIVE || !status->epoch ||
        (status->flags & (required | BATTERY_CACHE_STALE)) != required ||
        status->age_us > BATTERY_SERVICE_FRESH_US ||
        !(status->sample.valid & SBS_VALID_SOC) || status->sample.relative_soc > 100) {
        policy->hold = false;
        return CHARGER_POLICY_NO_SAMPLE;
    }
    if (!(status->flags & BATTERY_CACHE_AC_PRESENT)) {
        policy->hold = false;
        return CHARGER_POLICY_NO_AC;
    }
    if (status->sample.relative_soc >= policy->hold_percent) {
        policy->hold = true;
        return CHARGER_POLICY_HOLD_LIMIT;
    }
    if (status->sample.relative_soc <= policy->resume_percent) {
        policy->hold = false;
        return CHARGER_POLICY_RESUME_LIMIT;
    }
    return CHARGER_POLICY_BETWEEN_LIMITS;
}
