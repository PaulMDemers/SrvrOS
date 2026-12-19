#include <assert.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "../kernel/src/arch/x86_64/pro121_order.h"

enum { TICK_CAP=4 };
static struct {uint64_t count; unsigned char saved_if[TICK_CAP];} tick_audit;
static struct {uint64_t epoch;} jitter;
static uint64_t stamp,depth=6;
static bool enabled;
static bool jitter_enabled(void) {return enabled;}
static bool masked=true;
static bool jitter_masked(void) {return masked;}
static uint64_t tick_stamp(void) {return stamp;}
uint64_t pro121_usb_scope(uint64_t *call) {*call=33;return depth;}
static void console_printf(const char *fmt,...) {
    va_list args;
    va_start(args,fmt);
    for(;*fmt;fmt++) {
        if(*fmt=='%') {
            assert(*++fmt=='u');
            printf("%llu",(unsigned long long)va_arg(args,uint64_t));
        } else putchar(*fmt);
    }
    va_end(args);
}
#include "../kernel/src/arch/x86_64/pro121_usb_gap.inc"

int main(void) {
    struct pro121_usb_span s;
    pro121_usb_start(&s,1,512);
    assert(!s.id && !usb_gap.started);
    enabled=true;stamp=10000;tick_audit.count=1;jitter.epoch=1;
    pro121_usb_start(&s,1,512);
    stamp=11010;pro121_usb_leave(&s,1,512,10000,11010,256);
    masked=false;tick_audit.saved_if[1]=2;stamp=11100;tick_audit.count++;jitter.epoch++;
    pro121_usb_resume(&s,0);
    stamp=30100;pro121_usb_leave(&s,1,512,10000,30100,768);
    masked=true;stamp=30500;pro121_usb_resume(&s,1);
    stamp=30550;pro121_usb_finish(&s,30400);
    assert(usb_gap.count==2 && !usb_gap.bad && usb_gap.max_tail==50);
    usb_gap_report();
    stamp++;pro121_usb_start(&s,1,512);stamp++;
    pro121_usb_leave(&s,1,13,31000,32000,256);depth--;stamp++;
    pro121_usb_resume(&s,0);
    assert(usb_gap.bad==1);
    usb_gap.count=USB_GAP_CAP;
    pro121_usb_leave(&s,1,13,31000,33000,512);
    assert(usb_gap.bad==2 && usb_gap.count==USB_GAP_CAP);
}
