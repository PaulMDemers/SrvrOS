#include <stdint.h>
#include <stdbool.h>
#include <assert.h>
static unsigned state,stores,ignore,fail_read,reads,lose,checks,delay_failure;
static uint64_t now;
static uint64_t timer_monotonic_us(void){return ++now;}
static bool timer_delay_us(unsigned us){
    assert(state==2 && us==100);
    now+=delay_failure==2?10001:us;
    return delay_failure!=1;
}
#include "../kernel/src/drivers/air71_well_transfer.inc"
static bool owned(void *ctx){
    assert(ctx==&state);
    checks++;
    return !lose || checks<lose;
}
static uint32_t load(void *ctx,unsigned i){
    assert(ctx==&state && i<4);
    if(++reads==fail_read)return UINT32_MAX;
    return state&(1u<<i)?0xc0000000:0x40000000;
}
static void store(void *ctx,unsigned i,uint32_t v){
    assert(ctx==&state && i<2 && (v==0x40000000 || v==0xc0000000));
    assert((state&(1u<<(1-i))) && stores<4);
    if(++stores!=ignore){
        if(v>>31)state|=1u<<i;else state&=~(1u<<i);
    }
    assert(state);
}
static void run(unsigned initial,bool expect) {
    state=initial;checks=reads=stores=now=0;
    struct well_record r;
    struct well_io io={&state,owned,load,store};
    bool safe=air71_well_transfer(&io,&r);
    assert(r.writes==stores && (!stores || state));
    if(safe && stores)assert(state==1 && r.restored);
    if(r.complete)assert(safe && stores==4 && r.states[0]==1 && r.states[1]==3 &&
                         r.states[2]==2 && r.states[3]==3 && r.states[4]==1);
    if(expect)assert(r.complete);
    if(initial!=1)assert(!stores && !r.complete);
    if(ignore || delay_failure)assert(!r.complete);
}
int main(void){
    run(1,true);
    unsigned count=reads,guards=checks;
    for(unsigned i=0;i<16;i++)if(i!=1)run(i,false);
    for(ignore=1;ignore<=4;ignore++){
        run(1,false);
        assert(state==(ignore==3?2:ignore==4?3:1));
    }
    ignore=0;
    for(delay_failure=1;delay_failure<=2;delay_failure++){run(1,false);assert(state==1);}
    delay_failure=0;
    for(fail_read=1;fail_read<=count;fail_read++)run(1,false);
    fail_read=0;
    for(lose=1;lose<=guards;lose++)run(1,false);
}
