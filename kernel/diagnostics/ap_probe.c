#include <srvros/ap_probe.h>
#include <srvros/console.h>
#include <srvros/idle_audit.h>
#include <srvros/timer.h>
#include <srvros/pci.h>
#include <srvros/package_audit.h>
#include <limine.h>
#include <stddef.h>

#define AP_MAX 4
#ifdef SRVROS_AIR71_D3IDLE
#define COORD_LIMIT (AP_PROBE_ROUNDS+3)
_Static_assert(AP_PROBE_ROUNDS==32,"assembly mailbox sequence");
#else
#define COORD_LIMIT AP_PROBE_ROUNDS
#endif
_Static_assert(AP_PROBE_ROUNDS==SCHEDULER_MWAIT_ATTEMPTS && AP_PROBE_LIMIT_US==SCHEDULER_MWAIT_LIMIT_US,"existing limits");
struct __attribute__((packed)) desc { uint16_t limit; uint64_t base; };
struct __attribute__((packed)) gate { uint16_t low, cs; uint8_t ist, attr; uint16_t mid; uint32_t high, zero; };
struct __attribute__((packed)) tss {
    uint32_t zero; uint64_t rsp[3], reserved, ist[7], reserved2;
    uint16_t reserved3, iomap;
};
struct slot {
    _Alignas(64) uint64_t command;
    unsigned char pad[56];
    _Alignas(64) uint64_t ack;
    uint64_t state, fault, apic, signature, monitor, waits, inject;
    struct desc gdtr; unsigned char pad2[6];
    struct desc idtr; unsigned char pad3[6];
    uint64_t stack_top;
    uint64_t c3_mode, armed, done, deep_count, early, tsc_delta, c3_delta;
    uint64_t config_before, config_after, c3_cap;
#ifdef SRVROS_PRO112_PEERS
    uint64_t original, reduced, restored, final, owned, misc, shadow, c7_delta;
#endif
#ifdef SRVROS_AIR71_DEPTH
    uint64_t c6_delta, hint;
#ifdef SRVROS_AIR71_C7S
    uint64_t c7_delta;
    uint64_t wake_command,wait_start,wait_end,last_ack;
#endif
#endif
#ifdef SRVROS_AIR71_C3
    uint64_t begin_tsc, end_tsc, wake_command;
#endif
#ifdef SRVROS_AIR72_PARK
    uint64_t edge_tsc, edge_core, edge_attempts;
#ifdef SRVROS_AIR72_IDLE
    uint64_t cancel;
    _Alignas(64) uint64_t event;
    unsigned char event_pad[56];
#endif
#endif
    _Alignas(16) uint64_t gdt[5];
    struct tss tss;
    _Alignas(16) struct gate idt[256];
    _Alignas(16) unsigned char stack[16384], emergency[16384];
};
_Static_assert(offsetof(struct slot,ack)==64 && offsetof(struct slot,gdtr)==128 &&
               offsetof(struct slot,idtr)==144 && offsetof(struct slot,stack_top)==160,
               "AP assembly layout");
_Static_assert(offsetof(struct slot,c3_mode)==168 && offsetof(struct slot,armed)==176 &&
               offsetof(struct slot,config_after)==232 && offsetof(struct slot,c3_cap)==240,"C3 assembly layout");
_Static_assert(sizeof(struct tss)==104,"x86 TSS layout");
#ifdef SRVROS_AIR71_DEPTH
_Static_assert(offsetof(struct slot,c6_delta)==248 && offsetof(struct slot,hint)==256,"depth assembly layout");
#ifdef SRVROS_AIR71_C7S
_Static_assert(offsetof(struct slot,c7_delta)==264 && offsetof(struct slot,wake_command)==272 &&
               offsetof(struct slot,wait_start)==280 && offsetof(struct slot,wait_end)==288 &&
               offsetof(struct slot,last_ack)==296,"C7 assembly layout");
#endif
static unsigned depth_hint(unsigned seq) {
#ifdef SRVROS_AIR71_D3IDLE
    if(seq>=33 && seq<=35)return 0x32;
#endif
    if(seq<9 || seq>24)return 0x10;
#ifdef SRVROS_AIR71_C7S
    return 0x32;
#else
    return 0x20;
#endif
}
#endif
static struct slot slots[AP_MAX];
static bool used, owner_pending, final_pass;
static unsigned count, coord_mode, coord_rounds, coord_fault;
static struct limine_mp_info *info[AP_MAX];
static uint64_t startup[AP_MAX],max[AP_MAX],retire[AP_MAX];
static unsigned rounds[AP_MAX];
static uint64_t coord_epoch,coord_config;
/* Freeze validated admission before publishing AP startup. Final receipt must
 * describe that admission, not reconstruct it from successful retirement. */
static struct {bool vm,monitor;uint64_t cpus,bsp,mask;} admission;
static void report_admission(bool progress) {
    console_printf("%s: v=1 admitted=1 mode=%s cpus=%u bsp=%u mask=%u method=%s rounds=32 limit_us=20000 retained=yes\n",
        progress?"ap-owner-progress":"ap-owner",admission.vm?"vm":"native",
        admission.cpus,admission.bsp,admission.mask,admission.monitor?"monitor-c1":"pause");
}
struct coord_row { uint64_t us,tsc,core,package,peer_tsc[3],peer_core[3]; };
static struct coord_row coord_rows[COORD_LIMIT];
static uint64_t read64(unsigned reg) {
    unsigned a,d;__asm__ volatile("rdmsr":"=a"(a),"=d"(d):"c"(reg));return a|((uint64_t)d<<32);
}
#ifdef SRVROS_AIR71_C3
_Static_assert(offsetof(struct slot,begin_tsc)==248 && offsetof(struct slot,end_tsc)==256 &&
               offsetof(struct slot,wake_command)==264,"Air7,1 wake trace layout");
/* BSP-only scratch, retained on rejection. This wider bracket covers even
 * a peer returning before the scheduler can start its own MWAIT bracket. */
static struct {
    uint64_t seq, begin, core, package, release, released, end;
    bool finish;
} attempt;
static void trace_begin(uint64_t seq) {
    attempt.seq=seq;
    attempt.finish=false;
    attempt.release=attempt.released=attempt.end=0;
    if(coord_mode==1) {
        attempt.begin=read64(0x10);
        attempt.core=read64(0x3fc);
        attempt.package=read64(0x3f8);
    }
}
static uint64_t trace_clock(void) {
    unsigned a,d;
    __asm__ volatile("lfence; rdtsc; lfence":"=a"(a),"=d"(d)::"memory");
    return a|((uint64_t)d<<32);
}
static void trace_release(bool finish) {
    if(!attempt.seq || attempt.release)return;
    attempt.finish=finish;
    if(coord_mode==1)attempt.release=trace_clock();
}
static void trace_released(void) {
    if(coord_mode!=1 || !attempt.release || attempt.end)return;
    __asm__ volatile("mfence":::"memory");
    attempt.released=trace_clock();
    uint64_t core=read64(0x3fc),package=read64(0x3f8);
    attempt.end=read64(0x10);
    attempt.core=core>=attempt.core?core-attempt.core:UINT64_MAX;
    attempt.package=package>=attempt.package?package-attempt.package:UINT64_MAX;
}
#endif
/* Optional package audit: PCI snapshots run outside the measured masked rounds.
 * Counter brackets include only fixed MSR reads; no policy writes or new waits. */
static bool package_requested,platform_requested;
static uint64_t package_snap_us[2];
static uint64_t package_irtl[2],package_t0,package_c0;
static uint64_t package_dt[AP_PROBE_ROUNDS],package_dc[AP_PROBE_ROUNDS];
static unsigned package_rows,package_fault,pci_count;
static struct package_pci_snapshot package_pci[2][PCI_MAX_DEVICES];
static uint32_t package_bdf[PCI_MAX_DEVICES];
static uint32_t config_read(void *arg,unsigned offset) {
    return pci_read_config32(arg,(uint8_t)offset);
}
#ifdef SRVROS_AIR71_PLATFORM
#include "air71_platform.inc"
#endif
static void package_snapshot(unsigned phase) {
    if(!package_requested || coord_mode!=1)return;
    package_snap_us[phase]=timer_monotonic_us();
#if !defined(SRVROS_AIR71_PLATFORM) && !defined(SRVROS_AIR72_PARK)
    if(platform_requested)platform_audit_snapshot(phase);
#endif
    package_irtl[phase]=read64(0x60a);
    uint64_t n=pci_device_count();
    if(!phase) {if(!n || n>PCI_MAX_DEVICES){package_fault=1;return;}pci_count=n;}
    if(n!=pci_count){package_fault=1;return;}
    for(unsigned i=0;i<pci_count;i++) {
        const struct pci_device *dev=pci_device_at(i);
        if(!dev){package_fault=1;return;}
        uint32_t bdf=((uint32_t)dev->bus<<8)|(dev->device<<3)|dev->function;
        if(!phase)package_bdf[i]=bdf;
        struct package_pci_snapshot *v=&package_pci[phase][i];
        package_pci_read(v,config_read,(void *)dev);
        if(v->state!=1 || bdf!=package_bdf[i] || v->id!=((uint32_t)dev->device_id<<16|dev->vendor_id) ||
           v->class_code!=((uint32_t)dev->class_code<<16|(uint32_t)dev->subclass<<8|dev->prog_if) ||
           (phase && (v->id!=package_pci[0][i].id || v->class_code!=package_pci[0][i].class_code)))package_fault=1;
    }
#ifdef SRVROS_AIR71_PLATFORM
    if(platform_requested && !package_fault)air71_platform_snapshot(phase);
#endif
}
static bool package_report(void) {
    if(!package_requested)return true;
    if(coord_mode!=1){console_write("ap-package: v=1 unavailable=vm policy_writes=0\n");return true;}
    package_snapshot(1);
    if(package_irtl[0]!=package_irtl[1])package_fault=3;
    if(!package_snap_us[0] || package_snap_us[1]<=package_snap_us[0])package_fault=4;
    bool ok=!package_fault && package_rows==AP_PROBE_ROUNDS;
    console_printf("ap-package: v=1 epoch=%u rounds=%u fault=%u irtl=%u,%u snap_us=%u,%u devices=%u policy_writes=0 gpu_rc6=unknown platform_permission=unknown completed=%s\n",
        coord_epoch,(uint64_t)package_rows,(uint64_t)package_fault,package_irtl[0],package_irtl[1],package_snap_us[0],package_snap_us[1],(uint64_t)pci_count,ok?"yes":"NO");
    for(unsigned i=0;i<package_rows;i++)console_printf("ap-package-round: seq=%u tsc=%u c2=%u\n",(uint64_t)i+1,package_dt[i],package_dc[i]);
    for(unsigned phase=0;phase<2;phase++)for(unsigned i=0;i<pci_count;i++) {
        const struct package_pci_snapshot *v=&package_pci[phase][i];
        console_printf("ap-package-pci: phase=%u bdf=%u id=%u class=%u state=%u command=%u flags=%u pm=%u link_cap=%u link=%u ltr_cap=%u ltr=%u\n",
            (uint64_t)phase,(uint64_t)package_bdf[i],(uint64_t)v->id,(uint64_t)v->class_code,(uint64_t)v->state,(uint64_t)v->command,
            (uint64_t)v->flags,(uint64_t)v->pm,(uint64_t)v->link_cap,(uint64_t)v->link,(uint64_t)v->ltr_cap,(uint64_t)v->ltr);
    }
    return ok;
}
extern volatile struct limine_mp_request ap_probe_request;
extern void ap_probe_entry(struct limine_mp_info *);
extern void ap_probe_fault(void);
static uint64_t get(uint64_t *p) { return __atomic_load_n(p,__ATOMIC_ACQUIRE); }
static void put(uint64_t *p,uint64_t v) { __atomic_store_n(p,v,__ATOMIC_RELEASE); }
static void cpuid(unsigned leaf,unsigned *a,unsigned *b,unsigned *c,unsigned *d) {
    __asm__ volatile("cpuid":"=a"(*a),"=b"(*b),"=c"(*c),"=d"(*d):"a"(leaf),"c"(0));
}
static bool token(const char *s,const char *want) {
    for(;*s;s++) { if(s[0]==' ')continue;const char *a=s,*b=want;
        while(*b && *a==*b){a++;b++;}if(!*b && (!*a || *a==' '))return true;
        while(*s && *s!=' ')s++;if(!*s)break;
    }return false;
}
static void prepare(struct slot *s,bool monitor,unsigned inject) {
    s->stack_top=(uint64_t)(s->stack+sizeof(s->stack));
    s->monitor=monitor;s->inject=inject;
    s->gdt[1]=0x00af9a000000ffffull;s->gdt[2]=0x00cf92000000ffffull;
    uint64_t t=(uint64_t)&s->tss,limit=sizeof(s->tss)-1;
    s->gdt[3]=limit|((t&0xffffff)<<16)|(0x89ull<<40)|((t&0xff000000)<<32);
    s->gdt[4]=t>>32;
    s->tss.rsp[0]=s->stack_top;s->tss.ist[0]=(uint64_t)(s->emergency+sizeof(s->emergency));
    s->tss.iomap=sizeof(s->tss);
    s->gdtr=(struct desc){sizeof(s->gdt)-1,(uint64_t)s->gdt};
    for(unsigned i=0;i<256;i++) {
        uint64_t h=(uint64_t)ap_probe_fault;
        s->idt[i]=(struct gate){h,8,1,0x8e,h>>16,h>>32,0};
    }
    s->idtr=(struct desc){sizeof(s->idt)-1,(uint64_t)s->idt};
}
/* BSP only. IRQ masking bounds measurement without allowing scheduler entry on
 * APs. A second spin bound handles a stopped reference. No console or allocation
 * while masked. Timeout never frees/reuses slots or Limine's retained storage. */
static bool wait_value(struct slot *s,bool state,uint64_t value,uint64_t *maximum,struct limine_mp_info *launch,bool send) {
    uint64_t flags;__asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
    uint64_t start=timer_monotonic_us();bool ok=false;
    if(launch)__atomic_store_n(&launch->goto_address,ap_probe_entry,__ATOMIC_RELEASE);
    if(send)put(&s->command,state?AP_PROBE_STOP:value);
    for(unsigned spin=0;spin<1000000;spin++) {
        uint64_t now=timer_monotonic_us(),ack=get(state?&s->state:&s->ack);
        int result=ap_probe_observe(value,ack,get(&s->fault),now-start,now>=start);
        if(now>=start && now-start>*maximum)*maximum=now-start;
        if(result){ok=result>0;break;}
        __asm__ volatile("pause");
    }
    if(flags&(1ull<<9))__asm__ volatile("sti":::"memory");
    return ok;
}
#ifdef SRVROS_AIR71_AP_TIMER
static void checkpoint(const char *label) {
    console_printf("ap-step: %s\n",label);
    console_sync();
}
#include "air71_private_timer.inc"
#ifdef SRVROS_AIR71_ALLIDLE
#include "air71_allidle.inc"
#elif defined(SRVROS_AIR71_SINGLE)
#include "air71_single.inc"
#endif
static bool timer_pass, timer_clean=true;
static unsigned deliveries;
static void exercise_timer(void) {
    checkpoint("40 Checking and calibrating local timer");
    bool ok=read64(0x1b)==0xfee00900 && jt_prove();
    if(ok) {
        deliveries=1;
        checkpoint("60 First interrupt received, checking 32 more");
        while(deliveries<33 && (ok=jt_poll()))deliveries++;
    }
    unsigned expected=33;
#ifdef SRVROS_AIR71_ALLIDLE
    expected=65;
#ifdef SRVROS_AIR71_RC6_IDLE
    if(ok)ok=rc6_bind();
#endif
    if(ok)ok=allidle_run(&deliveries);
    backstop.clean=rtc_release();
    ok=ok && backstop.clean;
#ifdef SRVROS_AIR71_RC6_IDLE
    rc6_release();
    ok=ok && rc6_clean;
#elif defined(SRVROS_AIR71_VCS1_RTC)
    rc6_report();
#endif
    allidle_report();
#elif defined(SRVROS_AIR71_CYCLES)
    expected=65;
    if(ok)ok=core_cycles(&deliveries);
#elif defined(SRVROS_AIR71_SINGLE)
    expected=34;
    if(ok && (ok=single_wake()))deliveries++;
#endif
    checkpoint("70 Restoring local timer");
    timer_clean=jt_restore();
#ifdef SRVROS_AIR71_ALLIDLE
    timer_clean=timer_clean && backstop.clean;
#ifdef SRVROS_AIR71_RC6_IDLE
    timer_clean=timer_clean && rc6_clean;
#endif
#endif
    timer_pass=ok && timer_clean && deliveries==expected && joint_irqs==expected;
    console_printf("ap-timer: v=1 mode=%s period=%u delivered=%u irqs=%u restored=%u pass=%u\n",
        admission.vm?"vm":"native",(uint64_t)jt.period,(uint64_t)deliveries,joint_irqs,
        (uint64_t)timer_clean,(uint64_t)timer_pass);
}
#endif

#ifdef SRVROS_AIR71_D3IDLE
#include "air71_d3idle.inc"
#endif
#ifdef SRVROS_AIR72_PARK
#include "air72_park.inc"
#elif defined(SRVROS_AIR72_PEER)
/* Only the secondary CPUs execute MWAIT. The BSP remains a bounded
 * independent writer to every monitored line. No timer or RTC changes. */
static bool air72_peer_idle(void) {
    for(unsigned i=0;i<count;i++) {
        if(rounds[i]!=AP_PROBE_ROUNDS || get(&slots[i].state)!=1 || get(&slots[i].fault) ||
           (coord_mode==1 && (!get(&slots[i].waits) || !get(&slots[i].c3_cap))))return false;
    }
    console_write("air72-peer: mailboxes=ready bsp=active hint=16 rounds=32 hold_us=3000\n");
    console_sync();
    for(unsigned seq=1;seq<=AP_PROBE_ROUNDS;seq++) {
        uint64_t flags;
        __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
        uint64_t start=timer_monotonic_us();
        bool ok=ap_c3_prepare(1,seq,start);
        if(ok) {
            uint64_t t=0,c=0,p=0;
            if(coord_mode==1) {
                t=read64(0x10);c=read64(0x3fc);p=read64(0x3f8);
            }
            bool held=timer_delay_us(3000);
            if(coord_mode==1) {
                p=read64(0x3f8)-p;c=read64(0x3fc)-c;t=read64(0x10)-t;
                held=held && read64(0xe2)==coord_config;
            }
            ok=ap_c3_finish(seq,start,t,c,p,held);
        }
        if(flags&(1ull<<9))__asm__ volatile("sti":::"memory");
        if(!ok)return false;
    }
    return true;
}
#endif

bool ap_probe_run(const char *cmdline) {
    if(used || !timer_reference_ready()) { console_write("ap-owner: v=1 admitted=0 reason=lifetime-clock\n");return false; }
    used=true;
#ifdef SRVROS_AIR72_PEER
#ifdef SRVROS_AIR72_RC6
    bool requested=token(cmdline,"srvros.bcm4360=rc6");
#elif defined(SRVROS_AIR72_IDLE)
    bool requested=token(cmdline,"srvros.bcm4360=idle");
#elif defined(SRVROS_AIR72_PARK)
    bool requested=token(cmdline,"srvros.bcm4360=park");
#else
    bool requested=token(cmdline,"srvros.ap-peer=air72-c3-v1");
#endif
    if(!requested || token(cmdline,"srvros.ap=c3-test") || token(cmdline,"srvros.capture=cpu-load") ||
       token(cmdline,"srvros.ap-package=read-only") || token(cmdline,"srvros.ap-platform=read-only"))return false;
    console_write("Air7,2    Checking four processors before secondary core idle.\n");
    console_sync();
#elif defined(SRVROS_AIR71_JOINT_IDLE)
    bool requested=token(cmdline,"srvros.intel-ring=gt-bootstrap-wake-check-vcs1-c3-v1");
#else
    bool requested=token(cmdline,"srvros.ap=c3-test");
#endif
    package_requested=requested && token(cmdline,"srvros.ap-package=read-only");
    platform_requested=package_requested && token(cmdline,"srvros.ap-platform=read-only");
    unsigned a,b,c,d;cpuid(0,&a,&b,&c,&d);
    bool intel=b==0x756e6547 && d==0x49656e69 && c==0x6c65746e;
    unsigned maxleaf=a;cpuid(1,&a,&b,&c,&d);
    uint32_t signature=a;bool vm=c&(1u<<31),monitor=c&(1u<<3);
    unsigned bsp=b>>24;
    if(monitor && maxleaf>=5) { cpuid(5,&a,&b,&c,&d);monitor=a==64 && b==64 && (c&1) && (d&0xf0); }
    else monitor=false;
    struct limine_mp_response *r=ap_probe_request.response;
    bool valid=r && r->cpus && bsp<AP_MAX && r->revision==0 && r->flags==0 && r->cpu_count>=2 && r->cpu_count<=AP_MAX && r->bsp_lapic_id==bsp;
    uint64_t mask=0;
    if(valid) for(uint64_t i=0;i<r->cpu_count;i++) {
        struct limine_mp_info *p=r->cpus[i];
        if(!p || p->lapic_id>=AP_MAX || (mask&(1ull<<p->lapic_id)) || p->goto_address) {valid=false;break;}
        mask|=1ull<<p->lapic_id;
    }
    valid=valid && (mask&(1ull<<bsp));
#if defined(SRVROS_AIR71_AP_OWNER) || defined(SRVROS_AIR71_C3) || defined(SRVROS_AIR72_PEER)
#ifdef SRVROS_AIR72_PEER
    valid=valid && token(cmdline,"srvros.workspace-volume=0ef50236") &&
          !bsp && mask==15 && r->cpu_count==4;
#ifdef SRVROS_AIR72_PARK
    valid=valid && token(cmdline,"srvros.desktop=session");
#else
    valid=valid && token(cmdline,"srvros.capture=ap-ownership") && token(cmdline,"srvros.capture-failure=reboot");
#endif
    if(vm)monitor=false;
#elif defined(SRVROS_AIR71_C3)
#ifdef SRVROS_AIR71_PLATFORM
    valid=valid && platform_requested;
#elif defined(SRVROS_AIR71_PACKAGE)
    valid=valid && package_requested && !platform_requested;
#else
    valid=valid && !package_requested;
#endif
#ifdef SRVROS_AIR71_JOINT_IDLE
    valid=valid && requested && !vm && token(cmdline,"srvros.capture=intel-display") &&
          token(cmdline,"srvros.workspace-volume=6ada85bb");
#else
    valid=valid && requested &&
          token(cmdline,"srvros.capture=cpu-load") && token(cmdline,"srvros.idle=mwait-c3-test") &&
          token(cmdline,"srvros.workspace-volume=6ada85bb") && token(cmdline,"srvros.power=read-only");
#endif
#else
    /* This image only owns APs for the short mailbox test. Reject any
     * coordinated run before publishing even the first goto_address. */
#if defined(SRVROS_AIR71_RC6_IDLE) || defined(SRVROS_AIR71_VCS1_RTC)
    valid=valid && !requested && !vm && token(cmdline,"srvros.capture=intel-display") &&
#else
    valid=valid && !requested && token(cmdline,"srvros.capture=ap-ownership") &&
#endif
          token(cmdline,"srvros.workspace-volume=6ada85bb") &&
          token(cmdline,"srvros.capture-failure=reboot");
#endif
    if(!vm) {
        valid=valid && intel && signature==0x306d4 && monitor && bsp==0 &&
              r->cpu_count==4 && mask==15 && maxleaf>=0xb &&
              c==3 && d==0x11142120; /* CPUID.5 above */
        if(valid) {
            cpuid(0xb,&a,&b,&c,&d);
            valid=a==1 && b==2 && c==0x100 && d==0;
            __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(0xb),"c"(1));
            valid=valid && a==4 && b==4 && c==0x201 && d==0;
        }
    }
#else
    if(!vm)valid=valid && intel && signature==0x40651 && monitor && bsp==0 && r->cpu_count==4 && mask==15;
#endif
#ifdef SRVROS_AIR71_AP_TIMER
    valid=valid && r->cpu_count==4 && mask==15 && !bsp;
#ifdef SRVROS_AIR71_ALLIDLE
    simulate_lost_rtc=vm && token(cmdline,"srvros.ap-inject=rtc-missing");
#ifdef SRVROS_AIR71_D3IDLE
    valid=valid && token(cmdline,"srvros.intel-ring=gt-bootstrap-wake-check-vcs1-d3idle-v1") &&
          !token(cmdline,"srvros.ap-timer=allidle-v1") &&
#elif defined(SRVROS_AIR71_D3HOT)
    valid=valid && token(cmdline,"srvros.intel-ring=gt-bootstrap-wake-check-vcs1-d3hot-v1") &&
          !token(cmdline,"srvros.ap-timer=allidle-v1") &&
#elif defined(SRVROS_AIR71_PREACK)
    valid=valid && token(cmdline,"srvros.intel-ring=gt-bootstrap-wake-check-vcs1-preack-v1") &&
          !token(cmdline,"srvros.ap-timer=allidle-v1") &&
#elif defined(SRVROS_AIR71_CRST)
    valid=valid && token(cmdline,"srvros.intel-ring=gt-bootstrap-wake-check-vcs1-crst-v1") &&
          !token(cmdline,"srvros.ap-timer=allidle-v1") &&
#elif defined(SRVROS_AIR71_RESTART)
    valid=valid && token(cmdline,"srvros.intel-ring=gt-bootstrap-wake-check-vcs1-restart-v1") &&
          !token(cmdline,"srvros.ap-timer=allidle-v1") &&
#elif defined(SRVROS_AIR71_ROUTES)
    valid=valid && token(cmdline,"srvros.intel-ring=gt-bootstrap-wake-check-vcs1-routes-v1") &&
          !token(cmdline,"srvros.ap-timer=allidle-v1") &&
#elif defined(SRVROS_AIR71_CODEC)
    valid=valid && token(cmdline,"srvros.intel-ring=gt-bootstrap-wake-check-vcs1-codec-v1") &&
          !token(cmdline,"srvros.ap-timer=allidle-v1") &&
#elif defined(SRVROS_AIR71_WPULSE)
    valid=valid && token(cmdline,"srvros.intel-ring=gt-bootstrap-wake-check-vcs1-wpulse-v1") &&
          !token(cmdline,"srvros.ap-timer=allidle-v1") &&
#elif defined(SRVROS_AIR71_HRESET)
    valid=valid && token(cmdline,"srvros.intel-ring=gt-bootstrap-wake-check-vcs1-hreset-v1") &&
          !token(cmdline,"srvros.ap-timer=allidle-v1") &&
#elif defined(SRVROS_AIR71_HWAKE)
    valid=valid && token(cmdline,"srvros.intel-ring=gt-bootstrap-wake-check-vcs1-hwake-v1") &&
          !token(cmdline,"srvros.ap-timer=allidle-v1") &&
#elif defined(SRVROS_AIR71_WIDGET)
    valid=valid && token(cmdline,"srvros.intel-ring=gt-bootstrap-wake-check-vcs1-widget-v1") &&
          !token(cmdline,"srvros.ap-timer=allidle-v1") &&
#elif defined(SRVROS_AIR71_VENDOR)
    valid=valid && token(cmdline,"srvros.intel-ring=gt-bootstrap-wake-check-vcs1-vendor-v1") &&
          !token(cmdline,"srvros.ap-timer=allidle-v1") &&
#elif defined(SRVROS_AIR71_TRANSFER)
    valid=valid && token(cmdline,"srvros.intel-ring=gt-bootstrap-wake-check-vcs1-transfer-v1") &&
          !token(cmdline,"srvros.ap-timer=allidle-v1") &&
#elif defined(SRVROS_AIR71_BCS_IDLE)
    valid=valid && token(cmdline,"srvros.intel-ring=gt-bootstrap-wake-check-vcs1-bcs-v1") &&
          !token(cmdline,"srvros.ap-timer=allidle-v1") &&
#elif defined(SRVROS_AIR71_PCH)
    valid=valid && token(cmdline,"srvros.intel-ring=gt-bootstrap-wake-check-vcs1-pch-v1") &&
          !token(cmdline,"srvros.ap-timer=allidle-v1") &&
#elif defined(SRVROS_AIR71_C7S)
    valid=valid && token(cmdline,"srvros.intel-ring=gt-bootstrap-wake-check-vcs1-c7s-v1") &&
          !token(cmdline,"srvros.ap-timer=allidle-v1") &&
#elif defined(SRVROS_AIR71_DEPTH)
    valid=valid && token(cmdline,"srvros.intel-ring=gt-bootstrap-wake-check-vcs1-depth-v1") &&
          !token(cmdline,"srvros.ap-timer=allidle-v1") &&
#elif defined(SRVROS_AIR71_VCS1_RTC)
    valid=valid && token(cmdline,"srvros.intel-ring=gt-bootstrap-wake-check-vcs1-rtc-v1") &&
          !token(cmdline,"srvros.ap-timer=allidle-v1") &&
#elif defined(SRVROS_AIR71_RC6_IDLE)
    valid=valid && token(cmdline,"srvros.intel-ring=gt-bootstrap-wake-check-rc6-idle-v1") &&
          !token(cmdline,"srvros.ap-timer=allidle-v1") &&
#else
    valid=valid && token(cmdline,"srvros.ap-timer=allidle-v1") &&
#endif
          !token(cmdline,"srvros.ap-timer=poll-v1") && !token(cmdline,"srvros.ap-timer=single-v1") &&
          !token(cmdline,"srvros.ap-timer=cycles-v1");
#elif defined(SRVROS_AIR71_CYCLES)
    valid=valid && token(cmdline,"srvros.ap-timer=cycles-v1") &&
          !token(cmdline,"srvros.ap-timer=poll-v1") && !token(cmdline,"srvros.ap-timer=single-v1");
#elif defined(SRVROS_AIR71_SINGLE)
    valid=valid && token(cmdline,"srvros.ap-timer=single-v1") && !token(cmdline,"srvros.ap-timer=poll-v1");
#else
    valid=valid && token(cmdline,"srvros.ap-timer=poll-v1");
#endif
#endif
    if(!valid) {console_write("ap-owner: v=1 admitted=0 reason=identity-topology\n");return false;}
#ifdef SRVROS_AIR72_PEER
    bool simulation=vm;
#else
    bool simulation=vm && requested && token(cmdline,"srvros.ap-protocol=simulate");
#endif
    if(requested) {
        bool gated=simulation;
        if(!vm) {
            cpuid(5,&a,&b,&c,&d);gated=(c&3)==3 && ((d>>8)&15);
            cpuid(6,&a,&b,&c,&d);gated=gated && (a&(1u<<2));
            cpuid(0x80000000,&a,&b,&c,&d);gated=gated && a>=0x80000007;
            cpuid(0x80000007,&a,&b,&c,&d);gated=gated && (d&(1u<<8));
#ifdef SRVROS_AIR71_JOINT_IDLE
            gated=gated && read64(0x1b)==0xfee00900; /* Private timer proven before first wait. */
#elif defined(SRVROS_AIR72_PEER)
            /* No interrupt wake required. The BSP never enters a deep wait. */
            gated=gated && timer_reference_ready();
#else
            gated=gated && timer_idle_wakeup_ready();
#endif
            if(gated) {coord_config=read64(0xe2);gated=(coord_config&15)>=2 && (coord_config&15)<=8;}
        }
#if defined(SRVROS_AIR71_C3) || defined(SRVROS_AIR72_PEER)
        if(!vm)gated=gated && coord_config==0x408 && (read64(0x1b)&0xd00)==0x900 &&
                      (read64(0x1a0)&(1ull<<18));
#endif
        if(!gated || count || r->cpu_count!=4 || mask!=15) {
            console_write("ap-c3: v=1 admitted=0 reason=native-gates\n");return false;
        }
        coord_mode=simulation?2:1;
#ifndef SRVROS_AIR71_JOINT_IDLE
        package_snapshot(0);
#endif
    }
    unsigned inject=vm && token(cmdline,"srvros.ap-inject=missing")?1:vm && token(cmdline,"srvros.ap-inject=fault")?2:0;
    admission.vm=vm;admission.monitor=monitor;
    admission.cpus=r->cpu_count;admission.bsp=bsp;admission.mask=mask;
    report_admission(true);
    if(simulation) {
        if(token(cmdline,"srvros.ap-inject=c3-missing"))inject=3;
        if(token(cmdline,"srvros.ap-inject=c3-early"))inject=4;
        if(token(cmdline,"srvros.ap-inject=c3-fault"))inject=5;
    }
    for(uint64_t i=0;i<r->cpu_count;i++) if(r->cpus[i]->lapic_id!=bsp) {
        info[count]=r->cpus[i];prepare(&slots[count],monitor,count==0?inject:0);slots[count].c3_mode=coord_mode;
#ifdef SRVROS_AIR71_ALLIDLE
        slots[count].c3_mode=vm?2:1;
#elif defined(SRVROS_AIR71_CYCLES)
        if(info[count]->lapic_id==1)slots[count].c3_mode=vm?2:1;
#endif
        count++;
    }
    bool ok=true;owner_pending=true;
    for(unsigned i=0;i<count;i++) {
        info[i]->extra_argument=(uint64_t)&slots[i];
    }
    for(unsigned i=0;i<count;i++) {
#ifdef SRVROS_AIR71_AP_TIMER
        console_printf("ap-step: %u Starting processor APIC %u\n",(uint64_t)(21+i),(uint64_t)info[i]->lapic_id);
        console_sync();
#endif
        bool ready=wait_value(&slots[i],true,1,&startup[i],info[i],false);
        ok=ok && ready && get(&slots[i].apic)==info[i]->lapic_id && get(&slots[i].signature)==signature;
    }
#ifdef SRVROS_AIR71_AP_TIMER
    if(ok)checkpoint("30 All processors ready, checking mailboxes");
#endif
    for(uint64_t seq=1;seq<=AP_PROBE_ROUNDS && ok;seq++) {
        /* Give APs time to arm MONITOR. This is not counted as wake latency. */
        if(!timer_delay_us(1000)){ok=false;break;}
        for(unsigned i=0;i<count;i++) {
            if(!wait_value(&slots[i],false,seq,&max[i],NULL,true)) {ok=false;break;}
            rounds[i]++;
        }
    }
#ifdef SRVROS_AIR71_AP_TIMER
    if(ok)exercise_timer();
#ifdef SRVROS_AIR71_D3IDLE
    if(ok && timer_pass && !admission.vm)audio_idle_run();
#endif
    checkpoint("80 Retiring secondary processors");
#endif
#ifdef SRVROS_AIR72_PARK
    /* The long comparison has its own counters and stop condition. */
    coord_mode=0;
    if(ok && park_ready())return true;
    ap_c3_cancel();
    ok=false;
#elif defined(SRVROS_AIR72_PEER)
    if(ok)ok=air72_peer_idle();
#else
    if(coord_mode && ok) {
        for(unsigned i=0;i<count;i++) if(coord_mode==1 && !get(&slots[i].c3_cap))ok=false;
        if(ok && simulation) {
            for(uint64_t seq=1;seq<=AP_PROBE_ROUNDS && !coord_fault;seq++) {
                uint64_t flags;__asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
                uint64_t start=timer_monotonic_us();
                bool armed=ap_c3_prepare(1,seq,start);
                if(armed) { (void)timer_delay_us(1000); (void)ap_c3_finish(seq,start,0,0,0,true); }
                if(flags&(1ull<<9))__asm__ volatile("sti":::"memory");
            }
        }
        if(ok)return true;
    }
#endif
    if(coord_mode && !ok)ap_c3_cancel();
#ifdef SRVROS_AIR71_JOINT_IDLE
    return false; /* Caller always drains published slots. */
#else
    bool retired=ap_c3_stop();return ok && retired;
#endif
}

static bool coord_fail(unsigned code) {
    if(!coord_fault)coord_fault=code;
    /* Unconditional store breaks any AP monitored wait, even after a deadline.
     * No subsequent wait/free in this IRQ-masked failure cleanup. */
#ifdef SRVROS_AIR71_C3
    if(!attempt.finish)trace_release(false);
#endif
    for(unsigned i=0;i<count;i++)put(&slots[i].command,AP_PROBE_STOP);
#ifdef SRVROS_AIR71_C3
    trace_released();
#endif
    return false;
}
void ap_c3_cancel(void) { (void)coord_fail(1); }
bool ap_c3_active(void) { return coord_mode && owner_pending && !coord_fault && coord_rounds<COORD_LIMIT; }
static bool within(uint64_t start) {
    uint64_t now=timer_monotonic_us();return now>=start && now-start<=AP_PROBE_LIMIT_US;
}
bool ap_c3_prepare(uint64_t epoch,uint64_t seq,uint64_t start) {
    if(!ap_c3_active() || !epoch || seq!=coord_rounds+1 || (coord_epoch && coord_epoch!=epoch))return coord_fail(2);
    coord_epoch=epoch;
#ifdef SRVROS_AIR71_C3
    trace_begin(seq);
#endif
    for(unsigned i=0;i<count;i++)put(&slots[i].command,256+seq);
    for(unsigned spin=0;spin<1000000;spin++) {
        if(!within(start))return coord_fail(3);
        bool all=true;
        for(unsigned i=0;i<count;i++) {
            struct slot *s=&slots[i];uint64_t armed=get(&s->armed);
            if(get(&s->fault) || get(&s->state)!=1 || armed>seq || get(&s->done)>=seq)return coord_fail(4);
            if(armed!=seq)all=false;
            else if(coord_mode==1 && get(&s->config_before)!=coord_config)return coord_fail(5);
        }
        if(all) {
            if(package_requested && coord_mode==1) {package_t0=read64(0x10);package_c0=read64(0x60d);}
            return true;
        }
        __asm__ volatile("pause");
    }
    return coord_fail(3);
}
bool ap_c3_finish(uint64_t seq,uint64_t start,uint64_t tsc,uint64_t core,uint64_t package,bool waited) {
    /* Always release peers before checking BSP data/deadline. */
#ifdef SRVROS_AIR71_C3
    trace_release(true);
#endif
#ifdef SRVROS_AIR71_C7S
    if(seq && seq<=AP_PROBE_ROUNDS)release_tsc[seq-1]=air_mwait_tsc();
#endif
    for(unsigned i=0;i<count;i++)put(&slots[i].command,512+seq);
#ifdef SRVROS_AIR71_C3
    trace_released();
#endif
    if(package_requested && coord_mode==1 && seq==coord_rounds+1 && seq<=AP_PROBE_ROUNDS) {
        uint64_t c1=read64(0x60d),t1=read64(0x10);
        if(!package_counter_delta(package_t0,package_c0,c1,t1,&package_dt[seq-1],&package_dc[seq-1])) {
            package_fault=2;return coord_fail(9);
        }
        package_rows++;
    }
    if(!ap_c3_active() || seq!=coord_rounds+1 || !waited ||
       (coord_mode==1 && (!tsc || core>tsc || package>tsc)))return coord_fail(6);
    for(unsigned spin=0;spin<1000000;spin++) {
        if(!within(start))return coord_fail(3);
        bool all=true;
        for(unsigned i=0;i<count;i++) {
            struct slot *s=&slots[i];uint64_t done=get(&s->done),ack=get(&s->ack);
            if(get(&s->fault) || get(&s->state)!=1 || get(&s->early) || done>seq || ack>512+seq)return coord_fail(7);
            if(done!=seq || ack!=512+seq)all=false;
        }
        if(all) {
            struct coord_row *row=&coord_rows[coord_rounds];
            row->tsc=tsc;row->core=core;row->package=package;
            for(unsigned i=0;i<count;i++) {
                struct slot *s=&slots[i];row->peer_tsc[i]=get(&s->tsc_delta);row->peer_core[i]=get(&s->c3_delta);
                if(get(&s->deep_count)!=seq || (coord_mode==1 &&
                   (!row->peer_tsc[i] || row->peer_core[i]>row->peer_tsc[i] ||
                    get(&s->config_before)!=coord_config || get(&s->config_after)!=coord_config)))return coord_fail(8);
#ifdef SRVROS_AIR71_DEPTH
                if(get(&s->hint)!=depth_hint(seq) ||
                   get(&s->c6_delta)>row->peer_tsc[i]-row->peer_core[i])return coord_fail(9);
#ifdef SRVROS_AIR71_C7S
                if(get(&s->c7_delta)>row->peer_tsc[i]-row->peer_core[i]-get(&s->c6_delta))return coord_fail(10);
#endif
#endif
            }
            uint64_t end=timer_monotonic_us();
            if(end<start || end-start>AP_PROBE_LIMIT_US)return coord_fail(3);
            row->us=end-start;coord_rounds++;return true;
        }
        __asm__ volatile("pause");
    }
    return coord_fail(3);
}
bool ap_c3_stop(void) {
    if(!owner_pending)return final_pass;
    report_admission(false);
    bool ok=true;
    for(unsigned i=0;i<count;i++) {
        bool stopped=wait_value(&slots[i],true,2,&retire[i],NULL,true);
        ok=ok && stopped && get(&slots[i].ack)==AP_PROBE_STOP && rounds[i]==AP_PROBE_ROUNDS && (!slots[i].monitor || get(&slots[i].waits)>0);
        console_printf("ap-owner-cpu: id=%u seen=%u signature=%u ready_us=%u rounds=%u max_us=%u retire_us=%u state=%u fault=%u waits=%u\n",
            (uint64_t)info[i]->lapic_id,get(&slots[i].apic),get(&slots[i].signature),startup[i],(uint64_t)rounds[i],max[i],retire[i],get(&slots[i].state),get(&slots[i].fault),get(&slots[i].waits));
    }
    console_printf("ap-owner: completed=%s retired=%s memory=retained policy_writes=0\n",ok?"yes":"NO",ok?"yes":"see-cpu-receipts");
    if(coord_mode) {
        ok=ok && !coord_fault && coord_rounds==AP_PROBE_ROUNDS;
        console_printf("ap-c3: v=1 mode=%s epoch=%u rounds=%u fault=%u config=%u limit_us=20000 completed=%s retained=yes\n",
            coord_mode==1?"native":"vm-simulation",coord_epoch,(uint64_t)coord_rounds,(uint64_t)coord_fault,coord_config,ok?"yes":"NO");
        for(unsigned i=0;i<count;i++) console_printf("ap-c3-peer: id=%u mode=%u armed=%u done=%u attempts=%u early=%u config=%u,%u\n",
            (uint64_t)info[i]->lapic_id,slots[i].c3_mode,get(&slots[i].armed),get(&slots[i].done),get(&slots[i].deep_count),get(&slots[i].early),get(&slots[i].config_before),get(&slots[i].config_after));
#ifdef SRVROS_AIR71_C3
        if(attempt.seq) {
            console_printf("air71-c3-last: v=1 seq=%u finish=%u begin=%u release=%u released=%u end=%u core=%u package=%u\n",
                attempt.seq,(uint64_t)attempt.finish,attempt.begin,attempt.release,attempt.released,
                attempt.end,attempt.core,attempt.package);
            for(unsigned i=0;i<count;i++) {
                struct slot *s=&slots[i];
                /* Never reuse deltas from an earlier round. Read only after
                 * terminal retirement and the matching done publication. */
                bool valid=get(&s->state)==2 && !get(&s->fault) && get(&s->done)==attempt.seq &&
                           get(&s->deep_count)==attempt.seq && get(&s->armed)==attempt.seq;
                console_printf("air71-c3-wake: seq=%u id=%u done=%u begin=%u end=%u core=%u command=%u\n",
                    attempt.seq,(uint64_t)info[i]->lapic_id,(uint64_t)valid,
                    valid?get(&s->begin_tsc):0,valid?get(&s->end_tsc):0,
                    valid?get(&s->c3_delta):0,valid?get(&s->wake_command):0);
            }
        }
#endif
        for(unsigned n=0;n<coord_rounds;n++) {
            const struct coord_row *v=&coord_rows[n];
            console_printf("ap-c3-round: seq=%u us=%u tsc=%u core=%u package=%u p0=%u,%u,%u p1=%u,%u,%u p2=%u,%u,%u\n",
                (uint64_t)n+1,v->us,v->tsc,v->core,v->package,
                (uint64_t)info[0]->lapic_id,v->peer_tsc[0],v->peer_core[0],
                (uint64_t)info[1]->lapic_id,v->peer_tsc[1],v->peer_core[1],
                (uint64_t)info[2]->lapic_id,v->peer_tsc[2],v->peer_core[2]);
        }
    }
    bool audited=package_report();
#ifdef SRVROS_AIR72_PARK
    audited=audited && !platform_requested;
#else
    if(platform_requested) {
#ifdef SRVROS_AIR71_PLATFORM
        if(coord_mode==1)audited=air71_platform_report() && audited;
#else
        if(coord_mode==1)audited=platform_audit_report() && audited;
#endif
        else console_write("ap-platform: v=1 unavailable=vm policy_writes=0\n");
    }
#endif
    owner_pending=false;final_pass=ok && audited;return final_pass;
}

#ifdef SRVROS_AIR71_JOINT_IDLE
#include "air71_joint_idle.inc"
#endif

#ifdef SRVROS_AIR71_AP_TIMER
#ifdef SRVROS_AIR71_C7S
/* Called only after timer restoration and confirmed retirement. The post
 * scan observes handback state, never the instant of the wake itself. */
static void wake_report(void) {
    extern bool intel_early_clients_ready(void);
    extern bool intel_vcs1_rolled_back(void);
    struct latency_point post={0};
    bool safe=failed_round && !admission.vm && count==3 && latency_count &&
              intel_early_clients_ready() && intel_vcs1_rolled_back();
    bool scanned=safe && latency_scan(&post,true);
    console_printf("ap-wake: v=1 failed=%u fault=%u release=%u safe=%u scanned=%u device=%u\n",
        (uint64_t)failed_round,(uint64_t)coord_fault,failed_round?release_tsc[failed_round-1]:0,
        (uint64_t)safe,(uint64_t)scanned,(uint64_t)latency_fault);
    if(!failed_round)return;
    for(unsigned i=0;i<count;i++) {
        struct slot *s=&slots[i];
        /* A canceled peer can still contain the previous round's data. */
        bool valid=s->done==failed_round;
        console_printf("ap-peer: id=%u armed=%u done=%u early=%u ack=%u cmd=%u start=%u end=%u c3=%u c6=%u c7=%u\n",
            (uint64_t)info[i]->lapic_id,s->armed,s->done,s->early,s->last_ack,
            valid?s->wake_command:0,valid?s->wait_start:0,valid?s->wait_end:0,
            valid?s->c3_delta:0,valid?s->c6_delta:0,valid?s->c7_delta:0);
    }
    if(scanned)latency_print("ap-post:",&post,failed_round);
}
#endif
bool air_timer_early(const char *line,bool *passed) {
    bool owned=ap_probe_run(line);
    *passed=owned && timer_pass;
    if(!timer_clean)return false;
    for(unsigned i=0;i<count;i++) {
        /* An injected VM fault parks in the static exception handler. */
        if(admission.vm && slots[i].inject)continue;
        if(get(&slots[i].state)!=2 || get(&slots[i].ack)!=AP_PROBE_STOP || get(&slots[i].fault))return false;
    }
#ifdef SRVROS_AIR71_C7S
#ifdef SRVROS_AIR71_PCH
    extern bool air_pch_report(void);
    if(!air_pch_report()) {
        console_write("ap-step: 85 HALTED uncertain PCH command. Restart into Ubuntu.\n");
        return false;
    }
#endif
    wake_report();
#ifdef SRVROS_AIR71_D3IDLE
    if(audio_idle.started){
        if(!audio_idle.safe || !owned)return false;
        *passed=*passed && audio_idle.complete;
        return true;
    }
    return true; /* Never fall through to a second audio probe. */
#endif
#ifdef SRVROS_AIR71_CRST
    extern bool air71_audio_begin(void);
    extern bool air71_audio_step(const char *);
    extern void air71_audio_halt(void);
    bool show_audio=!admission.vm && *passed;
    if(show_audio && !air71_audio_begin()){
        *passed=false; /* No reset without visible progress. */
        console_write("ap-step: 80 REFUSED audio panel unavailable.\n");
        return true;
    }
#endif
    extern bool air71_audio_audit(void);
    if(!admission.vm && !air71_audio_audit()) {
#ifdef SRVROS_AIR71_CRST
        air71_audio_halt();
#endif
        console_write("ap-step: 85 HALTED uncertain PCH mapping. Restart into Ubuntu.\n");
        return false;
    }
#ifdef SRVROS_AIR71_CONSTRAINTS
    extern bool air71_display_power(bool *);
    if(!admission.vm && *passed && !air71_display_power(passed)){
        console_write("ap-step: 85 HALTED uncertain display handback. Restart into Ubuntu.\n");
        return false;
    }
#endif
#ifdef SRVROS_AIR71_CODEC
    extern bool air71_codec_query(void);
#ifdef SRVROS_AIR71_CRST
    if(show_audio && !air71_audio_step("Audio 81  Checking codec, routes and controller restart\n")){
        *passed=false;
        return true;
    }
#endif
    if(!admission.vm && *passed && !air71_codec_query()){
#ifdef SRVROS_AIR71_CRST
        air71_audio_halt();
#endif
        console_write("ap-step: 85 HALTED uncertain codec transaction. Restart into Ubuntu.\n");
        return false;
    }
#ifdef SRVROS_AIR71_CRST
    if(show_audio){
        air71_audio_step("Audio 89  Diagnostic returned. Preparing USB logs.\n");
        (void)timer_delay_us(2000000);
    }
#endif
#endif
#endif
    return true;
}
#endif
