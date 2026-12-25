/* Private Pro11,2 observation. No controller writes, acknowledgements
 * or policy changes here. Preserve dispatch even after a refusal. */
#include "pro112_irq_quiet.h"
#include <srvros/console.h>
#include <srvros/timer.h>
#include "../src/arch/x86_64/irq.h"
#include "../src/arch/x86_64/isr_frame.h"
#include "../src/arch/x86_64/lapic.h"

enum { BANKS=7, FINAL=4 };
static struct {
    volatile bool active, failed;
    volatile uint64_t ticks, calls, first;
    uint64_t origin, last;
    uint32_t lint0, lint1, tmr[BANKS];
#ifdef SRVROS_PRO112_USBSTOP
    struct {
        bool open, done, pending, called, resolved;
        uint64_t address, error, reads, writes, handled, returned;
    } init;
#endif
    unsigned phase;
} watch;

static uint64_t stop_irqs(void) {
#ifdef SRVROS_PRO112_IRQ_HOST
    return 0;
#else
    uint64_t f;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(f)::"memory");
    return f;
#endif
}

static void resume_irqs(uint64_t f) {
#ifdef SRVROS_PRO112_IRQ_HOST
    (void)f;
#else
    if (f & (1ull<<9)) __asm__ volatile("sti":::"memory");
#endif
}

void pro112_irq_begin(void) {
    uint64_t f=stop_irqs();
    if (watch.active) watch.failed=true;
    else {
        watch.origin=timer_ticks();
        watch.active=true;
    }
    resume_irqs(f);
}

bool pro112_irq_intact(void) {
    return watch.active && !watch.failed;
}

unsigned pro112_irq_first(void) { return (unsigned)watch.first; }

static void observe_irq(uint64_t vector) {
    if (!pro112_irq_intact()) return;
    if (vector==IRQ_VECTOR_BASE && watch.ticks!=UINT64_MAX) watch.ticks++;
    else if (vector==0x80 && watch.calls!=UINT64_MAX) watch.calls++;
    else {
        watch.first=vector;
        watch.failed=true;
    }
}

#ifdef SRVROS_PRO112_USBSTOP
#include "../src/arch/x86_64/descriptor_tables.h"
#ifdef SRVROS_PRO112_IRQ_HOST
static uint64_t test_cr2;
static uint64_t fault_address(void) { return test_cr2; }
#else
static uint64_t fault_address(void) {
    uint64_t address;
    __asm__ volatile("mov %%cr2,%0":"=r"(address));
    return address;
}
#endif

/* The normal user pager can now run during boot_system_init_mode.
 * Track exactly one synchronous fault at a time. Never change the
 * disposition of a fault or infer success just from returning to C. */
void pro112_init_begin(void) {
    uint64_t f=stop_irqs();
    if (watch.active) {
        if (watch.phase!=3 || watch.init.open || watch.init.done) watch.failed=true;
        else watch.init.open=true;
    }
    resume_irqs(f);
}

void pro112_init_end(bool ready) {
    uint64_t f=stop_irqs();
    if (watch.active) {
        if (!ready || !watch.init.open || watch.phase!=3 || watch.init.pending ||
            watch.init.handled!=watch.init.returned ||
            watch.init.reads+watch.init.writes!=watch.init.returned) watch.failed=true;
        watch.init.open=false;
        watch.init.done=true;
        console_printf("pro112-usbpf: ready=%u reads=%u writes=%u resolved=%u returned=%u failed=%u\n",
            (uint64_t)ready,watch.init.reads,watch.init.writes,watch.init.handled,
            watch.init.returned,(uint64_t)watch.failed);
    }
    resume_irqs(f);
}

static bool begin_miss(const struct isr_frame *frame) {
    if (!pro112_irq_intact() || !watch.init.open || watch.init.pending ||
        frame->cs!=GDT_USER_CODE || (frame->error_code!=4 && frame->error_code!=6) ||
        watch.init.returned>=UINT32_MAX) return false;
    watch.init.address=fault_address();
    watch.init.error=frame->error_code;
    watch.init.pending=true;
    watch.init.called=watch.init.resolved=false;
    if (frame->error_code==4) watch.init.reads++;
    else watch.init.writes++;
    return true;
}

extern bool __real_process_page_fault(uint64_t address,uint64_t error);
bool __wrap_process_page_fault(uint64_t address,uint64_t error) {
    bool pair=pro112_irq_intact() && watch.init.open && watch.init.pending &&
        !watch.init.called && watch.init.address==address && watch.init.error==error;
    if (pair) watch.init.called=true;
    else observe_irq(14);
    bool resolved=__real_process_page_fault(address,error);
    if (pair && resolved && pro112_irq_intact()) {
        watch.init.resolved=true;
        watch.init.handled++;
    } else if (pair) observe_irq(14);
    return resolved;
}

#endif
/* Link only these two assembly call sites to the observer. The direct
 * legacy timer stub bypasses dispatch but advances timer_ticks(), checked
 * against observed vector 32 entries. Do not infer a source from a vector. */
extern void __real_isr_dispatch(struct isr_frame *);
extern void __real_irq1_legacy_dispatch(void);
void __wrap_isr_dispatch(struct isr_frame *frame) {
#ifdef SRVROS_PRO112_USBSTOP
    if (frame->vector==14 && begin_miss(frame)) {
        __real_isr_dispatch(frame);
        if (!watch.init.resolved || !watch.init.pending || !watch.init.open ||
            frame->vector!=14 || frame->cs!=GDT_USER_CODE || frame->error_code!=watch.init.error)
            observe_irq(14);
        else watch.init.returned++;
        watch.init.pending=false;
        return;
    }
#endif
    observe_irq(frame->vector);
    __real_isr_dispatch(frame);
}
void __wrap_irq1_legacy_dispatch(void) {
    observe_irq(9);
    __real_irq1_legacy_dispatch();
}

/* Sample banks covering vectors 32..255 in both directions
 * with maskable delivery paused. A pending periodic tick is expected
 * during initialization. Keep trigger state separate from activity. */
static bool sample_irq(unsigned phase,uint32_t *pending,uint32_t *bad) {
    uint32_t priority,l0,l1;
    if (irq_legacy_pic_mask()!=0xffff ||
        !lapic_s3_read_routing(&priority,&l0,&l1) || priority) return false;
    if (!phase) { watch.lint0=l0; watch.lint1=l1; }
    for (unsigned pass=0;pass<2;pass++) {
        for (unsigned i=0;i<BANKS;i++) {
            unsigned bank=pass ? BANKS-i : i+1;
            struct pro112_bank s;
            *bad=bank;
            if (!pro112_irq_bank(bank,&s) || s.isr || (s.irr & ~(bank==1 ? 1u : 0u)) ||
                (bank==1 && (s.tmr&1))) return false;
            if (bank==1 && (s.irr&1)) *pending|=1u<<pass;
            if (!phase && !pass) watch.tmr[bank-1]=s.tmr;
            if (watch.tmr[bank-1]!=s.tmr) return false;
        }
        *bad=0;
        if (irq_legacy_pic_mask()!=0xffff ||
            !lapic_s3_read_routing(&priority,&l0,&l1) || priority ||
            l0!=watch.lint0 || l1!=watch.lint1) return false;
    }
    return true;
}

bool pro112_irq_check(unsigned phase) {
    uint64_t f=stop_irqs();
    uint32_t pending=0,bad=0;
    uint64_t ticks=watch.ticks,calls=watch.calls,now=timer_ticks();
    bool ok=pro112_irq_intact() && phase==watch.phase && phase<=FINAL &&
        now>=watch.origin && now-watch.origin==ticks && (phase<3 || (ticks>watch.last && timer_idle_wakeup_ready())) &&
        sample_irq(phase,&pending,&bad) && pro112_irq_intact();
    if (!ok) watch.failed=true;
    else {
        watch.last=ticks;
        watch.phase++;
    }
    resume_irqs(f);
    if (!ok) {
        console_printf("pro112-irqquiet: refused phase=%u first=%u bank=%u ticks=%u clock=%u\n",
                       (uint64_t)phase,watch.first,(uint64_t)bad,ticks,now);
        return false;
    }
    console_printf("pro112-irqquiet: phase=%u pic=65535 vectors=224 passes=2 pending32=%u ticks=%u int80=%u other=0 lint=%u,%u tmr=%u,%u,%u,%u,%u,%u,%u\n",
                   (uint64_t)phase,(uint64_t)pending,ticks,calls,(uint64_t)watch.lint0,(uint64_t)watch.lint1,
                   (uint64_t)watch.tmr[0],(uint64_t)watch.tmr[1],(uint64_t)watch.tmr[2],
                   (uint64_t)watch.tmr[3],(uint64_t)watch.tmr[4],(uint64_t)watch.tmr[5],(uint64_t)watch.tmr[6]);
    return true;
}

#ifdef SRVROS_PRO112_USBSTOP
#include "pro112_usb_stop.h"
/* Called with interrupts masked. Do not advance or replace the five
 * archived checkpoints. Only the timer may be queued on the boot CPU. */
bool pro112_stop_irq(void) {
    uint32_t pending=0,bad=0;
    uint64_t now=timer_ticks();
    if (!watch.init.done || watch.init.pending || watch.phase!=FINAL+1 || !pro112_irq_intact() || now<watch.origin ||
        now-watch.origin!=watch.ticks || !sample_irq(FINAL,&pending,&bad))
        watch.failed=true;
    return pro112_irq_intact();
}
#endif
