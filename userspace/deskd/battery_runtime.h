#ifndef SRVROS_DESK_BATTERY_RUNTIME_H
#define SRVROS_DESK_BATTERY_RUNTIME_H
#include <srvros/battery_abi.h>

/* Estimate from the last eight distinct discharging samples. Reading the
 * cached status more often must not give one observation extra weight. */
struct desk_runtime {
    uint64_t epoch,generation,first,last;
    unsigned rates[8],count,next,minutes,mw;
};

static inline void desk_runtime_update(struct desk_runtime *r,const struct srv_battery_status *b) {
    unsigned mask=SRV_BATTERY_VALID|SRV_BATTERY_FRESH|SRV_BATTERY_STALE|SRV_BATTERY_AC_PRESENT;
    unsigned need=SRV_BATTERY_VOLTAGE_VALID|SRV_BATTERY_CURRENT_VALID|SRV_BATTERY_CAPACITY_VALID;
    if(!b || b->state!=SRV_BATTERY_ACTIVE || (b->flags&mask)!=(SRV_BATTERY_VALID|SRV_BATTERY_FRESH) ||
       (b->valid&need)!=need || !b->sampled_us || !b->generation || b->age_us>6000000 ||
       b->current_ua>=0 || b->current_ua < -20000000 || b->voltage_uv<1000000 || b->voltage_uv>30000000 ||
       !b->remaining_capacity || b->remaining_capacity>b->full_capacity || b->full_capacity>1000000000 ||
       (b->capacity_unit!=SRV_BATTERY_CAPACITY_UAH && b->capacity_unit!=SRV_BATTERY_CAPACITY_UWH)) {
        *r=(struct desk_runtime){0};
        return;
    }
    if(r->epoch!=b->epoch || b->generation<r->generation || b->sampled_us<r->last ||
       b->sampled_us-r->last>6000000)*r=(struct desk_runtime){0};
    if(b->generation==r->generation)return;
    if(!r->count)r->first=b->sampled_us;
    r->last=b->sampled_us;
    r->epoch=b->epoch;
    r->generation=b->generation;
    r->rates[r->next]=(unsigned)((uint64_t)(-b->current_ua)*b->voltage_uv/1000000);
    r->next=(r->next+1)%8;
    if(r->count<8)r->count++;
    uint64_t sum=0;
    for(unsigned i=0;i<r->count;++i)sum+=r->rates[i];
    uint64_t uw=sum/r->count;
    r->mw=(unsigned)(uw/1000);
    r->minutes=0;
    if(r->count<4 || r->last-r->first<10000000 || uw<100000)return;
    uint64_t uwh=b->capacity_unit==SRV_BATTERY_CAPACITY_UAH?
        b->remaining_capacity*b->voltage_uv/1000000:b->remaining_capacity;
    uint64_t minutes=uwh*60/uw;
    if(minutes && minutes<=1440)r->minutes=(unsigned)minutes;
}
#endif
