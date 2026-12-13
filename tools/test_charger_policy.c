#include <assert.h>
#include <srvros/charger_policy.h>

int main(void) {
    const uint32_t ready = BATTERY_CACHE_VALID | BATTERY_CACHE_FRESH | BATTERY_CACHE_AC_PRESENT;
    struct charger_policy policy = {0};
    struct battery_service_status status = {
        .state = BATTERY_SERVICE_ACTIVE, .flags = ready, .epoch = 1,
        .sample = {.valid = SBS_VALID_SOC, .relative_soc = 80},
    };
    assert(charger_policy_update(&policy, &status) == CHARGER_POLICY_OFF && !policy.hold);
    assert(!charger_policy_configure(&policy, 80, 80));
    assert(!charger_policy_configure(&policy, 80, 101));
    assert(charger_policy_configure(&policy, 70, 80));
    assert(charger_policy_update(&policy, &status) == CHARGER_POLICY_HOLD_LIMIT && policy.hold);
    assert(!charger_policy_configure(&policy, 90, 80) && policy.hold);
    status.sample.relative_soc = 75;
    assert(charger_policy_update(&policy, &status) == CHARGER_POLICY_BETWEEN_LIMITS && policy.hold);
    status.sample.relative_soc = 70;
    assert(charger_policy_update(&policy, &status) == CHARGER_POLICY_RESUME_LIMIT && !policy.hold);
    status.sample.relative_soc = 80;
    assert(charger_policy_update(&policy, &status) == CHARGER_POLICY_HOLD_LIMIT && policy.hold);
    status.sample.relative_soc = 75;
    status.epoch++;
    assert(charger_policy_update(&policy, &status) == CHARGER_POLICY_BETWEEN_LIMITS && !policy.hold);

    status.sample.relative_soc = 85;
    assert(charger_policy_update(&policy, &status) == CHARGER_POLICY_HOLD_LIMIT && policy.hold);
    status.flags &= ~BATTERY_CACHE_AC_PRESENT;
    assert(charger_policy_update(&policy, &status) == CHARGER_POLICY_NO_AC && !policy.hold);
    status.flags = ready;
    status.age_us = BATTERY_SERVICE_FRESH_US;
    assert(charger_policy_update(&policy, &status) == CHARGER_POLICY_HOLD_LIMIT && policy.hold);
    status.age_us++;
    assert(charger_policy_update(&policy, &status) == CHARGER_POLICY_NO_SAMPLE && !policy.hold);
    status.age_us = 0;
    status.flags |= BATTERY_CACHE_STALE;
    assert(charger_policy_update(&policy, &status) == CHARGER_POLICY_NO_SAMPLE && !policy.hold);
    status.flags = ready;
    status.sample.valid = 0;
    assert(charger_policy_update(&policy, &status) == CHARGER_POLICY_NO_SAMPLE && !policy.hold);
    status.sample.valid = SBS_VALID_SOC;
    status.sample.relative_soc = 101;
    assert(charger_policy_update(&policy, &status) == CHARGER_POLICY_NO_SAMPLE && !policy.hold);
    status.sample.relative_soc = 90;
    status.state = BATTERY_SERVICE_STOPPING;
    assert(charger_policy_update(&policy, &status) == CHARGER_POLICY_NO_SAMPLE && !policy.hold);
    return 0;
}
