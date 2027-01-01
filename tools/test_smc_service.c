#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/battery_snapshot.h>
#include <srvros/desk_battery.h>
#define SRVROS_SMC_HOST_TEST
#include "../kernel/src/drivers/smc.c"
#include "smc_model.h"
static uint64_t clock_us=1000000;
static unsigned power_reads;
void power_status(struct power_snapshot *out) {
    power_reads++;
    *out=(struct power_snapshot){.state=POWER_ACTIVE,.flags=POWER_ENERGY_VALID,.sampled_us=clock_us};
}
static bool chipset=true,firmware=true,spawn_ok=true,delay_ok=true;
static struct pci_device devices[]={ {.vendor_id=0x8086,.device_id=0x1626,.class_code=3}, {.vendor_id=0x8086,.device_id=0x9cc3,.class_code=6} };
static struct acpi_table_info table={.signature="DSDT",.physical_address=0x1000,.length=35034};
uint64_t timer_ticks(void) { return clock_us/10000; }
uint64_t timer_monotonic_us(void) { return clock_us; }
bool timer_reference_ready(void) { return true; }
static bool air_board,reference_board,pro112_board,home_held;
bool scheduler_home_held(void) { return home_held; }
bool display_profile_is_pro112_board(void) { return pro112_board; }
static uint32_t subsystem=0x011b106b;
bool display_profile_is_air72_board(void) { return reference_board; }
bool display_profile_is_air62_board(void) { return air_board; }
uint32_t pci_read_config32(const struct pci_device *p,uint8_t reg) {
    assert(p==devices && reg==0x2c);return subsystem;
}
bool laptop_air62_probe_match(uint16_t gpu,uint16_t pch,uint32_t sub,const uint8_t *d,size_t n) {
    return gpu==0x0a26 && pch==0x9c43 && sub==0x011b106b && firmware && d==(const uint8_t*)&table && n==35034;
}
bool display_profile_is_pro81(void) { return false; }
/* Each count uses two waits per short pulse and four for the long marker.
 * The longest result is 6,4,5,5 twice with four half-second waits between. */
enum { MAX_SIGNAL_WAITS=2*(6+4+5+5)+4*4, REPEAT_WAITS=2*MAX_SIGNAL_WAITS+4 };
static uint64_t signal_waits[REPEAT_WAITS];
static unsigned signal_count,signal_fail_at;
bool timer_delay_us(uint64_t us) {
    assert(us==8 || us==400000 || us==450000 || us==500000 || us==1200000);
    if (us!=8) {
        assert(signal_count<sizeof signal_waits/sizeof *signal_waits);
        signal_waits[signal_count++]=us;
    }
    clock_us+=us;
    return delay_ok && (us==8 || signal_count!=signal_fail_at);
}
uint64_t pci_device_count(void) { return chipset?2:0; }
const struct pci_device *pci_device_at(uint64_t i) { assert(i<2);return &devices[i]; }
uint64_t acpi_table_count(void) { return 1; }
const struct acpi_table_info *acpi_table_at(uint64_t i) { assert(!i);return &table; }
void *pmm_phys_to_virt(uint64_t physical) { assert(physical==0x1000);return &table; }
bool laptop_firmware_match(const uint8_t *data,size_t size) { assert(data==(uint8_t*)&table && size==35034);return firmware; }
bool laptop_pro_display_match(uint16_t gpu,uint16_t pch,const uint8_t *data,size_t size) {
    assert(data==(uint8_t*)&table && size==35034);return firmware && gpu==0x0d26 && pch==0x8c4b;
}
bool laptop_air61_display_match(uint16_t gpu,uint16_t pch,const uint8_t *data,size_t size) {
    assert(data==(uint8_t*)&table && size==35034);return firmware && gpu==0x0a26 && pch==0x9c43;
}
bool laptop_pro121_firmware_match(uint16_t gpu,uint16_t pch,const uint8_t *data,size_t size) {
    assert(data==(uint8_t*)&table && size==35034);return firmware && gpu==0x162b && pch==0x9cc3;
}
bool laptop_pro81_firmware_match(uint16_t gpu,uint16_t pch,const uint8_t *data,size_t size) {
    assert(data==(uint8_t*)&table && size==35034);return firmware && gpu==0x0126 && pch==0x1c49;
}
bool scheduler_spawn_io_service(const char *name,scheduler_thread_fn fn,void *arg,scheduler_wait_condition_fn eligible) { assert(!strcmp(name,"smc") && fn==worker && !arg && eligible==ready);return spawn_ok; }
bool scheduler_wait(struct scheduler_wait_queue *q,scheduler_wait_condition_fn fn,void *arg) { (void)q;(void)fn;(void)arg;assert(0);return false; }
bool scheduler_wait_timeout(struct scheduler_wait_queue *q,scheduler_wait_condition_fn fn,void *arg,uint64_t deadline) { (void)q;(void)fn;(void)arg;(void)deadline;assert(0);return false; }
void console_printf(const char *fmt,...) { (void)fmt; }
void scheduler_wake_all(struct scheduler_wait_queue *q) {assert(q==&wake);}
void scheduler_yield(void) {clock_us+=10000;step();}
static struct model m;
static uint8_t light_wire[7];
static unsigned light_index,light_commands;
static bool reject_light;
static uint8_t light_status(void *ctx) {
    (void)ctx;return reject_light?1:light_index<7?4:0;
}
static void light_command(void *ctx,uint8_t cmd) {
    (void)ctx;assert(cmd==0x11 && light_index==7);
    light_index=0;light_commands++;
}
static void light_byte(void *ctx,uint8_t byte) {
    (void)ctx;assert(light_index<7);light_wire[light_index++]=byte;
}
static void check_light(unsigned value) {
    step();
    assert(light_index==7 && !memcmp(light_wire,"LKSB",4));
    assert(light_wire[4]==2 && light_wire[5]==value && !light_wire[6]);
}
static void exercise_keys(void) {
    assert(smc_air62_light_key(false)<0 && !light_commands);
    require_off=true;light_enabled=true;
    assert(smc_air62_light_key(false)<0); /* wrong attributes */
    power_trace.keyboard_attributes=0x50;
    light_index=7;
    transport.io=(struct smc_io){NULL,light_status,model_read,light_command,light_byte};
    assert(smc_air62_light_key(true)==-3 && !light_commands);
    assert(smc_air62_light_key(false)==0 && smc_air62_light_key(true)==-2);
    check_light(0);assert(power_trace.light_baseline);
    assert(smc_air62_light_key(true)==32);check_light(32);
    assert(smc_air62_light_key(true)==64);check_light(64);
    assert(smc_air62_light_key(true)==-4);
    assert(smc_air62_light_key(false)==32);check_light(32);
    assert(smc_air62_light_key(false)==0);check_light(0);
    assert(smc_air62_light_key(false)==-4 && light_commands==5);
    assert(power_trace.light_up==2 && power_trace.light_down==2 && power_trace.light_off);
    assert(smc_air62_light_key(true)==32);check_light(32);
    assert(smc_quiesce() && power_trace.light_auto_off==1 && power_trace.light_off);
    assert(!light_wire[5] && light_commands==7 && !working);
    stopping=false;working=true;full_range=true;
    assert(smc_air62_slider(256)<0);
    for(unsigned i=1;i<=16;i++) assert(smc_air62_light_key(true)==(i==16?255:(int)i*16));
    assert(smc_air62_light_key(true)==-4 && smc_air62_slider(-1)==255);
    check_light(255);assert(power_trace.light_merged==15 && power_trace.light_peak==255);
    assert(smc_air62_light_key(false)==240);check_light(240);
    assert(smc_air62_slider(101)==101);check_light(101);
    assert(smc_air62_slider(0)==0);check_light(0);
    assert(power_trace.light_slider==2 && power_trace.light_off);
    full_range=false;reject_light=true;
    assert(smc_air62_light_key(true)==32);step();
    assert(!working && power_trace.light_errors==1 && !power_trace.light_off && light_commands==11);
    assert(smc_air62_light_key(true)<0);
    reject_light=false;light_enabled=false;working=true;
    snapshot.state=SRV_SMC_ACTIVE;battery.value.state=BATTERY_SERVICE_ACTIVE;
}
static void reply(const uint8_t *data,unsigned length) {
    m=(struct model){.length=length};memcpy(m.reply,data,length);
    transport.io=(struct smc_io){&m,model_status,model_read,model_command,model_argument};
    step();assert(m.commands==1 && m.args==5 && m.reads==length);
}
static void init(void) { initialized=stopping=false;stage=0;snapshot=(struct srv_smc_status){.version=SRV_SMC_VERSION};smc_init(); }
static void battery_sample(const uint16_t words[AC_END+1]) {
    clock_us+=1500000;
    for(unsigned i=0;i<=AC_END;i++) {
        uint8_t data[2]={(uint8_t)words[i],0};
        if(battery_keys[i].size==2) { data[0]=(uint8_t)(words[i]>>8);data[1]=(uint8_t)words[i]; }
        reply(data,battery_keys[i].size);
        assert(m.command==0x10 && !memcmp(m.key,battery_keys[i].name,4));
    }
}
static void check_wake_detail(unsigned code) {
    signal_count=light_commands=0;
    unsigned shorts=0;
    for (unsigned place=1000;place;place/=10) {
        unsigned count=code/place%10;
        assert(signal_wake_pattern(count));
        shorts+=count;
    }
    unsigned n=signal_count;
    uint64_t copy[MAX_SIGNAL_WAITS];
    assert(n==16+2*shorts && n<=MAX_SIGNAL_WAITS);
    memcpy(copy,signal_waits,n*sizeof *copy);
    signal_count=light_commands=0;
    assert(signal_wake_repeat(code) && signal_count==2*n+4);
    assert((signal_count==REPEAT_WAITS)==(code==6455));
    assert(light_commands==2*n && !light_wire[5]);
    assert(!memcmp(copy,signal_waits,n*sizeof *copy));
    for (unsigned i=n;i<n+4;i++) assert(signal_waits[i]==500000);
    assert(!memcmp(copy,signal_waits+n+4,n*sizeof *copy));
    for (signal_fail_at=1;signal_fail_at<=2*n+4;signal_fail_at++) {
        signal_count=light_commands=0;
        assert(!signal_wake_repeat(code) && signal_count==signal_fail_at && !light_wire[5]);
    }
    signal_fail_at=0;
}
static void test_wake_detail(void) {
    bool valid[10000]={0};
    for (unsigned a=1;a<=6;a++) for (unsigned b=1;b<=4;b++)
        if (a!=2 || b!=1) valid[2100+10*a+b]=true;
    const unsigned roots[]={1,2,4,5,6,7,8,9,10,11,12,14,15};
    for (unsigned i=0;i<sizeof roots/sizeof *roots;i++) {
        for (unsigned gain=1;gain<=7;gain++) {
            unsigned n=7*roots[i]+gain-1;
            unsigned digits=100*(1+n/25)+10*(1+n/5%5)+1+n%5;
            assert(!valid[5000+digits] && !valid[6000+digits]);
            valid[5000+digits]=valid[6000+digits]=true;
        }
    }
    unsigned accepted=0;
    for (unsigned code=100;code<10000;code++) {
        signal_count=light_commands=0;
        if (valid[code]) {
            check_wake_detail(code);
            ++accepted;
        } else assert(!signal_wake_repeat(code) && !signal_count && !light_commands);
    }
    assert(accepted==23+2*13*7);
    assert(!signal_wake_repeat(12111) && !signal_wake_repeat(16455) &&
           !signal_wake_repeat(UINT32_MAX) && !signal_count && !light_commands);
}
static void test_wake_signal(void) {
    assert(!smc_air72_signal_start() && !smc_air72_signal_finish(3));
    for (unsigned i=0;i<6;i++) {
        m=(struct model){.length=6,.reply={2,'{','l','k','b',0x40}};
        if(i) m.reply[i-1]^=1;
        smc_transport_init(&transport,(struct smc_io){&m,model_status,model_read,model_command,model_argument});
        assert(signal_info()==(i==0));
        assert(m.command==0x13 && !memcmp(m.key,"LKSB",4));
    }
    m=(struct model){.length=6,.reply={2,'{','l','k','b',0xc0}};
    assert(!signal_info());
    transport.io=(struct smc_io){NULL,light_status,model_read,light_command,light_byte};
    light_index=7;
    for(unsigned n=1;n<=6;n++) {
        light_commands=0;
        signal_count=0;
        assert(signal_wake_pattern(n));
        assert(light_commands==2*n+4 && !memcmp(light_wire,"LKSB",4) && !light_wire[5]);
        assert(signal_count==2*n+4);
        for(unsigned i=0;i<n;i++)
            assert(signal_waits[2*i]==400000 && signal_waits[2*i+1]==450000);
        assert(signal_waits[2*n]==500000 && signal_waits[2*n+1]==400000 &&
               signal_waits[2*n+2]==1200000 && signal_waits[2*n+3]==500000);
    }
    for (unsigned code=0; code<100; code++) {
        signal_count=light_commands=0;
        unsigned a=code/10, b=code%10;
        if (!a || a>4 || !b || b>4) {
            assert(!signal_wake_code(code) && !light_commands);
            continue;
        }
        assert(signal_wake_code(code) && signal_count==2*(a+b)+8 && !light_wire[5]);
        assert(signal_waits[2*a+2]==1200000 && signal_waits[signal_count-2]==1200000);
        unsigned n=signal_count;
        signal_count=light_commands=0;
        assert(signal_wake_repeat(code) && signal_count==2*n+4 && !light_wire[5]);
        for (unsigned i=n;i<n+4;i++) assert(signal_waits[i]==500000);
        assert(!memcmp(signal_waits,signal_waits+n+4,n*sizeof *signal_waits));
    }
    test_wake_detail();
    delay_ok=false;light_commands=signal_count=0;
    assert(!signal_wake_repeat(32) && light_commands==1 && !light_wire[5]);
    delay_ok=true;reject_light=true;
    assert(!signal_pulses(1,1200000));
    reject_light=false;light_commands=0;
    assert(!smc_air72_signal_finish(6));
    clock_us=1000000;
    puts("smc-signal: PASS Air keyboard metadata, off baseline, repeated pairs and PCI details, timeout and busy refusal");
}

int main(void) {
    test_wake_signal();
    chipset=false;init();assert(snapshot.state==SRV_SMC_UNAVAILABLE);
    chipset=true;firmware=false;init();assert(snapshot.state==SRV_SMC_UNAVAILABLE);
    firmware=true;spawn_ok=false;init();assert(snapshot.state==SRV_SMC_UNAVAILABLE && !working);
    spawn_ok=true;init();assert(snapshot.state==SRV_SMC_STARTING && working);
    uint8_t count_info[]={1,'u','i','8',' ',0x80},count[]={1},fan_info[]={2,'f','p','e','2',0x80},fan[]={0x65,0x94};
    reply(count_info,6);assert(stage==1 && m.command==0x13);
    reply(count,1);assert(stage==2 && snapshot.fan_count==1 && m.command==0x10);
    reply(fan_info,6);assert(stage==4);
    reply(fan,2);assert(stage==4 && snapshot.state==SRV_SMC_ACTIVE && snapshot.fan_millirpm==6501000 && snapshot.samples==1 && snapshot.transactions==4);
    assert(!ready(0));clock_us+=1000000;assert(ready(0));fan[0]=fan[1]=0;reply(fan,2);assert(snapshot.fan_millirpm==0 && snapshot.samples==2 && snapshot.flags==SRV_SMC_FAN_VALID);
    uint64_t saved=snapshot.sampled_us;
    transport.phase=SMC_IDLE;m=(struct model){.status=4};step();clock_us+=500000;step();
    assert(!working && snapshot.state==SRV_SMC_FAULT && !snapshot.flags && snapshot.samples==2 && snapshot.sampled_us==saved && snapshot.error==SMC_DEADLINE && !m.commands);
    init();count_info[5]=0;reply(count_info,6);assert(snapshot.state==SRV_SMC_FAULT && snapshot.error==0x101 && !working);
    init();count_info[5]=0x80;reply(count_info,6);count[0]=2;reply(count,1);assert(snapshot.state==SRV_SMC_FAULT && snapshot.error==0x102);
    init();m=(struct model){.length=6};transport.io=(struct smc_io){&m,model_status,model_read,model_command,model_argument};
    delay_ok=false;step();assert(snapshot.state==SRV_SMC_FAULT && snapshot.error==SMC_CANCELED && !working && m.commands==1 && !m.args);
    delay_ok=true;devices[0].device_id=0x0d26;devices[1].device_id=0x8c4b;
    firmware=false;init();assert(snapshot.state==SRV_SMC_UNAVAILABLE && !expected_fans);
    firmware=true;devices[1].device_id=0x9cc3;init();assert(snapshot.state==SRV_SMC_UNAVAILABLE);
    devices[1].device_id=0x8c4b;init();assert(expected_fans==2 && snapshot.state==SRV_SMC_STARTING);
    count[0]=1;reply(count_info,6);reply(count,1);assert(snapshot.state==SRV_SMC_FAULT && snapshot.error==0x102);
#ifdef SRVROS_PRO112_BATTERY_INFO
    static const char *names[]={"ACIN","BBIN","B0AC","B0AV","B0RM","B0FC","BRSC"};
    static const char *types[]={"flag","flag","si16","ui16","ui16","ui16","ui16"};
    for(unsigned trial=0;trial<4;trial++) {
        init();info_index=info_matches=0;count[0]=2;
        reply(count_info,6);reply(count,1);reply(fan_info,6);reply(fan_info,6);
        for(unsigned i=0;i<7;i++) {
            reply(fan,2);assert(stage==5 && !memcmp(m.key,"F0Ac",4));
            reply(fan,2);assert(stage==PRO112_KEY_INFO && !memcmp(m.key,"F1Ac",4));
            assert(snapshot.samples==i+1 && snapshot.flags==SRV_SMC_FAN_VALID);
            if(trial==2) {
                transport.phase=SMC_IDLE;m=(struct model){.status=4};step();clock_us+=500000;step();
                assert(!working && snapshot.state==SRV_SMC_FAULT && !info_index && !m.commands);
                break;
            }
            if(trial==3) {
                unsigned before=m.commands;
                assert(smc_quiesce() && !working && !info_index && m.commands==before);
                break;
            }
            uint8_t desc[6]={i<2?1:2,0,0,0,0,0x80};
            memcpy(desc+1,types[i],4);
            if(i==CURRENT)desc[5]=0x81;
            if(trial==1 && i<3)desc[i==0?0:i==1?1:5]=0;
            reply(desc,6);
            assert(m.command==0x13 && !memcmp(m.key,names[i],4) && stage==4);
            assert(info_index==i+1 && !battery_mode && snapshot.samples==i+1);
        }
        if(trial<2) {
            assert(info_matches==(trial?120:127));
            reply(fan,2);reply(fan,2);
#ifdef SRVROS_PRO112_BATTERY_VALUES
            if(!trial) {
                uint16_t words[]={1,1,(uint16_t)-123,12634,6298,6483,75,1};
                for(unsigned n=0;n<3;n++) {
                    assert(stage==PRO112_VALUES);
                    if(n==1)words[AC_END]=0;
                    if(n==2) { words[AC_END]=1;words[SOC]=101; }
                    battery_sample(words);
                    assert(stage==4 && battery_generation==n+1 && trial_power.value.attempts==n+1);
                    assert(trial_power.value.rejected==n && trial_power.value.sample.generation==1);
                    assert(trial_power.value.sample.current_ua==-123000 && trial_power.value.sample.relative_soc==75);
                    assert(trial_power.value.sample.remaining_capacity==6298000 && trial_power.value.sample.full_capacity==6483000);
                    assert(trial_power.value.sample.voltage_uv==12634000 && !(battery.value.flags&BATTERY_CACHE_VALID));
                    assert(trial_power.value.error==(n==0?BATTERY_SERVICE_OK:n==1?BATTERY_SERVICE_AC_CHANGED:BATTERY_SERVICE_BAD_SAMPLE));
#ifdef SRVROS_PRO112_BATTERY_DESKTOP
                    struct battery_service_status cache;
                    battery_service_status(&cache);
                    struct srv_battery_status ui=battery_snapshot(&cache);
                    assert(desk_battery_view(&ui).fresh==(n==0));
#endif
                    reply(fan,2);reply(fan,2);
                }
#ifdef SRVROS_PRO112_BATTERY_DESKTOP
                assert(stage==PRO112_VALUES && source_phase==1);
                words[AC_BEGIN]=words[AC_END]=0;words[SOC]=98;
                battery_sample(words);
                struct battery_service_status cache;
                battery_service_status(&cache);
                struct srv_battery_status ui=battery_snapshot(&cache);
                struct desk_battery_view label=desk_battery_view(&ui);
                assert(label.fresh && !strcmp(label.label,"98%") && strstr(label.detail,"Discharging"));
                assert(source_phase==2 && dc_reads==1);
                reply(fan,2);reply(fan,2);
                words[AC_BEGIN]=words[AC_END]=1;words[CURRENT]=0;
                battery_sample(words);battery_service_status(&cache);
                ui=battery_snapshot(&cache);label=desk_battery_view(&ui);
                assert(label.fresh && !strcmp(label.label,"AC · 98%") && strstr(label.detail,"On AC power"));
                assert(source_phase==3 && ac_reads==2 && fresh_reads==3);
                clock_us+=BATTERY_SERVICE_FRESH_US+1;
                battery_service_status(&cache);ui=battery_snapshot(&cache);
                assert(!desk_battery_view(&ui).fresh);
                assert(smc_quiesce());battery_service_status(&cache);
                assert(cache.state==BATTERY_SERVICE_STOPPED && !(cache.flags&BATTERY_CACHE_FRESH));
#else
                assert(stage==4 && snapshot.samples==11 && snapshot.transactions==57 && !snapshot.failures);
#endif
                battery_generation=0;
            } else
#endif
            assert(stage==4 && snapshot.samples==8 && snapshot.transactions==27 && !snapshot.failures);
        }
    }
#ifdef SRVROS_PRO112_BATTERY_DESKTOP
    assert(!pro112_keys && smc_air62_slider(10)==-1); /* Different board. */
    assert(smc_pro112_lid()==-1 && !smc_pro112_keyboard_sleep(true));
    pro112_board=true;
    for(unsigned pass=0;pass<4;pass++) {
        info_index=info_matches=0;
        power_trace=(struct smc_power_trace){0};
        probe=(struct smc_probe_result){0};
        init();
        assert(pro112_keys && smc_air62_light_key(true)==-1);
        reply(count_info,6);reply(count,1);reply(fan_info,6);reply(fan_info,6);
        reply(fan,2);reply(fan,2);
        assert(probe.state==SMC_PROBE_PENDING && !light_commands && smc_air62_slider(64)==-1);
        uint8_t desc[]={2,'{','l','k','b',0x50};
        if(pass<3)desc[pass==0?0:pass==1?4:5]=0;
        reply(desc,6);
        assert(m.command==0x13 && !memcmp(m.key,"LKSB",4) && !light_commands);
        assert(power_trace.keyboard_checked && stage==PRO112_KEY_INFO);
        if(pass<3) {
            assert(!light_ready() && smc_air62_slider(255)==-1 && smc_quiesce());
            continue;
        }
        assert(smc_air62_slider(-1)==-2 && smc_air62_light_key(true)==16);
        for(unsigned i=0;i<7;i++) {
            uint8_t meta[6]={i<2?1:2,0,0,0,0,i==CURRENT?0x81:0x80};
            memcpy(meta+1,types[i],4);
            reply(meta,6);
            assert(m.command==0x13 && !memcmp(m.key,names[i],4));
            if(!i) {
                light_index=7;
                transport.io=(struct smc_io){NULL,light_status,model_read,light_command,light_byte};
                check_light(16);
                assert(due==fan_deadline && !ready(NULL));
                assert(smc_air62_light_key(true)==32 && smc_air62_light_key(true)==48);
                check_light(48);
                assert(smc_air62_light_key(false)==32);
                check_light(32);
                assert(smc_air62_slider(256)==-1 && smc_air62_slider(255)==255);
                check_light(255);
                assert(smc_air62_slider(-1)==255 && smc_air62_light_key(true)==-4);
            }
            clock_us+=1000000;
            reply(fan,2);
            if(i==6)assert(smc_air62_slider(85)==85);
            reply(fan,2);
        }
        /* A queued slider move waits for fan 1 and the entire battery sample. */
        assert(stage==PRO112_VALUES && light_commands==4 && light_pending);
        assert(smc_pro112_lid()==-2);
        uint16_t words[]={1,1,0,12634,6298,6483,75,1};
        battery_sample(words);
        assert(light_pending && trial_power.value.sample.relative_soc==75 && snapshot.samples==8);
        assert(!power_reads);
        struct sbs_snapshot dc=trial_power.value.sample;
        discharge112(&dc);
        assert(!power_reads);
        dc.current_ua=-1600000;
        discharge112(&dc);discharge112(&dc);
        assert(power_reads==1);
        dc.completed_us+=2000000;
        discharge112(&dc);
        assert(power_reads==2);
        transport.io=(struct smc_io){NULL,light_status,model_read,light_command,light_byte};
        check_light(85);
        assert(power_trace.light_peak==255 && power_trace.light_slider==2);
        struct smc_io writer=transport.io;
        transport.io=(struct smc_io){&m,model_status,model_read,model_command,model_argument};
        m=(struct model){.length=6,.reply={1,'u','i','8',' ',0x80}};
        servicing=true;
        assert(smc_pro112_lid()==-2 && !m.commands);
        servicing=false;
        assert(smc_pro112_lid()==-2 && lid112_pending && !m.commands && ready(NULL));
        assert(smc_pro112_lid()==-2 && !m.commands);
        step();
        assert(!lid112_pending && due==fan_deadline && lid112_checked && m.command==0x13 && !memcmp(m.key,"MSLD",4));
        for (unsigned i=0;i<2;i++) {
            m=(struct model){.length=1,.reply={1}};
            assert(smc_pro112_lid()==-2 && lid112_pending && !m.commands);
            step();
            assert(smc_pro112_lid()==1 && lid112_reply==-2 && m.commands==1 && m.command==0x10 && !memcmp(m.key,"MSLD",4));
            transport.io=writer;
            assert(smc_pro112_keyboard_sleep(true) && !light_wire[5]);
            transport.io=(struct smc_io){&m,model_status,model_read,model_command,model_argument};
            m=(struct model){.length=1};
            assert(smc_pro112_lid_parked()==0);
            transport.io=writer;
            assert(smc_pro112_keyboard_sleep(false) && light_wire[5]==85 && smc_air62_slider(-1)==85);
            transport.io=(struct smc_io){&m,model_status,model_read,model_command,model_argument};
        }
        m=(struct model){.length=1,.reply={1}};
        assert(smc_pro112_lid()==-2 && !m.commands);
        step();
        clock_us+=510000;
        assert(smc_pro112_lid()==-2 && lid112_pending); /* discard a stale close */
        m=(struct model){.length=1,.reply={2}};
        step();
        assert(smc_pro112_lid()==-1 && smc_pro112_lid()==-1 && m.commands==1);
        transport.io=writer;
        assert(smc_quiesce() && light_commands==10 && power_trace.light_auto_off==1 && !light_wire[5]);
        assert(smc_air62_slider(32)==-1 && !power_trace.light_errors);
    }
    pro112_board=pro112_keys=light_enabled=full_range=false;
    light_commands=light_index=info_matches=battery_generation=0;
    power_trace=(struct smc_power_trace){0};probe=(struct smc_probe_result){0};
    puts("PASS Pro11,2 keyboard metadata, F5/F6, slider, fan and battery sequencing, exit off");
#endif
    info_index=AC_END; /* Continue with the ordinary post-inspection fan tests. */
#endif
    init();count[0]=2;reply(count_info,6);reply(count,1);reply(fan_info,6);
    assert(stage==3 && !snapshot.samples && !memcmp(m.key,"F0Ac",4));
    reply(fan_info,6);assert(stage==4 && !memcmp(m.key,"F1Ac",4));
    fan[0]=0x23;fan[1]=0xa0;reply(fan,2);
    assert(stage==5 && !snapshot.samples && !snapshot.flags && !memcmp(m.key,"F0Ac",4));
    fan[0]=0x21;fan[1]=0x20;reply(fan,2);
    assert(stage==4 && snapshot.samples==1 && snapshot.fan_count==2 && snapshot.fan_millirpm==2280000 && snapshot.fan1_millirpm==2120000);
    assert(!memcmp(m.key,"F1Ac",4) && snapshot.flags==SRV_SMC_FAN_VALID);
    fan[0]=fan[1]=0;reply(fan,2);assert(snapshot.samples==1 && snapshot.fan_millirpm==2280000);
    reply(fan,2);assert(snapshot.samples==2 && !snapshot.fan_millirpm && !snapshot.fan1_millirpm && snapshot.flags==SRV_SMC_FAN_VALID);
    reply(fan,2);assert(stage==5);transport.phase=SMC_IDLE;m=(struct model){.status=4};step();clock_us+=500000;step();
    assert(snapshot.state==SRV_SMC_FAULT && !snapshot.flags && snapshot.samples==2);
    init();reply(count_info,6);reply(count,1);reply(fan_info,6);
    fan_info[0]=1;reply(fan_info,6);assert(snapshot.state==SRV_SMC_FAULT && !snapshot.samples && !snapshot.flags);
    devices[0].device_id=0x0a26;devices[1].device_id=0x9c43;
    firmware=false;init();assert(snapshot.state==SRV_SMC_UNAVAILABLE && !expected_fans);
    firmware=true;devices[1].device_id=0x9cc3;init();assert(snapshot.state==SRV_SMC_UNAVAILABLE);
    devices[1].device_id=0x9c43;init();assert(expected_fans==1 && snapshot.state==SRV_SMC_STARTING);
    fan_info[0]=2;count[0]=1;reply(count_info,6);reply(count,1);reply(fan_info,6);
    assert(stage==4 && !memcmp(m.key,"F0Ac",4));
    fan[0]=0x12;fan[1]=0xc8;reply(fan,2);
    assert(snapshot.state==SRV_SMC_ACTIVE && snapshot.fan_count==1 && snapshot.fan_millirpm==1202000);
    assert(!snapshot.fan1_millirpm && snapshot.samples==1 && m.command==0x10 && !memcmp(m.key,"F0Ac",4));
    struct srv_smc_status cached;unsigned commands=m.commands;smc_status(&cached);
    assert(cached.samples==1 && m.commands==commands);
    clock_us+=1000000;reply(fan,2);assert(snapshot.samples==2 && !memcmp(m.key,"F0Ac",4));
    /* Normal fan-only startup never claims LKSB. The Air6,1 desktop first
     * requests metadata, checks the exact attributes and requires F5. */
    assert(!light_enabled && !air61_keys);
    for(unsigned pass=0;pass<2;pass++) {
        initialized=stopping=false;stage=0;snapshot=(struct srv_smc_status){.version=SRV_SMC_VERSION};
        smc_air61_keys_init();
        assert(air61_target && light_enabled && require_off && full_range);
        reply(count_info,6);reply(count,1);reply(fan_info,6);reply(fan,2);
        assert(probe.kind==SMC_PROBE_KEYBOARD && probe.state==SMC_PROBE_PENDING);
        uint8_t info[]={2,'{','l','k','b',pass?0x50:0x40};reply(info,6);
        assert(m.command==0x13 && !memcmp(m.key,"LKSB",4) && power_trace.keyboard_checked);
        assert(light_ready()==(pass!=0));
        if(pass) {
            light_index=7;
            transport.io=(struct smc_io){NULL,light_status,model_read,light_command,light_byte};
            assert(smc_air62_slider(-1)==-2 && smc_air62_slider(255)==-3);
            assert(smc_air62_light_key(true)==-3 && !light_commands);
            assert(!smc_air62_light_key(false));check_light(0);
            assert(smc_air62_light_key(true)==16);check_light(16);
            assert(smc_air62_slider(255)==255);check_light(255);
            assert(smc_air62_light_key(false)==240);check_light(240);
            assert(smc_air62_slider(101)==101);check_light(101);
            assert(smc_air62_slider(-1)==101 && power_trace.light_peak==255);
            assert(smc_quiesce() && power_trace.light_auto_off==1 && !light_wire[5]);
        } else assert(smc_air62_light_key(false)<0 && !light_commands);
    }
    air61_keys=light_enabled=require_off=full_range=false;light_commands=0;
    devices[0].device_id=0x1626;devices[0].device=2;
    devices[1].device_id=0x9cc3;devices[1].device=31;devices[1].subclass=1;
    for(unsigned pass=0;pass<4;pass++) {
        initialized=stopping=false;stage=0;snapshot=(struct srv_smc_status){.version=SRV_SMC_VERSION};
        power_trace=(struct smc_power_trace){0};probe=(struct smc_probe_result){0};
        subsystem=pass?0x011a106b:0x011b106b;
        light_commands=0;
        smc_air71_keys_init(pass!=2);
        assert(light_enabled==(pass!=0) && full_range==(pass!=0 && pass!=2));
        assert(smc_air62_slider(255)==-1 && smc_air62_light_key(false)==-1 && !light_commands);
        reply(count_info,6);reply(count,1);reply(fan_info,6);reply(fan,2);
        if(!pass) { assert(!probe.state && !light_ready());continue; }
        assert(probe.kind==SMC_PROBE_KEYBOARD && probe.state==SMC_PROBE_PENDING);
        uint8_t info[]={2,'{','l','k','b',pass>=2?0x50:0x40};reply(info,6);
        assert(power_trace.keyboard_checked && light_ready()==(pass>=2));
        if(pass==1) { assert(smc_air62_light_key(false)==-1 && !light_commands);continue; }
        light_index=7;
        transport.io=(struct smc_io){NULL,light_status,model_read,light_command,light_byte};
        for(unsigned visit=1;visit<=2;visit++) {
            if(pass==3) {
                assert(smc_air62_slider(-1)==-2 && smc_air62_slider(128)==-3);
                assert(smc_air62_light_key(true)==-3 && !smc_air62_light_key(false));
                assert(smc_air62_slider(-1)==-2 && smc_air62_light_key(true)==-2);
                check_light(0);
                for(int i=1;i<=16;i++)assert(smc_air62_light_key(true)==(i==16?255:i*16));
                assert(smc_air62_light_key(true)==-4 && smc_air62_slider(-1)==255);
                check_light(255);
                for(int i=15;i>=0;i--)assert(smc_air62_light_key(false)==i*16);
                assert(smc_air62_light_key(false)==-4);check_light(0);
                assert(smc_air62_slider(256)==-1);
                for(int i=1;i<=255;i++)assert(smc_air62_slider(i)==i && smc_air62_slider(-1)==i);
                assert(smc_air62_slider(0)==0 && smc_air62_slider(127)==127);
                check_light(127);
                assert(smc_air71_light_finish() && light_ready() && !light_wire[5]);
                assert(power_trace.light_auto_off==visit && light_commands==5*visit);
                assert(power_trace.light_slider==257*visit && power_trace.light_merged==286*visit);
                continue;
            }
            assert(smc_air62_light_key(true)==-3 && smc_air62_slider(255)==-1);
            assert(smc_air62_light_key(false)==0);check_light(0);
            assert(smc_air62_light_key(true)==32);check_light(32);
            assert(smc_air62_light_key(true)==64);check_light(64);
            assert(smc_air62_light_key(true)==-4);
            assert(smc_air62_light_key(false)==32);check_light(32);
            assert(smc_air62_light_key(true)==64); /* queued while exiting */
            assert(smc_air71_light_finish() && working && light_ready());
            assert(!power_trace.light_baseline && !power_trace.light_level && power_trace.light_off);
            assert(light_commands==5*visit && power_trace.light_auto_off==visit && !light_wire[5]);
        }
        if(pass==2)continue;
        assert(!smc_air62_light_key(false));check_light(0);
        assert(smc_air62_slider(32)==32);check_light(32);
        reject_light=true;
        assert(!smc_air71_light_finish() && !working && power_trace.light_errors==1);
        assert(!power_trace.light_off && smc_air62_light_key(true)==-1);
        reject_light=light_closing=false;
    }
    devices[0].device_id=0x0a26;devices[1].device_id=0x9c43;subsystem=0x011b106b;
    air71_keys=light_enabled=require_off=full_range=false;light_commands=0;
    power_trace=(struct smc_power_trace){0};probe=(struct smc_probe_result){0};
    init();count[0]=2;reply(count_info,6);reply(count,1);assert(snapshot.state==SRV_SMC_FAULT && snapshot.error==0x102);
    devices[0].device_id=0x162b;devices[1].device_id=0x9cc3;
    firmware=false;init();assert(snapshot.state==SRV_SMC_UNAVAILABLE && !expected_fans);
    firmware=true;init();assert(pro121 && !pro81 && expected_fans==1);
    count[0]=1;reply(count_info,6);reply(count,1);reply(fan_info,6);reply(fan,2);
    assert(snapshot.state==SRV_SMC_ACTIVE && snapshot.fan_millirpm==1202000);
    assert(m.command==0x10 && !memcmp(m.key,"F0Ac",4) && !smc_probe_request(SMC_PROBE_ALS,0));
    init();count[0]=2;reply(count_info,6);reply(count,1);assert(snapshot.state==SRV_SMC_FAULT && snapshot.error==0x102);
    devices[0].device_id=0x0126;devices[1].device_id=0x1c49;
    firmware=false;init();assert(snapshot.state==SRV_SMC_UNAVAILABLE && !expected_fans);
    firmware=true;init();assert(expected_fans==1 && snapshot.state==SRV_SMC_STARTING);
    count[0]=1;reply(count_info,6);reply(count,1);reply(fan_info,6);
    assert(stage==4 && !memcmp(m.key,"F0Ac",4));
    fan[0]=0x1f;fan[1]=0x48;reply(fan,2);
    assert(snapshot.state==SRV_SMC_ACTIVE && snapshot.fan_count==1 && snapshot.fan_millirpm==2002000);
    commands=m.commands;
    stopping=true;step();
    assert(!working && transaction_boundary() && m.commands==commands && snapshot.samples==1);
    initialized=stopping=false;smc_battery_init();
    assert(working && battery.value.state==BATTERY_SERVICE_STARTING);
    for(unsigned i=0;i<AC_END;i++) {
        uint8_t info[6]={battery_keys[i].size,0,0,0,0,0x80};
        memcpy(info+1,battery_keys[i].type,4);
        reply(info,6);assert(m.command==0x13 && !memcmp(m.key,battery_keys[i].name,4));
    }
    uint16_t words[AC_END+1]={1,1,0,12435,5276,5401,98,1};
    battery_sample(words);
    struct battery_service_status power;
    smc_battery_status(&power);
    assert(power.flags==(BATTERY_CACHE_VALID|BATTERY_CACHE_FRESH|BATTERY_CACHE_AC_PRESENT));
    assert(power.sample.voltage_uv==12435000 && power.sample.current_ua==0 && power.sample.relative_soc==98);
    assert(power.sample.remaining_capacity==5276000 && power.sample.full_capacity==5401000);
    words[AC_END]=0;battery_sample(words);
    smc_battery_status(&power);
    assert(power.error==BATTERY_SERVICE_AC_CHANGED && power.rejected==1 && (power.flags&BATTERY_CACHE_STALE));
    words[AC_BEGIN]=0;words[CURRENT]=0xf8f0;battery_sample(words);
    smc_battery_status(&power);
    assert(power.sample.current_ua==-1808000 && power.sample.generation==3);
    assert(power.flags==(BATTERY_CACHE_VALID|BATTERY_CACHE_FRESH));
    stopping=true;step();
    assert(!working && transaction_boundary());
    initialized=stopping=false;devices[1].device_id=0x9c43;smc_battery_init();
    assert(!working && battery.value.state==BATTERY_SERVICE_UNAVAILABLE);
    devices[0].device=2;devices[0].device_id=0x0a26;
    devices[1].device=31;devices[1].subclass=1;
    initialized=false;assert(!smc_air72_battery_init());
    reference_board=true;
    initialized=false;assert(!smc_air72_battery_init());
    devices[0].device_id=0x1626;
    initialized=false;assert(!smc_air72_battery_init());
    devices[1].device_id=0x9cc3;subsystem=0x011a106b;
    initialized=false;assert(!smc_air72_battery_init());
    subsystem=0x011b106b;firmware=false;
    initialized=false;assert(!smc_air72_battery_init());
    firmware=true;initialized=false;battery_key=0;battery_generation=0;
    assert(smc_air72_battery_init() && !smc_air72_battery_init() && !smc_air62_battery_init());
    for(unsigned i=0;i<AC_END;i++) {
        uint8_t info[6]={battery_keys[i].size,0,0,0,0,0x80};
        memcpy(info+1,battery_keys[i].type,4);reply(info,6);
        assert(m.command==0x13 && !memcmp(m.key,battery_keys[i].name,4));
    }
    uint16_t discharge[AC_END+1]={1,1,0,7850,5400,6200,87,1};
    battery_sample(discharge);
    commands=m.commands;
    battery_service_status(&power);
    struct srv_battery_status visible=battery_snapshot(&power);
    struct desk_battery_view view=desk_battery_view(&visible);
    assert(view.fresh && !strcmp(view.label,"AC · 87%") && m.commands==commands);
    assert(power_trace.phase==1);
    discharge[AC_BEGIN]=discharge[AC_END]=0;
    discharge[CURRENT]=(uint16_t)-870;
    battery_sample(discharge);battery_service_status(&power);
    visible=battery_snapshot(&power);view=desk_battery_view(&visible);
    assert(view.fresh && !strcmp(view.label,"87%") && strstr(view.detail,"Discharging"));
    assert(power_trace.phase==2);
    assert(power.flags==(BATTERY_CACHE_VALID|BATTERY_CACHE_FRESH));
    assert(power.sample.current_ua==-870000 && power.sample.voltage_uv==7850000);
    discharge[AC_END]=1;battery_sample(discharge);battery_service_status(&power);
    assert(power.error==BATTERY_SERVICE_AC_CHANGED && (power.flags&BATTERY_CACHE_STALE));
    visible=battery_snapshot(&power);view=desk_battery_view(&visible);
    assert(!view.fresh && !strchr(view.label,'%') && power_trace.phase==2);
    discharge[AC_BEGIN]=1;discharge[CURRENT]=450;
    battery_sample(discharge);battery_service_status(&power);
    visible=battery_snapshot(&power);view=desk_battery_view(&visible);
    assert(view.fresh && !strcmp(view.label,"AC · 87%") && strstr(view.detail,"Charging"));
    assert(power_trace.phase==3 && power_trace.ac_samples==2 && power_trace.battery_samples==1);
    clock_us+=BATTERY_SERVICE_FRESH_US+1;
    battery_service_status(&power);visible=battery_snapshot(&power);
    assert(!desk_battery_view(&visible).fresh);
    puts("air72: PASS SMC cache to desktop, AC, discharge, torn read, recharge and expiry");
    assert(smc_quiesce() && !working);
    initialized=stopping=false;battery_key=0;
    power_trace=(struct smc_power_trace){0};
    snapshot=(struct srv_smc_status){.version=SRV_SMC_VERSION};
    assert(smc_air72_home_init(true) && !smc_air72_home_init(false) && !smc_air72_battery_init());
    for(unsigned i=0;i<AC_END;i++) {
        uint8_t info[6]={battery_keys[i].size,0,0,0,0,0x80};
        memcpy(info+1,battery_keys[i].type,4);reply(info,6);
    }
    battery_sample(discharge);assert(sensor_phase==AIR_COUNT_INFO);
    reply(count_info,6);count[0]=1;reply(count,1);reply(fan_info,6);
    reply((uint8_t[]){0x12,0xc0},2);
    assert(snapshot.fan_millirpm==1200000 && sensor_phase==AIR_LIGHT_INFO);
    assert(smc_air62_light_key(true)<0);
    reply((uint8_t[]){2,'{','l','k','b',0x50},6);
    assert(sensor_phase==AIR_LID_INFO);
    reply(count_info,6);assert(air_lid_ready && !memcmp(m.key,"MSLD",4) && m.command==0x13);
    struct air72_lid_status lid;
    const uint8_t edges[]={0,0,1,0,1,1,3,0,0};
    for(unsigned i=0;i<sizeof edges;i++) {
        clock_us+=100000;
        reply(edges+i,1);
        assert(!memcmp(m.key,"MSLD",4) && m.command==0x10 && smc_air72_lid_status(&lid));
        assert(lid.valid==(edges[i]<=1) && lid.samples==i+1 && lid.closed==(edges[i]==1));
        assert(lid.stable==(i==1 || i==5 || i==8));
    }
    struct air72_power_sample prior, resumed;
    assert(!smc_air72_sleep_resume());
    for (unsigned cycle=0;cycle<2;cycle++) {
        home_held=false;assert(!smc_air72_sleep_hold(&prior));
        assert(smc_air72_sleep_ready());
        battery.value.flags&=~BATTERY_CACHE_AC_PRESENT;assert(!smc_air72_sleep_ready());
        battery.value.flags|=BATTERY_CACHE_AC_PRESENT;
        clock_us+=BATTERY_SERVICE_FRESH_US+1;assert(!smc_air72_sleep_ready());
        clock_us-=BATTERY_SERVICE_FRESH_US+1;
        light_busy=true;assert(!smc_air72_sleep_ready());light_busy=false;
        home_held=true;
        power_trace.light_level=48;
        assert(smc_air72_sleep_ready() && !smc_air72_sleep_hold(&prior));
        power_trace.light_level=0;
        servicing=true;assert(!smc_air72_sleep_hold(&prior));servicing=false;
        battery_key=PRESENT;assert(!smc_air72_sleep_hold(&prior));battery_key=AC_BEGIN;
        light_pending=true;assert(!smc_air72_sleep_hold(&prior));light_pending=false;
        air_lid.closed=true;assert(!smc_air72_sleep_hold(&prior));air_lid.closed=false;
        transport.phase=SMC_RESULT;assert(!smc_air72_sleep_hold(&prior));transport.phase=SMC_DONE;
        assert(smc_air72_sleep_hold(&prior) && !smc_air72_sleep_hold(&prior));
        assert(!ready(NULL) && !smc_air72_lid_status(&lid) && smc_air62_light_key(false)<0);
        smc_desktop_release(true);
        assert(desktop_held && working && signal_owner);
        clock_us+=8000000;
        m=(struct model){.length=6,.reply={2,'{','l','k','b',0x50}};
        transport.io=(struct smc_io){&m,model_status,model_read,model_command,model_argument};
        step();assert(!m.commands);
        assert(smc_air72_sleep_resume() && !smc_air72_sleep_resume());
        assert(!desktop_held && working && !signal_owner && ready(NULL));
        assert(m.commands==1 && !memcmp(m.key,"LKSB",4));
        assert(battery.value.epoch==prior.epoch+1 && !battery.value.sample.generation);
        assert(!air_lid.valid && !snapshot.samples && !snapshot.flags && !light_ready());
        assert(!smc_air72_sleep_sample(&resumed));
        for(unsigned i=0;i<AC_END;i++) {
            uint8_t info[6]={battery_keys[i].size,0,0,0,0,0x80};
            memcpy(info+1,battery_keys[i].type,4);reply(info,6);
        }
        battery_sample(discharge);
        reply(count_info,6);reply(count,1);reply(fan_info,6);
        reply((uint8_t[]){0x12,0xc0},2);
        reply((uint8_t[]){2,'{','l','k','b',0x50},6);reply(count_info,6);
        reply((uint8_t[]){0},1);assert(!smc_air72_sleep_sample(&resumed));
        clock_us+=100000;
        reply((uint8_t[]){0},1);assert(smc_air72_sleep_sample(&resumed));
        assert(resumed.epoch==prior.epoch+1 && resumed.generation>prior.generation &&
               resumed.fan==1 && resumed.lid==2);
    }
    puts("air72: PASS two retained SMC cycles, busy and stale refusals, fresh AC, fan, lid and light");
    battery_sample(discharge);
    assert(sensor_phase==AIR_FAN);
    reply((uint8_t[]){0x12,0xc0},2);
    assert(smc_air62_light_key(true)==-3 && smc_air62_slider(100)==-3);
    light_index=7;
    transport.io=(struct smc_io){NULL,light_status,model_read,light_command,light_byte};
    assert(!smc_air62_light_key(false));check_light(0);
    assert(power_trace.light_baseline && smc_air62_light_key(true)==16);check_light(16);
    assert(power_trace.light_level==16);
    assert(smc_quiesce() && !power_trace.light_level && power_trace.light_auto_off);
    assert(!smc_air72_lid_status(&lid));
    air_lid_requested=air_lid_ready=false;
    light_commands=light_index=0;
    air_sensors=fan_ready=light_enabled=full_range=require_off=false;
    initialized=stopping=false;battery_key=0;
    assert(smc_air72_battery_init());
    uint8_t wrong[6]={2,'u','i','1','6',0x80};reply(wrong,6);
    assert(!working && battery.value.state==BATTERY_SERVICE_FAULTED && m.command==0x13);
    air72_power=reference_board=false;devices[0].device_id=0x0a26;devices[1].device_id=0x9c43;
    battery_generation=0;battery_key=0;
    initialized=false;assert(!smc_air62_battery_init());
    initialized=false;air_board=true;firmware=false;assert(!smc_air62_battery_init());
    initialized=false;firmware=true;power_trace=(struct smc_power_trace){0};
    assert(smc_air62_battery_init() && !smc_air62_battery_init());
    for(unsigned i=0;i<AC_END;i++) {
        uint8_t info[6]={battery_keys[i].size,0,0,0,0,0x80};
        memcpy(info+1,battery_keys[i].type,4); reply(info,6);
        assert(m.command==0x13);
    }
    uint16_t air[AC_END+1]={1,1,0,8450,5425,5425,100,1};
    battery_sample(air);
    smc_battery_status(&power);
    assert(power.sample.relative_soc==100 && power.sample.voltage_uv==8450000);
    air[AC_END]=0;battery_sample(air);assert(power_trace.phase==1 && battery.value.rejected==1);
    air[AC_BEGIN]=0;air[CURRENT]=(uint16_t)-740;battery_sample(air);
    assert(power_trace.phase==2 && battery.value.sample.current_ua==-740000);
    air[AC_BEGIN]=air[AC_END]=1;air[CURRENT]=0;battery_sample(air);
    assert(power_trace.phase==3 && power_trace.ac_samples==2 && power_trace.battery_samples==1);
    stopping=true;step();assert(!working);
    initialized=stopping=false;power_trace=(struct smc_power_trace){0};
    snapshot=(struct srv_smc_status){.version=SRV_SMC_VERSION};
    assert(smc_air62_sensors_init());
    for(unsigned i=0;i<AC_END;i++) {
        uint8_t info[6]={battery_keys[i].size,0,0,0,0,0x80};
        memcpy(info+1,battery_keys[i].type,4);reply(info,6);
    }
    battery_sample(air);assert(sensor_phase==AIR_COUNT_INFO);
    reply(count_info,6);assert(m.command==0x13 && !memcmp(m.key,"FNum",4));
    count[0]=1;reply(count,1);assert(m.command==0x10);
    reply(fan_info,6);assert(m.command==0x13 && !memcmp(m.key,"F0Ac",4));
    uint8_t rpm[]={0x12,0xc0},light_info[]={2,'{','l','k','b',0x40};
    reply(rpm,2);assert(snapshot.fan_millirpm==1200000 && snapshot.samples==1);
    assert(!smc_probe_request(SMC_PROBE_KEYBOARD,0));
    reply(light_info,6);assert(m.command==0x13 && !memcmp(m.key,"LKSB",4));
    assert(power_trace.keyboard_match && sensor_phase==AIR_BATTERY);
    battery_sample(air);reply(rpm,2);assert(snapshot.samples==2 && sensor_phase==AIR_BATTERY);
    assert(battery.value.attempts==2 && !battery.value.rejected);
    exercise_keys();
    fan_ready=false;power_trace.keyboard_checked=0;
    battery_sample(air);reply(count_info,6);count[0]=2;reply(count,1);
    assert(sensor_phase==AIR_LIGHT_INFO && snapshot.state==SRV_SMC_UNAVAILABLE);
    light_info[5]=0x80;reply(light_info,6);
    assert(!power_trace.keyboard_match && power_trace.keyboard_checked && sensor_phase==AIR_BATTERY);
    stopping=true;step();assert(!working);
    initialized=stopping=air62_power=air_sensors=false;
    assert(!smc_lid_probe_start());
    lid_probe=true;
    smc_transport_init(&transport,(struct smc_io){&m,model_status,model_read,model_command,model_argument});
    uint8_t closed;
    for (uint8_t raw=0;raw<2;raw++) {
        m=(struct model){.length=1,.reply={raw}};
        assert(smc_lid_probe_read(&closed) && closed==raw);
        assert(m.command==0x10 && !memcmp(m.key,"MSLD",4));
    }
    m=(struct model){.length=1,.reply={2}};
    assert(!smc_lid_probe_read(&closed) && !lid_probe);
    assert(!smc_lid_probe_read(&closed) && m.commands==1);
    devices[0].device_id=0x1626;devices[1].device_id=0x9cc3;
    /* Discovery is opt-in and shares the serialized worker. */
    init();count[0]=1;reply(count_info,6);reply(count,1);reply(fan_info,6);reply(fan,2);
    assert(!smc_probe_request(SMC_PROBE_FAN_TARGET,1));
    assert(smc_probe_request(SMC_PROBE_ALS,0));
    assert(!smc_probe_request(SMC_PROBE_KEYBOARD,0));
    uint8_t als_info[]={10,'{','a','l','v',0x80};
    uint8_t als_value[]={0,1,2,3,4,5,6,7,8,9};
    reply(als_info,6);assert(probe.state==SMC_PROBE_PENDING && probe.length==10);
    reply(als_value,10);assert(probe.state==SMC_PROBE_DONE && !memcmp(probe.value,als_value,10));
    assert(probe.als_valid && probe.alv0_raw_level==385 && probe.sampled_us==clock_us);
    uint64_t als_sampled=probe.sampled_us;
    assert(!smc_probe_request(SMC_PROBE_FAN_TARGET,1));
    assert(probe.als_valid && probe.alv0_raw_level==385 && probe.sampled_us==als_sampled);
    assert(smc_probe_request(SMC_PROBE_ALS,0));
    assert(!probe.als_valid && !probe.sampled_us && !probe.alv0_raw_level);
    uint8_t als6_info[]={6,'{','a','l','v',0x80};
    uint8_t als6_value[]={0,1,180,3,4,5};
    reply(als6_info,6);reply(als6_value,6);
    assert(probe.state==SMC_PROBE_DONE && probe.als_valid && probe.alv0_raw_level==180 && probe.sampled_us==clock_us);
    assert(smc_probe_request(SMC_PROBE_KEYBOARD,0));
    uint8_t kbd_info[]={2,'{','l','k','b',0x40};reply(kbd_info,6);
    assert(probe.state==SMC_PROBE_DONE && probe.length==2 && m.command==0x13);
    assert(smc_probe_request(SMC_PROBE_FAN_MODE,0));
    uint8_t bad_info[]={2,'u','i','1','6',0};reply(bad_info,6);
    assert(probe.state==SMC_PROBE_REFUSED && snapshot.state==SRV_SMC_ACTIVE);
    struct smc_probe_result p;smc_probe_status(&p);assert(p.state==SMC_PROBE_REFUSED);
    assert(smc_probe_request(SMC_PROBE_FAN_TARGET,0));
    m=(struct model){.status=1};transport.io=(struct smc_io){&m,model_status,model_read,model_command,model_argument};
    step();smc_probe_status(&p);
    assert(p.state==SMC_PROBE_FAULT && p.error==SMC_EXTRA_DATA && snapshot.state==SRV_SMC_FAULT && !working && !m.commands);
    /* A later regular fan failure quarantines and erases a completed ALS. */
    init();count[0]=1;reply(count_info,6);reply(count,1);reply(fan_info,6);reply(fan,2);
    assert(smc_probe_request(SMC_PROBE_ALS,0));reply(als6_info,6);reply(als6_value,6);
    assert(probe.state==SMC_PROBE_DONE && probe.als_valid);
    m=(struct model){.status=1};transport.phase=SMC_IDLE;
    transport.io=(struct smc_io){&m,model_status,model_read,model_command,model_argument};
    step();smc_probe_status(&p);
    assert(p.kind==SMC_PROBE_ALS && p.state==SMC_PROBE_FAULT && p.error==SMC_EXTRA_DATA);
    assert(!p.als_valid && !p.alv0_raw_level && !p.sampled_us && !p.length);
    for(unsigned i=0;i<sizeof(p.metadata);i++)assert(!p.metadata[i]);
    for(unsigned i=0;i<sizeof(p.value);i++)assert(!p.value[i]);
    /* A queued probe must retire if the preceding regular read faults. */
    init();count[0]=1;reply(count_info,6);reply(count,1);reply(fan_info,6);reply(fan,2);
    m=(struct model){.length=2};transport.io=(struct smc_io){&m,model_status,model_read,model_command,model_argument};
    assert(smc_transport_begin(&transport,false,"F0Ac",2,clock_us));
    assert(!smc_transport_poll(&transport,clock_us) && m.commands==1);
    assert(smc_probe_request(SMC_PROBE_ALS,0));
    m.status=1;step();smc_probe_status(&p);
    assert(p.state==SMC_PROBE_FAULT && p.error==SMC_EXTRA_DATA && !working);
    assert(m.commands==1 && m.args==0 && m.reads==0);
    /* One Pro worker, with the pre-existing lid probe as the sole owner. */
    devices[0].device_id=0x0126;devices[1].device_id=0x1c49;
    initialized=lid_probe=pro81=true;
    working=stopping=false;expected_fans=1;
    smc_transport_init(&transport,(struct smc_io){&m,model_status,model_read,model_command,model_argument});
    assert(smc_desktop_start() && !smc_desktop_start());
    assert(!smc_lid_probe_read(&closed));
    servicing=true;assert(!smc_desktop_hold());servicing=false;
    transport.phase=SMC_RESULT;assert(!smc_desktop_hold());transport.phase=SMC_IDLE;
    count_info[5]=0x80;count[0]=1;fan_info[0]=2;
    for (unsigned cycle=0;cycle<3;cycle++) {
        reply(count_info,6);reply(count,1);reply(fan_info,6);reply(fan,2);
        assert(battery_mode && snapshot.state==SRV_SMC_ACTIVE);
        for(unsigned i=0;i<AC_END;i++) {
            uint8_t info[6]={battery_keys[i].size,0,0,0,0,0x80};
            memcpy(info+1,battery_keys[i].type,4);
            reply(info,6);
        }
        reply((uint8_t[]){0},1);
        assert(battery_key==PRESENT && smc_desktop_hold() && !smc_desktop_hold());
        m=(struct model){.length=1,.reply={1}};
        step();assert(!m.commands);
        assert(smc_lid_probe_read(&closed) && closed==1 && !memcmp(m.key,"MSLD",4));
        smc_desktop_release(false);
        assert(battery_key==PRESENT);
        for(unsigned i=PRESENT;i<=AC_END;i++) {
            uint8_t bytes[2]={words[i]>>8,words[i]};
            reply(bytes+2-battery_keys[i].size,battery_keys[i].size);
        }
        smc_battery_status(&power);
        assert(!battery_mode && power.epoch==cycle+1 && (power.flags&BATTERY_CACHE_FRESH));
        assert(smc_desktop_hold());smc_desktop_release(true);
        smc_battery_status(&power);assert(!(power.flags&BATTERY_CACHE_FRESH) && !snapshot.flags);
    }
    puts("smc-service: PASS shared lid, fan, battery, cancellation and repeated wake");
    assert(smc_quiesce());
    desktop_shared=lid_probe=false;
    battery_generation=0;
    devices[0].device_id=0x1626;devices[1].device_id=0x9cc3;
    /* Pro12,1 opt-in uses one transport and keeps fan reads between samples. */
    initialized=stopping=false;smc_pro121_power_init(false,false);
    assert(!working && battery.value.state==BATTERY_SERVICE_UNAVAILABLE);
    devices[0].device_id=0x162b;devices[1].device_id=0x9cc3;
    initialized=false;stage=0;snapshot=(struct srv_smc_status){.version=SRV_SMC_VERSION};
    smc_pro121_power_init(false,false);
    assert(working && combined && !battery_mode && pro121);
    reply(count_info,6);reply(count,1);reply(fan_info,6);reply(fan,2);
    assert(battery_mode && !memcmp(m.key,"F0Ac",4));
    for(unsigned i=0;i<AC_END;i++) {
        uint8_t info[6]={battery_keys[i].size,0,0,0,0,0x80};
        memcpy(info+1,battery_keys[i].type,4);
        reply(info,6);assert(m.command==0x13 && !memcmp(m.key,battery_keys[i].name,4));
    }
    uint16_t on_ac[]={1,1,(uint16_t)-428,12585,6588,6600,100,1};
    battery_sample(on_ac);smc_battery_status(&power);
    assert(!battery_mode && (power.flags&BATTERY_CACHE_AC_PRESENT) && (power.flags&BATTERY_CACHE_FRESH));
    assert(power.sample.current_ua==-428000 && power.sample.relative_soc==100);
    clock_us+=1000000;reply(fan,2);
    assert(snapshot.samples==2 && battery_mode && !memcmp(m.key,"F0Ac",4));
    on_ac[AC_END]=0;battery_sample(on_ac);smc_battery_status(&power);
    assert(power.error==BATTERY_SERVICE_AC_CHANGED && power.rejected==1 && (power.flags&BATTERY_CACHE_STALE));
    clock_us+=1000000;reply(fan,2);on_ac[AC_BEGIN]=0;battery_sample(on_ac);
    smc_battery_status(&power);assert(power.flags==(BATTERY_CACHE_VALID|BATTERY_CACHE_FRESH));
    assert(probe.state!=SMC_PROBE_PENDING);
    stopping=true;step();assert(!working);
    initialized=stopping=false;stage=0;battery_generation=0;
    snapshot=(struct srv_smc_status){.version=SRV_SMC_VERSION};
    power_trace=(struct smc_power_trace){0};
    assert(smc_pro121_power_init(true,true));
    assert(smc_air62_light_key(true)<0);
    assert(working && pro121 && illumination);
    reply(count_info,6);reply(count,1);reply(fan_info,6);reply(fan,2);
    for(unsigned i=0;i<AC_END;i++) {
        uint8_t info[6]={battery_keys[i].size,0,0,0,0,0x80};
        memcpy(info+1,battery_keys[i].type,4);
        reply(info,6);
    }
    battery_sample(on_ac);
    assert(!battery_mode && probe.kind==SMC_PROBE_KEYBOARD && probe.state==SMC_PROBE_PENDING);
    uint64_t next_fan=resume_due;
    m=(struct model){.status=2,.length=6,.reply={2,'{','l','k','b',0x50}};
    step();assert(probe_inflight && !probe_stage && !m.commands);
    m.status=0;step();assert(!probe_inflight && m.reads==6);
    assert(m.command==0x13 && !memcmp(m.key,"LKSB",4) && probe.state==SMC_PROBE_DONE && due==next_fan);
    assert(!smc_keyboard_trial_request(60) && !smc_probe_request(SMC_PROBE_ALS,0));
    assert(light_ready() && smc_air62_light_key(true)==-3);
    light_index=7;
    transport.io=(struct smc_io){NULL,light_status,model_read,light_command,light_byte};
    assert(!smc_air62_light_key(false));check_light(0);
    assert(smc_air62_light_key(true)==16);check_light(16);
    assert(smc_air62_light_key(true)==32);check_light(32);
    assert(smc_air62_light_key(false)==16);check_light(16);
    reply(fan,2);battery_sample(on_ac);
    assert(probe.kind==SMC_PROBE_ALS && probe.state==SMC_PROBE_PENDING);
    reply(als_info,6);assert(m.command==0x13 && !memcmp(m.key,"ALV0",4));
    reply(als_value,10);assert(m.command==0x10 && !memcmp(m.key,"ALV0",4));
    assert(probe.als_valid && probe.alv0_raw_level==385 && due==resume_due);
    smc_status(&cached);assert((cached.flags&SRV_SMC_AMBIENT_VALID) && cached.ambient_raw==515);
    clock_us+=3000001;smc_status(&cached);assert(!(cached.flags&SRV_SMC_AMBIENT_VALID));
    reply(fan,2);battery_sample(on_ac);
    assert(probe.state==SMC_PROBE_DONE);
    reply(fan,2);battery_sample(on_ac);
    reply((uint8_t[]){10,'{','a','l','v',0x40},6);
    assert(probe.state==SMC_PROBE_REFUSED && !illumination && !probe.als_valid);
    transport.io=(struct smc_io){NULL,light_status,model_read,light_command,light_byte};
    stopping=true;due=timer_ticks()+100;assert(ready(NULL));stopping=false;
    assert(smc_quiesce() && power_trace.light_off && power_trace.light_auto_off==1 && !light_wire[5]);
    stopping=false;working=true;
    clock_us+=1000000;reply(fan,2);
    fault(SMC_DEADLINE);smc_battery_status(&power);
    assert(!working && snapshot.state==SRV_SMC_FAULT && !snapshot.flags && power.state==BATTERY_SERVICE_FAULTED);
    puts("smc-service: PASS exact-target gate, worker failure, metadata/count checks, cached fan samples, zero RPM and fault invalidation without control writes");
}
