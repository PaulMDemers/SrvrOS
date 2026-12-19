/* Run the second lease against deterministic timer/peer boundaries.
 * The codec model separately drives the power transition at each index. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
static void console_printf(const char *fmt,...){
    va_list args;va_start(args,fmt);
    for(;*fmt;fmt++){if(*fmt=='%'){fmt++;assert(*fmt=='u');printf("%lu",va_arg(args,uint64_t));}else putchar(*fmt);}
    va_end(args);
}
#define console_write(s) ((void)(s))
struct slot {
    uint64_t state,fault,early,apic,c3_cap,c3_mode,armed,done,command,ack,deep_count,config_after;
};
struct idle_sample {uint64_t age,us,pending,backup,peers,pass,tsc,tsc2,c7_0,c7_2,p2,p3,p6,p7;};
static struct slot slots[3];
static struct cpu {unsigned lapic_id;} cpu[3],*info[3];
static struct {bool vm,monitor;} admission={false,true};
static struct {bool complete;} pci_prep={true};
static struct {bool saved;unsigned period;} jt;
static struct {bool owned,clean;uint64_t last,gap,post;} backstop;
static bool second_timer,timer_clean,timer_pass=true,owner_pending=true,package_requested;
static unsigned count=3,rtc_peer=1,coord_epoch=1,coord_fault,coord_rounds,coord_mode,deliveries=65;
static uint64_t coord_config=0x408,joint_irqs,allidle_rtc_irqs,now;
static unsigned fault,waits,restored,released;
static uint64_t get(uint64_t *value){return *value;}
static uint64_t read64(unsigned index){return index==0x1b?0xfee00900:coord_config;}
static bool air_mwait_caps(void){return true;}
static uint64_t timer_monotonic_us(void){return now;}
static bool jt_prove(void){
    assert(second_timer && !joint_irqs && !jt.saved);
    jt.saved=true;jt.period=62500;joint_irqs++;return fault!=1;
}
static bool jt_poll(void){joint_irqs++;return fault!=2;}
static bool rtc_begin(void){
    assert(joint_irqs==33 && !backstop.owned);
    backstop.owned=true;backstop.gap=1000000;allidle_rtc_irqs=2;
    now=fault==4?400000:5000;return fault!=3;
}
static bool rtc_enabled(void){return true;}
static bool jt_quiet(void){return true;}
static bool rtc_edge(uint64_t *post){
    assert(waits==3 && !coord_mode);
    *post=1000000;allidle_rtc_irqs++;return fault!=8;
}
static bool rtc_release(void){released++;return fault!=9;}
static bool jt_restore(void){restored++;return fault!=10;}
static void peers(unsigned seq){
    coord_rounds=seq;
    for(unsigned i=0;i<3;i++){
        cpu[i].lapic_id=i+1;info[i]=&cpu[i];
        slots[i]=(struct slot){1,0,0,i+1,1,1,seq,seq,512+seq,512+seq,seq,coord_config};
    }
}
static bool allidle_sample(unsigned seq,unsigned peer,unsigned *delivered,struct idle_sample *v,unsigned prior){
    assert(coord_mode==1 && peer==1 && seq==33+waits && prior==joint_irqs && prior==*delivered);
    waits++;
    *v=(struct idle_sample){now,10000,1,0,1,1,16000000,16000100,15900000,15900100,15000000,0,0,0};
    now+=22000;peers(seq);(*delivered)++;joint_irqs++;
    if(fault==5 && seq==33)slots[1].early=1;
    if(fault==6 && seq==34)allidle_rtc_irqs++;
    if(fault==7 && seq==35)slots[2].ack--;
    return !(fault==11 && seq==34);
}
#include "../kernel/diagnostics/air71_d3idle.inc"
bool air71_audio_begin(void){return true;}
bool air71_audio_step(const char *s){return !!s;}
void air71_audio_halt(void){}
bool air71_audio_audit(void){return true;}
bool air71_codec_query(void){
    if(!air71_d3_idle_begin())return true;
    assert(!air71_d3_idle_begin() && !air71_d3_idle_wait(1));
    for(unsigned i=0;i<3;i++)if(!air71_d3_idle_wait(i))return false;
    assert(!air71_d3_idle_wait(3));return true;
}
int main(void){
    for(fault=0;fault<=12;fault++){
        memset(&audio_idle,0,sizeof audio_idle);
        second_timer=false;timer_clean=backstop.clean=backstop.owned=true;
        allidle_rtc_irqs=3;joint_irqs=65;waits=restored=released=0;
        peers(32);if(fault==12)slots[0].fault=1;
        audio_idle_run();
        assert(audio_idle.complete==!fault && !coord_mode);
        assert(released==(fault!=12) && restored==released);
        assert(waits==(fault==12 || (fault>=1 && fault<=4)?0u:fault==5?1u:fault==6 || fault==11?2u:3u));
        if(fault==9 || fault==10)assert(!timer_clean && !audio_idle.safe);
    }
}
