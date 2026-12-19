#ifndef SRVROS_AIR71_TIMER_H
#define SRVROS_AIR71_TIMER_H
#include <stdint.h>
#include <stdbool.h>

/* Diagnostic timer bounds. Calibrated
 * counts per 10 ms, rounded down to leave the full lead before expiry. */
enum { AIR71_LEAD_US=200, AIR71_MIN_US=500, AIR71_COST_LIMIT_US=50, AIR71_TRIES=8 };
struct timer_probe {
    uint64_t period, refused, writes, expired, cost_sum, cost_max, min_lead, max_lead, fault;
    bool periodic;
};
extern struct timer_probe air71_program;
struct air71_pair_state {
    volatile unsigned request;
    volatile uint64_t target;
    uint64_t start,credit,wake,samples,preemptions,expired,aligned,follow;
};
extern struct air71_pair_state air71_pair;
bool air71_pair_begin(uint64_t now);
bool air71_pair_credit(uint64_t tick);
void air71_pair_return(uint64_t now);
void air71_repeat_sample(uint64_t us,uint64_t age,uint32_t energy,uint64_t wakes,uint64_t timer);
bool air71_repeat_arm(uint64_t tick);
bool air71_repeat_tick(uint64_t tick,uint64_t stamp,bool resumed);
void air71_repeat_expiry(uint64_t now,bool matched);
void air71_repeat_stop(void);
bool air71_backup_start(void);
bool air71_backup_ready(void);
uint64_t air71_backup_stop(void);
bool air71_guarded_test(void);
void air71_halt_frame(uint64_t vector,uint64_t cs,uint64_t rip);
bool air71_delivery_test(void);
bool air71_delivery_tick(uint64_t tick,uint64_t stamp);
void air71_delivery_report(void);
static inline uint32_t air71_count(uint64_t period,uint64_t target,uint64_t now) {
    if (!period || period>UINT32_MAX || target<=now) return 0;
    uint64_t left=target-now;
    if (left<AIR71_MIN_US || left>20000) return 0;
    uint64_t count=(left-AIR71_LEAD_US)*period/10000;
    return count<=UINT32_MAX ? (uint32_t)count : 0;
}
static inline bool air71_probe_ok(const struct timer_probe *t) {
    return t->periodic && !t->fault && t->period && t->writes==AIR71_TRIES &&
        t->expired==AIR71_TRIES && t->refused==2 && t->cost_max<=AIR71_COST_LIMIT_US &&
        t->min_lead>=AIR71_COST_LIMIT_US;
}

struct timer_plan {
    uint64_t accepted, fallback, checked, unsafe, min_margin, max_margin;
    uint64_t latest_us;
};
static inline void air71_plan(struct timer_plan *p,const struct timer_probe *t,
                              uint64_t start,uint64_t entry) {
    p->latest_us=0;
    uint32_t count=0;
    if (air71_probe_ok(t) && entry>=start && start<=UINT64_MAX-20000)
        count=air71_count(t->period,start+20000,entry);
    if (!count) { p->fallback++; return; }
    /* Round projected duration up and charge the whole programming budget. */
    uint64_t duration=((uint64_t)count*10000+t->period-1)/t->period;
    p->latest_us=entry+duration+AIR71_COST_LIMIT_US;
    p->accepted++;
}
static inline void air71_check_plan(struct timer_plan *p,uint64_t actual) {
    if (!p->latest_us) return;
    p->checked++;
    if (actual<=p->latest_us) { p->unsafe++; return; }
    uint64_t margin=actual-p->latest_us;
    if (!p->min_margin || margin<p->min_margin) p->min_margin=margin;
    if (margin>p->max_margin) p->max_margin=margin;
}
#endif
