/* The LAPIC countdown stays stopped after the polling proof. A single
 * RTC edge is expected within the previously qualified AP2 store window. */
#include "early_rtc.inc"
bool pro121_map_ioapic(void);
static uint64_t rtc_age,rtc_gap,rtc_lvt,rtc_lost;
static uint32_t rtc_low,rtc_high;
static bool rtc_stopped(void) {
    return JR(0x320)==(JT_MASK|240) && !JR(0x380) && !JR(0x390) && joint_irqs==1;
}

static bool rtc_prepare(void) {
    const struct acpi_ioapic_info *io=acpi_ioapic();
    if(!io || !io->present || io->address!=0xfec00000 || io->gsi_base ||
       !rtc_stopped() || !pro121_map_ioapic() ||
       !ioapic_read_gsi(8,&rtc_low,&rtc_high))return false;
    checkpoint("Qualifying independent RTC IRQ8, APIC 2 remains active");
#ifdef PRO121_CPU_FIXTURE
    /* Suppress only the disposable guest route. A missing edge must
     * end in a bounded refusal without entering a processor wait. */
    simulate_lost_rtc=true;
    bool unexpected=rtc_begin();
    simulate_lost_rtc=false;
    bool lost=!unexpected && backstop.owned && !allidle_rtc_irqs &&
              rtc_route(JT_MASK|241) && (rtc_read_reg(0xc)&0x90)==0x90;
    if(!rtc_release() || !lost)return false;
    backstop.owned=false;
    rtc_lost=1;
#endif
    if(!rtc_begin() || !rtc_stopped())return false;
    /* Wait awake until about 8 ms before the next update. The PM clock
     * and spin limit bound this alignment independently of IRQ8. */
    for(unsigned i=0;i<30000000;i++) {
        uint64_t age=timer_monotonic_us()-backstop.last;
        if(age>993000 || (JR(0x270)&0xffff0000u))return false;
        if(age>=992000)return rtc_enabled() && jt_quiet() && rtc_stopped();
        __asm__ volatile("pause");
    }
    return false;
}

static bool rtc_start_wait(uint64_t begin) {
    rtc_age=begin-backstop.last;
    rtc_lvt=JR(0x320);
    return rtc_age>=992000 && rtc_age<=994000 && rtc_enabled() &&
           rtc_stopped() && jt_quiet() && allidle_rtc_irqs==2;
}

static bool rtc_consume(uint64_t now) {
    rtc_gap=now-backstop.last;
    if(!rtc_stopped() || !rtc_ack_edge() || allidle_rtc_irqs!=3 ||
       !rtc_enabled() || !jt_quiet())return false;
    backstop.last=now;
    return rtc_gap>=996000 && rtc_gap<=1004000;
}

static void rtc_report(void) {
    console_printf("pro121-rtc: low=%u high=%u b=%u owned=%u loss_test=%u edges=%u first=%u age=%u gap=%u post=%u lvt=%u clean=%u\n",
        (uint64_t)rtc_low,(uint64_t)rtc_high,(uint64_t)backstop.saved,
        (uint64_t)backstop.owned,rtc_lost,allidle_rtc_irqs,backstop.gap,
        rtc_age,rtc_gap,backstop.post,rtc_lvt,(uint64_t)backstop.clean);
}
