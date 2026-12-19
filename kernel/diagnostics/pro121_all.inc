/* Diagnostic only. All three peers use independent monitored mailboxes.
 * No active guard CPU remains. Start each wait just before a fresh IRQ8. */
#include "air71_mwait_caps.inc"
static void checkpoint(const char *s) {
    console_printf("pro121-step: %s\n",s);
    console_sync();
}
#define SRVROS_AIR71_AP_TIMER
#include "air71_private_timer.inc"
#undef SRVROS_AIR71_AP_TIMER
#include "early_rtc.inc"
bool lapic_init(void);
bool pro121_map_ioapic(void);
bool pro121_lapic_ready;
static bool timer_clean=true;
enum { PRIMARY_WAITS=4, ALL_WAITS=PRIMARY_WAITS+(PEER_MODE==2) };
static struct all_sample {
    uint64_t age,us,irr,gap,p2,p6,p7;
} all_rows[ALL_WAITS];
static unsigned started;

static bool align_rtc(unsigned seq) {
    if(joint_irqs!=seq || allidle_rtc_irqs!=seq+1 || !jt_quiet() ||
       !rtc_enabled() || !air_mwait_caps() || JR(0x390))return false;
    for(unsigned i=0;i<30000000;i++) {
        uint64_t age=timer_monotonic_us()-backstop.last;
        if(age>985000 || (JR(0x270)&0xffff0000u))return false;
        if(age>=984000)return rtc_enabled() && jt_quiet();
        __asm__ volatile("pause");
    }
    return false;
}

static bool all_round(unsigned seq) {
    struct all_sample *r=&all_rows[seq-1];
    if(!align_rtc(seq))return false;
    started=seq;
    uint64_t start=timer_monotonic_us();
    if(!ap_c3_prepare(1,seq,start))return false;
    uint64_t begin=timer_monotonic_us();
    r->age=begin-backstop.last;
    bool control=admission.vm && seq>PRIMARY_WAITS;
    if(begin-start>1500 || r->age<984000 || r->age>986000 ||
       !rtc_enabled() || !jt_quiet() || (control ?
       (JR(0x320)!=(JT_MASK|240) || JR(0x380) || JR(0x390)) : !jt_arm())) {
        ap_c3_cancel();
        return false;
    }
    uint64_t t=0,c=0,p3=0;
    bool entered=true;
#ifdef PRO121_CPU_FIXTURE
    uint64_t poll_start=air_mwait_tsc();
    for(unsigned i=0;i<1000000 && !(JR(0x270)&0xffff0000u);i++) {
        if(timer_monotonic_us()-start>=20000 || air_mwait_tsc()-poll_start>100000000)break;
        __asm__ volatile("pause");
    }
#else
    t=air_mwait_tsc();
    c=read64(0x3fc);
    r->p2=read64(0x60d);
    p3=read64(0x3f8);
    r->p6=read64(0x3f9);
    r->p7=read64(0x3fa);
    __asm__ volatile("monitor"::"a"(idle_line),"c"(0),"d"(0):"memory");
    entered=!(JR(0x270)&0xffff0000u);
    if(entered)__asm__ volatile("mwait"::"a"(0x10),"c"(1):"memory");
    r->p7=read64(0x3fa)-r->p7;
    r->p6=read64(0x3f9)-r->p6;
    p3=read64(0x3f8)-p3;
    r->p2=read64(0x60d)-r->p2;
    c=read64(0x3fc)-c;
    t=air_mwait_tsc()-t;
#endif
    r->irr=(JR(0x270)>>16);
    uint64_t now=timer_monotonic_us();
    r->us=now-begin;
    /* Release first, even for early, ambiguous or fallback wakes. */
    bool peers=ap_c3_finish(seq,start,t,c,p3,entered);
    if(!peers || !entered)return false;
    if(control) {
        r->gap=now-backstop.last;
        return r->irr==2 && r->us>=13000 && r->us<=18000 &&
            r->gap>=997000 && r->gap<=1003000 && rtc_ack_edge() &&
            jt_quiet() && rtc_enabled() && joint_irqs==seq && allidle_rtc_irqs==seq+2;
    }
    if(r->irr!=1 || !jt_drain() || joint_irqs!=seq+1 || r->us<9000 || r->us>11000 ||
       !rtc_edge(&r->gap) || allidle_rtc_irqs!=seq+2 || r->gap<=r->age+r->us)return false;
    if(!admission.vm) {
        if(t<2500*r->us || t>2900*r->us || r->p2>t || p3>t-r->p2 ||
           r->p6>t-r->p2-p3 || r->p7>t-r->p2-p3-r->p6 || !air_mwait_caps())return false;
        for(unsigned i=0;i<3;i++) {
            uint64_t ap=coord_rows[seq-1].peer_tsc[i];
            if(ap<t || ap>54000000)return false;
        }
    }
    return true;
}

static bool all_run(void) {
    admission.vm=PEER_MODE==2;
    count=3;
    coord_mode=PEER_MODE;
    coord_config=0x408;
    owner_pending=true;
    for(unsigned i=0;i<3;i++) {
        struct slot *s=&slots[i];
        if(get(&s->state)!=1 || get(&s->apic)!=i+1 || get(&s->ack)!=32 ||
           get(&s->fault) || (!admission.vm && get(&s->c3_cap)!=1))return false;
    }
    const struct acpi_ioapic_info *io=acpi_ioapic();
    if(!air_mwait_caps() || read64(0x1b)!=0xfee00900 || !io || !io->present ||
       io->address!=0xfec00000 || io->gsi_base || !pro121_map_ioapic() ||
       !(pro121_lapic_ready=lapic_init()))return false;
    checkpoint("Checking LAPIC and two RTC edges before four all-core waits");
    bool ok=jt_prove() && joint_irqs==1 && rtc_begin();
    for(unsigned seq=1;ok && seq<=ALL_WAITS;seq++) {
        checkpoint(seq>PRIMARY_WAITS?"VM only: RTC fallback":"Aligning all four threads to IRQ8");
        ok=all_round(seq);
    }
    for(unsigned i=0;i<3;i++)put(&slots[i].command,AP_PROBE_STOP);
    backstop.clean=rtc_release();
    timer_clean=jt_restore() && backstop.clean;
    ok=ok && timer_clean && !coord_fault && coord_rounds==ALL_WAITS &&
        joint_irqs==PRIMARY_WAITS+1 && allidle_rtc_irqs==ALL_WAITS+2;
    for(unsigned i=0;i<started;i++) {
        const struct all_sample *r=&all_rows[i];
        const struct coord_row *v=&coord_rows[i];
        console_printf("pro121-all-row: %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u\n",
            (uint64_t)i+1,r->age,r->us,r->irr,r->gap,v->us,v->tsc,v->core,
            v->peer_tsc[0],v->peer_core[0],v->peer_tsc[1],v->peer_core[1],
            v->peer_tsc[2],v->peer_core[2],r->p2,v->package,r->p6,r->p7);
    }
    console_printf("pro121-all: synthetic=%u period=%u proof=%u rtc=%u timer=%u rounds=%u fault=%u restored=%u pass=%u\n",
        (uint64_t)admission.vm,(uint64_t)jt.period,backstop.gap,allidle_rtc_irqs,
        joint_irqs,(uint64_t)coord_rounds,(uint64_t)coord_fault,(uint64_t)timer_clean,(uint64_t)ok);
    return ok;
}
