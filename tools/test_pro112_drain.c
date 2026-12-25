#include "../kernel/diagnostics/pro112_drain.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

struct fixture {
    uint32_t reg[0x110/4], completion;
    unsigned loads,writes,delay,damage,fail,expire,guards;
    bool lost, replay, dropped;
};

static uint64_t now(void *p) {
    struct fixture *f=p;
    if (++f->guards==f->expire) return 100002;
    return f->guards;
}

static bool read_reg(void *p,unsigned off,uint32_t *out) {
    struct fixture *f=p;
    assert(!(off&3) && off<=0x10c);
    if (++f->loads==f->fail) return false;
    if (off==0x10c && f->writes && f->delay) {
        f->delay--;
        *out=0x90030000;
    } else *out=f->reg[off/4];
    if (f->loads==f->damage) *out^=1;
    return true;
}

static bool submit(void *p,unsigned off,uint32_t value) {
    struct fixture *f=p;
    assert(!f->writes && off==0x10c && value==0x90030000);
    f->writes++;
    if (!f->dropped) f->reg[off/4]=f->completion;
    return !f->lost;
}

static struct fixture setup(bool replay) {
    return (struct fixture){.replay=replay,.completion=0x12030000,.reg={
        [0]=16,[2]=0x20660462,[3]=0xd20080,[4]=0xf010da,
        [7]=0x41000000,[8]=0x7af7b000,[11]=replay?0x28000000:0x08000000,[0xb8/4]=0x7af7a007,
        [0x10c/4]=replay?0x12000003:0x02000000}};
}

static void test(struct fixture *f,bool ok,unsigned writes) {
    struct pro112_drain d={0};
    struct pro112_drain_io io={f,now,read_reg,submit,false,f->replay};
    assert(pro112_drain_exercise(&d,io)==ok && d.complete==ok);
    assert(d.attempts==writes && f->writes==writes && d.polls<=256);
    unsigned calls=f->guards;
    assert(!pro112_drain_exercise(&d,io) && !pro112_drain_inventory(&d,io));
    assert(calls==f->guards && f->writes==writes);
}

static void faults(bool replay) {
    struct fixture f=setup(replay);
    test(&f,true,1);
    unsigned count=f.loads,guards=f.guards;
    assert(count==66+4+4+66);
    for (unsigned i=1;i<=count;i++) {
        f=setup(replay); f.fail=i; test(&f,false,i>70);
        f=setup(replay); f.damage=i; test(&f,false,i>70);
    }
    for (unsigned i=1;i<=guards;i++) {
        f=setup(replay); f.expire=i;
        /* Two guards per load, one at inventory end and one before submit. */
        test(&f,false,i>142);
    }
    for (unsigned i=0;i<32;i++) {
        f=setup(replay); f.completion^=1u<<i; test(&f,false,1);
    }
    for (unsigned i=0;i<32;i++) {
        if (replay) {
            const unsigned words[]={0x28/4,0x2c/4,0x108/4,0x10c/4,0x64/4};
            for (unsigned j=0;j<sizeof(words)/sizeof(*words);j++) {
                f=setup(replay); f.reg[words[j]]^=1u<<i; test(&f,false,0);
            }
        } else {
            f=setup(replay); f.reg[0x10c/4]=1u<<i;
            if (i!=25) test(&f,false,0);
        }
    }
    f=setup(!replay); f.replay=replay; test(&f,false,0);
    f=setup(replay); f.dropped=true; test(&f,false,1);
    f=setup(replay); f.completion|=3; test(&f,false,1);
    f=setup(replay); f.delay=255; test(&f,true,1);
    f=setup(replay); f.delay=256; test(&f,false,1);
    f=setup(replay); f.lost=true; test(&f,false,1);
    f=setup(replay); f.reg[0x10c/4]=f.completion; test(&f,false,0);
    f=setup(replay); f.reg[11]|=0x80000000; test(&f,false,0);
    f=setup(replay); f.reg[0x64/4]=1; test(&f,false,0);
    f=setup(replay); f.reg[0x90/4]=4096; test(&f,false,0);
    printf("PASS %s both drains, read failures, mutations, deadlines, stale status, no retry\n",
           replay?"inherited":"default");
}

/* qtest owns all VM I/O, with a separate process supervising this owner. */
static uint64_t rpc(const char *op,unsigned reg,unsigned value) {
    unsigned long long r;
    printf("%s %x %x\n",op,reg,value); fflush(stdout);
    assert(scanf("%llx",&r)==1);
    return r;
}
static uint64_t guard(void *p) { (void)p; return rpc("guard",0,0); }
static bool load(void *p,unsigned reg,uint32_t *out) {
    (void)p; *out=rpc("read",reg,0); return true;
}
static bool store(void *p,unsigned reg,uint32_t v) {
    (void)p; return rpc("write",reg,v)==1;
}
int main(int argc,char **argv) {
    if (argc==1) { faults(false); faults(true); return 0; }
    assert(argc==2 && !strcmp(argv[1],"--q35"));
    struct pro112_drain d={0};
    struct pro112_drain_io io={&d,guard,load,store,true,rpc("replay",0,0)==1};
    bool ok=pro112_drain_exercise(&d,io);
    assert(!pro112_drain_exercise(&d,io));
    printf("done %u %u %u %u\n",ok,d.attempts,d.polls,d.reads);
    return 0;
}
