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
        CHECK(line_bar[n][0x24/4]==1 && !calls[n] && !acks[n] && !completed[n]);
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
    unsigned count=level_test==LEVEL_HELD ? 2:1;
    if (level_test!=LEVEL_SERVICE) {
        level_pending();
        level_deliver(count);
    }
    CHECK(acks[0]==1 && acks[1]==1);
    pinned_line();
    if (level_test==LEVEL_HELD)
        console_write("vtd-guest: held peer redelivered after first EOI\n");
    if (clean) {
        for (unsigned n=0;n<2;n++) CHECK(ioapic_hold_leave(line_share+n,line_owner+n));
        joined=false;
    }
    /* Prove each device works alone and does not acknowledge the other. */
    for (unsigned n=0;n<2;n++) {
        unsigned other=acks[1-n];
        line_bar[n][0x60/4]=1;
        level_deliver(++count);
        CHECK(acks[n]==2 && acks[1-n]==other && ioapic_hold_check(line_owner+n));
    }
    if (joined) pinned_line();
    console_write("vtd-guest: both peers acknowledged once, then serviced independently\n");
}
