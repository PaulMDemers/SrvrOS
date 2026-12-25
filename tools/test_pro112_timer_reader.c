/* Run the diagnostic sampler with the real read-only byte transport. */
#include "../kernel/diagnostics/pro112_smc_timer.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "smc_model.h"

struct fixture {
    struct model m;
    struct pro112_timer_reader reader;
    unsigned step,guards,loss,corrupt,bad_step;
    bool reverse,late;
};
static void command(void *ctx,uint8_t value) {
    struct fixture *f=ctx;
    assert(!f->m.status && f->step<5 && value==(f->step<2?0x13:0x10));
    unsigned step=f->step++;
    static const unsigned lengths[]={6,6,1,2,1};
    static const uint8_t replies[][6]={
        {1,'u','i','8',' ',0xc0},{2,'u','i','1','6',0xc0},{1},{0x12,0x34},{1}
    };
    f->m=(struct model){.length=lengths[step]};
    memcpy(f->m.reply,replies[step],6);
    if (f->corrupt && f->bad_step==step) {
        unsigned bit=f->corrupt-1;
        f->m.reply[bit/8]^=1u<<(bit%8);
    }
    model_command(&f->m,value);
}
static void argument(void *ctx,uint8_t value) {
    struct fixture *f=ctx;
    model_argument(&f->m,value);
    if (f->m.args==5)
        assert(value==f->m.length && !memcmp(f->m.key,(f->step%2)?"NATJ":"NATi",4));
}
static uint64_t held(void *ctx) {
    struct fixture *f=ctx;
    struct pro112_timer_sample nested;
    assert(!pro112_timer_sample(&f->reader,&nested));
    if (++f->guards==f->loss) return f->late?600000:f->reverse?1:0;
    return 1000+f->guards;
}
static unsigned run(struct fixture f,bool expected) {
    struct smc_transport t;
    smc_transport_init(&t,(struct smc_io){&f,model_status,model_read,command,argument});
    f.reader=(struct pro112_timer_reader){.transport=&t,.guard=held,.ctx=&f};
    struct pro112_timer_sample out={.remaining=77,.job=12};
    assert(pro112_timer_sample(&f.reader,&out)==expected);
    if (expected) {
        assert(!f.reader.failed && f.step==5 && f.m.reads==1 && out.remaining==0x1234 &&
               out.job==1 && out.start_us==1001 && out.end_us==1000+f.guards);
    } else {
        unsigned n=f.guards;
        assert(f.reader.failed && out.remaining==77 && out.job==12 && !out.start_us);
        assert(!pro112_timer_sample(&f.reader,&out) && f.guards==n);
    }
    return f.guards;
}
int main(void) {
    unsigned count=run((struct fixture){0},true);
    for (unsigned i=1;i<=count;i++) {
        run((struct fixture){.loss=i},false);
        if (i>1) {
            run((struct fixture){.loss=i,.reverse=true},false);
            run((struct fixture){.loss=i,.late=true},false);
        }
    }
    for (unsigned step=0;step<2;step++) {
        for (unsigned bit=1;bit<=40;bit++)
            run((struct fixture){.bad_step=step,.corrupt=bit},false);
        run((struct fixture){.bad_step=step,.corrupt=48},false);
    }
    for (unsigned step=2;step<=4;step+=2)
        for (unsigned bit=1;bit<=8;bit++)
            run((struct fixture){.bad_step=step,.corrupt=bit},false);
    printf("PASS Pro timer reader, %u guard points, %u clock faults and 98 descriptor/job changes\n",
           count,2*(count-1));
}
