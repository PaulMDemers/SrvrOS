/* Model the single-pass BCS, VCS1 and pre-MWAIT gates without any I/O. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define JT_MASK (1u<<16)
static unsigned count=33, *rtc_delivered=&count, attempted;
static uint64_t rc6_page,allidle_rtc_irqs=2,joint_irqs=33,age=399999;
static struct {bool owned; uint8_t saved; uint64_t last;} backstop={true,2,123};
static unsigned reads, fault;
static uint64_t timer_monotonic_us(void){assert(!reads++);return age+backstop.last;}
static bool rtc_route(unsigned v){assert(v==241 && reads++==1);return fault!=8;}
static unsigned rtc_read_reg(unsigned r){assert(r==11 && reads++==2);return fault==9?2:18;}
static unsigned irq_legacy_pic_mask(void){assert(reads++==3);return fault==10?0:256;}
static unsigned JR(unsigned reg){
    static const unsigned offsets[]={0xf0,0x350,0x270,0x170,0x80,0xa0};
    static const unsigned good[]={511,JT_MASK,1,2,224,224};
    unsigned n=reads++-4;
    assert(n<6 && reg==offsets[n]);
    return good[n]^(fault==n+11?JT_MASK:0);
}
static unsigned lines;
static void console_printf(const char *fmt,const char *stage,uint64_t timed,uint64_t us,
                           const char *failed,uint64_t value){
    const char *names[]={"blitter","vcs1","wait"};
    assert(lines<3 && !strcmp(stage,names[lines]));
    assert(strstr(fmt,"ap-ready: v=1 ") && timed==(lines<2 || fault>=7));
    assert(us==(lines<2?399999:timed?age:0));
    if(lines<2 || fault==17)assert(!strcmp(failed,"none") && !value);
    lines++;
}
#include "../kernel/diagnostics/air71_ready.inc"

int main(void){
    const char *names[]={"counter","delivered","attempted","borrowed","owned","rtc_irqs",
        "timer_irqs","age_us","route","rtc_b","pic","svr","lint0","irr","isr","tpr","ppr"};
    for(unsigned i=0;i<=17;i++){
        memset(ready_points,0,sizeof ready_points);
        ready_count=lines=0;
        fault=17;
        for(unsigned j=0;j<2;j++){reads=0;assert(air_vcs1_ready() && reads==10);}
        fault=i;reads=0;
        rtc_delivered=i==0?NULL:&count;count=i==1?32:33;attempted=i==2;rc6_page=i==3;
        backstop.owned=i!=4;allidle_rtc_irqs=i==5?3:2;joint_irqs=i==6?34:33;
        age=i==7?400000:399999;
        assert(air_vcs1_ready()==(i==17));
        assert(reads==(i<7?0:i==17?10:i-6));
        if(i<17)assert(!strcmp(ready_points[2].failed,names[i]));
        assert(!lines && !air_vcs1_ready());
        ready_report();assert(lines==3);
        rtc_delivered=&count;count=33;attempted=rc6_page=0;
        backstop.owned=true;allidle_rtc_irqs=2;joint_irqs=33;age=399999;
    }
    puts("PASS three RTC gates, 17 first failures, 399999/400000 us, ordered reads and deferred reporting");
}
