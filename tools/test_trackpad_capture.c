#include <assert.h>
#include <stdio.h>
#include <string.h>
#define SRVROS_TRACKPAD_TEST_HOST
#include "../kernel/src/trackpad_test.c"
int main(int argc,char **argv) {

    char id[17];
    assert(option("normal","run=",id)==0);
    assert(option("run=0123456789abcdef","run=",id)==1 && equal(id,"0123456789abcdef"));
    assert(option("run=0123456789abcdef run=0123456789abcdef","run=",id)==-1);
    assert(option("run=0123456789abcdeg","run=",id)==-1);
    assert(option("run=0123456789abcde","run=",id)==-1);
    assert(crc32((const uint8_t *)"123456789",9)==0xcbf43926);
    struct xhci_trackpad_capture s={.found=true,.ready=true,.reports=10,.contact_reports=5,
        .vendor_id=0x05ac,.product_id=0x0291,.device_bcd=0x0171,.report_type=3,
        .button_reports=2,.lifts=2,.max_contacts=2,.keyboard_reports=20};
    for (unsigned i=0;i<4;i++) { s.samples[i].length=APPLE_TRACKPAD_REPORT_MAX; s.samples[i].data[0]=0xab; }
    assert(coverage(&s,true)); assert(!coverage(&s,false));
    s.errors=1; assert(!coverage(&s,true)); s.errors=0;
    build_report("0123456789abcdef","fedcba9876543210",&s,"AaZz09",10,0,1000,-1);
    assert(!overflow && used<8192 && strstr(report,"status=CAPTURED\n") && strstr(report,"sample_touch=ab"));
    if (argc>1 && strcmp(argv[1],"--dump")==0) { fwrite(report,1,used,stdout); return 0; }
    if (argc>1 && strcmp(argv[1],"--dump-type4")==0) {
        s.report_type=4;
        for (unsigned i=0;i<4;i++) s.samples[i].length=APPLE_TRACKPAD_TYPE4_MAX;
        build_report("0123456789abcdef","fedcba9876543210",&s,"AaZz09",10,0,1000,-1);
        assert(!overflow);
        fwrite(report,1,used,stdout);
        return 0;
    }
    assert(!air62_speed_trial(true,&s));
    s.pointer_enabled=true;
    assert(!air62_speed_trial(false,&s) && air62_speed_trial(true,&s));
    desktop_speed=4; desktop_options=SRV_POINTER_ACCELERATION;
    s.pointer_motion=5; s.pointer_buttons=4;
    build_report("0123456789abcdef","fedcba9876543210",&s,"AaZz09",10,0,1000,0);
    assert(strstr(report,"pointer_trial=INCOMPLETE\n"));
    s.held_motion=3; s.pointer_buttons=3;
    build_report("0123456789abcdef","fedcba9876543210",&s,"AaZz09",10,0,1000,0);
    assert(strstr(report,"pointer_trial=INCOMPLETE\n"));
    s.pointer_buttons=4;
    build_report("0123456789abcdef","fedcba9876543210",&s,"AaZz09",10,0,1000,0);
    assert(strstr(report,"pointer_trial=EXERCISED\n"));
    assert(strstr(report,"desktop_start_speed=4\ndesktop_start_options=1\n"));
    if (argc>1 && strcmp(argv[1],"--dump-pointer")==0) { fwrite(report,1,used,stdout); return 0; }
    s.gestures_enabled=true; s.scroll_events=12;
    assert(air62_speed_trial(true,&s) && !air62_speed_trial(false,&s));
    measure_io=true; assert(!air62_speed_trial(true,&s)); measure_io=false;
    measure_policy=true; assert(air62_speed_trial(true,&s)); measure_policy=false;
    measure_scroll=true; s.scroll_positive=6;
    build_report("0123456789abcdef","fedcba9876543210",&s,"AaZz09",10,0,1000,0);
    assert(strstr(report,"gesture_trial=INCOMPLETE\n"));
    s.scroll_negative=5;
    build_report("0123456789abcdef","fedcba9876543210",&s,"AaZz09",10,0,1000,0);
    assert(!overflow && strstr(report,"gesture_trial=EXERCISED\n"));
    if (argc>1 && strcmp(argv[1],"--dump-scroll")==0) { fwrite(report,1,used,stdout); return 0; }
    measure_policy=true; desktop_options=policy_options=15;
    s.tap_primary=2; s.tap_secondary=1; s.typing_suppressed=3;
    build_report("0123456789abcdef","fedcba9876543210",&s,"AaZz09",10,0,1000,0);
    assert(strstr(report,"tap_typing_trial=INCOMPLETE\n"));
    if(argc>1 && (!strcmp(argv[1],"--dump-light") || !strcmp(argv[1],"--dump-power") || !strcmp(argv[1],"--dump-sensors") || !strcmp(argv[1],"--dump-keys") || !strcmp(argv[1],"--dump-range"))) {
        range_trial=!strcmp(argv[1],"--dump-range");
        keyboard_light_trial=range_trial || !strcmp(argv[1],"--dump-keys");
        sensor_trial=keyboard_light_trial || !strcmp(argv[1],"--dump-sensors");
        power_trial=power_started=power_stopped=sensor_trial || !strcmp(argv[1],"--dump-power");
        trace=(struct smc_power_trace){.ac_samples=2,.battery_samples=1,.phase=3};
        power=(struct battery_service_status){.state=BATTERY_SERVICE_ACTIVE,.attempts=3,
            .flags=BATTERY_CACHE_FRESH|BATTERY_CACHE_VALID|BATTERY_CACHE_AC_PRESENT,
            .sample={.relative_soc=100,.voltage_uv=8450000,.remaining_capacity=5425000,.full_capacity=5425000}};
        regular_apps=light_trial=true;
        panel=(struct air62_pwm_sample){0,0,0xc0000000u,(2777u<<16)|1400,true,true,true};
        light=(struct backlight_trial){.initial_duty=1400,.final_duty=1389,.writes=2,.restored=true};
        keys=(struct gui_light_stats){1,1,1,1,1,1};
        if(sensor_trial) {
            trace.keyboard_checked=trace.keyboard_match=1;trace.keyboard_attributes=64;
            if(keyboard_light_trial) {
                trace.keyboard_attributes=80;keys.kbd_dim=3;keys.kbd_raise=2;
                trace.light_baseline=trace.light_off=1;
                trace.light_peak=range_trial?255:64;trace.light_up=trace.light_down=2;
                if(range_trial) trace.light_slider=1;
            }
            sensor_end=4000000;
            fan=(struct srv_smc_status){.state=3,.samples=3,.flags=1,.fan_count=1,.sampled_us=3000000,.fan_millirpm=1200000};
            temps=(struct srv_thermal_status){.state=2,.samples=4,.flags=19,.cpu_model=69,
                .sampled_us=3500000,.core_mc=49000,.package_mc=51000,.target_mc=100000};
        }
        build_report("0123456789abcdef","fedcba9876543210",&s,"",10,0,1000,0);
        assert(!overflow && strstr(report,"brightness_trial=EXERCISED\n"));
        fwrite(report,1,used,stdout);return 0;
    }
    regular_apps=argc>1 && !strcmp(argv[1],"--dump-apps");
    s.secondary_presses=1; s.vertical_commits=2; s.tap_pending_frames=4; s.typing_two_frames=1;
    build_report("0123456789abcdef","fedcba9876543210",&s,"AaZz09",10,0,1000,0);
    assert(!overflow && strstr(report,"tap_typing_trial=EXERCISED\n"));
    if (regular_apps) assert(strstr(report,"desktop_session=apps\n"));
    if (regular_apps || (argc>1 && strcmp(argv[1],"--dump-air62-policy")==0)) { fwrite(report,1,used,stdout); return 0; }
    measure_policy=false; desktop_options=1; s.tap_primary=s.tap_secondary=s.typing_suppressed=s.secondary_presses=0;
    measure_scroll=false;
    build_report("0123456789abcdef","fedcba9876543210",&s,"AaZz09",10,0,1000,0);
    assert(strstr(report,"gesture_trial=EXERCISED\n"));
    if (argc>1 && strcmp(argv[1],"--dump-policy")!=0) { fwrite(report,1,used,stdout); return 0; }
    measure_policy=true;policy_options=14;s.tap_primary=2;s.typing_suppressed=3;
    build_report("0123456789abcdef","fedcba9876543210",&s,"AaZz09",10,0,1000,0);
    assert(strstr(report,"tap_typing_trial=EXERCISED\n"));
    if (argc>1) { fwrite(report,1,used,stdout); return 0; }
    s.tap_primary=0;
    build_report("0123456789abcdef","fedcba9876543210",&s,"AaZz09",10,0,1000,0);
    assert(strstr(report,"tap_typing_trial=INCOMPLETE\n"));
    s.tap_primary=2;s.typing_suppressed=0;
    build_report("0123456789abcdef","fedcba9876543210",&s,"AaZz09",10,0,1000,0);
    assert(strstr(report,"tap_typing_trial=INCOMPLETE\n"));
    s.typing_suppressed=3;policy_options=0;
    build_report("0123456789abcdef","fedcba9876543210",&s,"AaZz09",10,0,1000,0);
    assert(strstr(report,"tap_typing_trial=INCOMPLETE\n"));
    measure_policy=false;

    s.scroll_events=0;
    build_report("0123456789abcdef","fedcba9876543210",&s,"AaZz09",10,0,1000,0);
    assert(strstr(report,"gesture_trial=INCOMPLETE\n"));
    s.pointer_cancels=1;
    build_report("0123456789abcdef","fedcba9876543210",&s,"AaZz09",10,0,1000,0);
    assert(strstr(report,"pointer_trial=INCOMPLETE\n"));
    build_report("0123456789abcdef","fedcba9876543210",&s,"wrong",10,0,1000,-1);
    assert(strstr(report,"status=INCOMPLETE\n"));
    s.samples[0].length=APPLE_TRACKPAD_REPORT_MAX+1;
    build_report("0123456789abcdef","fedcba9876543210",&s,"AaZz09",10,0,1000,-1);
    assert(overflow);
    puts("trackpad-capture: PASS identity parsing, bounded raw samples, coverage, CRC report");
}
