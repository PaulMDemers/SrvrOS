#ifndef SRVROS_CHARGER_POLICY_H
#define SRVROS_CHARGER_POLICY_H

#include <srvros/battery_service.h>

struct charger_policy {
    uint64_t epoch;
    unsigned resume_percent;
    unsigned hold_percent;
    bool enabled;
    bool hold;
};

enum charger_policy_reason {
    CHARGER_POLICY_OFF,
    CHARGER_POLICY_NO_SAMPLE,
    CHARGER_POLICY_NO_AC,
    CHARGER_POLICY_RESUME_LIMIT,
    CHARGER_POLICY_HOLD_LIMIT,
    CHARGER_POLICY_BETWEEN_LIMITS,
};

/* Preview only. There is no charger backend in the battery telemetry service. */
bool charger_policy_configure(struct charger_policy *policy, unsigned resume, unsigned hold);
enum charger_policy_reason charger_policy_update(struct charger_policy *policy,
    const struct battery_service_status *status);

/* Live observational preview. All state shares the battery service CPU0 IRQ
 * exclusion. Snapshot is passive: it never advances policy or accesses hardware.
 * transitions counts changes to configuration, epoch, reason or action. */
struct charger_policy_live {
    struct charger_policy policy;
    enum charger_policy_reason reason;
    enum battery_service_state state;
    uint64_t epoch, generation, transitions;
};
bool charger_policy_live_configure(unsigned resume, unsigned hold);
void charger_policy_live_off(void);
void charger_policy_live_snapshot(struct charger_policy_live *out);
/* Battery owner only, with IRQs already disabled. No hardware access. */
/* Optional VM-only trace hook; called with IRQs disabled. The default hook
 * is empty and must remain free of hardware or console I/O. */
void charger_policy_live_trace(const struct charger_policy_live *live,
    const struct battery_service_status *status);
bool charger_policy_live_enabled_locked(void);
void charger_policy_live_refresh_locked(const struct battery_service_status *status);
#endif
