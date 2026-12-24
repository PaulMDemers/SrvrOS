/* Test transport only. No device files, privileged instructions or physical mappings. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/diagnostics/pro112_isolation.h"

enum { BASE=0x1000000 };
static struct pro112_deny_pages image;
static struct pro112_usb_pages usb;
static unsigned calls,fail,stores;
static uint32_t regs[64];
static bool remote,stall;
static uint64_t exchange(const char *op,unsigned reg,unsigned v) {
    unsigned long long answer;
    printf("%s %x %x\n",op,reg,v);
    fflush(stdout);
    assert(scanf("%llx",&answer)==1);
    return answer;
}
static uint64_t guard(void *ctx) {
    (void)ctx;
    if(++calls==fail)return 0;
    return remote?exchange("guard",0,0):calls;
}
static bool read_word(void *ctx,uint32_t reg,uint32_t *v) {
    (void)ctx;
    if(++calls==fail)return false;
    *v=remote?(uint32_t)exchange("read",reg,0):regs[reg/4];
    return true;
}
static bool write_word(void *ctx,uint32_t reg,uint32_t v) {
    (void)ctx;
    stores++;
    if(remote)return exchange("write",reg,v)==1;
    if(!stall) {
        if(reg==0x18)regs[0x1c/4]|=v;
        else regs[reg/4]=v;
        if(reg==0x88)regs[0x80/4]=v;
    } else if(reg!=0x18)regs[reg/4]=v;
    return ++calls!=fail; /* Store can land even on failure. */
}
static bool pages(void *ctx,uint32_t base,bool complete) {
    (void)ctx;
    assert(base==BASE);
    if(++calls==fail)return false;
    return !remote || exchange("pages",base,complete)==1;
}
static const struct pro112_deny_io io={NULL,guard,read_word,write_word,pages};
static void init(void) {
    memset(regs,0,sizeof regs);
    regs[0]=0x10;
    regs[2]=0x22260206;
    regs[3]=0x80d2008c;
    regs[4]=0xf00f4a;
    calls=stores=0;
}
static bool run(struct pro112_deny *o) {
    return pro112_deny_install(o,io,BASE,10000) && pro112_deny_verify(o);
}
static void host(void) {
    struct pro112_deny o={0};
    assert(!pro112_deny_prepare(&image,0) && !pro112_deny_prepare(&image,BASE+1));
    assert(!pro112_deny_prepare(&image,0xfffff000));
    memset(&image,0xff,sizeof image);
    assert(pro112_deny_prepare(&image,BASE));
    for(unsigned i=0;i<512;i++) {
        assert(!image.root[i] && !image.interrupts[i] && !image.completion[i] && !image.completion[i+512]);
        if(i>=8 || i==1 || i==3 || i==5)assert(!image.queue[i]);
    }
    assert(image.queue[0]==0x11 && image.queue[2]==0xd2 && image.queue[4]==4);
    assert(image.queue[6]==0x5149444e00000065ull && image.queue[7]==BASE+0x3000);
    init();
    assert(run(&o) && stores==9 && o.state==DENY_INSTALLED);
    unsigned total=calls;
    struct pro112_deny copy=o;
    assert(!pro112_deny_verify(&copy) && !run(&o) && calls==total);
    for(fail=1;fail<=total;fail++) {
        init();
        o=(struct pro112_deny){0};
        assert(!run(&o) && calls==fail && o.writes==stores);
        assert(o.state==(stores?DENY_RETAINED:DENY_REFUSED));
        assert(!run(&o) && !pro112_deny_verify(&o) && calls==fail);
    }
    fail=0;
    unsigned changes=0;
    const unsigned critical[]={0x1c,0x20,0x24,0xb8,0xbc,0x80,0x84,0x88,0x8c,0x90,0x94,0x34};
    for(unsigned i=0;i<sizeof critical/sizeof *critical;i++)for(unsigned bit=0;bit<32;bit++) {
        init();
        o=(struct pro112_deny){0};
        assert(run(&o));
        regs[critical[i]/4]^=1u<<bit;
        assert(!pro112_deny_verify(&o) && o.state==DENY_RETAINED);
        regs[critical[i]/4]^=1u<<bit;
        assert(!pro112_deny_verify(&o) && stores==9);
        changes++;
    }
    init();
    o=(struct pro112_deny){0};
    regs[2]=0x20660462; regs[3]=0xd20080; regs[4]=0xf010da; regs[7]=0x41000000;
    assert(!run(&o) && !stores && o.state==DENY_REFUSED);
    init();
    o=(struct pro112_deny){0};
    regs[7]=0x41000000;
    assert(!run(&o) && !stores);
    init();
    o=(struct pro112_deny){0};
    stall=true;
    assert(!run(&o) && stores==2 && o.state==DENY_RETAINED && calls<1000);
    printf("PASS %u interrupted operations, %u register changes, inherited state refused, stalled command retained\n",
           total,changes);
}
int main(int argc,char **argv) {
    if(argc==1)host();
    else if(argc==2 && (!strcmp(argv[1],"--usb-pages") || !strcmp(argv[1],"--storage-pages"))) {
        memset(&usb,0xff,sizeof usb);
        assert(!pro112_usb_prepare(NULL,BASE) && !pro112_usb_prepare(&usb,BASE+4096));
        assert(pro112_usb_prepare(&usb,BASE));
        /* Q35 storage only: xHCI updates its output device context. */
        if(!strcmp(argv[1],"--storage-pages"))usb.leaves[2]=0x1802000|3;
        assert(fwrite(&usb,sizeof usb,1,stdout)==1);
    }
    else if(argc==2 && !strcmp(argv[1],"--pages")) {
        assert(pro112_deny_prepare(&image,BASE));
        assert(fwrite(&image,sizeof image,1,stdout)==1);
    } else if(argc==2 && !strcmp(argv[1],"--q35")) {
        struct pro112_deny o={0};
        unsigned action;
        remote=true;
        while(scanf("%u",&action)==1) {
            bool ok=action?pro112_deny_verify(&o):pro112_deny_install(&o,io,BASE,30000);
            printf("done %u %u %u\n",(unsigned)ok,(unsigned)o.state,o.writes);
            fflush(stdout);
        }
    } else return 2;
    return 0;
}
