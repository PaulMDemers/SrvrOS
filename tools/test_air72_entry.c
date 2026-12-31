/* Run the actual entry with only the chipset I/O and CPU
 * transition replaced. Nothing in this binary can issue physical S3. */
#include <assert.h>
#include <setjmp.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/include/srvros/s3_interrupts.h"
#include "../kernel/src/arch/x86_64/s3_status.h"
#include "../kernel/src/arch/x86_64/s3_vector.h"

struct air72_interval { bool entry, execute, live; uint64_t low; void *sources; unsigned routes; struct s3_timer_window timer; };
struct wake_page { uint64_t low, kernel, root; };
static struct { bool planned,failed; unsigned stage; } air_trace;
static uint64_t s3_resume_wake_cr3;
static uint16_t s3_resume_pm1_status, control;
static uint8_t s3_resume_lid_status;
enum { S3_WAKE_FLOOR = 0x10000 };
static unsigned writes, waits, retired;
static jmp_buf reset;
static unsigned fault, typed, commits, flashes, disarmed, samples;
static uint8_t facs[64] __attribute__((aligned(64))), saved[64];
static uint64_t load_le(const uint8_t *p,unsigned n) {
    uint64_t v=0;
    for(unsigned i=0;i<n;i++)v|=(uint64_t)p[i]<<(8*i);
    return v;
}
static bool air72_routes_intact(struct air72_interval *p) {
    return p && !commits && fault!=6;
}
static bool air72_interval_ready(void *p) { return p && fault!=7; }
static bool air72_sources_ready(void *p) { return p && fault!=8; }
static bool vmm_kernel_root_current(uint64_t kernel) { return kernel==0x9000 && fault!=9; }
static void *pmm_phys_to_virt(uint64_t a) { assert(a==S3_WAKE_FLOOR);return saved; }
static bool image_matches(void *p) { return p && fault!=10; }
static uint64_t s3_read_pat(void) { return commits && fault==20 ? 0 : 12; }
static uint16_t inw(uint16_t p) {
    if (p==0x1802) return fault==23?0:0x100;
    assert(p==0x1804);
    return control;
}
static uint8_t inb(uint16_t p) { assert(p==0x189e);return fault==24?0:1; }
static _Noreturn void air_entry_halt(void) {
    assert(fault==22 && commits==1 && facs[14]==1 && !writes && !flashes && !disarmed);
    longjmp(reset,2);
}
static void outw(uint16_t p,uint16_t v) {
    assert(p==0x1804 && (v==0x1401 || v==1));
    if (v!=1) {
        assert(!typed++);
        if(fault==11)facs[16]=1;
        if(fault==12)v=0x401;
        if(fault==21)v=1;
    }
    control=v;
}
uint32_t s3_read_status(uint32_t p) { assert(p==S3_STATUS_AIR72);return fault==13?0x101:1; }
static bool s3_fixture_enter(uint16_t p,uint16_t v,bool native,uint8_t rtc,uint32_t ports) {
    assert(typed==1 && !commits++ && p==0x1804 && v==0x3401 && native && !rtc && ports==S3_STATUS_AIR72);
    assert(s3_resume_wake_cr3==0 && s3_resume_pm1_status==0xffff && s3_resume_lid_status==255);
    s3_resume_wake_cr3=fault==14?0x9000:0x8000;
    s3_resume_pm1_status=fault==15?1:fault==16?0x8001:0x8101;
    s3_resume_lid_status=fault==17?1:0;
    if(fault==18) facs[12]=1;
    if(fault==27) facs[20]=1;
    return fault!=22;
}
static bool timer_delay_us(uint64_t t) {
    if (!writes) assert(t==1000);
    else {
        assert(++waits==writes && t==(writes==1?50:100000));
    }
    return fault!=19;
}
static bool smc_air72_signal_finish(unsigned n) {
    if (n/1000==5 || n/1000==6) {
        assert(fault==31);
        for (unsigned d=100;d;d/=10) assert(n/d%10>=1 && n/d%10<=5);
    } else {
        assert((n<=44 || (fault==31 && n/100==21 && n%100!=21)) &&
               n/10%10>=1 && n/10%10<=(n/100==21 ? 6u : 4u) && n%10>=1 && n%10<=4);
    }
    assert(disarmed==(n!=11 || fault==29 || fault==30 || fault==33) && !flashes && !writes);
    flashes=n;
    return true;
}
static bool air_retire_context(const struct wake_page *w) {
    assert(w->low==S3_WAKE_FLOOR && commits && !retired++ && !memcmp(facs,saved,64));
    return fault!=28;
}
#include "../kernel/src/arch/x86_64/air72_wake.h"
static enum air72_cleanup air72_wake_restore(void *p) {
    assert(p && (control==0x1401 || control==1) && retired==1 && !disarmed++);
    return fault==29 ? AIR72_ECSS : fault==30 ? AIR72_STATUS : fault==33 ? AIR72_FIXED : AIR72_CLEAN;
}
static unsigned pci_failure;
static unsigned air_wake_pci(unsigned *routes) {
    assert(!(*routes)++ && disarmed==1 && retired==1 && !writes);
    assert(fault!=29 && fault!=30 && fault!=33);
    return fault==31 ? pci_failure : fault==32 ? 44 : 42;
}
static bool timer_reference_reanchor(void) {
    assert(commits && !writes && !retired);
    return fault!=34;
}
enum s3_probe_result s3_interrupts_probe(const struct s3_interrupt_state *saved_irq) {
    assert(saved_irq && !samples++ && disarmed && retired && fault!=31 && !writes);
    return fault==35 ? S3_PROBE_RESTORE : fault==36 ? S3_PROBE_DELIVERY :
           fault==37 ? S3_PROBE_GUARD : S3_PROBE_OK;
}
static unsigned air_command_probe(unsigned *routes) {
    assert(*routes==1 && samples==1 && !writes && (fault<34 || fault>=41));
    return fault>=41 && fault<44 ? fault : 0;
}
struct suspended_cpu { bool saved; };
static void suspend_cpu(struct suspended_cpu *cpu) { cpu->saved=true; }
static bool air_prepare_dispatch(struct air72_interval *i,struct suspended_cpu *cpu) {
    assert(cpu->saved && i->routes==1 && disarmed && retired && samples && !flashes && !writes);
    return fault!=26 && fault!=45;
}
static bool air_resume_dispatch(struct air72_interval *i) {
    assert(i->routes==1 && fault!=26 && fault!=45 && samples && !flashes && !writes);
    return fault!=44;
}
static void outb(uint16_t port,uint8_t v) {
    assert(commits==1 && port==0xcf9 && writes==waits && writes<2);
    assert(v==(writes==0?2:14));
    writes++;
    if (fault==26 && writes==2) longjmp(reset,1);
}
static _Noreturn void air_cpu_reset(void) {
    assert(writes==2 && waits==2 && fault!=26);
    longjmp(reset,1);
}
static bool air_cache_save(void) {
    assert(!typed && !commits && !samples);
    return fault!=46;
}
static bool air_cache_restore(void) {
    assert(commits && disarmed && retired && samples && !writes);
    return fault!=47;
}
#include "../kernel/src/arch/x86_64/air72_entry.inc"
static void run(void) {
    samples=retired=writes=waits=typed=commits=flashes=disarmed=0;
    control=fault==5?0:1;
    memcpy(facs,saved,64);
    uint32_t low=fault==25?4096:S3_WAKE_FLOOR;
    struct s3_vector v={facs,saved,low,false};
    assert(s3_vector_publish(&v));
    struct wake_page page={low,0x9000,0x8000};
    struct air72_interval i={fault!=1,fault!=2,fault!=3,low,&v,0,{.parked=fault!=38,.changed=fault!=39,.stopped=fault!=40}};
    air_trace.planned=true;air_trace.stage=5;air_trace.failed=fault==4;
    switch(setjmp(reset)) {
    case 0:
        if (air_sleep_entry(&i,&page,&v)) {
            assert((!fault || fault==21 || fault==32) && commits==1 && !v.published &&
                   !writes && !flashes && retired && disarmed && samples);
            break;
        }
        assert(((fault>=1 && fault<=13) || fault==23 || fault==24 || fault==25 || fault==46) && !commits && !disarmed && !flashes);
        assert(typed==(fault>=11 && fault!=25 && fault!=46) && !writes);
        if (fault==13 || fault>=23) assert(control==1);
        break;
    case 2:
        assert(fault==22);
        break;
    case 1:
        assert((!fault || fault>=14) && writes==2);
        assert(flashes==(fault==14 || fault==18 || fault==19 || fault==20?0:
                         fault==15 || fault==16 || fault==17 || fault==27 || fault==28 ? 11 :
                         fault==29 || fault==30 || fault==33 ? 11 : fault==31 ? pci_failure :
                         fault>=41 && fault<=44 ? fault : 22));
        assert(samples==((flashes>=41 && flashes<=44) || fault==35 || fault==36 || fault==37 || fault==44 || fault==26 || fault==45 || fault==47));
        assert(retired==(disarmed || fault==28));
    }
}
int main(void) {
    memcpy(saved,"FACS",4);saved[4]=64;
    uint8_t fadt[244]={[64]=4,[65]=24,[76]=8,[77]=24,[113]=4,[116]=1,[117]=8,
                       [119]=1,[120]=0xf9,[121]=12,[128]=6};
    assert(air_entry_resources(fadt,244) && !air_entry_resources(fadt,243));
    for(unsigned offset=116;offset<=128;offset++) {
        fadt[offset]^=1;
        assert(!air_entry_resources(fadt,244));
        fadt[offset]^=1;
    }
    pci_failure=AIR_ENDPOINT_HELD;
    for(fault=0;fault<=47;fault++)run();
    fault=31;
    const unsigned failures[]={12,13,14,2111,2112,2113,2114,2122,2123,2124,
                               2131,2132,2133,2134,2141,2142,2143,2144,2151,2152,2153,2154,
                               2161,2162,2163,2164,5135,6135,6455};
    for(unsigned i=0;i<sizeof failures/sizeof *failures;i++) {
        pci_failure=failures[i];
        run();
        assert(commits==1 && retired==1 && disarmed==1 && !samples && flashes==pci_failure && writes==2);
    }
    assert(air_wake_code(true,false,0x8101,0)==1 && air_wake_code(true,true,0xffff,0)==1);
    puts("air72-entry: PASS split sleep writes, last-minute refusals, wake provenance, cleanup levels, live return, low page refusal and failure reset");
}
