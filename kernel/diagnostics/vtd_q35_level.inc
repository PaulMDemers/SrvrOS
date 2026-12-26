/* Q35 swizzles INTA for slots 6, 10 and 14 to input 22. Slot 6 keeps
 * INTx disabled throughout, like the passive Pro receive transport.
 * Two other EDU functions assert the real shared level independently.
 * Neither can bus master. Only CPU0 touches the interrupt controllers. */
#include <srvros/irq_handlers.h>
#include "../src/arch/x86_64/ioapic.h"
#include "../src/arch/x86_64/irq.h"

enum { GSI=22, LINE=11, VECTOR=IRQ_VECTOR_BASE+LINE, ROUTE=0xa000|VECTOR, REMOTE=1<<14 };
static struct ioapic_hold line_owner[2],line_share[2];
static struct pci_claim line_claim[2];
static uint64_t line_token[2];
static volatile uint32_t *line_bar[2];
static volatile unsigned calls[2],acks[2],completed[2];
static bool joined;
static unsigned previous;

static unsigned line_bits(void) {
    struct lapic_vector_state irq;
    CHECK(lapic_vector_snapshot(VECTOR,&irq));
    return irq.bits;
}
static unsigned line_low(void) {
    uint32_t low,high;
    CHECK(ioapic_read_gsi(GSI,&low,&high) && high==0);
    return low;
}

static void pinned_line(void) {
    CHECK(!ioapic_mask_gsi(GSI,true) && !ioapic_prepare_gsi(GSI,VECTOR,true,true));
    for (unsigned n=0;n<2;n++) {
        CHECK(ioapic_hold_check(line_owner+n) && ioapic_hold_check(line_share+n));
        CHECK(!ioapic_hold_release(line_owner+n) && !irq_handler_remove(line_token[n]));
        CHECK(pci_claim_state(line_claim+n)==PCI_CLAIMED && pci_read_config16(level_pci[n],4)==2);
    }
}

static bool line_irq(void *ctx) {
    unsigned n=ctx==line_owner?0:1;
    CHECK(ctx==line_owner+n && calls[n]==completed[n] && calls[n]<4);
    calls[n]++;
    CHECK(line_bits()==5 && line_low()==(ROUTE|REMOTE));
    CHECK(!irq_handler_remove(line_token[n]));
    if (joined) CHECK(!ioapic_hold_leave(line_share+n,line_owner+n));
    unsigned status=line_bar[n][0x24/4];
    if (!status) return false;
    CHECK(status==1);
    if (!n && calls[n]==1 && level_test==LEVEL_SERVICE) {
        /* CPU0 remains inside the original handler, IF clear. Observe
         * actual denial before either source is cleared or EOI sent. */
        CHECK(device_watch_state(&watch)==WATCH_LIVE && dev->in_flight);
        CHECK(dma_domain_quarantine(&dev->domain));
        wait_ap(&finished);
        CHECK(device_watch_state(&watch)==WATCH_BLOCKED && expected_fault());
        CHECK(line_bits()==5 && line_low()==(ROUTE|REMOTE) && line_bar[1][0x24/4]==1);
        console_write("vtd-guest: denial observed in shared handler before acknowledgement\n");
    }
    /* Deliberately leave the second device asserted for one EOI. */
    if (n && calls[n]==1 && level_test==LEVEL_HELD) return false;
    line_bar[n][0x64/4]=1;
    CHECK(!line_bar[n][0x24/4] && line_low()==(ROUTE|REMOTE));
    acks[n]++;
    if (n && calls[n]==1 && level_test==LEVEL_NO_EOI) {
        CHECK(acks[0]==1 && !completed[0] && line_bits()==5);
        __asm__ volatile("1: hlt; .global watched_irq_halted; watched_irq_halted: jmp 1b":::"memory");
        __builtin_unreachable();
    }
    return true;
}
static void line_done(void *ctx) {
    unsigned n=ctx==line_owner?0:1;
    CHECK(ctx==line_owner+n && calls[0]==calls[1] && completed[n]+1==calls[n]);
    bool again=level_test==LEVEL_HELD && calls[n]==1;
    CHECK(line_low()==(again ? ROUTE|REMOTE : ROUTE));
    CHECK(again ? line_bits()==6 : !(line_bits()&3));
    CHECK(!irq_handler_remove(line_token[n]));
    /* Remote IRR can be clear already, but the observed callback is
     * still executing. Releasing either dependency here must fail. */
    if (joined) CHECK(!ioapic_hold_leave(line_share+n,line_owner+n));
    completed[n]++;
}
static void level_setup(void) {
    CHECK(line_low()==0x10000 && !line_bits() && ioapic_prepare_gsi(GSI,VECTOR,true,true));
    for (unsigned n=0;n<2;n++) {
        const struct pci_device *d=level_pci[n];
        uint64_t va=0xffffc00522102000ull+n*PAGE,frame;
        CHECK(pci_read_config16(d,4)==0x402 && pci_read_config32(d,0x40)==0x800005 &&
              pci_read_config8(d,0x3d)==1 && !vmm_virt_to_phys(va,&frame));
        CHECK((d->bar[0]&0xffefffff)==0x81000000 && level_pci[0]->bar[0]!=level_pci[1]->bar[0]);
        CHECK(vmm_map_page(va,d->bar[0],VMM_PAGE_PRESENT|VMM_PAGE_WRITABLE|VMM_PAGE_CACHE_DISABLE|
                           VMM_PAGE_WRITE_THROUGH|VMM_PAGE_NO_EXECUTE));
        line_bar[n]=(volatile uint32_t *)va;
        CHECK(line_bar[n][0]==0x010000ed && !line_bar[n][0x24/4]);
        line_token[n]=irq_handler_register_observed(LINE,line_irq,line_done,line_owner+n);
        CHECK(line_token[n]);
    }
    CHECK(ioapic_mask_gsi(GSI,false) && line_low()==ROUTE);
    for (unsigned n=0;n<2;n++) {
        CHECK(ioapic_hold_gsi(line_owner+n,GSI,ROUTE,0));
        CHECK(!ioapic_hold_join(line_share+n,line_owner+n,GSI,line_token[1-n]));
        CHECK(ioapic_hold_join(line_share+n,line_owner+n,GSI,line_token[n]));
        pci_write_config16(level_pci[n],4,2);
        CHECK(pci_claim_open(line_claim+n,level_pci+n,1));
    }
    joined=true;
    pinned_line();
    console_write("vtd-guest: two INTx owners pinned on GSI 22, no peer bus mastering\n");
}

static void level_pending(void) {
    CHECK(line_bits()==6 && line_low()==(ROUTE|REMOTE));
    for (unsigned n=0;n<2;n++) {
        CHECK(line_bar[n][0x24/4]==1 && calls[n]==previous && acks[n]==previous && completed[n]==previous);
        CHECK(!ioapic_hold_leave(line_share+n,line_owner+n));
    }
    pinned_line();
}
static void level_raise(void) {
    CHECK(!(line_bits()&3) && line_low()==ROUTE);
    line_bar[0][0x60/4]=1;
    line_bar[1][0x60/4]=1;
    for (unsigned i=0;i<20000 && line_bits()!=6;i++) __asm__ volatile("pause");
    level_pending();
}
static void level_deliver(unsigned count) {
    for (unsigned i=0;i<1000000 && completed[1]<count;i++) __asm__ volatile("sti; nop; nop; cli":::"memory");
    CHECK(line_low()==ROUTE && !(line_bits()&3));
    for (unsigned n=0;n<2;n++)
        CHECK(calls[n]==count && completed[n]==count && !line_bar[n][0x24/4]);
}

static void level_finish(void) {
    unsigned count=previous+(level_test==LEVEL_HELD ? 2:1);
    if (level_test!=LEVEL_SERVICE) {
        level_pending();
        level_deliver(count);
    }
    CHECK(acks[0]==previous+1 && acks[1]==previous+1);
    pinned_line();
    if (level_test==LEVEL_HELD)
        console_write("vtd-guest: held peer redelivered after first EOI\n");
    if (clean && level_test!=LEVEL_RETAIN) {
        for (unsigned n=0;n<2;n++) CHECK(ioapic_hold_leave(line_share+n,line_owner+n));
        joined=false;
    }
    /* Prove each device works alone and does not acknowledge the other. */
    for (unsigned n=0;n<2;n++) {
        unsigned other=acks[1-n];
        line_bar[n][0x60/4]=1;
        level_deliver(++count);
        CHECK(acks[n]==previous+2 && acks[1-n]==other && ioapic_hold_check(line_owner+n));
    }
    if (joined) pinned_line();
    console_write("vtd-guest: both peers acknowledged once, then serviced independently\n");
}

/* CPU1 hands back the untouched queue only on normal acknowledged
 * closure. Use a fresh CPU0 ticket under a stopped-device lease. */
static uint64_t lease(void *ctx);
static uint64_t retire_guard(void *ctx) {
    return ctx==&stop_key && device_watch_state(&watch)==WATCH_DONE &&
        denial.state==VTD_UNUSED && !submissions ? lease(dev) : 0;
}
static bool retire_image(void *ctx,const struct vtd_job *job,const struct vtd_batch *b,bool done) {
    if (ctx!=&stop_key || job->target.source!=0x30 || job->target.domain!=1 ||
        job->tail!=64 || job->token!=TOKEN) return false;
    for (unsigned i=0;i<8;i++) if (b->words[i]!=before[2*PAGE/8+8+i]) return false;
    return after[3*PAGE/8+8]==(done?TOKEN:0) && equal(dev->ticket.state==VTD_CHECKING ? before : after);
}
static bool retire_tail(void *ctx,uint32_t tail) {
    return submit_stop(ctx,tail) && level_test!=LEVEL_RETAIN;
}
static void level_detach(void) {
    wait_ap(&finished);
    CHECK(stopped(dev) && !stop_key.attempted && equal(before) && rd(0x88)==64);
    verify_copy(dev,2);
    CHECK(dma_sync_for_cpu(&dev->domain,&dev->input));
    level_pending();
    struct vtd_job job=stop_job();
    struct vtd_queue_io io={&stop_key,retire_guard,inspect,retire_image,retire_tail,reply};
    struct vtd_block arena={actual,PAGES,visible};
    bool ok=vtd_queue_block(&dev->ticket,&job,&io,&arena);
    CHECK(dev->ticket.attempts==1 && !vtd_queue_block(&dev->ticket,&job,&io,&arena));
    CHECK(rd(0x88)==112 && equal(after));
    if (level_test==LEVEL_RETAIN) {
        CHECK(!ok && dev->ticket.state==VTD_RETAINED && dma_domain_quarantine(&dev->domain));
        console_write("vtd-guest: lost retirement reply, no retry or release\n");
        return;
    }
    CHECK(ok && dev->ticket.state==VTD_CONFIRMED);
    retired=true;
    CHECK(dma_unmap_buffer(&dev->domain,&dev->input) && dma_unmap_buffer(&dev->domain,&dev->output));
    CHECK(dma_domain_close(&dev->domain) && pci_claim_release(&dev->claim));
    CHECK(dma_recovery_poll(&stop_key,true)==DMA_RECOVERY_INVALID && !dma_cutoff_trip(&stop_key));
    console_write("vtd-guest: target detached and both pages released with shared IRQ pending\n");
}

static void level_recovery(void) {
    issue(dev,8,true);
    uint64_t until=timer_monotonic_us()+(clean ? 1000000 : 5000);
    CHECK(dma_recovery_begin(&stop_key,timer_monotonic_us,until,5000000)==DMA_RECOVERY_WAIT);
    CHECK(dma_domain_state(&dev->domain)==DMA_SEALED && !dma_domain_drain(&dev->domain));
    CHECK(!dma_submit(&dev->domain,&dev->input,0,8,DMA_TO_DEVICE,ring_doorbell,dev));
    CHECK(dma_recovery_poll(&stop_key,false)==DMA_RECOVERY_WAIT);
    level_raise();
    level_deliver(1);
    previous=1;
    unsigned pending;
    CHECK(dma_domain_pending(&dev->domain,&pending) && pending==1 && (dev->bar[0x98/4]&1));
    console_write("vtd-guest: peers serviced while sealed with one pending write\n");
    level_raise();
    enum dma_recovery_result result;
    do {
        result=dma_recovery_poll(&stop_key,false);
        if (result!=DMA_RECOVERY_WAIT) break;
        __asm__ volatile("pause");
    } while (!clean || (dev->bar[0x98/4]&1));
    if (clean) {
        CHECK(result==DMA_RECOVERY_WAIT && idle(dev) && dma_complete(&dev->domain,dev->in_flight));
        dev->in_flight=0;
        do {
            result=dma_recovery_poll(&stop_key,true);
            __asm__ volatile("pause");
        } while (result==DMA_RECOVERY_WAIT);
        CHECK(result==DMA_RECOVERY_DRAINED);
        level_detach();
    } else {
        /* The PCI lease is deliberately unavailable. The AP's ordinary
         * gap exceeds EDU latency, so CPU0's timeout must request denial. */
        owner_lost=true;
        CHECK(result==DMA_RECOVERY_RETAINED && timer_monotonic_us()>=until);
        CHECK(stop_key.attempted && !stop_key.blocked && !stop_key.fenced && permits==1);
        CHECK(dma_recovery_poll(&stop_key,true)==result && !dma_cutoff_trip(&stop_key));
        wait_ap(&finished);
        CHECK(device_watch_state(&watch)==WATCH_BLOCKED && expected_fault() && equal(after));
        observed_fault=true;
        CHECK(!dma_complete(&dev->domain,dev->in_flight));
        console_write("vtd-guest: recovery deadline expired, CPU1 denied pending write\n");
    }
    if (!retired) {
        CHECK(dma_domain_state(&dev->domain)==DMA_QUARANTINED &&
              pci_claim_state(&dev->claim)==PCI_QUARANTINED && !pci_claim_release(&dev->claim));
        CHECK(!dma_domain_drain(&dev->domain) && !dma_unmap_buffer(&dev->domain,&dev->input));
    }
    for (unsigned i=0;i<2;i++)
        CHECK(pmm_frame_has_tag(ranges[i].mapping.physical,retired ? PMM_FRAME_FREE : PMM_FRAME_DMA_PINNED));
    level_finish();
    issue(dev+1,8,false);
    wait_complete(dev+1,1);
    issue(dev+1,8,true);
    wait_complete(dev+1,2);
    verify_copy(dev+1,2);
    CHECK(stable() && equal(after));
    console_write("vtd-guest: peer DMA and MSI verified after recovery\n");
}
