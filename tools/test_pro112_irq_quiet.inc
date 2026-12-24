#include "../kernel/diagnostics/pro112_irq_quiet.c"
static uint64_t clock_ticks;
static unsigned forwarded, reads, fail_at;
static uint32_t priority, lint, pic;
static bool timer_ready, routing;
static struct pro112_bank banks[8];

uint64_t timer_ticks(void) { return clock_ticks; }
bool timer_idle_wakeup_ready(void) { return timer_ready; }
uint16_t irq_legacy_pic_mask(void) { return pic; }
bool lapic_s3_read_routing(uint32_t *tpr,uint32_t *l0,uint32_t *l1) {
    *tpr=priority;
    *l0=lint;
    *l1=0x400;
    return routing;
}
bool pro112_irq_bank(unsigned bank,struct pro112_bank *out) {
    unsigned pos=reads++%14;
    assert(bank==(pos<7 ? pos+1 : 14-pos));
    *out=banks[bank];
    return reads!=fail_at;
}
void __real_isr_dispatch(struct isr_frame *frame) {
    forwarded++;
    if (frame->vector==32) clock_ticks++;
}
void __real_irq1_legacy_dispatch(void) { forwarded++; }
static void dispatch(unsigned v) {
    struct isr_frame frame={.vector=v};
    unsigned old=forwarded;
    __wrap_isr_dispatch(&frame);
    assert(forwarded==old+1 && frame.vector==v);
}
static void reset_irq(void) {
    memset(&watch,0,sizeof watch);
    memset(banks,0,sizeof banks);
    forwarded=reads=priority=fail_at=0;
    pic=65535;
    clock_ticks=7;
    lint=65536;
    timer_ready=routing=true;
    banks[1].irr=1;
    banks[5].tmr=256;
    pro112_irq_begin();
}
static void test_irq(void) {
    watch.active=false;
    dispatch(36);
    assert(!watch.failed);
    for (unsigned v=0;v<256;v++) {
        reset_irq();
        dispatch(v);
        if (v==32 || v==128) {
            assert(pro112_irq_check(0));
            continue;
        }
        dispatch(96);
        assert(watch.failed && watch.first==v && !pro112_irq_check(0));
    }
    reset_irq();
    __wrap_irq1_legacy_dispatch();
    assert(watch.first==9 && forwarded==1 && watch.failed);
    for (unsigned i=32;i<256;i++) {
        uint32_t bit=1u<<(i%32);
        reset_irq();
        banks[i/32].isr|=bit;
        assert(!pro112_irq_check(0));
        reset_irq();
        banks[i/32].irr|=bit;
        assert(pro112_irq_check(0)==(i==32));
        reset_irq();
        assert(pro112_irq_check(0));
        banks[i/32].tmr^=bit;
        assert(!pro112_irq_check(1));
    }
    for (unsigned i=1;i<=14;i++) {
        reset_irq();
        fail_at=i;
        assert(!pro112_irq_check(0) && !pro112_irq_intact());
    }
    reset_irq(); banks[1].tmr=1; assert(!pro112_irq_check(0));
    reset_irq(); pic^=1; assert(!pro112_irq_check(0));
    reset_irq(); priority=1; assert(!pro112_irq_check(0));
    reset_irq(); routing=false; assert(!pro112_irq_check(0));
    reset_irq(); clock_ticks++; assert(!pro112_irq_check(0));
    reset_irq(); pro112_irq_begin(); assert(!pro112_irq_check(0));
    reset_irq(); assert(!pro112_irq_check(1) && !pro112_irq_check(0));
    reset_irq(); assert(pro112_irq_check(0)); lint^=1; assert(!pro112_irq_check(1));
    for (unsigned i=0;i<3;i++) {
        reset_irq();
        for (unsigned j=0;j<3;j++) assert(pro112_irq_check(j));
        if (i) dispatch(32);
        timer_ready=i!=1;
        assert(pro112_irq_check(3)==(i==2));
        assert(!pro112_irq_check(4));
    }
    puts("PASS dispatch forwarding, sticky refusal, 224 ISR/IRR/TMR bits, routing and clock continuity");
}
