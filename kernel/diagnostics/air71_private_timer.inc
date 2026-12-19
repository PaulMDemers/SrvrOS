/* Diagnostic only. The normal timer, IOAPIC and device workers have not
 * started. Keep IF clear during MWAIT. Only admit the pending private tick
 * after releasing peers, with all lower priority classes blocked. */
#define JR(off) (*(volatile uint32_t *)(0xffffc000fee00000ull+(off)))
#define JT_MASK (1u<<16)
#define JT_LVT (0x20000u|240u)
static struct {
    uint32_t lvt,divide,priority,period,initial;
    unsigned retired;
    bool saved;
} jt;
volatile uint64_t joint_irqs;
__asm__(".text\n.global joint_timer_irq\njoint_timer_irq:\n incq joint_irqs(%rip)\n iretq\n");


static bool jt_quiet(void) {
    return JR(0xf0)==0x1ff && (JR(0x350)&JT_MASK) && !(JR(0x270)&0xffff0000u) &&
           !(JR(0x170)&0xffff0000u) && JR(0x80)==0xe0 && JR(0xa0)==0xe0;
}
static bool jt_drain(void) {
    JR(0x320)=JT_MASK|240;
    JR(0x380)=0;
    if(JR(0x390) || JR(0x80)!=0xe0 || !(JR(0x350)&JT_MASK) ||
       (JR(0x270)&0xffff0000u)!=JT_MASK || (JR(0x170)&0xffff0000u))return false;
    uint64_t before=joint_irqs;
    __asm__ volatile("sti; nop; cli":::"memory","cc");
    if(joint_irqs!=before+1 || (JR(0x170)&0xffff0000u)!=JT_MASK)return false;
    JR(0xb0)=0;
    return jt_quiet();
}
static bool jt_arm(void) {
    if(!jt_quiet() || JR(0x390) || JR(0x3e0)!=3)return false;
    JR(0x320)=JT_LVT;
    JR(0x380)=jt.period;
    return JR(0x320)==JT_LVT && JR(0x380)==jt.period && JR(0x390)>jt.period/2;
}
static bool jt_poll(void) {
    uint64_t t=timer_monotonic_us();
    if(!jt_arm())return false;
    for(unsigned i=0;i<1000000;i++) {
        uint64_t us=timer_monotonic_us()-t;
        if(us>15000)return false;
        if(JR(0x270)&JT_MASK)return jt_drain() && us>=9000 && us<=11000;
    }
    return false;
}
#ifdef SRVROS_AIR71_D3IDLE
static bool second_timer;
#endif
static bool jt_prove(void) {
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0":"=r"(flags));
    if((flags&512) || JR(0x20) || !(JR(0x320)&JT_MASK) ||
       !(JR(0x350)&JT_MASK) || JR(0xa0) || JR(0x80))return false;
    /* Firmware may leave a masked periodic counter running. Preserve its
     * period and mode, never restart a spent one-shot or alter a deadline. */
    jt.lvt=JR(0x320);
    jt.initial=JR(0x380);
    if((jt.lvt&0x40000) || (!(jt.lvt&0x20000) && (jt.initial || JR(0x390))))return false;
    jt.divide=JR(0x3e0);jt.priority=JR(0x80);jt.saved=true;
    JR(0x380)=0;
    JR(0x80)=0xe0;
    if(!jt_quiet())return false;
    JR(0x320)=JT_MASK|240;
    JR(0x3e0)=3;
    uint64_t t=timer_monotonic_us();
    JR(0x380)=UINT32_MAX;
    if(!timer_delay_us(5000))return false;
    uint64_t elapsed=UINT32_MAX-JR(0x390),us=timer_monotonic_us()-t;
    JR(0x380)=0;
    unsigned scale=1;
#ifdef SRVROS_AIR71_AP_TIMER
    /* Q35 TCG models a 1 GHz bus. Native limits remain unchanged. */
    if(admission.vm)scale=10;
#endif
    if(us<5000 || us>7000 || elapsed<25000*scale || elapsed>50000*scale)return false;
    jt.period=elapsed*10000/us;
    if(jt.period<58000*scale || jt.period>67000*scale)return false;
#ifdef SRVROS_AIR71_AP_TIMER
#ifdef SRVROS_AIR71_D3IDLE
    if(!second_timer)
#endif
        checkpoint("50 Waiting for private interrupt 240");
#endif
    return jt_poll();
}
static bool jt_restore(void) {
    bool ok=true;
    if(jt.saved) {
        JR(0x320)=JT_MASK|240;JR(0x380)=0;
        if(JR(0x270)&JT_MASK)ok=jt_drain();
        ok=ok && jt_quiet() && !JR(0x390);
        JR(0x3e0)=jt.divide;JR(0x320)=jt.lvt;JR(0x380)=jt.initial;JR(0x80)=jt.priority;
        ok=ok && JR(0x3e0)==jt.divide && JR(0x320)==jt.lvt && JR(0x380)==jt.initial &&
           JR(0x80)==jt.priority;
    }
    return ok;
}
