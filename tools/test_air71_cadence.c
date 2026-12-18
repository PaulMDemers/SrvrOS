/* Exercise the native interval checks with a synthetic RC6 page and PM clock. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#define SRVROS_AIR71_VCS1_RTC
#define AP_PROBE_ROUNDS 32
static struct {uint64_t last;} backstop;
static struct idle_sample {uint64_t age,us;} samples[32];
static unsigned attempted;
static uint64_t now;
static uint32_t page[1024];
static const char *mode;
static uint64_t air_mwait_tsc(void) {return now*1600;}
static uint64_t timer_monotonic_us(void) {return now++;}
static bool allidle_round(unsigned seq,unsigned peer,unsigned *delivered) {
    assert(peer==2);
    attempted=seq;
    samples[seq-1]=(struct idle_sample){now,10000};
    now+=10052; /* Two timestamps before and one after give 10,055 us. */
    page[0x108/4]+=seq==15?7858:7750;
    if(!strcmp(mode,"invalid"))page[0x108/4]=UINT32_MAX;
    if(!strcmp(mode,"reset"))page[0x108/4]=0;
    if(!strcmp(mode,"aggregate"))page[0x108/4]+=500;
    (*delivered)++;
    return strcmp(mode,"early")!=0;
}
static void console_write(const char *s) {fputs(s,stdout);}
static void console_printf(const char *fmt,...) {
    va_list ap;
    va_start(ap,fmt);
    while(*fmt) {
        if(*fmt=='%') {
            assert(*++fmt=='u');
            printf("%llu",(unsigned long long)va_arg(ap,uint64_t));
        } else putchar(*fmt);
        fmt++;
    }
    va_end(ap);
}
#include "../kernel/diagnostics/air71_rc6_idle.inc"
int main(int argc,char **argv) {
    assert(argc==2);
    mode=argv[1];
    rc6_page=(uintptr_t)page;
    page[0x108/4]=13853328;
    unsigned delivered=0;
    for(unsigned n=1;n<=32;n++) {
        bool ok=rc6_round(n,2,&delivered);
        if(!strcmp(mode,"aggregate")) {
            assert(ok==(n<32));
        } else if(strcmp(mode,"pass")) {
            assert(!ok && n==1);
            return 0;
        } else {
            assert(ok && cadence[n-1].excess==(n==15));
        }
    }
    assert(delivered==32);
    rc6_report();
}
