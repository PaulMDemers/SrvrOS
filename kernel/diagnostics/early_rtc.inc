/* Shared early IRQ8 update-ended probe. Requires the private timer IDT. */
#include <srvros/acpi.h>
#include "../src/arch/x86_64/io.h"
#include "../src/arch/x86_64/ioapic.h"
#include "../src/arch/x86_64/irq.h"

#define RTC_IRR (1u<<17) /* vector 241, same class as private vector 240 */
volatile uint64_t allidle_rtc_irqs;
__asm__(".text\n.global allidle_rtc_irq\nallidle_rtc_irq:\n incq allidle_rtc_irqs(%rip)\n iretq\n");
static struct {
    bool owned,clean;
    uint8_t saved;
    uint64_t last,gap,post;
} backstop;
static bool simulate_lost_rtc;
static _Alignas(64) uint64_t idle_line[8];

static uint8_t rtc_read_reg(uint8_t reg) {
    outb(0x70,reg);
    return inb(0x71);
}
static void rtc_write_b(uint8_t b) {
    outb(0x70,0xb);
    outb(0x71,b);
}
static bool rtc_route(uint32_t expected) {
    uint32_t low,high;
    return ioapic_read_gsi(8,&low,&high) && low==expected && !high;
}
static bool rtc_ack_edge(void) {
    if(!(JR(0x270)&RTC_IRR) || (JR(0x270)&0xfffc0000u) ||
       (JR(0x170)&0xffff0000u) || JR(0x80)!=0xe0 || !(JR(0x350)&JT_MASK))return false;
    uint64_t before=allidle_rtc_irqs;
    __asm__ volatile("sti; nop; cli":::"memory","cc");
    if(allidle_rtc_irqs!=before+1 || (JR(0x170)&0xffff0000u)!=RTC_IRR)return false;
    uint8_t c=rtc_read_reg(0xc);
    JR(0xb0)=0;
    return (c&0x90)==0x90 && !(JR(0x170)&RTC_IRR) && !(JR(0x270)&RTC_IRR);
}
static bool rtc_enabled(void) {
    return rtc_route(241) && rtc_read_reg(0xb)==(backstop.saved|0x10) &&
           (irq_legacy_pic_mask()&256);
}
#ifdef SRVROS_AIR71_BCS_IDLE
#include "air71_pci_prep.inc"
#endif
static bool rtc_edge(uint64_t *gap) {
    uint64_t start=timer_monotonic_us();
    for(unsigned i=0;i<30000000;i++) {
        uint64_t now=timer_monotonic_us();
        if(now-start>1150000)return false;
#ifdef SRVROS_AIR71_BCS_IDLE
        if(gap==&backstop.gap && !pci_prep.complete && now-backstop.last>=900000) {
            if(!pci_prep_run(now-backstop.last))return false;
            continue; /* Timestamp the edge only with a fresh poll. */
        }
#endif
        if(JR(0x270)&RTC_IRR) {
            if(!rtc_ack_edge() || !rtc_enabled() || !jt_quiet())return false;
            if(gap) {
                *gap=now-backstop.last;
                if(*gap<990000 || *gap>1010000)return false;
            }
            backstop.last=now;
            return true;
        }
        __asm__ volatile("pause");
    }
    return false;
}
static bool rtc_begin(void) {
    if(!jt_quiet() || JR(0x390) || acpi_irq_override(8) || !rtc_route(1u<<16) ||
       !(irq_legacy_pic_mask()&256) || !(rtc_read_reg(0xd)&128))return false;
    backstop.saved=rtc_read_reg(0xb);
    if(backstop.saved&0xf0)return false;
    backstop.owned=true;
    (void)rtc_read_reg(0xc);
    if(!ioapic_route_isa_irq(8,241) || !rtc_route(241))return false;
    rtc_write_b(backstop.saved|0x10);
    if(!rtc_enabled())return false;
    /* Q35 fault rehearsal masks only the temporary route. */
    if(simulate_lost_rtc && !ioapic_mask_gsi(8,true))return false;
    if(!rtc_edge(NULL) || !rtc_edge(&backstop.gap) || allidle_rtc_irqs!=2)return false;
#ifdef SRVROS_AIR71_BCS_IDLE
    return pci_prep.complete;
#else
    return true;
#endif
}
static bool rtc_release(void) {
    if(!backstop.owned)return true;
    rtc_write_b(backstop.saved);
    bool masked=ioapic_mask_gsi(8,true);
    if(JR(0x270)&RTC_IRR)(void)rtc_ack_edge();
    (void)rtc_read_reg(0xc);
    return masked && rtc_read_reg(0xb)==backstop.saved &&
           !((JR(0x170)|JR(0x270))&RTC_IRR) &&
           ioapic_restore_masked_gsi(8,1u<<16,0) && rtc_route(1u<<16);
}
