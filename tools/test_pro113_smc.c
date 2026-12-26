/* Reuse the SMC service's transport model and UI decoder for the private kernel. */
#define main other_machine_cases
#include "test_smc_service.c"
#undef main
static bool accepted,keys,extended;
bool pro113_range_selected(void) { return extended; }
bool pro113_keys_selected(void) { return keys; }
static void light_io(void) {
    light_index=7;
    transport.io=(struct smc_io){NULL,light_status,model_read,light_command,light_byte};
}
bool pro113_admitted(void) { return accepted; }
static void paired(void) {
    const uint8_t left[]={0x23,0xa0},right[]={0x21,0x20};
    reply(left,2);assert(!memcmp(m.key,"F0Ac",4) && m.command==0x10);
    reply(right,2);assert(!memcmp(m.key,"F1Ac",4) && m.command==0x10);
    assert(snapshot.fan_millirpm==2280000 && snapshot.fan1_millirpm==2120000);
}
int main(int argc,char **argv) {
    keys=argc==2;
    extended=keys && !strcmp(argv[1],"range");
    bool wrong=keys && !strcmp(argv[1],"reject");
    bool fail=keys && !strcmp(argv[1],"fault");
    bool drive=keys && !wrong;
    init();assert(!working && !info_target && !expected_fans && !m.commands);
    accepted=true;
    init();assert(working && info_target && expected_fans==2 && light_enabled==keys);
    const uint8_t count_info[]={1,'u','i','8',' ',0x80},count[]={2},fan_info[]={2,'f','p','e','2',0x80};
    reply(count_info,6);reply(count,1);reply(fan_info,6);reply(fan_info,6);
    const char *types[]={"flag","flag","si16","ui16","ui16","ui16","ui16"};
    for(unsigned i=0;i<7;i++) {
        paired();assert(stage==PRO112_KEY_INFO);
        uint8_t desc[6]={i<2?1:2,0,0,0,0,i==CURRENT?0x81:0x80};
        memcpy(desc+1,types[i],4);reply(desc,6);assert(m.command==0x13);
    }
    assert(info_matches==127);
    assert(smc_air62_light_key(false)==-1 && !light_commands);
    if(keys) {
        paired();
        assert(probe.state==SMC_PROBE_PENDING);
        uint8_t desc[]={2,'{','l','k','b',wrong?0x40:0x50};
        reply(desc,6);
        assert(m.command==0x13 && !memcmp(m.key,"LKSB",4) && power_trace.keyboard_checked);
        assert(!!power_trace.keyboard_match==drive);
    }
    if(drive) {
        light_io();
        assert(smc_air62_light_key(true)==-3 && !light_commands);
        if(extended)assert(smc_air62_slider(-1)==-2 && smc_air62_slider(1)==-3);
        assert(!smc_air62_light_key(false));check_light(0);
    }
    if(extended) {
        for(int i=1;i<=16;i++) {
            int level=i==16?255:16*i;
            assert(smc_air62_light_key(true)==level);check_light(level);
        }
        assert(smc_air62_light_key(true)==-4 && smc_air62_slider(256)==-1);
        for(int i=15;i>=0;i--) {
            assert(smc_air62_light_key(false)==16*i);check_light(16*i);
        }
        assert(smc_air62_light_key(false)==-4);
        assert(smc_air62_slider(1)==1);check_light(1);
        assert(smc_air62_slider(255)==255);check_light(255);
        assert(smc_air62_slider(127)==127 && smc_air62_slider(48)==48);
        assert(power_trace.light_merged==1 && smc_air62_slider(-1)==48);
        check_light(48);
    } else if(drive) {
        assert(smc_air62_light_key(true)==32);
        if(fail) {
            reject_light=true;step();
            assert(!working && power_trace.light_errors && !smc_quiesce());
            puts("PASS Pro11,3 ambiguous light write quarantined");
            return 0;
        }
        check_light(32);
        assert(smc_air62_light_key(true)==64);check_light(64);
        assert(smc_air62_light_key(true)==-4 && smc_air62_slider(255)<0);
    } else assert(smc_air62_light_key(false)==-1 && !light_commands);
    for(unsigned i=0;i<3;i++) {
        paired();assert(stage==PRO112_VALUES);
        if(drive && i==0)assert(smc_air62_light_key(false)==32);
        uint16_t words[]={i!=1,1,i==1?(uint16_t)-1250:0,12300,5956,6011,99,i!=1};
        battery_sample(words);
        if(drive && i==0) {
            assert(light_pending && light_commands==(extended?36:3));
            light_io();check_light(32);
        }
        struct battery_service_status cache;
        battery_service_status(&cache);
        struct srv_battery_status ui=battery_snapshot(&cache);
        struct desk_battery_view view=desk_battery_view(&ui);
        assert(view.fresh && !strcmp(view.label,i==1?"99%":"AC · 99%"));
    }
    if(drive)light_io();
    assert(source_phase==3 && snapshot.samples==10u+keys && !snapshot.failures && smc_quiesce());
    if(drive)assert(light_commands==(extended?38:5) && power_trace.light_auto_off && power_trace.light_off &&
        !power_trace.light_errors && !power_trace.light_level && light_wire[5]==0);
    else assert(!light_commands);
    puts("PASS Pro11,3 denial, paired fans, metadata, AC/DC/AC battery UI and drain");
}
