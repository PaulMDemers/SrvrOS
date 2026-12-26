/* Dedicated AP, Q35 only. CPU0 owns all broker/PCI metadata. CPU1 owns
 * the prebuilt revocation job. Never walk device registers or take a BSP
 * lock on the timeout path. No pages, tokens or AP stacks are reused. */
#include <srvros/device_watch.h>
#include "../src/arch/x86_64/supervisor.h"

__attribute__((used,section(".limine_requests")))
static volatile struct limine_mp_request request_mp={.id=LIMINE_MP_REQUEST_ID};

static struct device_watch watch;
static struct vtd_queue_io ap_io;
static struct vtd_block ap_arena;
static struct vtd_job ap_job;
static uint64_t ap_generation;
static const volatile uint64_t *payload;
static bool silent,lost_reply,clean,inject_fault;
static unsigned online,begin,tightened,finished,submissions;
static bool trap_live,trap_tail,explicit_stop;
static unsigned write_pending;
static bool recovering;

/* Q35 virtual TSC units, read solely on CPU1. Never touches CPU0's
 * accumulated ACPI clock. No physical rate or synchronized TSC assumed. */
static uint64_t ticks(void) {
    unsigned a,d;
    __asm__ volatile("lfence; rdtsc; lfence":"=a"(a),"=d"(d)::"memory");
    return ((uint64_t)d<<32)|a;
}
static void report_ap(const char *s) {
    while (*s) outb(0xe9,*s++);
    outb(0xe9,'\n');
}
static _Noreturn void ap_fail(void) {
    report_ap("AP refused");
    outl(0xf4,0x11);
    for (;;) __asm__ volatile("cli; hlt");
}
static uint64_t ap_guard(void *ctx) {
    return ctx==&stop_key && !supervisor_faulted() && stable() ? ticks() : 0;
}
static bool advance_tail(void *ctx,uint32_t tail) {
    if (ctx!=&stop_key || submissions || tail!=(ap_job.target.vector?128:112) || rd(0x88)!=64 || !equal(after)) return false;
    ++submissions;
    __asm__ volatile("mfence":::"memory");
    unit[0x88/4]=tail;
    after[3*PAGE/8+8]=TOKEN;
    if (trap_tail) __asm__ volatile("ud2":::"memory");
    return !lost_reply;
}
static bool ap_block(void *ctx) {
    if (ctx!=&watch || device_watch_state(&watch)!=WATCH_TRIPPING) return false;
    return vtd_queue_block(&denial,&ap_job,&ap_io,&ap_arena);
}

static void watch_cpu(void *ctx) {
    if (ctx!=&watch) ap_fail();
    if (inject_fault) __asm__ volatile("ud2":::"memory");
    ap_job.deadline=ticks()+12000000000ull;
    if (!vtd_queue_block_ready(&denial,&ap_job,&ap_io,&ap_arena)) ap_fail();
    const struct vtd_requester *r=&ap_job.target;
    struct watch_target target={ap_generation,r->source,r->domain,r->vector,r->interrupt_index};
    if (!device_watch_start(&watch,target,ticks(),2000000000,8000000000ull,ap_block,ctx)) ap_fail();
    report_ap("CPU1 ready");
    __atomic_store_n(&online,1,__ATOMIC_RELEASE);
    /* Supervise from before the grant. After both domains complete
     * the control transfers, shorten the gap for the final operation.
     * Only this CPU owns the clock, gap and absolute deadline. */
    enum watch_state state=WATCH_LIVE;
    bool fast=false;
    for (unsigned i=0;i<50000000 && state==WATCH_LIVE;i++) {
        if (trap_live && __atomic_load_n(&write_pending,__ATOMIC_ACQUIRE))
            __asm__ volatile("ud2":::"memory");
        bool transition=!fast && __atomic_load_n(&begin,__ATOMIC_ACQUIRE);
        state=device_watch_poll(&watch,ticks());
        if (transition && state==WATCH_LIVE) {
            /* For the explicit stop the normal deadline falls after
             * EDU completes, so a timeout cannot pass the write test. */
            if (!explicit_stop) watch.gap=30000000;
            fast=true;
            __atomic_store_n(&tightened,1,__ATOMIC_RELEASE);
        }
        __asm__ volatile("pause");
    }
    if (!fast) ap_fail();
    if (clean) {
        if (state!=WATCH_DONE || submissions || denial.state!=VTD_UNUSED || !equal(before)) ap_fail();
        report_ap("CPU1 closed without revocation");
    } else {
        if (state!=(lost_reply ? WATCH_UNCERTAIN : WATCH_BLOCKED) || submissions!=1 ||
            denial.attempts!=1 || denial.state!=(lost_reply ? VTD_RETAINED : r->vector ? VTD_MSI_BLOCKED : VTD_CONFIRMED)) ap_fail();
        report_ap(lost_reply ? "CPU1 uncertain, no retry" : "CPU1 invalidation confirmed");
        /* Q35 test oracle only. A lost completion remains unconfirmed
         * even if the simulator subsequently exposes a matching fault. */
        for (unsigned i=0;i<10000000 && !expected_fault();i++) {
            if (ticks()>=ap_job.deadline) ap_fail();
            __asm__ volatile("pause");
        }
        if (!expected_fault() || !equal(after) || payload[0]!=0x636f707900ull) ap_fail();
        for (unsigned i=1;i<PAGE/8;i++) if (payload[i]) ap_fail();
        report_ap("CPU1 saw fault for 00:06.0, destination unchanged");
    }
    __atomic_store_n(&finished,1,__ATOMIC_RELEASE);
    if (silent) report_ap("CPU1 terminal");
    for (;;) __asm__ volatile("cli; hlt");
}

static void wait_ap(unsigned *flag) {
    uint64_t until=timer_monotonic_us()+2000000;
    for (unsigned i=0;i<5000000;i++) {
        if (__atomic_load_n(flag,__ATOMIC_ACQUIRE)) return;
        CHECK(!supervisor_faulted() && timer_monotonic_us()<until);
        __asm__ volatile("pause");
    }
    CHECK(false);
}

/* CPU0 owns only the Q35 PCI fence. No device callback or queue access
 * is required to check this lease, even with a half-finished AP job. */
static bool watch_config(void *ctx,uint16_t source) {
    CHECK(ctx==&stop_key && source==0x30 && permits<2);
    permits++;
    return supervisor_faulted() && timer_monotonic_us()<deadline &&
        pci_claim_state(&dev->claim)==PCI_QUARANTINED;
}

static bool watch_visible(void *ctx,uint64_t address) {
    if (address==root+PAGE && ap_job.target.vector && !ap_job.target.interrupt_index) {
        __asm__ volatile("mfence":::"memory");
        return ctx==&stop_key && equal(after);
    }
    return visible(ctx,address);
}

#include "vtd_q35_level.inc"

static void prepare_watch(void) {
    struct limine_mp_response *r=request_mp.response;
    CHECK(r && !r->bsp_lapic_id && r->cpu_count==(scenario("srvros.vtd-test=watch-missing") ? 1u : 2u));
    silent=level_test==LEVEL_SILENT || level_test==LEVEL_NO_EOI ||
        scenario("srvros.vtd-test=watch-silent") || scenario("srvros.vtd-test=watch-msi-silent");
    recovering=level_test==LEVEL_RECOVER || level_test==LEVEL_TIMEOUT || level_test==LEVEL_RETAIN;
    clean=level_test==LEVEL_RECOVER || level_test==LEVEL_RETAIN ||
        level_test==LEVEL_CLEAN || scenario("srvros.vtd-test=watch-clean");
    lost_reply=level_test==LEVEL_LOST || scenario("srvros.vtd-test=watch-lost") || scenario("srvros.vtd-test=watch-msi-lost");
    inject_fault=scenario("srvros.vtd-test=watch-fault");
    explicit_stop=recovering || level_test==LEVEL_SERVICE || scenario("srvros.vtd-test=watch-msi-stop");
    trap_live=scenario("srvros.vtd-test=watch-trap-live");
    trap_tail=scenario("srvros.vtd-test=watch-trap-tail");
    CHECK(level_test || explicit_stop || silent || clean || lost_reply || inject_fault || trap_live || trap_tail || r->cpu_count==1 ||
          scenario("srvros.vtd-test=watch-late") || scenario("srvros.vtd-test=watch-msi"));
    CHECK(pmm_frames_have_tag(root,PAGES,PMM_FRAME_DMA_PINNED) && equal(before));
    payload=pmm_phys_to_virt(ranges[1].mapping.physical);
    CHECK(payload && !((uintptr_t)payload&(PAGE-1)));
    console_printf("vtd-guest: root=%x in0=%x out0=%x in1=%x out1=%x\n",root,
                   ranges[0].mapping.physical,ranges[1].mapping.physical,
                   ranges[2].mapping.physical,ranges[3].mapping.physical);
    if (level_test) level_setup();
    ap_job=stop_job();
    ap_generation=dev->domain.generation;
    ap_io=(struct vtd_queue_io){&stop_key,ap_guard,inspect,image_ok,advance_tail,reply};
    ap_arena=(struct vtd_block){actual,PAGES,watch_visible};
    watch.failure=supervisor_fault_latch();
    bool sent=supervisor_launch(r,1,watch_cpu,&watch);
    if (r->cpu_count==1 || inject_fault) {
        CHECK(sent==inject_fault);
        if (inject_fault) {
            for (unsigned i=0;i<5000000 && !supervisor_faulted();i++) __asm__ volatile("pause");
            CHECK(supervisor_faulted());
        }
        CHECK(!__atomic_load_n(&online,__ATOMIC_ACQUIRE) && equal(before));
        for (unsigned i=0;i<2;i++) CHECK(pci_read_config16(edu[i],4)==0x402);
        console_write("vtd-guest: supervisor unavailable, both masters off\n");
        finish(true);
    }
    CHECK(sent && !supervisor_launch(r,1,watch_cpu,&watch));
    wait_ap(&online);
    CHECK(dma_watch_bind(&dev->domain,&watch) && !dma_watch_bind(&dev[1].domain,&watch) &&
          !dma_watch_close(&dev->domain));
    struct dma_cutoff_ops io={&stop_key,block_dma,watch_config};
    CHECK(!dma_cutoff_arm(&dev->domain,&stop_key,edu[0],&io));
    io.block=NULL;
    CHECK(dma_cutoff_arm(&dev->domain,&stop_key,edu[0],&io));
    console_write("vtd-guest: CPU1 online before DMA grant\n");
}

static void trap_fallback(void) {
    CHECK(supervisor_faulted() && device_watch_state(&watch)==WATCH_UNCERTAIN);
    CHECK(dma_cutoff_trip(&stop_key) && stop_key.attempted && stop_key.fenced && !stop_key.blocked);
    CHECK(!dma_cutoff_trip(&stop_key) && permits==2 && !blocks);
    /* Test oracle only, after the stop. The PCI change must precede
     * EDU's deferred transfer. Never adopt CPU1's queue or receipt. */
    CHECK(pci_read_config16(edu[0],4)==0x402 && dev->in_flight && (dev->bar[0x98/4]&1));
    for (unsigned i=0;i<5000000 && (dev->bar[0x98/4]&1);i++) __asm__ volatile("pause");
    CHECK(idle(dev) && stable() && submissions==(unsigned)trap_tail && rd(0x88)==(trap_tail?112:64));
    CHECK(denial.state!=VTD_CONFIRMED && payload[0]==0x636f707900ull);
    for (unsigned i=1;i<PAGE/8;i++) CHECK(!payload[i]);
    console_write(trap_tail ? "vtd-guest: CPU1 trapped after tail, PCI stopped pending write without replay\n"
                            : "vtd-guest: CPU1 trapped while live, PCI stopped pending write without replay\n");
}

static void test_watch(void) {
    verify_copy(dev,1);
    verify_copy(dev+1,1);
    issue(dev,8,false);
    wait_complete(dev,polled(dev)?0:1);
    CHECK(equal(before) && stable() && !supervisor_faulted());
    console_write("vtd-guest: primed both domains, watching final operation\n");
    CHECK(device_watch_progress(&watch));
    __atomic_store_n(&begin,1,__ATOMIC_RELEASE);
    wait_ap(&tightened);
    CHECK(device_watch_state(&watch)==WATCH_LIVE && device_watch_progress(&watch));
    if (recovering) {
        level_recovery();
        finish(true);
    }
    if (clean) {
        /* No outstanding work. Close before issuing another doorbell. */
        unsigned pending;
        CHECK(dma_domain_pending(&dev->domain,&pending) && !pending && idle(dev));
        if (level_test) level_raise();
        CHECK(!dma_watch_close(&dev->domain) && dma_domain_seal(&dev->domain) &&
              dma_domain_drain(&dev->domain) && dma_watch_close(&dev->domain));
        wait_ap(&finished);
        CHECK(device_watch_state(&watch)==WATCH_DONE && equal(before) && rd(0x88)==64);
        if (level_test) level_finish();
        console_write("vtd-guest: closure acknowledged, no tail advance\n");
        finish(true);
    }
    CHECK(!dma_submit(&dev->domain,&dev->output,8,8,DMA_FROM_DEVICE,ring_doorbell,dev));
    if (supervisor_faulted()) trap_fallback();
    else CHECK(!silent && __atomic_load_n(&finished,__ATOMIC_ACQUIRE) && !supervisor_faulted());
    CHECK(!device_watch_progress(&watch) && !device_watch_close(&watch));
    CHECK(dma_domain_state(&dev->domain)==DMA_QUARANTINED && pci_claim_state(&dev->claim)==PCI_QUARANTINED);
    CHECK(!dma_complete(&dev->domain,dev->in_flight) && !dma_domain_drain(&dev->domain) &&
          !dma_unmap_buffer(&dev->domain,&dev->output) && !pci_claim_release(&dev->claim) &&
          !dma_submit(&dev->domain,&dev->output,8,8,DMA_FROM_DEVICE,ring_doorbell,dev));
    if (!trap_live && !trap_tail) {
        CHECK(expected_fault() && pci_read_config16(edu[0],4)==0x406);
        observed_fault=true;
    }
    issue(dev+1,8,false);
    wait_complete(dev+1,1);
    issue(dev+1,8,true);
    wait_complete(dev+1,2);
    verify_copy(dev+1,2);
    for (unsigned i=0;i<2;i++) CHECK(pmm_frame_has_tag(ranges[i].mapping.physical,PMM_FRAME_DMA_PINNED));
    CHECK(equal(trap_live?before:after) && stable());
    console_write("vtd-guest: late CPU0 quarantined, both pages pinned, peer DMA and MSI verified\n");
    finish(true);
}

/* A vector already accepted into the LAPIC survives IEC invalidation.
 * Deliver it before returning to dma_submit, while the PCI claim is
 * still attached. The IRQ path must consult the watch on its own. */
static void pending_msi(bool deliver) {
    struct lapic_vector_state irq;
    if (!deliver) {
        CHECK(msi_live(&dev->route) && dev->served==1);
        dev->bar[0x60/4]=1;
    } else {
        CHECK(pci_claim_state(&dev->claim)==(explicit_stop?PCI_QUARANTINED:PCI_ATTACHED) && !msi_live(&dev->route));
        CHECK(lapic_vector_snapshot(targets[0].vector,&irq) && irq.bits==2);
    }
    for (unsigned i=0;i<1000000;i++) {
        if (deliver) __asm__ volatile("sti; nop; nop; cli":::"memory");
        CHECK(lapic_vector_snapshot(targets[0].vector,&irq));
        if (irq.bits==(deliver?0:2)) {
            if (deliver) {
                CHECK(dev->served==1 && dev->in_flight && pci_claim_state(&dev->claim)==PCI_QUARANTINED);
                CHECK(!msi_quiesce(&dev->route) && !msi_retire(&dev->route));
                console_write("vtd-guest: pending MSI acknowledged without target callback, vector retained\n");
            }
            return;
        }
    }
    CHECK(false);
}

static bool watched_write(volatile uint64_t *bar) {
    /* Already inside the broker, after publishing the ticket, IRQs off.
     * No late register read, self-report or CPU0 lock needed by CPU1. */
    if (device_watch_state(&watch)!=WATCH_LIVE || supervisor_faulted()) return false;
    __asm__ volatile("cli; mfence":::"memory");
    if (recovering) {
        bar[0x98/8]=3;
        return bar[0x98/8]&1;
    }
    if (level_test) level_raise();
    if (!polled(dev)) pending_msi(false);
    CHECK(device_watch_state(&watch)==WATCH_LIVE);
    bar[0x98/8]=3;
    if (level_test==LEVEL_SERVICE || level_test==LEVEL_NO_EOI) level_deliver(1);
    if (explicit_stop && !level_test) {
        CHECK(dma_domain_quarantine(&dev->domain));
        CHECK(device_watch_state(&watch)!=WATCH_LIVE);
        console_write("vtd-guest: CPU0 requested stop during pending write\n");
    }
    if (silent) {
        __asm__ volatile("1: hlt; .global watched_cpu0_halted; watched_cpu0_halted: jmp 1b":::"memory");
        __builtin_unreachable();
    }
    if (trap_live || trap_tail) {
        __atomic_store_n(&write_pending,1,__ATOMIC_RELEASE);
        for (unsigned i=0;i<5000000 && !supervisor_faulted();i++) __asm__ volatile("pause");
        CHECK(supervisor_faulted());
    } else wait_ap(&finished);
    owner_lost=true; /* Any further target guard call fails the test. */
    if (level_test) level_finish();
    if (!polled(dev)) pending_msi(true);
    /* Deliberately report success to the broker after revocation. Its
     * own check must quarantine before calling the device guard again. */
    return true;
}
