/* Disposable guest only. A dedicated virtual UART is a private socket to the test controller.
 * There is deliberately no physical SMC port or generic key write path.
 * Read transactions go through the ordinary kernel transport. The two
 * fixture-only messages D and S stage six seconds and request poweroff. */
#include "pro112_smc_timer.h"

enum { SERIAL=0x508, SECONDS=6 };
static struct {
    struct smc_transport transport;
    struct pro112_timer_reader reader;
    uint64_t staged;
    uint8_t op,args[5],reply[6],status;
    unsigned used,pos;
    bool failed;
} link_smc;

static bool serial_byte(uint8_t *byte,bool send) {
    uint64_t start=timer_monotonic_us();
    for (unsigned i=0;i<500000 && timer_monotonic_us()-start<250000;i++) {
        uint8_t status=inb(SERIAL+5);
        if (status&0x1e) break;
        if (!(status&(send?0x20:1))) continue;
        if (send) outb(SERIAL,*byte);
        else *byte=inb(SERIAL);
        return true;
    }
    link_smc.failed=true;
    return false;
}

static bool exchange(uint8_t op,uint8_t *args,unsigned length,unsigned reply) {
    if (link_smc.failed || !serial_byte(&op,true)) return false;
    for (unsigned i=0;i<length;i++) if (!serial_byte(args+i,true)) return false;
    for (unsigned i=0;i<reply;i++) if (!serial_byte(link_smc.reply+i,false)) return false;
    return true;
}

static uint64_t model_held(void *ctx) {
    return ctx==&link_smc && !link_smc.failed ? timer_monotonic_us() : 0;
}
static uint8_t model_status(void *ctx) {
    CHECK(ctx==&link_smc);
    return link_smc.status;
}
static void model_command(void *ctx,uint8_t value) {
    CHECK(ctx==&link_smc && !link_smc.status && (value==0x13 || value==0x10));
    link_smc.op=value;
    link_smc.used=link_smc.pos=0;
    link_smc.status=4;
}
static void model_argument(void *ctx,uint8_t value) {
    CHECK(ctx==&link_smc && link_smc.status==4 && link_smc.used<5);
    link_smc.args[link_smc.used++]=value;
    if (link_smc.used==5) {
        CHECK(value && value<=sizeof link_smc.reply);
        if (exchange(link_smc.op,link_smc.args,5,value)) link_smc.status=5;
    }
}
static uint8_t model_read(void *ctx) {
    CHECK(ctx==&link_smc && link_smc.status==5 && link_smc.pos<link_smc.args[4]);
    uint8_t value=link_smc.reply[link_smc.pos++];
    if (link_smc.pos==link_smc.args[4]) link_smc.status=0;
    return value;
}

static struct pro112_timer_sample snapshot_timer(void) {
    struct pro112_timer_sample s;
    CHECK(pro112_timer_sample(&link_smc.reader,&s) && s.job_flags==0xc0 && s.timer_flags==0xc0);
    return s;
}
static void model_prepare(void) {
    CHECK(sources_off() && cold() && !link_smc.reader.transport);
    outb(SERIAL+3,0x80); outb(SERIAL,1); outb(SERIAL+1,0);
    outb(SERIAL+3,3); outb(SERIAL+1,0); outb(SERIAL+2,7);
    smc_transport_init(&link_smc.transport,(struct smc_io){
        &link_smc,model_status,model_read,model_command,model_argument});
    link_smc.reader=(struct pro112_timer_reader){
        .transport=&link_smc.transport,.guard=model_held,.ctx=&link_smc};
    struct pro112_timer_sample s=snapshot_timer();
    if (s.job || s.remaining) {
        CHECK(scenario("srvros.vtd-test=storage-smc-held") || scenario("srvros.vtd-test=storage-smc-foreign"));
        console_write("vtd-guest: inherited SMC state, no changes or DMA grant\n");
        finish(true);
    }
    uint8_t duration[]={0,SECONDS},job=1;
    /* The duration might start running on the first message. A later
     * readback must never extend the original software deadline. */
    link_smc.staged=timer_monotonic_us();
    CHECK(link_smc.staged);
    if (!exchange('D',duration,2,1) || link_smc.reply[0]!='D') {
        CHECK(scenario("srvros.vtd-test=storage-smc-stage"));
        console_write("vtd-guest: uncertain SMC duration, no job or DMA grant\n");
        finish(true);
    }
    s=snapshot_timer();
    CHECK(!s.job && s.remaining==SECONDS && sources_off() && cold());
    if (scenario("srvros.vtd-test=storage-smc-stale")) CHECK(timer_delay_us(600000));
    uint64_t now=timer_monotonic_us();
    CHECK(now>=s.end_us && s.start_us>=link_smc.staged);
    if (now-link_smc.staged>=500000) {
        CHECK(scenario("srvros.vtd-test=storage-smc-stale"));
        console_write("vtd-guest: stale SMC duration, no job or DMA grant\n");
        finish(true);
    }
    if (!exchange('S',&job,1,1) || link_smc.reply[0]!='S') {
        CHECK(scenario("srvros.vtd-test=storage-smc-ack"));
        console_write("vtd-guest: uncertain SMC job, no retry or DMA grant\n");
        for (;;) __asm__ volatile("cli; hlt":::"memory");
    }
    s=snapshot_timer();
    CHECK(s.job==1 && s.remaining==SECONDS && timer_delay_us(1100000));
    s=snapshot_timer();
    CHECK(s.job==1);
    if (s.remaining==SECONDS) {
        CHECK(scenario("srvros.vtd-test=storage-smc-stuck"));
        console_write("vtd-guest: SMC countdown unchanged, no refresh or DMA grant\n");
        finish(true);
    }
    CHECK(s.remaining==SECONDS-1 && sources_off() && cold());
    console_write("vtd-guest: SMC job stable, countdown advanced before handoff\n");
}
static void model_check(unsigned minimum) {
    static unsigned last=SECONDS-1;
    struct pro112_timer_sample s=snapshot_timer();
    /* Compare against the earliest possible origin as well as the
     * controller's rounded counter. Reserve at least minimum-1 seconds. */
    CHECK(s.job==1 && s.remaining>=minimum && s.remaining<=last &&
          s.end_us-link_smc.staged<(SECONDS-minimum+1)*1000000ull);
    last=s.remaining;
}
