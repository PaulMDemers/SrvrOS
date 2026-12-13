#include <srvros/charger_policy.h>

/* CPU0; all preview operations and service refreshes share IRQ exclusion. */
static uint64_t irq_save(void) { uint64_t f; __asm__ volatile("pushfq; popq %0; cli":"=r"(f)::"memory"); return f; }
static void irq_restore(uint64_t f) { if(f&(1ull<<9)) __asm__ volatile("sti":::"memory"); }

/* Live preview shares the service cache's IRQ exclusion. A publication,
 * lifecycle transition or existing owner wake evaluates one coherent snapshot. */
__attribute__((weak)) void charger_policy_live_trace(const struct charger_policy_live *live,
    const struct battery_service_status *status) { (void)live;(void)status; }
static struct charger_policy_live charger_live;
bool charger_policy_live_enabled_locked(void) { return charger_live.policy.enabled; }
static void charger_transition(const struct charger_policy_live *before,
    const struct battery_service_status *status) {
    const struct charger_policy *a=&before->policy,*b=&charger_live.policy;
    bool changed=a->enabled!=b->enabled || a->hold!=b->hold ||
        a->epoch!=b->epoch || a->resume_percent!=b->resume_percent ||
        a->hold_percent!=b->hold_percent || before->reason!=charger_live.reason ||
        before->state!=status->state || before->epoch!=status->epoch;
    charger_live.state=status->state;charger_live.epoch=status->epoch;
    charger_live.generation=status->sample.generation;
    if (changed && charger_live.transitions!=UINT64_MAX) charger_live.transitions++;
    if (changed && (a->enabled || b->enabled))
        charger_policy_live_trace(&charger_live,status);
}
void charger_policy_live_refresh_locked(const struct battery_service_status *status) {
    if (!status || !charger_live.policy.enabled) return;
    struct charger_policy_live before=charger_live;
    charger_live.reason=charger_policy_update(&charger_live.policy,status);
    charger_transition(&before,status);
}
bool charger_policy_live_configure(unsigned resume,unsigned hold) {
    struct charger_policy next;
    if (!charger_policy_configure(&next,resume,hold)) return false;
    uint64_t f=irq_save();
    struct charger_policy_live before=charger_live;
    charger_live.policy=next;
    struct battery_service_status status;
    battery_service_status(&status);
    charger_live.reason=charger_policy_update(&charger_live.policy,&status);
    charger_transition(&before,&status);
    irq_restore(f);return true;
}
void charger_policy_live_off(void) {
    uint64_t f=irq_save();
    struct charger_policy_live before=charger_live;
    charger_live.policy=(struct charger_policy){0};
    charger_live.reason=CHARGER_POLICY_OFF;
    struct battery_service_status status;
    battery_service_status(&status);
    charger_transition(&before,&status);
    irq_restore(f);
}
void charger_policy_live_snapshot(struct charger_policy_live *out) {
    if (!out) return;
    uint64_t f=irq_save();*out=charger_live;irq_restore(f);
}
