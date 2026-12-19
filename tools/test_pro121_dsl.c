/* Reuse the existing adapter model and assert every extra MMIO access. */
#define main ordinary_capture_main
#include "test_intel_display_capture.c"
#undef main
#include <stdarg.h>
static unsigned fault,extra,printed;
static struct fake model;

void console_printf(const char *fmt,...) {
    assert(model.unmaps==9);
    printed++;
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
static uint64_t tick(void *ctx) {
    struct fake *f=ctx;
    if(fault==5 && extra>=3)return 0;
    return ++f->time;
}
static bool word(void *ctx,uint32_t off,uint32_t *v) {
    struct fake *f=ctx;
    if(!read(ctx,off,v))return false;
    bool gap=f->identities==2 && f->reads>58;
    if(gap) {
        assert(off==(extra%3==1?0x70000u:0x70040u));
        extra++;
        if(fault==1 && extra==5)return false;
    }
    unsigned line=500+(unsigned)(f->time*537/5440);
    switch(off) {
    case 0x6001c:*v=0x09ff063f;break;
    case 0x70180:*v=0x98000400;break;
    case 0x70188:*v=10240;break;
    case 0x6f000:*v=0x0a9f09ff;break;
    case 0x6f00c:case 0x6f010:*v=fault==2?0:0x066d063f;break;
    case 0x6f400:*v=0x82010006;break;
    case 0x7f008:*v=0xc0000000;break;
    case 0x70000:*v=gap && fault==3?1646:line%1646;break;
    case 0x70040:
        *v=100+(line+46)/1646;
        if(fault==4 && extra==3)*v+=2;
        if(!fault && extra==33)(*v)++;
        break;
    }
    return true;
}
int main(void) {
    for(fault=0;fault<=6;fault++) {
        model=fresh();model.id.id=0x162b8086;model.id.subsystem=0x013f106b;
        if(fault==6)model.fail_unmap=5;
        const struct intel_capture_fb panel={0xb0000000,2560,1600,10240,32,1,8,16,8,8,8,0};
        struct intel_capture_result r;
        extra=printed=0;
        bool ok=pro121_display_capture(&r,&panel,&(struct intel_capture_io){
            &model,identify,map,unmap,word,tick});
        assert(ok==(!fault) && model.maps==9 && model.unmaps==9);
        assert(fault?!printed:printed>40);
        if(!fault)assert(extra==6000 && r.sample[1].begin_us-r.sample[0].end_us<20010);
        if(fault==2)assert(!extra);
    }
    return 0;
}
