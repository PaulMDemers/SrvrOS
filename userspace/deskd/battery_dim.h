#ifndef SRVROS_DESK_BATTERY_DIM_H
#define SRVROS_DESK_BATTERY_DIM_H
#include <stdbool.h>
#include <stdint.h>
#include <srvros/battery_abi.h>

struct desk_dim_timer {
    uint64_t since,last,retry,shortest_us;
    unsigned dims,input_restores;
    bool dimmed,refused;
};

/* Count only uninterrupted idle time on fresh battery power. A failed
 * optional dim is not retried until activity or a change of power. */
static inline void desk_dim_tick(struct desk_dim_timer *d,const struct srv_battery_status *s,
    uint64_t now,uint64_t input,bool exiting,bool (*change)(bool))
{
    unsigned mask=SRV_BATTERY_VALID|SRV_BATTERY_FRESH|SRV_BATTERY_AC_PRESENT|SRV_BATTERY_STALE;
    bool eligible=!exiting && now && now>=d->last && input<=now && s &&
        s->state==SRV_BATTERY_ACTIVE && (s->flags&mask)==(SRV_BATTERY_VALID|SRV_BATTERY_FRESH) &&
        s->sampled_us && s->sampled_us<=now && now-s->sampled_us<=6000000;
    d->last=now;
    bool activity=eligible && input>d->since;
    if (!eligible || !d->since || activity) {
        d->since=eligible?now:0;
        d->refused=false;
    }
    bool dim=d->since && now-d->since>=60000000;
    if (d->retry && now<d->retry && d->retry-now<=1000000) return;
    d->retry=0;
    if (dim==d->dimmed || (dim && d->refused)) return;
    if (change(dim)) {
        if (dim) {
            uint64_t idle=now-d->since;
            if (!d->dims || idle<d->shortest_us) d->shortest_us=idle;
            ++d->dims;
        } else if (activity) ++d->input_restores;
        d->dimmed=dim;
    } else if (dim) d->refused=true;
    else d->retry=now+1000000;
}
#endif
