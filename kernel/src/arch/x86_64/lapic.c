#include <srvros/console.h>
#include <srvros/vmm.h>
#include <srvros/timer.h>

#include "lapic.h"

#include <stdint.h>

#define IA32_APIC_BASE_MSR 0x1b
#define IA32_APIC_BASE_ENABLE (1ull << 11)
#define LAPIC_BASE_MASK 0x000ffffffffff000ull
#define LAPIC_EOI_OFFSET 0x0b0
#define LAPIC_SPURIOUS_OFFSET 0x0f0
#define LAPIC_TASK_PRIORITY_OFFSET 0x080
#define LAPIC_LVT_TIMER_OFFSET 0x320
#define LAPIC_LVT_LINT0_OFFSET 0x350
#define LAPIC_LVT_LINT1_OFFSET 0x360
#define LAPIC_LINT_CONFIG_MASK 0x1a7ffu /* Exclude delivery status and remote IRR. */
#define LAPIC_TIMER_INITIAL_COUNT_OFFSET 0x380
#define LAPIC_TIMER_CURRENT_COUNT_OFFSET 0x390
#define LAPIC_TIMER_MASKED (1u << 16)
#define LAPIC_TIMER_DIVIDE_OFFSET 0x3e0
#define LAPIC_VIRTUAL_BASE 0xffffc000fee00000ull
#define LAPIC_TIMER_PERIODIC (1u << 17)
#define LAPIC_SPURIOUS_ENABLE (1u << 8)

static volatile uint32_t *lapic;
static uint32_t idle_timer_count;
static uint64_t boot_apic_base;

static uint64_t rdmsr(uint32_t msr) {
    uint32_t low;
    uint32_t high;
    __asm__ volatile ("rdmsr" : "=a"(low), "=d"(high) : "c"(msr));
    return ((uint64_t)high << 32) | low;
}

bool lapic_init(void) {
    uint64_t apic_base = rdmsr(IA32_APIC_BASE_MSR);
    uint64_t physical = apic_base & LAPIC_BASE_MASK;

    if ((apic_base & IA32_APIC_BASE_ENABLE) == 0 || physical == 0) {
        console_write("lapic: disabled\n");
        return false;
    }

    if (!vmm_map_page(LAPIC_VIRTUAL_BASE,
            physical,
            VMM_PAGE_WRITABLE | VMM_PAGE_CACHE_DISABLE | VMM_PAGE_NO_EXECUTE)) {
        console_write("lapic: mapping failed\n");
        return false;
    }

    lapic = (volatile uint32_t *)LAPIC_VIRTUAL_BASE;
    boot_apic_base = apic_base;
    lapic[LAPIC_SPURIOUS_OFFSET / sizeof(uint32_t)] = LAPIC_SPURIOUS_ENABLE | 0xff;
    console_printf("lapic: mapped phys=%x virt=%x\n", physical, LAPIC_VIRTUAL_BASE);
    return true;
}

/* CPU0 rehearsal only. The caller must attempt restoration even when
 * a readback fails after the first write. Never change a one-shot timer. */
bool lapic_pause_periodic_timer(bool *changed) {
    *changed = false;
    uint32_t periodic = LAPIC_TIMER_PERIODIC | 32;
    if (!lapic || !idle_timer_count || rdmsr(IA32_APIC_BASE_MSR) != boot_apic_base ||
        lapic[LAPIC_SPURIOUS_OFFSET/4] != (LAPIC_SPURIOUS_ENABLE | 0xff) ||
        lapic[LAPIC_LVT_TIMER_OFFSET/4] != periodic || lapic[LAPIC_TIMER_DIVIDE_OFFSET/4] != 3 ||
        lapic[LAPIC_TIMER_INITIAL_COUNT_OFFSET/4] != idle_timer_count) return false;

    *changed = true;
    lapic[LAPIC_LVT_TIMER_OFFSET/4] = periodic | LAPIC_TIMER_MASKED;
    if (lapic[LAPIC_LVT_TIMER_OFFSET/4] != (periodic | LAPIC_TIMER_MASKED)) return false;
    lapic[LAPIC_TIMER_INITIAL_COUNT_OFFSET/4] = 0;
    return lapic[LAPIC_TIMER_INITIAL_COUNT_OFFSET/4] == 0 &&
        lapic[LAPIC_TIMER_CURRENT_COUNT_OFFSET/4] == 0;
}

bool lapic_periodic_timer_paused(void) {
    return lapic && idle_timer_count && rdmsr(IA32_APIC_BASE_MSR) == boot_apic_base &&
        lapic[LAPIC_LVT_TIMER_OFFSET/4] == (LAPIC_TIMER_PERIODIC | LAPIC_TIMER_MASKED | 32) &&
        !lapic[LAPIC_TIMER_INITIAL_COUNT_OFFSET/4] && !lapic[LAPIC_TIMER_CURRENT_COUNT_OFFSET/4];
}

bool lapic_resume_timer(void) {
    if (!lapic || !idle_timer_count || rdmsr(IA32_APIC_BASE_MSR) != boot_apic_base)
        return false;
    lapic[LAPIC_SPURIOUS_OFFSET / 4] = LAPIC_SPURIOUS_ENABLE | 0xff;
    lapic[LAPIC_TIMER_DIVIDE_OFFSET / 4] = 3;
    lapic[LAPIC_LVT_TIMER_OFFSET / 4] = LAPIC_TIMER_PERIODIC | 32;
    lapic[LAPIC_TIMER_INITIAL_COUNT_OFFSET / 4] = idle_timer_count;
    return lapic[LAPIC_LVT_TIMER_OFFSET / 4] == (LAPIC_TIMER_PERIODIC | 32) &&
        lapic[LAPIC_TIMER_DIVIDE_OFFSET / 4] == 3 &&
        lapic[LAPIC_TIMER_INITIAL_COUNT_OFFSET / 4] == idle_timer_count &&
        lapic[LAPIC_TIMER_CURRENT_COUNT_OFFSET / 4] != 0;
}

bool lapic_s3_read_routing(uint32_t *task_priority, uint32_t *lint0, uint32_t *lint1) {
    if (!lapic || rdmsr(IA32_APIC_BASE_MSR) != boot_apic_base) return false;
    *task_priority = lapic[LAPIC_TASK_PRIORITY_OFFSET / 4] & 0xff;
    *lint0 = lapic[LAPIC_LVT_LINT0_OFFSET / 4] & LAPIC_LINT_CONFIG_MASK;
    *lint1 = lapic[LAPIC_LVT_LINT1_OFFSET / 4] & LAPIC_LINT_CONFIG_MASK;
    return true;
}

bool lapic_s3_restore_routing(uint32_t task_priority, uint32_t lint0, uint32_t lint1) {
    if (!lapic || rdmsr(IA32_APIC_BASE_MSR) != boot_apic_base) return false;
    lapic[LAPIC_TASK_PRIORITY_OFFSET / 4] = task_priority & 0xff;
    lapic[LAPIC_LVT_LINT0_OFFSET / 4] = lint0 & LAPIC_LINT_CONFIG_MASK;
    lapic[LAPIC_LVT_LINT1_OFFSET / 4] = lint1 & LAPIC_LINT_CONFIG_MASK;
    uint32_t priority, l0, l1;
    return lapic_s3_read_routing(&priority, &l0, &l1) &&
        priority == task_priority && l0 == lint0 && l1 == lint1;
}

#ifdef SRVROS_AIR71_CPU_WAKE
#include "../../air71_timer.h"
struct timer_probe air71_program;

/* Calibration already selected masked one-shot mode. Do not touch LVT,
 * the divider, routing or EOI. No HLT or dependency on IRQ delivery here. */
static bool masked_config(void) {
    return lapic[LAPIC_LVT_TIMER_OFFSET/4]==(LAPIC_TIMER_MASKED|32) &&
           lapic[LAPIC_TIMER_DIVIDE_OFFSET/4]==3;
}

static void masked_deadlines(uint32_t period) {
    struct timer_probe *t=&air71_program;
    t->period=period;
    if (!masked_config() || !timer_reference_ready()) { t->fault=1; return; }
    /* Both expired and too-close requests must refuse before any write. */
    uint64_t now=timer_monotonic_us();
    t->refused+=!air71_count(period,now,now);
    t->refused+=!air71_count(period,now+AIR71_MIN_US-1,now);
    if (t->refused!=2) { t->fault=2; return; }
    for (unsigned i=0;i<AIR71_TRIES;i++) {
        uint64_t start=timer_monotonic_us(),target=start+20000;
        /* Vary the time already spent in this interval. */
        if (!timer_delay_us(25u<<i) || !masked_config()) { t->fault=3; break; }
        uint64_t before=timer_monotonic_us();
        uint32_t count=air71_count(period,target,before);
        if (before<start || !count) { t->fault=4; break; }
        lapic[LAPIC_TIMER_INITIAL_COUNT_OFFSET/4]=count;
        t->writes++;
        uint32_t initial=lapic[LAPIC_TIMER_INITIAL_COUNT_OFFSET/4];
        uint32_t current=lapic[LAPIC_TIMER_CURRENT_COUNT_OFFSET/4];
        uint64_t after=timer_monotonic_us();
        if (initial!=count || !current || current>count || !masked_config()) { t->fault=5; break; }
        if (after<before) { t->fault=6; break; }
        uint64_t cost=after-before;
        t->cost_sum+=cost;
        if (cost>t->cost_max) t->cost_max=cost;
        if (cost>AIR71_COST_LIMIT_US) { t->fault=7; break; }
        /* Independent iteration limit if the PM reference stops. */
        uint64_t end=after;
        for (unsigned spin=0;spin<1000000 && current;spin++) {
            current=lapic[LAPIC_TIMER_CURRENT_COUNT_OFFSET/4];
            end=timer_monotonic_us();
            if (end<after || end>=target || current>count) break;
            __asm__ volatile("pause");
        }
        if (current || end<after || end>=target) { t->fault=8; break; }
        uint64_t lead=target-end;
        if (!t->min_lead || lead<t->min_lead) t->min_lead=lead;
        if (lead>t->max_lead) t->max_lead=lead;
        t->expired++;
        if (lead<AIR71_COST_LIMIT_US || lead>AIR71_LEAD_US+AIR71_COST_LIMIT_US) {
            t->fault=9; break;
        }
    }
    /* Stop any incomplete countdown before the normal periodic startup. */
    lapic[LAPIC_TIMER_INITIAL_COUNT_OFFSET/4]=0;
}
#endif

void lapic_timer_init(uint8_t vector, uint32_t initial_count) {
#ifdef SRVROS_AIR71_CPU_WAKE
    air71_program=(struct timer_probe){0};
#endif
    idle_timer_count=0;
    if (lapic == 0) {
        return;
    }

    lapic[LAPIC_TIMER_DIVIDE_OFFSET / sizeof(uint32_t)] = 0x3; /* Divide by 16. */
    bool calibrated = false;
    if (timer_reference_ready()) {
        lapic[LAPIC_LVT_TIMER_OFFSET / sizeof(uint32_t)] = LAPIC_TIMER_MASKED | vector;
        lapic[LAPIC_TIMER_INITIAL_COUNT_OFFSET / sizeof(uint32_t)] = 0xffffffffu;
        uint64_t start = timer_monotonic_us();
        uint32_t before = lapic[LAPIC_TIMER_CURRENT_COUNT_OFFSET / sizeof(uint32_t)];
        if (timer_delay_us(50000)) {
            uint32_t after = lapic[LAPIC_TIMER_CURRENT_COUNT_OFFSET / sizeof(uint32_t)];
            uint64_t elapsed = timer_monotonic_us() - start;
            uint64_t per_tick = elapsed ? (uint64_t)(before - after) * 10000 / elapsed : 0;
            if (before > after && after != 0 && per_tick > 0 && per_tick <= UINT32_MAX) {
                initial_count = (uint32_t)per_tick;
                calibrated = true;
            }
        }
    }
#ifdef SRVROS_AIR71_CPU_WAKE
    if (calibrated && vector==32) {
        masked_deadlines(initial_count);
        if (air71_program.fault) lapic[LAPIC_TIMER_DIVIDE_OFFSET/4]=3;
    }
#endif
    lapic[LAPIC_LVT_TIMER_OFFSET / sizeof(uint32_t)] = LAPIC_TIMER_PERIODIC | vector;
    lapic[LAPIC_TIMER_INITIAL_COUNT_OFFSET / sizeof(uint32_t)] = initial_count;
    if(calibrated && vector==32)idle_timer_count=initial_count;
#ifdef SRVROS_AIR71_CPU_WAKE
    air71_program.periodic=idle_timer_count &&
        lapic[LAPIC_LVT_TIMER_OFFSET/4]==(LAPIC_TIMER_PERIODIC|32) &&
        lapic[LAPIC_TIMER_DIVIDE_OFFSET/4]==3 &&
        lapic[LAPIC_TIMER_INITIAL_COUNT_OFFSET/4]==idle_timer_count &&
        lapic[LAPIC_TIMER_CURRENT_COUNT_OFFSET/4]>0;
#endif
    console_printf("lapic: timer vector=%u initial_count=%u calibrated=%s target=100Hz\n",
        (uint64_t)vector, (uint64_t)initial_count, calibrated ? "yes" : "no");
}

void lapic_send_eoi(void) {
    if (lapic != 0) {
        lapic[LAPIC_EOI_OFFSET / sizeof(uint32_t)] = 0;
    }
}

/* Intel SDM vol.3, local APIC register map: 32-bit words on 16-byte
 * boundaries. ISR/IRR/TMR are read-only. LINT0 is read without modification. */
static uint32_t snapshot_read(unsigned offset) {
#ifdef SRVROS_LAPIC_HOST_TEST
    extern uint32_t lapic_test_read(unsigned);
    return lapic_test_read(offset);
#else
    return lapic[offset/sizeof(uint32_t)];
#endif
}
bool timer_idle_wakeup_ready(void) {
    return lapic && idle_timer_count && timer_reference_ready() && timer_ticks() &&
        snapshot_read(LAPIC_LVT_TIMER_OFFSET)==(LAPIC_TIMER_PERIODIC|32) &&
        snapshot_read(LAPIC_TIMER_INITIAL_COUNT_OFFSET)==idle_timer_count &&
        snapshot_read(LAPIC_TIMER_CURRENT_COUNT_OFFSET)>0 &&
        snapshot_read(LAPIC_TIMER_DIVIDE_OFFSET)==3;
}
bool lapic_vector_snapshot(uint8_t vector,struct lapic_vector_state *out) {
    if(!out)return false;
    *out=(struct lapic_vector_state){0};
    if(!lapic || vector<32 || vector==255)return false;
    unsigned bank=(vector/32)*16;
    uint32_t mask=1u<<(vector%32);
    bool isr=(snapshot_read(0x100+bank)&mask)!=0;
    bool irr=(snapshot_read(0x200+bank)&mask)!=0;
    bool tmr=(snapshot_read(0x180+bank)&mask)!=0;
    out->bits=(isr?1u:0u)|(irr?2u:0u)|(tmr?4u:0u);
    out->lint0=snapshot_read(0x350);
    return true;
}

#ifdef SRVROS_AIR71_CPU_WAKE
#include "air71_delivery.inc"
#endif
