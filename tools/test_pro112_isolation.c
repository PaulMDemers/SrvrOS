/* Test transport only. No device files, privileged instructions or physical mappings. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/diagnostics/pro112_isolation.h"

enum { BASE=0x1000000 };
static struct pro112_deny_pages image;
static struct pro112_live_pages active;
static unsigned calls,fail,stores;
static uint32_t regs[64];
static bool remote,stall,storage,halted;
static unsigned stage,damage,corrupt_stage;
static const uint32_t inherited_offsets[]={0x1000,0xb000,0x1008,0xb008,0x7000,0x7008,0x7010,0x6010,0x5000,0xc008};
static unsigned visible,head_reads,status_reads,head_delay,status_delay;
static bool four,regress;
static unsigned clears,drop,tick;
enum fault { NONE, STUCK, NO_STATUS, OLD_STATUS, BAD_HEAD, LATE_FAULT };
static enum fault fault;
static struct pro112_live_pages expected[4];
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
    return remote?exchange("guard",0,0):++tick;
}
static bool read_word(void *ctx,uint32_t reg,uint32_t *v) {
    (void)ctx;
    if(++calls==fail)return false;
    if(four && stores && reg==0x80) {
        head_reads++;
        if(head_reads<=head_delay) {
            *v=regress && head_reads==2?64:80;
            return true;
        }
    }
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
        if(reg==0x88) {
            regs[0x80/4]=v;
            if(storage && v==64)active.usb.tables.completion[0]=0x5149444e;
            if(storage && v==128) {
                if(fault==STUCK)regs[0x80/4]=64;
                else if(fault==BAD_HEAD)regs[0x80/4]=129;
                else if(fault==OLD_STATUS)active.usb.tables.completion[16]=0x5149444e;
                else if(fault!=NO_STATUS)active.usb.tables.completion[16]=0x51494452;
                if(fault==LATE_FAULT)regs[0x34/4]=2;
            }
        }
    } else if(reg!=0x18)regs[reg/4]=v;
    return ++calls!=fail; /* Store can land even on failure. */
}
static bool pages(void *ctx,uint32_t base,enum pro112_image phase) {
    (void)ctx;
    assert(base==BASE);
    if(++calls==fail)return false;
    if(remote)return exchange("pages",base,phase)==1;
    if(phase>=IMAGE_INHERITED) {
        if(four) {
            assert(phase>=IMAGE_FOUR && phase<=IMAGE_FOUR_DRAINED);
            if(visible!=(phase==IMAGE_FOUR?0:10))return false;
            return active.usb.tables.completion[16]==(phase==IMAGE_FOUR_DRAINED?0x51494452u:0);
        }
        unsigned expected_clears=phase==IMAGE_INHERITED?0:9;
        uint32_t status=phase==IMAGE_INHERITED_DRAINED?0x51494452:0;
        return clears==expected_clears && active.usb.tables.completion[16]==status;
    }
    return storage?memcmp(&active,&expected[phase],sizeof active)==0:phase<=IMAGE_ACTIVE;
}
static bool stopped(void *ctx) {
    (void)ctx;
    if(++calls==fail)return false;
    return remote?exchange("stopped",0,0)==1:storage && halted;
}
static bool clear64(void *ctx,uint32_t address) {
    (void)ctx;
    assert(address>=BASE && address<=BASE+14*4096-8 && !(address&7));
    if(remote)return exchange("clear",address,0)==1;
    if(stage) {
        assert(stage==OLD_HELD && clears<(four?10:9) && address==BASE+inherited_offsets[clears]);
        clears++;
        return ++calls!=fail;
    }
    assert(address<=BASE+sizeof active.usb-8);
    if(++clears!=drop)memset((unsigned char *)&active+(address-BASE),0,8);
    return ++calls!=fail;
}
static uint64_t observe(void *ctx,enum pro112_stage step) {
    (void)ctx;
    if(++calls==fail)return 0;
    if(remote)return exchange("observe",step,0);
    static const unsigned flags[]={7,59,200,200};
    assert(step==stage);
    if(stage<OLD_HELD)stage++;
    uint64_t result=(17ull<<32)|flags[step];
    return step==corrupt_stage?result^damage:result;
}
static bool publish(void *ctx) {
    (void)ctx;
    if(remote)return exchange("publish",0,0)==1;
    assert(four && clears==10 && !visible && !stores);
    visible=drop?clears-1:clears;
    return ++calls!=fail;
}
static bool completion(void *ctx,uint32_t *word) {
    (void)ctx;
    if(++calls==fail)return false;
    if(remote)*word=(uint32_t)exchange("completion",0,0);
    else {
        assert(four && visible==10 && stores==1);
        *word=++status_reads<=status_delay?0:active.usb.tables.completion[16];
    }
    return true;
}
static const struct pro112_deny_io io={
    NULL,guard,read_word,write_word,pages,stopped,clear64,observe,publish,completion
};
static void init(void) {
    memset(regs,0,sizeof regs);
    regs[0]=0x10;
    regs[2]=0x22260206;
    regs[3]=0x80d2008c;
    regs[4]=0xf00f4a;
    calls=stores=tick=0;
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
static void start_storage(struct pro112_deny *o) {
    init();
    storage=halted=true;
    stall=false;
    fault=NONE;
    clears=drop=fail=0;
    *o=(struct pro112_deny){0};
    active=expected[IMAGE_INITIAL];
    assert(run(o));
    calls=0;
}
static void retained(struct pro112_deny *o) {
    unsigned before=calls;
    assert(o->state==DENY_RETAINED && !pro112_storage_retire(o));
    assert(!pro112_deny_verify(o) && !run(o) && calls==before);
}
static void retirement(bool live) {
    struct pro112_deny o;
    memset(expected,0,sizeof expected);
    if(live)assert(pro112_live_prepare(&expected[IMAGE_INITIAL],BASE));
    else assert(pro112_storage_prepare(&expected[IMAGE_INITIAL].usb,BASE));
    expected[IMAGE_ACTIVE]=expected[IMAGE_INITIAL];
    expected[IMAGE_ACTIVE].usb.tables.completion[0]=0x5149444e;
    expected[IMAGE_REVOKED]=expected[IMAGE_ACTIVE];
    struct pro112_usb_pages *u=&expected[IMAGE_REVOKED].usb;
    u->tables.interrupts[0]=u->tables.interrupts[1]=0;
    u->context[0x140]=u->context[0x141]=0;
    memset(u->directory_pointer,0,sizeof u->directory_pointer);
    memset(u->directory,0,sizeof u->directory);
    memset(u->leaves,0,sizeof u->leaves);
    expected[IMAGE_DRAINED]=expected[IMAGE_REVOKED];
    expected[IMAGE_DRAINED].usb.tables.completion[16]=0x51494452;
    start_storage(&o);
    struct pro112_deny copy=o;
    assert(!pro112_storage_retire(&copy) && !calls);
    assert(pro112_storage_retire(&o) && o.state==DENY_RETIRED && pro112_deny_verify(&o));
    assert(stores==10 && clears==9 && !pro112_storage_retire(&o));
    unsigned total=calls;
    for(unsigned n=1;n<=total;n++) {
        start_storage(&o);
        fail=n;
        assert(!(pro112_storage_retire(&o) && pro112_deny_verify(&o)) && calls==n);
        retained(&o);
    }
    for(unsigned n=1;n<=9;n++) {
        start_storage(&o);
        drop=n;
        assert(!pro112_storage_retire(&o) && stores==9);
        retained(&o);
    }
    for(enum fault f=STUCK;f<=LATE_FAULT;f++) {
        start_storage(&o);
        fault=f;
        assert(!pro112_storage_retire(&o) && stores==10 && calls<2000);
        retained(&o);
    }
    start_storage(&o);
    halted=false;
    assert(!pro112_storage_retire(&o) && !clears);
    retained(&o);
    start_storage(&o);
    active.usb.tables.completion[16]=0x51494452;
    assert(!pro112_storage_retire(&o) && !clears);
    retained(&o);
    start_storage(&o);
    o.deadline=o.last;
    assert(!pro112_storage_retire(&o) && !clears);
    retained(&o);
    start_storage(&o);
    assert(pro112_storage_retire(&o));
    active.usb.tables.interrupts[0]=1;
    assert(!pro112_deny_verify(&o));
    retained(&o);
    if(live) {
        /* Each preserved word is independently checked after the wait. */
        uint64_t *words[]={&active.usb.context[0x60],&active.usb.context[0x61],
            &active.usb.tables.interrupts[2],&active.usb.tables.interrupts[3],
            &active.directory_pointer[0],&active.directory[2],&active.leaves[0],&active.leaves[1]};
        for(unsigned i=0;i<sizeof words/sizeof *words;i++) {
            start_storage(&o);
            assert(pro112_storage_retire(&o));
            *words[i]^=1;
            assert(!pro112_deny_verify(&o));
            retained(&o);
        }
    }
    printf("PASS %s: %u retirement interruptions, 9 dropped clears, failed halt, deadline, stale completion, queue and fault checks\n",live?"live peer":"USB only",total);
}
static void inherit(struct pro112_deny *o) {
    /* Seed the predecessor's quiescent register image independently
     * of the new owner. Queue completion is separate from device idle. */
    init();
    storage=true;
    fault=NONE;
    stall=false;
    *o=(struct pro112_deny){0};
    stage=damage=clears=fail=0;
    active=expected[IMAGE_ACTIVE];
    regs[0x1c/4]=0xc7000000;
    regs[0x20/4]=BASE;
    regs[0xb8/4]=BASE+0x1007;
    regs[0x90/4]=BASE+0x2000;
    regs[0x80/4]=regs[0x88/4]=64;
}
static void no_retry(struct pro112_deny *o) {
    unsigned before=calls;
    assert(!pro112_handoff_retire(o,io,17,10000) && !pro112_four_retire(o,io,17,10000,FOUR_HIGH));
    retained(o);
    assert(calls==before);
}
static void takeover(void) {
    struct pro112_deny o;
    inherit(&o);
    assert(!pro112_handoff_retire(&o,io,0,10000) && !calls);
    assert(pro112_handoff_retire(&o,io,17,10000) && pro112_deny_verify(&o));
    assert(o.state==DENY_RETIRED && o.writes==1 && stores==1 && clears==9);
    unsigned total=calls;
    for(unsigned n=1;n<=total;n++) {
        inherit(&o);
        fail=n;
        assert(!(pro112_handoff_retire(&o,io,17,10000) && pro112_deny_verify(&o)));
        assert(calls==n && stores<=1);
        no_retry(&o);
    }
    for(corrupt_stage=0;corrupt_stage<=OLD_HELD;corrupt_stage++)
        for(unsigned bit=0;bit<32;bit++) {
            inherit(&o);
            damage=1u<<bit;
            assert(!pro112_handoff_retire(&o,io,17,10000) && !stores && !clears);
            no_retry(&o);
        }
    const unsigned critical[]={0x1c,0x20,0x24,0xb8,0xbc,0x80,0x84,0x88,0x8c,0x90,0x94,0x34};
    for(unsigned i=0;i<sizeof critical/sizeof *critical;i++)for(unsigned bit=0;bit<32;bit++) {
        inherit(&o);
        regs[critical[i]/4]^=1u<<bit;
        assert(!pro112_handoff_retire(&o,io,17,10000) && !stage && !stores && !clears);
        no_retry(&o);
    }
    inherit(&o);
    assert(!pro112_handoff_retire(&o,io,18,10000) && !clears && !stores);
    no_retry(&o);
    inherit(&o);
    regs[2]=0x20660462; regs[3]=0xd20080; regs[4]=0xf010da; regs[7]=0x41000000;
    assert(!pro112_handoff_retire(&o,io,17,10000) && !clears && !stores && !stage);
    no_retry(&o);
    printf("PASS %u handoff interruptions, 128 observation changes, 384 inherited register changes, stale epoch and Pro profile refused\n",total);
}
static void wide(struct pro112_deny *o,unsigned head,unsigned status) {
    inherit(o);
    regs[2]=0x222f0606;
    four=true;
    visible=head_reads=status_reads=drop=0;
    head_delay=head;
    status_delay=status;
    regress=false;
}
static void four_level(void) {
    struct pro112_deny o;
    wide(&o,3,4);
    struct pro112_deny_io missing=io;
    missing.publish=NULL;
    assert(!pro112_four_retire(&o,missing,17,10000,FOUR_HIGH));
    missing=io;
    missing.completion=NULL;
    assert(!pro112_four_retire(&o,missing,17,10000,FOUR_LOW));
    assert(!pro112_four_retire(&o,io,17,10000,THREE_LEVEL) && !calls);
    assert(pro112_four_retire(&o,io,17,10000,FOUR_HIGH) && pro112_deny_verify(&o));
    assert(visible==10 && stores==1 && status_reads==5 && head_reads==10);
    unsigned total=calls;
    for(unsigned n=1;n<=total;n++) {
        wide(&o,3,4);
        fail=n;
        assert(!(pro112_four_retire(&o,io,17,10000,FOUR_HIGH) && pro112_deny_verify(&o)));
        assert(calls==n && stores<=1);
        no_retry(&o);
    }
    for(unsigned i=0;i<2;i++) {
        wide(&o,127,128+i);
        assert(pro112_four_retire(&o,io,17,10000,FOUR_HIGH)==!i);
        assert(status_reads==129 && stores==1);
        if(i)no_retry(&o);
    }
    wide(&o,256,0);
    assert(!pro112_four_retire(&o,io,17,10000,FOUR_HIGH) && head_reads==256 && !status_reads);
    no_retry(&o);
    wide(&o,3,0);
    regress=true;
    assert(!pro112_four_retire(&o,io,17,10000,FOUR_HIGH) && head_reads==2 && !status_reads);
    no_retry(&o);
    wide(&o,0,0);
    drop=1;
    assert(!pro112_four_retire(&o,io,17,10000,FOUR_HIGH) && !stores && visible==9);
    no_retry(&o);
    wide(&o,0,0);
    fault=OLD_STATUS;
    assert(!pro112_four_retire(&o,io,17,10000,FOUR_HIGH) && status_reads==1);
    no_retry(&o);
    wide(&o,0,0);
    assert(pro112_four_retire(&o,io,17,10000,FOUR_HIGH));
    uint64_t deadline=o.last;
    wide(&o,0,200);
    assert(!pro112_four_retire(&o,io,17,deadline,FOUR_HIGH) && status_reads>0 && status_reads<200);
    no_retry(&o);
    wide(&o,0,0);
    regs[0x80/4]=48;
    assert(!pro112_four_retire(&o,io,17,10000,FOUR_HIGH) && !stage && !stores);
    no_retry(&o);
    wide(&o,0,0);
    assert(!pro112_handoff_retire(&o,io,17,10000) && !stage && !stores);
    no_retry(&o);
    wide(&o,0,0);
    regs[2]=0x22260206;
    assert(!pro112_four_retire(&o,io,17,10000,FOUR_HIGH) && !stage && !stores);
    no_retry(&o);
    wide(&o,0,0);
    regs[2]=0x20660462; regs[3]=0xd20080; regs[4]=0xf010da; regs[7]=0x41000000;
    assert(!pro112_four_retire(&o,io,17,10000,FOUR_HIGH) && !stage && !stores);
    no_retry(&o);
    printf("PASS four-level: %u interruptions, shared 256 polls, visibility, deadlines and profile checks\n",total);
}
int main(int argc,char **argv) {
    if(argc==1) { host(); retirement(false); retirement(true); takeover(); four_level(); }
    else if(argc==2 && !strcmp(argv[1],"--live-pages")) {
        memset(&active,0xff,sizeof active);
        assert(!pro112_live_prepare(NULL,BASE) && !pro112_live_prepare(&active,BASE+4096));
        assert(pro112_live_prepare(&active,BASE));
        assert(fwrite(&active,sizeof active,1,stdout)==1);
    }
    else if(argc==2 && (!strcmp(argv[1],"--usb-pages") || !strcmp(argv[1],"--storage-pages"))) {
        struct pro112_usb_pages usb;
        memset(&usb,0xff,sizeof usb);
        assert(!pro112_usb_prepare(NULL,BASE) && !pro112_usb_prepare(&usb,BASE+4096));
        if(!strcmp(argv[1],"--storage-pages"))assert(pro112_storage_prepare(&usb,BASE));
        else assert(pro112_usb_prepare(&usb,BASE));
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
            assert(action<=6);
            unsigned epoch=0;
            if(action==3 || action>=5)assert(scanf("%u",&epoch)==1);
            if(action==4) {
                struct pro112_deny cold={0};
                assert(!pro112_deny_install(&cold,io,BASE,30000));
                assert(cold.state==DENY_REFUSED && !cold.writes);
                printf("done 0 1 0\n");
                fflush(stdout);
                continue;
            }
            bool ok=action>=5?pro112_four_retire(&o,io,epoch,30000,action==5?FOUR_HIGH:FOUR_LOW):
                    action==3?pro112_handoff_retire(&o,io,epoch,30000):
                    action==2?pro112_storage_retire(&o):
                    action?pro112_deny_verify(&o):pro112_deny_install(&o,io,BASE,30000);
            printf("done %u %u %u\n",(unsigned)ok,(unsigned)o.state,o.writes);
            fflush(stdout);
        }
    } else return 2;
    return 0;
}
