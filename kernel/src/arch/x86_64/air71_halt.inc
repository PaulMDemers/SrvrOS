/* CPU0 only. Use RTC update-ended IRQs as an independent wake source.
 * The clock, rate, alarm and NMI policy are unchanged. IRQ8 starts masked.
 * Port 0x70 uses the same NMI-enabled indexing as the boot RTC reader. */
#include <srvros/acpi.h>
#include <srvros/irq_handlers.h>
#include "ioapic.h"
#include "irq.h"
#include "io.h"

static struct rtc_guard {
    volatile unsigned edges, invalid, waiting, vector, resume;
    volatile uint64_t last, gap;
    uint64_t token, age, returned;
    unsigned saved, enabled, entered, clean, fault;
} guard;

#ifdef SRVROS_DELIVERY_HOST_TEST
static uint8_t guard_read(uint8_t reg);
static void guard_mode(uint8_t mode);
static void guard_hlt(void);
static char air71_halt_resume[1];
#else
static uint8_t guard_read(uint8_t reg) {
    outb(0x70,reg);
    return inb(0x71);
}
static void guard_mode(uint8_t mode) {
    outb(0x70,0x0b);
    outb(0x71,mode);
}
extern char air71_halt_resume[];
static __attribute__((noinline)) void guard_hlt(void) {
    __asm__ volatile("sti; hlt; .global air71_halt_resume\nair71_halt_resume: cli" ::: "memory");
}
#endif

void air71_halt_frame(uint64_t vector,uint64_t cs,uint64_t rip) {
    repeat_interrupt(vector);
    if (!guard.waiting) return;
    guard.waiting=0;
    guard.vector=vector;
    guard.resume=!(cs&3) && rip==(uintptr_t)air71_halt_resume;
}

static bool guard_vector(unsigned bits) {
    struct lapic_vector_state state;
    return lapic_vector_snapshot(40,&state) && state.bits==bits;
}

static bool guard_irq(void *unused) {
    (void)unused;
    uint8_t status=guard_read(0x0c);
    if ((status&0x90)!=0x90 || !guard_vector(1)) {
        guard.invalid=1;
        return true;
    }
    uint64_t now=timer_monotonic_us();
    guard.gap=now-guard.last;
    guard.last=now;
    guard.edges++;
    if (guard.edges==2 && !guard.invalid && !air71_pair.target) air71_pair.request=1;
    return true;
}

static bool guard_route(uint32_t value) {
    uint32_t low,high;
    return ioapic_read_gsi(8,&low,&high) && low==value && !high;
}

/* Enter and return with IF clear. Only claim the untouched reset route. */
static bool guard_start(void) {
    if (acpi_irq_override(8) || !(irq_legacy_pic_mask()&(1u<<8)) ||
        !guard_route(1u<<16) || !guard_vector(0) || !(guard_read(0xd)&128)) return false;
    guard.saved=guard_read(0xb);
    if (guard.saved&0xf0) return false; /* SET or another IRQ owner */
    guard.token=irq_handler_register(8,guard_irq,NULL);
    if (!guard.token || !ioapic_prepare_gsi(8,40,false,false)) return false;
    (void)guard_read(0xc);
    if (!ioapic_mask_gsi(8,false) || !guard_route(40)) return false;
    guard.enabled=1;
    guard_mode(guard.saved|0x10);
    return guard_read(0xb)==(guard.saved|0x10);
}

static bool guard_stop(void) {
    if (!guard.token) return true;
    if (guard.enabled) {
        guard_mode(guard.saved);
        (void)guard_read(0xc);
    }
    bool masked=ioapic_mask_gsi(8,true);
    if (!masked || guard_read(0xb)!=guard.saved || !guard_vector(0) ||
        !ioapic_restore_masked_gsi(8,1u<<16,0) || !guard_route(1u<<16)) return false;
    return irq_handler_remove(guard.token);
}

/* Only attempt HLT soon after the second observed RTC edge, at the
 * beginning of a fresh periodic tick. Keep the periodic clock throughout
 * qualification. No waiting for RTC delivery with IF masked. */
static bool guard_qualify(void) {
    uint64_t start=timer_monotonic_us(), tick=0;
    for (unsigned i=0;i<30000000;i++) {
        if (guard.invalid || timer_monotonic_us()-start>2200000) break;
        if (guard.edges>=2) {
            if (!tick) tick=timer_ticks();
            if (timer_ticks()!=tick && air71_pair.target) return true;
            if (timer_monotonic_us()-guard.last>25000) break;
        }
        delivery_poll();
    }
    return false;
}

static bool guard_ready(void) {
    guard.age=timer_monotonic_us()-guard.last;
    return guard.edges==2 && !guard.invalid && guard.gap>=990000 && guard.gap<=1010000 &&
        guard.age<=25000 && guard_route(40) && guard_vector(0) &&
        guard_read(0xb)==(guard.saved|0x10);
}

static void guard_sleep(void) {
    guard.entered=1;
    guard.waiting=1;
    guard_hlt();
    guard.waiting=0;
    guard.returned=timer_monotonic_us()-delivery.start;
    if (delivery.armed) {
        delivery.fault=4;
        delivery_restore();
    }
    if (!guard.resume || guard.vector!=32 || guard.edges!=2 || guard.invalid ||
        guard.returned<delivery.elapsed || guard.returned-delivery.elapsed>500) guard.fault=4;
}

bool air71_guarded_test(void) {
    if (!air71_probe_ok(&air71_program)) {
        guard.fault=1;
        return air71_delivery_test(); /* existing no-write refusal */
    }
    if (!(delivery_lock()&512)) return false;
    uint64_t before=timer_ticks();
    bool started=timer_idle_wakeup_ready() && guard_start();
    delivery_unlock();
    bool qualified=started && guard_qualify();
    delivery_lock();
    air71_pair.request=0;
    if (!started) guard.fault=2;
    else if (!qualified || !guard_ready()) guard.fault=3;
    delivery_unlock();
    bool running=true;
    if (!guard.fault) running=air71_delivery_test();
    else delivery.fault=1;
    delivery_lock();
    guard.clean=guard_stop();
    if (!guard.clean) guard.fault=5;
    if (!guard.entered && !guard.fault) guard.fault=6;
    delivery_unlock();
    return running && guard.clean && timer_idle_wakeup_ready() &&
        (!started || timer_ticks()!=before);
}

static void guard_report(void) {
    console_printf("cpu-pair: v=1 counts=%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
        air71_pair.start,air71_pair.target,air71_pair.credit,air71_pair.aligned,
        air71_pair.wake,air71_pair.samples,air71_pair.preemptions,air71_pair.expired,air71_pair.follow);
    console_printf("cpu-halt: v=1 counts=%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
        (uint64_t)guard.edges,guard.gap,guard.age,(uint64_t)guard.entered,
        (uint64_t)guard.vector,(uint64_t)guard.resume,guard.returned,
        (uint64_t)guard.invalid,(uint64_t)guard.clean,(uint64_t)guard.fault);
}
