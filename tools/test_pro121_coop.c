#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
static long now,cost,line;
static unsigned calls,change,gen,stop;
struct glide_point { long begin,line,end; };
static long srv_monotonic_us(void) { return now; }
static void srv_yield(void) {now+=cost;if(change==1)gen++;}
static unsigned life_state(const unsigned *s) {return *s;}
static struct glide_point glide_sample(void) {
    calls++;
    if(change==2)gen++;
    return (struct glide_point){now,line,now};
}
#define desk_log(...) ((void)printf(__VA_ARGS__))
#include "../userspace/deskd/pro121_coop.h"

static struct dispatch_row run(long start,long step,unsigned inject) {
    struct dispatch_row r={0};
    struct glide_point p={1000,810,1010};
    now=start;cost=step;line=1050;change=inject;calls=0;gen=1;
    assert(coop_measure(&r,&p,3000,1,&gen,&stop));
    return r;
}
int main(void) {
    struct dispatch_row r=run(2000,100,0);
    assert(calls==2 && r.look[0].yields==14 && r.look[1].yields==6);
    coop_log(0,&r);
    r=run(2000,0,0);
    assert(calls==1 && r.look[0].yields==32);
    r=run(2000,1,1);
    assert(!calls && r.look[0].point.line==-2 && r.look[0].first==2);
    r=run(2000,100,2);
    assert(calls==1 && r.look[0].last==2 && !r.look[1].first);
    r=run(2000,2501,0);
    assert(!calls && r.look[0].point.line==-2);
    r=run(4500,100,0);
    assert(calls==1 && !r.look[0].yields);
    stop=1;
    struct glide_point p={1000,810,1010};
    assert(!coop_measure(&r,&p,3000,1,&gen,&stop));
}
