#include "pro121_pass_fixture.h"
static struct upload_stamp later(struct upload_stamp a,unsigned n) {
    uint64_t t=a.begin+((uint64_t)n*5440+268)/537;
    unsigned frame=a.frame+(a.line+n)/1646;
    return (struct upload_stamp){t,t+1,(a.line+n)%1646,frame,frame};
}
int main(void) {
    for(unsigned line=0;line<1646;line++) {
        struct upload_stamp a={100000,100001,line,UINT32_MAX,UINT32_MAX};
        unsigned need=(319+1646-line)%1646+1+776;
        if(need<1654)need=1654;
        struct upload_stamp b=later(a,need-1);
        assert(!pass_distance(&a,&b));
        b=later(a,need);
        assert(pass_distance(&a,&b)==need);
        b.after++;
        assert(!pass_distance(&a,&b));
        b.frame=b.after=a.frame;
        assert(!pass_distance(&a,&b));
        b=later(a,need);b.end+=50;
        assert(!pass_distance(&a,&b));
        b=later(a,need);b.begin+=250;b.end+=250;
        assert(!pass_distance(&a,&b));
    }
    start();
    assert(!pro121_pass_write(3,1,255,320,1,1));
    assert(!pro121_pass_write(3,1,256,1088,1,1));
    assert(!pro121_pass_write(3,1,1312,1087,1,1));
    assert(!pro121_pass_write(3,1,256,319,1,1));
    assert(pro121_pass_write(3,2,255,319,2,2)==1);sample=later(sample,1);assert(pro121_pass_done(1,true));
    assert(pro121_pass_write(3,4,1311,1087,2,2)==1);sample=later(sample,1);assert(pro121_pass_done(1,true));
    assert(pro121_pass_command(3,3)==1);
    assert(pro121_pass_write(3,3,256,320,1056,15)==-1 && trace121.failed);
    start();pro121_pass_unmute();assert(pro121_pass_command(3,3)<0);
    start();assert(pro121_pass_command(4,3)<0);
    start();assert(pro121_pass_command(3,4)<0);
    start();trace121.count=PASS_MAX;assert(pro121_pass_write(3,3,256,320,1,1)<0);
    start();assert(pro121_pass_command(3,3)==1);
    sample=later(sample,4500);assert(pro121_pass_command(3,3)<0);
    start();for(unsigned i=0;i<PASS_POLLS;i++)assert(pro121_pass_command(3,3)==1);
    assert(pro121_pass_command(3,3)<0);
    start();
    for(unsigned i=0;i<16;i++) {
        assert(pro121_pass_command(3,3)==1);
        sample=later(sample,2500);
        assert(pro121_pass_command(3,3)==0);
    }
    assert(pro121_pass_command(3,4)==0 && !trace121.active);
    unsigned line,delta,count=0;
    while(scanf("%u %u",&line,&delta)==2) {
        start();sample.line=line;
        assert(pro121_pass_command(3,3)==1);
        struct upload_stamp a=sample;
        sample=later(a,delta);
        assert(pro121_pass_command(3,3)==1);
        sample=later(a,1700);
        assert(pro121_pass_command(3,3)==0);
        count++;
    }
    assert(count==0 || count==4);
    printf("PASS all phases, faults, 16 releases and %u early overwrite replays\n",count);
}
