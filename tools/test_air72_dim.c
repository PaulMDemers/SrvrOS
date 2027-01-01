#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "../userspace/deskd/battery_dim.h"

enum { DESK_GTT=14, DESK_MAPS=22 };
static uint32_t desk_pages[22]={[20]=0x48000,[21]=0xc8000};
static struct pci_device { uint32_t base; } pci={0xc0000000};
static struct { bool active,bound; unsigned front; } desk={true,true,0};
static struct {
    bool registered;
    struct {struct {struct pci_device *gpu;} common;} adapter;
} air_display={true,{{&pci}}};
static struct {uint32_t mmio_base;} result={0xc0000000};
#ifdef SRVROS_AIR71_SERVICES
static uint32_t subsystem=0x011a106b;
static bool desk_dim_allowed(void) {return false;}
#else
static bool battery=true;
static bool desk_dim_allowed(void) {return battery;}
#endif
static bool live=true,alias=true,writable=true;
static unsigned samples,drift;
static uint32_t cpu,ctl=0xc0000000,raw=0x0ad90185;
static bool desk_live(unsigned i) {assert(!i);return live;}
static bool desk_writable(unsigned i) {return i==21 && writable;}
static bool desk_alias(unsigned i) {assert(i==20 || i==21);return alias;}
static uint16_t pci_read_config16(const struct pci_device *p,unsigned r) {
    assert(p==&pci && r==4);return 7;
}
static uint32_t pci_read_config32(const struct pci_device *p,unsigned r) {
#ifdef SRVROS_AIR71_SERVICES
    if(r==0x2c) {assert(p==&pci);return subsystem;}
#endif
    assert(p==&pci && (r==0x10 || r==0x14));return r==0x10?pci.base:0;
}
static volatile uint32_t *desk_reg(unsigned page,unsigned offset) {
    if(page==20) { assert(offset==0x48250);return &cpu; }
    assert(page==21);
    if(offset==0xc8250) {
        if(++samples==drift)raw=0x0ad90101;
        return &ctl;
    }
    assert(offset==0xc8254);return &raw;
}
#include "../kernel/src/drivers/intel_air72_dim.inc"

#ifdef SRVROS_AIR71_SERVICES
int main(void) {
    uint32_t original=raw;
    assert(!desk_idle_dim(true) && !desk_pwm.pending);
    subsystem=0x011b106b;
    assert(desk_brightness(20)<0 && samples==0);
    subsystem=0x011a106b;
    live=false;assert(desk_brightness(20)<0);live=true;
    desk.bound=false;assert(desk_brightness(20)<0);desk.bound=true;
    alias=false;assert(desk_brightness(20)<0);alias=true;
    writable=false;assert(desk_brightness(20)<0);writable=true;
    pci.base+=4096;assert(desk_brightness(20)<0);pci.base-=4096;
    ctl=0x80000000;assert(desk_brightness(20)<0);ctl=0xc0000000;
    assert(desk_brightness(4)<0 && desk_brightness(101)<0 && raw==original);
    for(unsigned i=1;i<=2;i++) {
        assert(desk_brightness(0)==14 && desk_brightness(20)==20);
        assert(raw==0x0ad9022b && desk_pwm.changes==i);
        raw++;assert(!desk_dim_end() && raw==0x0ad9022c);raw--;
        assert(desk_dim_end() && raw==original && desk_pwm.returned);
    }
    drift=samples+2;
    assert(desk_brightness(25)<0 && desk_pwm.errors==1 && raw==0x0ad90101);
    assert(!desk_dim_end() && raw==0x0ad90101);
    puts("Air7,1 manual brightness PASS identity, ownership, two handbacks and drift");
}
#else
static void verify_pwm(void) {
    uint32_t saved=raw;
    battery=false;assert(!desk_idle_dim(true));battery=true;
    live=false;assert(!desk_idle_dim(true));live=true;
    desk.bound=false;assert(!desk_idle_dim(true));desk.bound=true;
    alias=false;assert(!desk_idle_dim(true));alias=true;
    writable=false;assert(!desk_idle_dim(true));writable=true;
    pci.base+=4096;assert(!desk_idle_dim(true));pci.base-=4096;
    cpu=1;assert(!desk_idle_dim(true));cpu=0;
    ctl=0x80000000;assert(!desk_idle_dim(true));ctl=0xc0000000;
    assert(raw==saved && !desk_pwm.pending);
    raw=0x0ad9008b;assert(!desk_idle_dim(true) && raw==0x0ad9008b);
    raw=0x0ada0184;assert(!desk_idle_dim(true) && raw==0x0ada0184);
    raw=saved;drift=samples+2;
    assert(!desk_idle_dim(true) && !desk_pwm.pending && raw==0x0ad90101);
    raw=saved;drift=0;
    assert(desk_idle_dim(true) && raw==0x0ad900c2);
    assert(desk_idle_dim(true) && desk_pwm.dims==1);
    alias=false;assert(!desk_idle_dim(false) && desk_pwm.pending);alias=true;
    battery=false;assert(desk_idle_dim(false) && raw==saved && !desk_pwm.pending);battery=true;
    raw=0x0ad90090;assert(desk_idle_dim(true) && raw==0x0ad9008b);
    raw=0x0ad900ef;assert(!desk_idle_dim(false) && desk_pwm.pending && raw==0x0ad900ef);
    raw=0x0ad90090;assert(desk_idle_dim(false) && desk_pwm.restores==2);
    raw=saved;drift=samples+3;
    assert(!desk_idle_dim(true) && raw==0x0ad90101 && desk_pwm.pending);
    raw=desk_pwm.lower;assert(desk_idle_dim(false) && raw==saved && !desk_pwm.pending);
}
static unsigned calls;
static bool refuse;
static bool change(bool dim) {
    ++calls;
    return !refuse && desk_idle_dim(dim);
}
/* An early request changes no panel state and shares a single restore
 * with the later dim. Exercise cancellation on either side of the dim. */
static unsigned starts,restores,dims,minimums;
static void minimum_panel(void) { ++minimums; }
static bool rejected;
static bool early_begin(void) { ++starts;return !rejected; }
static bool early_panel(bool dim) {
    if(dim) ++dims;else ++restores;
    return !rejected;
}
static void verify_early_idle(void) {
    struct desk_dim_timer d={0};
    struct srv_battery_status s={.state=SRV_BATTERY_ACTIVE,
        .flags=SRV_BATTERY_VALID|SRV_BATTERY_FRESH};
#define IDLE(t,k) do {s.sampled_us=(t)*1000000ull; desk_idle_tick(&d,&s,s.sampled_us,(k)*1000000ull,false,early_panel,early_begin,minimum_panel);} while(0)
    IDLE(1,0);IDLE(15,0);assert(!starts);
    IDLE(16,0);IDLE(17,0);assert(starts==1 && d.early && !dims);
    IDLE(18,18);assert(restores==1 && !d.early && !d.input_restores);
    IDLE(33,18);IDLE(77,18);assert(starts==2 && !dims && d.early);
    IDLE(78,18);assert(d.dimmed && d.early && dims==1);
    IDLE(79,79);assert(!d.dimmed && !d.early && restores==2 && d.input_restores==1);
    IDLE(94,79);s.flags|=SRV_BATTERY_AC_PRESENT;
    IDLE(95,79);IDLE(150,79);assert(starts==3 && restores==3 && !d.early);
    s.flags&=~SRV_BATTERY_AC_PRESENT;
    IDLE(151,79);IDLE(166,79);
    desk_idle_tick(&d,&s,173000000,79000000,false,early_panel,early_begin,minimum_panel);
    assert(!d.early && restores==4);
    rejected=true;
    IDLE(174,79);IDLE(189,79);IDLE(190,79);assert(!d.early && starts==5);
    rejected=false;IDLE(234,79);assert(d.dimmed && dims==2);
    IDLE(235,235);IDLE(250,235);assert(d.early && starts==6);
    rejected=true;IDLE(251,251);assert(d.early && d.retry);
    rejected=false;IDLE(252,251);assert(!d.early && !d.retry);
    IDLE(267,251);assert(d.early);
    desk_idle_tick(&d,NULL,268000000,251000000,true,early_panel,early_begin,minimum_panel);
    assert(!d.early && !d.dimmed);
    assert(!minimums);
    IDLE(300,251);IDLE(315,251);IDLE(360,251);IDLE(419,251);
    assert(d.dimmed && !minimums);
    IDLE(420,251);IDLE(450,251);
    assert(minimums==1 && d.dimmed);
    IDLE(451,451);assert(!d.dimmed && d.input_restores==3);
    IDLE(511,451);IDLE(571,451);assert(minimums==2);
    s.flags|=SRV_BATTERY_AC_PRESENT;
    IDLE(572,451);assert(!d.dimmed && !d.early);
    s.flags&=~SRV_BATTERY_AC_PRESENT;
    IDLE(580,451);IDLE(640,451);
    desk_idle_tick(&d,&s,700000000,451000000,false,early_panel,early_begin,minimum_panel);
    assert(!d.dimmed && minimums==2);
#undef IDLE
}

static void verify_timer(void) {
    struct desk_dim_timer d={0};
    struct srv_battery_status s={.state=SRV_BATTERY_ACTIVE,
        .flags=SRV_BATTERY_VALID|SRV_BATTERY_FRESH|SRV_BATTERY_AC_PRESENT};
#define TICK(t,k) do {s.sampled_us=(t)*1000000ull; desk_dim_tick(&d,&s,s.sampled_us,(k)*1000000ull,false,change);} while(0)
    TICK(1,0);TICK(100,0);assert(!calls);
    s.flags&=~SRV_BATTERY_AC_PRESENT;
    TICK(101,0);TICK(160,0);assert(!calls);
    TICK(161,0);TICK(162,0);assert(calls==1 && d.dimmed);
    TICK(163,163);assert(calls==2 && !d.dimmed);
    assert(d.dims==1 && d.input_restores==1 && d.shortest_us==60000000);
    TICK(222,163);assert(calls==2);
    TICK(223,163);assert(d.dimmed);
    s.flags|=SRV_BATTERY_AC_PRESENT;TICK(224,163);assert(!d.dimmed);
    s.flags&=~SRV_BATTERY_AC_PRESENT;
    TICK(225,163);TICK(285,163);assert(d.dimmed);
    desk_dim_tick(&d,&s,292000000,163000000,false,change);
    assert(!d.dimmed);
    TICK(293,163);refuse=true;unsigned n=calls;
    TICK(353,163);TICK(354,163);assert(calls==n+1 && !d.dimmed);
    refuse=false;TICK(355,355);TICK(415,355);assert(d.dimmed);
    desk_dim_tick(&d,NULL,416000000,355000000,true,change);
    assert(!d.dimmed && !desk_pwm.pending);
    assert(d.dims==4 && d.input_restores==1);
    TICK(417,0);TICK(477,0);assert(d.dimmed);
    refuse=true;TICK(478,478);n=calls;
    desk_dim_tick(&d,&s,478500000,478000000,false,change);
    assert(calls==n && d.dimmed);
    refuse=false;TICK(479,478);assert(!d.dimmed && calls==n+1);
    n=calls;
    TICK(480,478);TICK(470,0);TICK(530,0);assert(calls==n);
    s.flags|=SRV_BATTERY_STALE;TICK(590,0);assert(calls==n);
    s.flags&=~SRV_BATTERY_STALE;TICK(591,0);
    s.sampled_us=651000000;
    desk_dim_tick(&d,&s,s.sampled_us,0,true,change);
    TICK(652,0);TICK(711,0);assert(calls==n);
    assert(desk_idle_dim(true) && desk_dim_end() && !desk_pwm.pending && desk_pwm.handback==1);
#undef TICK
}
static uint64_t trial_now;
static uint64_t clock_us(void) { return trial_now++; }
static void verify_panel_trial(void) {
    const uint64_t start=5000000;
    struct srv_battery_status s={.state=SRV_BATTERY_ACTIVE,
        .flags=SRV_BATTERY_VALID|SRV_BATTERY_FRESH};
    for (unsigned fault=0;fault<6;fault++) {
        struct desk_panel_trial p={0};
        unsigned n=calls;
        for (unsigned t=0;t<180;t++) {
            trial_now=start+t*1000000ull;
            s.sampled_us=trial_now;
            if (fault==2 && t==80) s.flags|=SRV_BATTERY_AC_PRESENT;
            else s.flags&=~SRV_BATTERY_AC_PRESENT;
            refuse=(fault==3 && t==64) || (fault==4 && t==133);
            desk_panel_tick(&p,&s,start,trial_now,fault==1 && t==80?trial_now:start,
                            fault==5 && t==80,change,clock_us);
            if(!fault) assert(p.lowered==(t>=64 && t<133));
            if(fault && t>=80 && fault!=4)assert(!p.lowered);
        }
        assert(p.invalid==(fault!=0) && !p.lowered && !desk_pwm.pending);
        assert(calls==n+(fault==3?1:fault==4?3:2));
        if(!fault)assert(p.before[0]==start+64000000 && p.after[1]==start+133000001);
    }
}
int main(void) {
    verify_pwm();
    verify_timer();
    verify_early_idle();
    verify_panel_trial();
    uint32_t original=raw;
    assert(desk_brightness(0)==14 && desk_brightness(1)<0 && desk_brightness(101)<0);
    assert(desk_brightness(5)==5 && (raw&65535)==139);
    assert(desk_brightness(14)==14 && raw==original);
    assert(desk_brightness(100)==100 && (raw&65535)==2777);
    assert(desk_idle_dim(true) && desk_brightness(0)==100 && desk_pwm.pending);
    assert(desk_brightness(35)==35 && !desk_pwm.pending);
    assert(desk_idle_dim(false) && desk_brightness(0)==35);
    uint32_t user=raw;
    assert(desk_idle_dim(true) && desk_blank(true) && raw==(user&0xffff0000u));
    assert(!desk_blank(true) && desk_brightness(50)<0 && !desk_idle_dim(true));
    raw+=155;assert(!desk_blank(false) && (raw&65535)==155);
    raw-=155;assert(desk_blank(false) && raw==user);
    assert(desk_blank(true) && desk_blank(false) && raw==user);
    raw++;assert(desk_brightness(50)<0 && !desk_dim_end());raw--;
    assert(desk_idle_dim(true) && desk_dim_end() && raw==original && desk_pwm.returned);
    puts("air72-dim: PASS battery idle, activity, AC, stale data, exit, ownership, drift and exact duty restoration");
}
#endif
