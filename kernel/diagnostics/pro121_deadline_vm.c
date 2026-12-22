/* Disposable one-vCPU Q35 only. Stop before any device or storage startup. */
#ifndef SRVROS_DEADLINE_VM
#error VM diagnostic only
#endif
#include <srvros/console.h>
#include <srvros/irq_handlers.h>
#include <srvros/scheduler.h>
#include <srvros/timer.h>
#include <srvros/vmm.h>
#include "../src/arch/x86_64/io.h"
#include "../src/arch/x86_64/ioapic.h"
#include "../src/arch/x86_64/lapic.h"

enum { GSI=16, VECTOR=43, GLOBAL=0x10, COUNTER=0xf0, CONFIG=0x100,
       COMPARE=0x108, ENABLE=4, ROUTE=GSI<<9 };
#define BASE 0xffffc000fed00000ull
#define HPET(off) (*(volatile uint64_t *)(BASE+(off)))
#define APIC(off) (*(volatile uint32_t *)(0xffffc000fee00000ull+(off)))
static inline void disable(void) { __asm__ volatile("cli":::"memory"); }
static inline void enable(void) { __asm__ volatile("sti":::"memory"); }
static void print(const char *s) { while(*s)outb(0xe9,*s++); }
static void number(uint64_t n) {
    if(n>=10)number(n/10);
    outb(0xe9,'0'+n%10);
}
static void field(uint64_t n) { outb(0xe9,' ');number(n); }
static _Noreturn void finish(const char *s,unsigned code) {
    disable();print(s);print("\n");outb(0xf4,code);
    for(;;)__asm__ volatile("hlt");
}
#define REQUIRE(x) do {if(!(x)){print("FAIL ");finish(#x,2);}}while(0)

#ifdef SRVROS_EARLY_VM
#include "pro121_early.h"
#else
enum { SAMPLES=74 };
#endif

static volatile uint64_t ticks,first_tick,last_tick;
void __real_timer_handle_tick(void);
void __wrap_timer_handle_tick(void) {
    uint64_t t=timer_monotonic_us();
    if(!ticks)first_tick=t;
    last_tick=t;
    ticks++;
    __real_timer_handle_tick();
}

struct receipt {
    uint64_t generation,requested,due,irq,ready,resume,before,after;
};
static struct scheduler_wait_queue queue;
static volatile struct receipt slot;
static volatile uint64_t epoch,completed,spurious,period_fs;
static volatile bool armed;
#if defined(SRVROS_FRAME_STREAM_VM) || defined(SRVROS_TRANSIT_VM)
static volatile uint64_t ambiguous,discarded;
#endif

#ifdef SRVROS_TRANSIT_VM
/* Cancellation alone makes subsequent same-vector deliveries ambiguous.
 * Never clear this latch just because the LAPIC appears idle. */
static volatile bool tracking,quarantine;
#ifdef SRVROS_VECTORS_VM
/* CPU0, IF masked. Never wrap to a cancelled vector, even with IRR clear. */
static volatile unsigned retired_mask,owner_bit;
enum { SECOND_VECTOR=42 };
#endif
#endif
static void disarm(void) { HPET(CONFIG)=ROUTE; REQUIRE(!(HPET(CONFIG)&ENABLE)); }

enum arm_status { OK, BUSY, LIMIT, PAST, SHORT, FAR, OVERFLOW, DISABLED, MISSED, PM_LATE };
static enum arm_status status;
static uint64_t refuse(enum arm_status reason) { status=reason;return 0; }
#if defined(SRVROS_RECOVERY_VM) || defined(SRVROS_FRAME_STREAM_VM)
enum { ENTRY=1, CLOCK, COUNT, PROGRAM, ENABLED, NO_ENABLE, CANCEL_EARLY, CANCEL_PENDING };
static unsigned fault;
/* IF stays clear from the first arm through replacement. Read the actual
 * local APIC pending bit before allowing either interrupt to run. */
static bool pending(void) {
    return APIC(0x200+16*(VECTOR/32)) & (1u<<(VECTOR%32));
}

static void await_edge(void) {
    REQUIRE(timer_delay_us(2500));
    uint64_t start=timer_monotonic_us();
    for(unsigned n=0;n<100000 && timer_monotonic_us()-start<3000;n++) {
        if(pending())return;
        __asm__ volatile("pause");
    }
    finish("FAIL pending edge timeout",2);
}
static void stall(unsigned stage) {
    if(stage==ENABLED && fault==stage) {await_edge();return;}
    if(fault==stage)REQUIRE(timer_delay_us(2500));
}
#else
#define stall(stage) ((void)0)
#endif

/* The caller owns CPU0 with interrupts masked. Never overwrite a live or
 * unconsumed generation. Convert against the independent PM clock. */
static uint64_t arm(uint64_t due) {
    stall(ENTRY);
    uint64_t now=timer_monotonic_us();
#if defined(SRVROS_FRAME_STREAM_VM) || defined(SRVROS_TRANSIT_VM)
    if(discarded || ambiguous)return refuse(BUSY);
#endif
    if(armed || completed)return refuse(BUSY);
#ifdef SRVROS_VECTORS_VM
    if(retired_mask==3)return refuse(LIMIT);
    if(tracking) {
        uint32_t lo,hi;
        REQUIRE(ioapic_read_gsi(GSI,&lo,&hi) && !hi);
        unsigned route=lo&255u;
        REQUIRE(route==VECTOR || route==SECOND_VECTOR);
        unsigned candidate=route==VECTOR?1:2;
        if(retired_mask&candidate)return refuse(LIMIT);
        owner_bit=candidate;
    }
#endif
    if(epoch==UINT64_MAX)return refuse(LIMIT);
    if(due<=now)return refuse(PAST);
    if(due-now<100)return refuse(SHORT);
    if(due-now>20000)return refuse(FAR);
    uint64_t delta=((due-now)*1000000000ull+period_fs-1)/period_fs;
    stall(CLOCK);
    uint64_t count=HPET(COUNTER);
    if(count>UINT64_MAX-delta)return refuse(OVERFLOW);
    stall(COUNT);
    slot=(struct receipt){.generation=++epoch,.due=due,.before=timer_ticks()};
    HPET(COMPARE)=count+delta;
    stall(PROGRAM);
    /* Avoid enabling an already stale comparator. Recheck after enable
     * as the guest can also lose CPU time during the MMIO write. */
    if(HPET(COUNTER)>=count+delta)return refuse(MISSED);
    if(timer_monotonic_us()>=due)return refuse(PM_LATE);
    armed=true;
    uint64_t config=ROUTE|ENABLE;
#if defined(SRVROS_RECOVERY_VM) || defined(SRVROS_FRAME_STREAM_VM)
    if(fault==NO_ENABLE)config=ROUTE;
#endif
    HPET(CONFIG)=config;
    stall(ENABLED);
    status=OK;
    if(!(HPET(CONFIG)&ENABLE))status=DISABLED;
    else if(HPET(COUNTER)>=count+delta)status=MISSED;
    else if(timer_monotonic_us()>=due)status=PM_LATE;
    if(status!=OK) {
        disarm();armed=false;return 0;
    }
#ifdef SRVROS_TRANSIT_VM
#ifndef SRVROS_VECTORS_VM
    if(quarantine)ambiguous=epoch;
#endif
#endif
    return epoch;
}
static bool cancel(uint64_t generation) {
    if(!armed || slot.generation!=generation)return false;
#ifdef SRVROS_TRANSIT_VM
    if(tracking) {
        quarantine=true;
#ifdef SRVROS_VECTORS_VM
        retired_mask|=owner_bit;
#endif
    }
#endif
    disarm();armed=false;return true;
}
static bool expired(void *unused) {
    (void)unused;
    uint64_t now=timer_monotonic_us();
    /* An old edge after cancellation cannot complete a newer future job. */
    if(!armed || now<slot.due) { spurious++;return true; }
    disarm();
    armed=false;
    slot.irq=now;
#if defined(SRVROS_FRAME_STREAM_VM) || defined(SRVROS_TRANSIT_VM)
    /* An overdue stale interrupt can release the waiter, but must
     * never publish a successful completion for the new image. */
    if(ambiguous==slot.generation)discarded=slot.generation;
    else
#endif
        completed=slot.generation;
    scheduler_wake_all(&queue);
    slot.ready=timer_monotonic_us();
    return true;
}
static bool done(void *arg) { return completed==*(uint64_t *)arg; }
#ifdef SRVROS_RECOVERY_VM
#include "pro121_recovery.h"
#endif
#ifndef SRVROS_TRANSIT_VM
static struct receipt samples[SAMPLES];
#endif
#ifdef SRVROS_SECOND_VM
#include "pro121_second.h"
#endif
static volatile bool stop,retired;
static volatile unsigned slices;
static void load(void *unused) {
    (void)unused;
    while(!stop) {
        (void)timer_delay_us(200);
        slices++;
        scheduler_yield();
    }
    retired=true;
}
#ifdef SRVROS_FRAME_STREAM_VM
#include "pro121_frame_stream.h"
#elif defined(SRVROS_TRANSIT_VM)
#include "pro121_transit.h"
#endif
void __real_lapic_timer_init(uint8_t,uint32_t);
_Noreturn void __wrap_lapic_timer_init(uint8_t vector,uint32_t count) {
    disable();
    uint32_t a,b,c,d;
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1),"c"(0));
    if(!(c&(1u<<31)) || (b>>24))for(;;)__asm__ volatile("hlt");
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(0x40000000),"c"(0));
    if(b!=0x4b4d564b || c!=0x564b4d56 || d!=0x4d)for(;;)__asm__ volatile("hlt");
    print("KVM deadline fixture\n");
    REQUIRE(vector==32 && timer_reference_ready() && ioapic_init());
    __real_lapic_timer_init(vector,count);
    uint32_t initial=APIC(0x380);
    REQUIRE(!timer_ticks() && initial && APIC(0x320)==(32|(1u<<17)) && APIC(0x3e0)==3);
    scheduler_enable_io_services();
    enable();
    REQUIRE(timer_wait_ticks_bounded(3,100000000));
    disable();
    REQUIRE(vmm_map_page(BASE,0xfed00000,VMM_PAGE_WRITABLE|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE));
    uint64_t caps=HPET(0);
    if(!caps || caps==UINT64_MAX)finish("REFUSED absent HPET",3);
    period_fs=caps>>32;
    uint64_t original=HPET(CONFIG),saved=HPET(COUNTER),cmp=HPET(COMPARE);
    print("caps");field(caps);field(original);field(HPET(GLOBAL));print("\n");
    REQUIRE(period_fs && period_fs<=100000000 && (caps&8192) && !HPET(GLOBAL));
    REQUIRE((original&(1ull<<(32+GSI))) && (original&32) && !(original&ENABLE));
    uint32_t low,high;
    REQUIRE(ioapic_read_gsi(GSI,&low,&high) && (low&65536));
#ifdef SRVROS_TRANSIT_VM
    uint64_t token=irq_handler_register_observed(VECTOR-32,transit_irq,transit_eoi,NULL);
#else
    uint64_t token=irq_handler_register(VECTOR-32,expired,NULL);
#endif
    REQUIRE(token && ioapic_prepare_gsi(GSI,VECTOR,false,false));
    disarm();
    HPET(GLOBAL)=1;
    REQUIRE(ioapic_mask_gsi(GSI,false));
    uint64_t now=timer_monotonic_us();
    REQUIRE(!arm(now) && !arm(now+30000));
    uint64_t cancelled=arm(now+5000);
    REQUIRE(cancelled && !arm(now+3000) && !cancel(cancelled+1) && cancel(cancelled));
    REQUIRE(!cancel(cancelled));
    /* Withhold the edge. The independent tick must release the waiter,
     * cancel the generation and permit a fresh request without a false wake. */
    REQUIRE(ioapic_mask_gsi(GSI,true));
    uint64_t lost=arm(timer_monotonic_us()+1500);
    uint64_t cutoff=timer_ticks()+2;
    REQUIRE(lost);
    enable();
    (void)scheduler_wait_timeout(&queue,done,&lost,cutoff);
    disable();
    REQUIRE(timer_ticks()>=cutoff && !queue.waiters && !completed && cancel(lost));
    REQUIRE(ioapic_mask_gsi(GSI,false));
    REQUIRE(!spurious);
#ifdef SRVROS_RECOVERY_VM
    recovery();
#endif
#if !defined(SRVROS_FRAME_STREAM_VM) && !defined(SRVROS_TRANSIT_VM)
    uint64_t prior=spurious;
#endif
    print("timeout recovered\n");
#ifdef SRVROS_FRAME_STREAM_VM
    stream();
#elif defined(SRVROS_TRANSIT_VM)
    transit(caps);
#else
    enable();
#ifndef SRVROS_EARLY_VM
    /* Positive remaining times at worker entry for the 13 sleeping short
     * retries from 68c73db79a93b2ed. The fourteenth was already late. */
    static const unsigned remaining[]={2075,2088,2132,2134,1815,2257,2284,
                                      2289,2325,2358,2382,2407,2434};
#endif
    for(unsigned i=0;i<SAMPLES;i++) {
        if(i==SAMPLES/2)REQUIRE(scheduler_spawn("deadline-load",load,NULL));
        disable();
#ifdef SRVROS_EARLY_VM
        uint64_t delay=early_delay(i);
#else
        unsigned j=i%(SAMPLES/2);
        uint64_t delay=j<24?1000+500*(j%6):remaining[j-24];
#endif
        uint64_t requested=timer_monotonic_us();
        uint64_t id=arm(requested+delay);
        slot.requested=requested;
        if(!id) {
            uint64_t elapsed=timer_monotonic_us()-requested;
            print("arm refused: index delay elapsed epoch status");field(i);field(delay);
            field(elapsed);field(epoch);field(status);print("\n");
#ifdef SRVROS_RECOVERY_VM
            report_recovery();
#endif
            finish("FAIL initial arm",2);
        }
        REQUIRE(!cancel(cancelled));
        if(i==0)REQUIRE(expired(NULL) && armed && !completed);
        enable();
        REQUIRE(scheduler_wait_timeout(&queue,done,&id,timer_ticks()+4));
        disable();
        slot.resume=timer_monotonic_us();
        slot.after=timer_ticks();
#ifdef SRVROS_EARLY_VM
        enable();
        revalidate(i,requested,id,&results[i]);
        disable();
#endif
        REQUIRE(completed==id && !armed && !queue.waiters && !arm(slot.resume+1000));
        REQUIRE(slot.irq>=slot.due && slot.ready>=slot.irq && slot.resume>=slot.ready);
        samples[i]=slot;
        completed=0;
#ifdef SRVROS_SECOND_VM
        second_check(i,requested,id);
#endif
        enable();
    }
#endif
    stop=true;
    for(unsigned j=0;j<10 && !retired;j++)scheduler_yield();
    REQUIRE(retired && slices);
    disable();
    disarm();
    REQUIRE(ioapic_mask_gsi(GSI,true));
    HPET(GLOBAL)=0;
    HPET(COMPARE)=cmp;
    HPET(COUNTER)=saved;
    HPET(CONFIG)=original;
    REQUIRE(!HPET(GLOBAL) && HPET(CONFIG)==original && HPET(COMPARE)==cmp && HPET(COUNTER)==saved);
    REQUIRE(irq_handler_remove(token) && ioapic_restore_masked_gsi(GSI,low,high));
    uint32_t lo,hi;
    REQUIRE(ioapic_read_gsi(GSI,&lo,&hi) && lo==low && hi==high);
    uint64_t phys;
    REQUIRE(vmm_unmap_page(BASE,&phys) && phys==0xfed00000);
    enable();
    REQUIRE(timer_wait_ticks_bounded(3,100000000));
    disable();
    REQUIRE(APIC(0x380)==initial && APIC(0x320)==(32|(1u<<17)) && APIC(0x3e0)==3);
    REQUIRE(timer_ticks()==ticks && ticks>=10);
#ifdef SRVROS_FRAME_STREAM_VM
    REQUIRE(spurious==frames[SAMPLES-1].ignored);
#elif defined(SRVROS_VECTORS_VM)
    REQUIRE(!spurious);
#elif defined(SRVROS_TRANSIT_VM)
    REQUIRE(spurious==6);
#else
    REQUIRE(spurious==prior+1);
#endif
#ifdef SRVROS_RECOVERY_VM
    report_recovery();
#endif
    print("tick");field(ticks);field(last_tick-first_tick);field(slices);print("\n");
#ifdef SRVROS_TRANSIT_VM
    report_transit();
#else
    for(unsigned i=0;i<SAMPLES;i++) {
        struct receipt r=samples[i];
        print("sample");field(i);field(r.generation);field(r.requested);field(r.due);field(r.irq);
        field(r.ready);field(r.resume);field(r.before);field(r.after);
#ifdef SRVROS_EARLY_VM
        struct observation o=results[i];
        field(lead(i));field(o.begin);field(o.end);field(o.low);field(o.high);field(o.flags);
#endif
#ifdef SRVROS_SECOND_VM
        print_second(i);
#elif defined(SRVROS_FRAME_STREAM_VM)
        print_frame(i);
#endif
        print("\n");
    }
#endif
    finish("PASS restored",1);
}
