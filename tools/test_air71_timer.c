/* Real masked programming path with simulated current-count and PM reads. */
#define SRVROS_AIR71_CPU_WAKE
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/src/arch/x86_64/lapic.c"

static uint32_t regs[1024];
static uint64_t clock_us, target;
static unsigned fault;
#define INITIAL regs[LAPIC_TIMER_INITIAL_COUNT_OFFSET/4]
#define CURRENT regs[LAPIC_TIMER_CURRENT_COUNT_OFFSET/4]
#define MODE regs[LAPIC_LVT_TIMER_OFFSET/4]

bool timer_reference_ready(void) { return fault!=10; }
uint64_t timer_ticks(void) { return 12; }
void console_printf(const char *s,...) { (void)s; }
bool timer_delay_us(uint64_t us) {
    assert(MODE==(LAPIC_TIMER_MASKED|32));
    if (us==50000) {
        clock_us+=us;
        CURRENT-=312500;
        if (fault==1) regs[LAPIC_TIMER_DIVIDE_OFFSET/4]=2;
        return true;
    }
    if (fault==3) return false;
    clock_us+=fault==4 ? 20000 : us;
    /* Model a positive current count on the first read after programming. */
    CURRENT=fault==5 ? 0 : 1;
    target=clock_us+(20000-us-200);
    return true;
}
uint64_t timer_monotonic_us(void) {
    if (target && INITIAL && INITIAL!=UINT32_MAX) {
        assert(MODE==(LAPIC_TIMER_MASKED|32));
        if (fault==6) return clock_us-1;
        if (fault==7) return clock_us+51;
        if (fault==8) return clock_us; /* stopped counter and reference */
        if (clock_us>=target) {
            CURRENT=0;
            target=0;
            if (fault==9) clock_us+=175;
        }
        clock_us++;
    }
    return clock_us;
}

static void reset(unsigned scenario) {
    memset(regs,0,sizeof(regs));
    lapic=regs;
    clock_us=1000;target=0;fault=scenario;
    CURRENT=UINT32_MAX;
}
int main(void) {
    assert(!air71_count(0,10000,0) && !air71_count(62500,100,100));
    assert(!air71_count(62500,100,101) && !air71_count(62500,500,1));
    assert(!air71_count(UINT32_MAX,20000,0) && !air71_count(62500,20001,0));
    assert(air71_count(62500,20000,0)==123750);
    assert(air71_count(62500,20000,300)==121875);
    reset(0);
    lapic_timer_init(32,10000000);
    assert(air71_program.expired==8 && !air71_program.fault && air71_program.refused==2);
    assert(MODE==(LAPIC_TIMER_PERIODIC|32) && INITIAL==62500);
    /* The fake register bank does not reload CURRENT on the final write. */
    assert(!air71_program.periodic && !air71_probe_ok(&air71_program));
    CURRENT=INITIAL;
    assert(timer_idle_wakeup_ready());
    air71_program.periodic=true;
    struct timer_plan p={0};
    air71_plan(&p,&air71_program,1000,1300);
    assert(p.accepted==1 && p.latest_us==20850);
    air71_check_plan(&p,21000);
    assert(p.min_margin==150 && p.max_margin==150 && !p.unsafe);
    air71_plan(&p,&air71_program,1000,1300);
    air71_check_plan(&p,20850);
    assert(p.unsafe==1);
    air71_plan(&p,&air71_program,1000,20700);
    air71_plan(&p,&air71_program,UINT64_MAX-100,UINT64_MAX);
    air71_plan(&p,&air71_program,1000,999);
    assert(!p.latest_us && p.fallback==3);
    for (unsigned i=1;i<=10;i++) {
        if (i==2) continue;
        reset(i);
        lapic_timer_init(32,10000000);
        assert(MODE==(LAPIC_TIMER_PERIODIC|32) && INITIAL==(i==10 ? 10000000u : 62500u));
        assert(regs[LAPIC_TIMER_DIVIDE_OFFSET/4]==3);
        if (i!=10) assert(air71_program.fault==i);
        assert(!air71_probe_ok(&air71_program));
        air71_plan(&p,&air71_program,1000,1001);
        assert(!p.latest_us);
    }
    puts("PASS masked countdown, absolute deadline, cost and periodic fallback");
}
