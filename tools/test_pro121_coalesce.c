/* Exercise the desktop's actual decision and upload path on a RAM display. */
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static uint32_t canvas[1600*2560], visible[768][1056];
static unsigned calls,fail_at,permanent;
static uint64_t bytes;
static int blitrect(unsigned x,unsigned y,unsigned w,unsigned h,const uint32_t *pixels,unsigned stride) {
    assert(x==256 && y>=320 && y<1088 && (y-320)%96==0 && w==1056 && h==96 && stride==2560);
    assert(pixels==&canvas[y*2560+x]);
    if(++calls==fail_at || permanent)return -1;
    for(unsigned j=0;j<h;j++)
        memcpy(visible[y-320+j],&canvas[(y+j)*2560+x],w*sizeof(uint32_t));
    return 0;
}
static bool coop_stop_move(unsigned i) { return i%6==5; }
struct glide_point {long begin,line,end;};
#include "../userspace/deskd/pro121_coalesce.h"

static void paint(unsigned gen,unsigned x) {
    assert(x>=128 && x<=144);
    for(unsigned y=0;y<768;y++) {
        for(unsigned col=0;col<1056;col++) {
            unsigned local=col-2*(x-128);
            canvas[(y+320)*2560+col+256]=local<1024 ? (gen<<21)|(y<<11)|local : 0;
        }
    }
}
static void check(unsigned gen,unsigned x) {
    for(unsigned y=0;y<768;y++)
        for(unsigned col=0;col<1056;col++) {
            unsigned local=col-2*(x-128);
            assert(visible[y][col]==(local<1024 ? (gen<<21)|(y<<11)|local : 0));
        }
}
static void faults(void) {
    struct glide_point miss={1000,500,1001}, hit={2000,1120,2001},bad={4000,-1,4001};
    assert(merge_decide(0,0,miss,miss,miss)==MERGE_FALLBACK);
    miss.end=miss.begin;
    assert(merge_decide(0,0,miss,miss,miss)==MERGE_HOLD);
    assert(merge_decide(0,2,miss,miss,miss)==MERGE_FALLBACK);
    assert(merge_decide(5,0,miss,miss,miss)==MERGE_FALLBACK);
    assert(merge_decide(1,1,miss,miss,hit)==MERGE_FALLBACK);
    assert(merge_decide(1,0,miss,miss,bad)==MERGE_FALLBACK);
    hit.end=hit.begin;
    assert(merge_decide(5,2,hit,hit,hit)==MERGE_COPY);
    for(unsigned cut=0;cut<8;cut++) {
        struct merge_state s={2,3};
        struct merge_record r={.action=MERGE_COPY};
        memset(visible,0,sizeof(visible));
        paint(6,128+cut);
        calls=0;fail_at=cut+1;bytes=0;
        assert(merge_submit(&s,&r,5,canvas,2560,&bytes));
        check(6,128+cut);
        assert(!s.pending && s.shown==6 && r.repaired && r.strips==cut+8);
        assert(bytes==(cut+8)*1056*96*4);
    }
    struct merge_state s={1,4};
    struct merge_record r={.action=MERGE_HOLD};
    assert(!merge_submit(&s,&r,5,canvas,2560,&bytes));
    permanent=1;
    r.action=MERGE_FALLBACK;
    assert(!merge_submit(&s,&r,5,canvas,2560,&bytes));
    assert(s.pending==1 && s.shown==4);
    permanent=fail_at=calls=0;
    bytes=0;
    memset(visible,0,sizeof(visible));
}
int main(void) {
    faults();
    unsigned i,x,positions[97]={128},count=0;
    struct merge_state s={0};
    struct glide_point a,q,b;
    while(scanf("%u %u %ld %ld %ld %ld %ld %ld %ld %ld %ld",&i,&x,&a.begin,&a.line,&a.end,
                &q.begin,&q.line,&q.end,&b.begin,&b.line,&b.end)==11) {
        assert(i==count && i<96);
        count++;
        paint(count,x);
        positions[count]=x;
        struct merge_record r={.action=merge_decide(i,s.pending,a,q,b)};
        const unsigned old=calls;
        assert(merge_submit(&s,&r,i,canvas,2560,&bytes));
        assert(calls-old==(r.action==MERGE_HOLD?0:8));
        assert(s.pending<=2 && s.shown+s.pending==count);
        if(coop_stop_move(i))assert(s.shown==count);
        if(s.shown)check(s.shown,positions[s.shown]);
        else assert(!calls);
        printf("pro121-merge: %u %u %u %u %u %u %u\n",i,r.action,r.strips,r.pending,r.shown,r.repaired,r.interrupted);
    }
    assert(feof(stdin) && count==96 && !s.pending && s.shown==96 && bytes==calls*1056ull*96*4);
}
