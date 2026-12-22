#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
static long now,cost,line,query,width;
static unsigned calls,change,gen,stop;
struct glide_point { long begin,line,end; };
static long srv_monotonic_us(void) { return now; }
static void srv_yield(void) {now+=cost;if(change==1)gen++;}
static unsigned life_state(const unsigned *s) {return *s;}
static struct glide_point glide_sample(void) {
    calls++;
    if(change==2)gen++;
    if(query) {
        long start=now;
        now+=width;
        return (struct glide_point){start,(line+(start-query)*537/5440)%1646,now};
    }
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
static int replay(void) {
    unsigned i;
    long end,delay;
    while(scanf("%u %ld %ld %ld %ld %ld %ld %ld",&i,&query,&end,&line,&delay,&now,&width,&cost)==8) {
        struct dispatch_row r={0};
        struct glide_point p={query,line,end};
        gen=i+1;
        assert(coop_measure(&r,&p,delay,i+1,&gen,&stop));
        coop_log(i,&r);
    }
    return !feof(stdin);
}
int main(int argc,char **argv) {
    (void)argv;
    if(argc==2)return replay();
    const long delays[]={0,1600,800,2400,400,2000,1200,2800};
    now=1000;
    cost=4;
    for(unsigned i=0;i<96;i++) {
        struct coop_stagger s={0};
        long delay=i<16?0:delays[i%8];
        assert(coop_phase_delay(i)==delay);
        assert(coop_wait_from(&s,coop_phase_delay(i),now,768));
        struct coop_stagger gap={0};
        struct glide_point sample={now-20,1089,now-10};
        long expect=coop_copy_delay(i,&sample,261,now);
        assert(expect==321);
        assert(coop_wait_from(&gap,expect,now,coop_gap_cap(i)) && gap.end-gap.begin==324);
        for(long pos=-1;pos<=1646;pos++) {
            sample.line=pos;
            long target=((1090-pos)*5440+536)/537+250;
            long wait=coop_copy_delay(i,&sample,target,sample.begin+20);
            bool release=i%6==5;
            assert(coop_gap_cap(i)==(release?3072:768));
            bool use=pos>=157 && pos<1090 && (release || (target<=1600 && delay+target<=3200));
            assert((wait>0)==use);
            if(use) {
                assert(wait+20>=target && wait+20<=target+80);
                if(release)assert(wait+20<=10000 && wait+20==target+80);
                else assert(wait+20<=1600 && wait+20+delay<=3200);
                assert(!coop_copy_delay(i,&sample,target,sample.begin+target));
                sample.end=sample.begin+51;
                assert(!coop_copy_delay(i,&sample,target,sample.end));
                sample.end=sample.begin+10;
            }
        }
        assert(s.end-s.begin==delay && s.yields==delay/4);
        assert(s.last_start==(delay?s.end-4:0));
    }
    struct coop_stagger frozen={0},late={0},bad={0};
    cost=0;
    assert(coop_wait_from(&frozen,2800,now,768) && frozen.yields==768);
    struct coop_stagger frozen_stop={0},stop_gap={0},overshoot={0};
    assert(coop_wait_from(&frozen_stop,9782,now,coop_gap_cap(95)) && frozen_stop.yields==3072);
    cost=4;
    assert(coop_wait_from(&stop_gap,9782,now,coop_gap_cap(95)));
    assert(stop_gap.end-stop_gap.begin==9784 && stop_gap.yields==2446);
    cost=21000;
    assert(coop_wait_from(&overshoot,9782,now,coop_gap_cap(95)) && overshoot.yields==1);
    cost=4000;
    assert(coop_wait_from(&late,2800,now,768) && late.yields==1);
    cost=-1;
    assert(!coop_wait_from(&bad,2800,now,768));
    struct dispatch_row r=run(2000,100,0);
    assert(calls==2 && r.look[0].yields==14 && r.look[1].yields==1);
    assert(r.look[1].last_start==3400 && now==3500);
    r=run(2700,4,0);
    assert(calls==2 && r.look[0].yields==175 && r.look[1].yields==150 && now==4000);
    r=run(2000,125,0);
    assert(calls==1 && now==3500 && r.look[0].last_start==3375);
    r=run(2000,1600,0);
    assert(calls==1 && r.look[0].yields==1 && !r.look[1].first);
    coop_log(0,&r);
    r=run(2000,0,0);
    assert(calls==1 && r.look[0].yields==384);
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
