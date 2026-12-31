#ifndef SRVROS_DESK_BATTERY_DIM_H
#define SRVROS_DESK_BATTERY_DIM_H
#include <stdbool.h>
#include <stdint.h>
#include <srvros/battery_abi.h>

static inline bool desk_dim_battery(const struct srv_battery_status *s,uint64_t now)
{
    unsigned mask=SRV_BATTERY_VALID|SRV_BATTERY_FRESH|SRV_BATTERY_AC_PRESENT|SRV_BATTERY_STALE;
    return s &&
        s->state==SRV_BATTERY_ACTIVE && (s->flags&mask)==(SRV_BATTERY_VALID|SRV_BATTERY_FRESH) &&
        s->sampled_us && s->sampled_us<=now && now-s->sampled_us<=6000000;
}

struct desk_dim_timer {
    uint64_t since,last,retry,shortest_us;
    unsigned dims,input_restores;
    bool dimmed,refused,early,early_refused,minimum_attempted;
};

/* Count only uninterrupted idle time on fresh battery power. A failed
 * optional dim is not retried until activity or a change of power. */
static inline void desk_idle_tick(struct desk_dim_timer *d,const struct srv_battery_status *s,
    uint64_t now,uint64_t input,bool exiting,bool (*change)(bool),bool (*begin)(void),
    void (*minimum)(void))
{
    bool eligible=!exiting && now>=d->last && input<=now && desk_dim_battery(s,now);
    d->last=now;
    bool activity=eligible && input>d->since;
    if (!eligible || !d->since || activity) {
        d->since=eligible?now:0;
        d->refused=d->early_refused=false;
    }
    bool dim=d->since && now-d->since>=60000000;
    if (d->retry && now<d->retry && d->retry-now<=1000000) return;
    d->retry=0;
    /* All stages share one clock and one restore. A provider without
     * early idle still gets its ordinary one-minute dim request. */
    if (!dim && !d->dimmed) {
        if (d->since && now-d->since>=15000000) {
            if (begin && !d->early && !d->early_refused) {
                d->early=begin();
                d->early_refused=!d->early;
            }
            return;
        }
        if (!d->early) return;
    }
    if (dim && d->dimmed) {
        if (minimum && !d->minimum_attempted && now-d->since>=120000000) {
            d->minimum_attempted=true;
            minimum();
        }
        return;
    }
    if (dim && d->refused) return;
    if (change(dim)) {
        if (dim) {
            uint64_t idle=now-d->since;
            if (!d->dims || idle<d->shortest_us) d->shortest_us=idle;
            d->minimum_attempted=false;
            ++d->dims;
        } else {
            if (activity && d->dimmed) ++d->input_restores;
            d->early=false;
        }
        d->dimmed=dim;
    } else if (dim) d->refused=true;
    else d->retry=now+1000000;
}

static inline void desk_dim_tick(struct desk_dim_timer *d,const struct srv_battery_status *s,
    uint64_t now,uint64_t input,bool exiting,bool (*change)(bool))
{
    desk_idle_tick(d,s,now,input,exiting,change,0,0);
}

/* Discharge trial only. The desktop owns the two changes, never the
 * network controller. Save both sides of each call so a delayed join
 * or slow flip cannot be mistaken for a settled measurement. */
struct desk_panel_trial {
    uint64_t before[2],after[2],last;
    bool invalid,lowered;
};

static inline void desk_panel_tick(struct desk_panel_trial *p,const struct srv_battery_status *s,
    uint64_t start,uint64_t now,uint64_t input,bool stop,bool (*change)(bool),uint64_t (*clock_us)(void))
{
    if (now<start || now<p->last || input>now || stop) p->invalid=true;
    p->last=now;
    if (!p->invalid && now-start<20000000) return;
    if (input>start+20000000 || !desk_dim_battery(s,now)) p->invalid=true;
    bool lower=!p->invalid && now-start>=64000000 && now-start<133000000;
    if (lower==p->lowered) return;
    if (!lower && p->after[1] && now>=p->after[1] && now-p->after[1]<1000000) return;
    unsigned i=lower?0:1;
    p->before[i]=clock_us();
    bool ok=change(lower);
    p->after[i]=clock_us();
    if (!ok || p->before[i]<now || p->after[i]<p->before[i]) p->invalid=true;
    if (ok) p->lowered=lower;
}
#endif
