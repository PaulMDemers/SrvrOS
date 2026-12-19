/* Early Air7,1 diagnostic. RTC update-ended IRQ8 is independent of the
 * LAPIC countdown. Do not change clock, alarm, divider or CPU policy. */
#include "air71_mwait_caps.inc"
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

struct idle_sample {
    uint64_t age,us,tsc,core0,tsc2,core2,p2,p3;
#ifdef SRVROS_AIR71_DEPTH
    uint64_t c6_0,c6_2,p6,p7;
#endif
#ifdef SRVROS_AIR71_C7S
    uint64_t c7_0,c7_2;
#endif
    bool pending,backup,peers,pass;
};
static struct idle_sample samples[AP_PROBE_ROUNDS];
static unsigned attempted;

static bool allidle_sample(unsigned seq,unsigned peer,unsigned *delivered,
                           struct idle_sample *v,unsigned prior_irqs) {
    uint64_t start=timer_monotonic_us();
    v->age=start-backstop.last;
    if(v->age>800000 || !rtc_enabled() || !jt_quiet() || allidle_rtc_irqs!=2 ||
       joint_irqs!=prior_irqs || !ap_c3_prepare(1,seq,start))return false;
    uint64_t begin=timer_monotonic_us();
    if(begin-start>1500 || !jt_arm()) {
        ap_c3_cancel();
        return false;
    }
    bool entered=admission.vm;
    if(admission.vm) {
        for(unsigned i=0;i<1000000 && !(JR(0x270)&(JT_MASK|RTC_IRR));i++) {
            if(timer_monotonic_us()-begin>15000)break;
            __asm__ volatile("pause");
        }
    } else {
        uint64_t t=air_mwait_tsc(),core=read64(0x3fc),p2=read64(0x60d),p3=read64(0x3f8);
#ifdef SRVROS_AIR71_DEPTH
        unsigned hint=depth_hint(seq);
        uint64_t c6=read64(0x3fd),p6=read64(0x3f9),p7=read64(0x3fa);
#else
        unsigned hint=0x10;
#endif
#ifdef SRVROS_AIR71_C7S
        uint64_t c7=read64(0x3fe);
#endif
        __asm__ volatile("monitor"::"a"(idle_line),"c"(0),"d"(0):"memory");
        entered=!(JR(0x270)&0xffff0000u);
        if(entered)
            __asm__ volatile("mwait"::"a"(hint),"c"(1):"memory");
#ifdef SRVROS_AIR71_C7S
        v->c7_0=read64(0x3fe)-c7;
#endif
#ifdef SRVROS_AIR71_DEPTH
        v->p7=read64(0x3fa)-p7;
        v->p6=read64(0x3f9)-p6;
        v->c6_0=read64(0x3fd)-c6;
#endif
        v->p3=read64(0x3f8)-p3;
        v->p2=read64(0x60d)-p2;
        v->core0=read64(0x3fc)-core;
        v->tsc=air_mwait_tsc()-t;
    }
    uint32_t irr=JR(0x270);
    v->pending=(irr&JT_MASK)!=0;
    v->backup=(irr&RTC_IRR)!=0;
    v->us=timer_monotonic_us()-begin;
    /* Release all three peers even on a premature or backup wake. */
    v->peers=ap_c3_finish(seq,start,v->tsc,v->core0,v->p3,true);
    if(get(&slots[peer].done)==seq) {
        v->tsc2=get(&slots[peer].tsc_delta);
        v->core2=get(&slots[peer].c3_delta);
#ifdef SRVROS_AIR71_DEPTH
        v->c6_2=get(&slots[peer].c6_delta);
#ifdef SRVROS_AIR71_C7S
        v->c7_2=get(&slots[peer].c7_delta);
#endif
#endif
    }
    if(v->backup)(void)rtc_ack_edge();
    if(!v->pending || !jt_drain())return false;
    (*delivered)++;
    bool counts=admission.vm || (v->tsc>=1450*v->us && v->tsc<=1750*v->us &&
        v->core0<=v->tsc && v->tsc2<=35000000 && v->tsc2*10>=v->tsc*9 && v->tsc2*10<=v->tsc*11 &&
        v->core2<=v->tsc2 && v->p2<=v->tsc && v->p3<=v->tsc-v->p2);
#ifdef SRVROS_AIR71_DEPTH
    counts=counts && v->c6_0<=v->tsc-v->core0 && v->c6_2<=v->tsc2-v->core2 &&
           v->p6<=v->tsc-v->p2-v->p3 && v->p7<=v->tsc-v->p2-v->p3-v->p6;
#endif
#ifdef SRVROS_AIR71_C7S
    counts=counts && v->c7_0<=v->tsc-v->core0-v->c6_0 && v->c7_2<=v->tsc2-v->core2-v->c6_2;
#endif
    v->pass=entered && counts && v->peers && !v->backup && v->us>=9000 && v->us<=11000 &&
            joint_irqs==prior_irqs+1 && allidle_rtc_irqs==2;
    return v->pass;
}

static bool allidle_round(unsigned seq,unsigned peer,unsigned *delivered) {
    attempted=seq;
    return allidle_sample(seq,peer,delivered,&samples[seq-1],32+seq);
}

#if defined(SRVROS_AIR71_RC6_IDLE) || defined(SRVROS_AIR71_VCS1_RTC)
#include "air71_rc6_idle.inc"
#endif
#ifdef SRVROS_AIR71_C7S
#include "air71_latency.inc"
static unsigned failed_round;
static uint64_t release_tsc[AP_PROBE_ROUNDS];
#endif
#ifdef SRVROS_AIR71_PCH
extern bool air_pch_before(unsigned,uint64_t);
extern bool air_pch_after(unsigned);
extern bool air_pch_close(void);
#endif
static bool allidle_waits(unsigned peer,unsigned *delivered) {
    coord_config=admission.vm?0:read64(0xe2);
    coord_mode=admission.vm?2:1;
    bool ok=true;
    for(unsigned seq=1;seq<=AP_PROBE_ROUNDS;seq++) {
        if(seq==1)checkpoint("62 All four threads, waits 1-16");
        if(seq==17)checkpoint("63 All four threads, waits 17-32");
#if defined(SRVROS_AIR71_RC6_IDLE) || defined(SRVROS_AIR71_VCS1_RTC)
#ifdef SRVROS_AIR71_C7S
        if(seq==1 && !latency_snapshot()){ok=false;break;}
#endif
#ifdef SRVROS_AIR71_PCH
        if(seq>=9 && seq<=24 && (admission.vm || !rtc_enabled() || !jt_quiet() ||
           allidle_rtc_irqs!=2 || !air_pch_before(seq,backstop.last))){ok=false;break;}
#endif
        if(!rc6_round(seq,peer,delivered)) {
#ifdef SRVROS_AIR71_C7S
            failed_round=seq;
#endif
            ok=false;break;
        }
#ifdef SRVROS_AIR71_C7S
#ifdef SRVROS_AIR71_PCH
        if(seq>=9 && seq<=24 && !air_pch_after(seq)){ok=false;break;}
        if(seq==24 && !air_pch_close()){ok=false;break;}
#endif
        if((seq==8 || seq==24 || seq==32) && !latency_snapshot()){ok=false;break;}
#endif
#else
        if(!allidle_round(seq,peer,delivered)) {ok=false;break;}
#endif
    }
#ifdef SRVROS_AIR71_PCH
    if(!ok)(void)air_pch_close(); /* before VCS1 and timer handback */
#endif
    coord_mode=0; /* Retire with the ordinary AP ownership receipt. */
    return ok;
}
#ifdef SRVROS_AIR71_VCS1_RTC
static unsigned rtc_peer,*rtc_delivered;
#ifdef SRVROS_AIR71_BCS_IDLE
#include "air71_ready.inc"
#else
bool air_vcs1_ready(void) {
    return rtc_delivered && *rtc_delivered==33 && !attempted && !rc6_page &&
           backstop.owned && allidle_rtc_irqs==2 && joint_irqs==33 &&
           timer_monotonic_us()-backstop.last<400000 && rtc_enabled() && jt_quiet();
}
#endif
bool air_vcs1_waits(uint64_t page) {
    if(!page || !air_vcs1_ready())return false;
    rc6_page=page;
    bool ok=allidle_waits(rtc_peer,rtc_delivered);
    rc6_page=0;
    return ok;
}
#endif
static bool allidle_run(unsigned *delivered) {
    checkpoint("61 Checking two independent RTC interrupts");
    unsigned peer=count;
    for(unsigned i=0;i<count;i++) {
        if(info[i]->lapic_id==2)peer=i;
        if(!admission.vm && !get(&slots[i].c3_cap))return false;
    }
    if(peer==count || !air_mwait_caps() || !rtc_begin())return false;
#ifdef SRVROS_AIR71_VCS1_RTC
    /* Establish the independent wake path before asking for any GT write.
     * Only the temporary, forcewake-released interval may enter MWAIT. */
    extern bool air_vcs1_capture(void);
    rtc_peer=peer;
    rtc_delivered=delivered;
    bool ok=air_vcs1_capture();
    rtc_delivered=NULL;
#else
    bool ok=allidle_waits(peer,delivered);
#endif
    if(!ok)return false;
    checkpoint("64 Verifying final RTC interrupt");
    return coord_rounds==32 && !coord_fault && rtc_edge(&backstop.post) &&
           allidle_rtc_irqs==3 && (admission.vm || read64(0xe2)==coord_config);
}
static void allidle_report(void) {
#ifdef SRVROS_AIR71_BCS_IDLE
    console_printf("ap-pci-prep: v=1 begin_us=%u end_us=%u complete=%u\n",
                   pci_prep.begin,pci_prep.end,(uint64_t)pci_prep.complete);
    ready_report();
#endif
#ifdef SRVROS_AIR71_C7S
    latency_report();
#endif
    console_printf("ap-rtc: mode=%s edges=%u gap=%u post=%u restored=%u rounds=%u fault=%u\n",
#ifdef SRVROS_AIR71_C7S
        "mwait-c7s",
#elif defined(SRVROS_AIR71_DEPTH)
        "mwait-depth",
#else
        admission.vm?"vm-poll":"mwait-c3",
#endif
        allidle_rtc_irqs,backstop.gap,backstop.post,
        (uint64_t)backstop.clean,(uint64_t)coord_rounds,(uint64_t)coord_fault);
    for(unsigned i=0;i<attempted;i++) {
        const struct idle_sample *v=&samples[i];
#ifdef SRVROS_AIR71_C7S
        console_printf("ap-depth: n=%u hint=%u c6_0=%u c6_2=%u p6=%u p7=%u c7_0=%u c7_2=%u\n",
            (uint64_t)i+1,(uint64_t)depth_hint(i+1),v->c6_0,v->c6_2,v->p6,v->p7,v->c7_0,v->c7_2);
#elif defined(SRVROS_AIR71_DEPTH)
        console_printf("ap-depth: n=%u hint=%u c6_0=%u c6_2=%u p6=%u p7=%u\n",
            (uint64_t)i+1,(uint64_t)depth_hint(i+1),v->c6_0,v->c6_2,v->p6,v->p7);
#endif
        console_printf("ap-idle: n=%u age=%u us=%u timer=%u backup=%u peers=%u tsc=%u core0=%u tsc2=%u core2=%u p2=%u p3=%u pass=%u\n",
            (uint64_t)i+1,v->age,v->us,(uint64_t)v->pending,(uint64_t)v->backup,(uint64_t)v->peers,
            v->tsc,v->core0,v->tsc2,v->core2,v->p2,v->p3,(uint64_t)v->pass);
    }
}
