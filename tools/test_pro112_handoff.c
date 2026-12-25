#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#define PRO112_HANDOFF_TEST
static const uint32_t addr[]={
    0x8000e200,0x8000e208,0x8000e218,0x8000e240,0x8000e248,0x8000e250,
    0x80020000,0x80020004,0x80020008,0x8002002c,0x800200ac,0x800200b4,0x800200bc,0x8000e248
};
static uint32_t values[]={0x8c148086,0x060400d5,0x20200,0x1428010,0x11000e,0x70110043,
    0x43a014e4,0x8100006,0x2800003,0x134106b,0x20010,0x123c10,0x10110143,0x11000e};
static unsigned count,mode,at,logs;
static uint32_t selector;
static bool hf_quiet(void) {return !(mode==1 && count==at);}
static void outl(unsigned port,uint32_t v) {
    assert(port==0xcf8 && count<14);
    if(selector==0x80001000) {
        assert(v==addr[count]);
        selector=v;
    } else {
        assert(v==0x80001000);
        selector=v;
        if(mode==4 && count==at)selector=0;
        count++;
    }
}
static uint32_t inl(unsigned port) {
    if(port==0xcf8)return mode==2 && count==at && selector!=0x80001000?0:selector;
    assert(port==0xcfc && count<14 && selector==addr[count]);
    return mode==3 && count==at?UINT32_MAX:values[count];
}
static bool recipe(const char *s) {return !strcmp(s,"valid");}
static void console_printf(const char *fmt,...) {
    assert(strstr(fmt,"cfg_writes=0 attach=0"));
    logs++;
}
#include "../kernel/diagnostics/pro112_handoff.inc"
int main(void) {
    struct hf_snapshot s;
    selector=0x80001000;
    pro112_handoff(1,"valid");
    pro112_handoff(0,"invalid");
    assert(!count && !logs);
    for(mode=1;mode<=4;mode++)for(at=0;at<14;at++) {
        selector=0x80001000;
        count=0;
        assert(!hf_sample(&s) && count==at+(mode!=1));
        assert(mode==4 || selector==0x80001000);
    }
    mode=0;
    selector=0x80001000;
    unsigned invalid[]={0,1,2,3,5,6,8,9,10};
    for(unsigned i=0;i<sizeof invalid/sizeof *invalid;i++) {
        count=0;
        values[invalid[i]]^=1;
        assert(!hf_sample(&s) && count==invalid[i]+1);
        values[invalid[i]]^=1;
    }
    for(unsigned i=0;i<2;i++) {
        count=0;
        values[4]=values[13]=0x10000e|(i<<16);
        assert(hf_sample(&s) && count==14 && s.upstream==values[4] &&
               s.final==s.upstream && s.device==values[11] && s.command==values[7]);
        count=0;
        pro112_handoff(i,"valid");
        pro112_handoff(i,"valid");
        assert(count==14 && logs==i+1 && selector==0x80001000);
    }
    hf_next=0;count=0;mode=3;at=4;
    pro112_handoff(0,"valid");
    pro112_handoff(1,"valid");
    assert(count==5 && logs==3 && hf_next==3);
    puts("PASS handoff: CF8 restoration, 56 interruptions, 9 identity/route guards and phase order");
}
