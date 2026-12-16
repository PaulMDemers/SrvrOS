/* Opt-in physical capture. Completion requires human gestures, never simulation. */
#include <srvros/trackpad_test.h>
#include <srvros/gui.h>
#include <srvros/audio.h>
#include <srvros/audio_abi.h>
static bool audio_trial;
static struct srv_audio_status sound;
static struct audio_trial_stats sound_stats;
#include <srvros/backlight.h>
#include <srvros/laptop_probe.h>
#include <srvros/display_profile.h>
#include <srvros/xhci.h>
#include <srvros/console.h>
#include <srvros/keyboard.h>
#include <srvros/timer.h>
#include <srvros/workspace.h>
#include <srvros/exfat.h>
#include <srvros/vfs.h>
#include <srvros/halt.h>
#include <srvros/process.h>
#include <srvros/mouse.h>
#include <srvros/latency.h>
#include <stddef.h>
#include <srvros/pointer_config.h>

static char report[8192];
static unsigned used;
static bool overflow;
static bool measure_io,measure_policy,measure_scroll,regular_apps;
#include <srvros/smc.h>
#include <srvros/battery_service.h>
#include <srvros/thermal.h>
static struct srv_thermal_status temps;
static struct srv_smc_status fan;
static uint64_t sensor_end;
static bool sensor_trial,keyboard_light_trial,range_trial;
static bool light_trial,power_trial,power_started,power_stopped;
static struct smc_power_trace trace;
static struct battery_service_status power;
static struct air62_pwm_sample panel;
static struct backlight_trial light;
static struct gui_light_stats keys;
static unsigned policy_options;
static unsigned desktop_speed,desktop_options;

static bool air62_speed_trial(bool board,const struct xhci_trackpad_capture *s) {
    return board && s->pointer_enabled && !measure_io;
}
static struct latency_stats io_stats;
static bool equal(const char *a,const char *b) {
    while (*a && *a==*b) { a++; b++; }
    return *a==*b;
}
static unsigned length(const char *s) { unsigned n=0; while (s[n]) n++; return n; }
static void append(char *s,unsigned *n,const char *value) {
    while (*value) s[(*n)++]=*value++;
    s[*n]=0;
}
/* Return 0 absent, 1 valid, -1 malformed/duplicate. */
static int option(const char *cmdline,const char *key,char out[17]) {
    unsigned matches=0,k=length(key);
    for (const char *p=cmdline; p && *p;) {
        while (*p==' ' || *p=='\t' || *p=='\n') p++;
        const char *end=p; while (*end && *end!=' ' && *end!='\t' && *end!='\n') end++;
        unsigned i=0; while (i<k && p+i<end && p[i]==key[i]) i++;
        if (i==k) {
            if (++matches>1 || end-p!=k+16) return -1;
            for (i=0;i<16;i++) {
                char c=p[k+i];
                if (!((c>='0' && c<='9') || (c>='a' && c<='f'))) return -1;
                out[i]=c;
            }
            out[16]=0;
        }
        p=end;
    }
    return matches?1:0;
}
static void field(const char *key,const char *value) {
    if (used+length(key)+length(value)+2>=sizeof(report)) { overflow=true; return; }
    append(report,&used,key); append(report,&used,"="); append(report,&used,value); append(report,&used,"\n");
}
static void number(const char *key,uint64_t n) {
    char reverse[20],text[21]; unsigned count=0,w=0;
    do { reverse[count++]='0'+n%10; n/=10; } while (n);
    while (count) text[w++]=reverse[--count];
    text[w]=0; field(key,text);
}
static uint32_t crc32(const uint8_t *data,unsigned n) {
    uint32_t crc=0xffffffff;
    for (unsigned i=0;i<n;i++) {
        crc^=data[i];
        for (unsigned j=0;j<8;j++) crc=(crc>>1)^(0xedb88320u&(0u-(crc&1)));
    }
    return ~crc;
}
static void path(char out[80],const char *run,const char *suffix) {
    unsigned n=0; append(out,&n,"/work/srvros-work/trackpad-"); append(out,&n,run); append(out,&n,suffix);
}
static bool file_equals(const char *name,const char *text,unsigned n) {
    const struct vfs_node *node=vfs_lookup(name); const uint8_t *data; uint64_t size;
    if (!node || node->type!=VFS_NODE_FILE || !vfs_read_all(node,&data,&size)) return false;
    bool ok=size==n;
    for (unsigned i=0;ok && i<n;i++) ok=data[i]==(uint8_t)text[i];
    vfs_release_data(node,data); return ok;
}
static bool coverage(const struct xhci_trackpad_capture *s,bool keyboard) {
    return s->found && s->ready && s->reports && s->contact_reports && s->max_contacts>=2 &&
        s->button_reports && s->lifts && !s->errors && !s->malformed && keyboard;
}
static void build_report(const char *run,const char *release,const struct xhci_trackpad_capture *s,
    const char *input,uint64_t keyboard_before,uint64_t dropped,uint64_t elapsed,int64_t desktop_exit) {
    used=0; overflow=false;
    bool keyboard=(light_trial?(keys.dim && keys.raise):equal(input,"AaZz09")) &&
        s->keyboard_reports>keyboard_before && !dropped;
    field("format","srvros-trackpad-v1"); field("run",run); field("release",release);
    number("found",s->found); number("ready",s->ready); number("slot",s->slot);
    if ((!s->gestures_enabled || measure_scroll) && s->found && s->report_type!=4) {
        number("usb_vendor",s->vendor_id); number("usb_product",s->product_id);
        number("usb_revision",s->device_bcd); number("report_type",s->report_type);
    }
    number("reports",s->reports); number("contact_reports",s->contact_reports);
    number("button_reports",s->button_reports); number("lifts",s->lifts);
    number("max_contacts",s->max_contacts); number("malformed",s->malformed); number("errors",s->errors);
    unsigned request_bytes=apple_trackpad_request_bytes(s->report_type);
    if (s->report_type==4) number("report_type",4);
    number("request_bytes",request_bytes); number("last_bytes",s->last_length);
    number("last_completion",s->completion); number("keyboard_reports_before",keyboard_before);
    number("keyboard_reports_after",s->keyboard_reports); number("keyboard_dropped",dropped);
    number("elapsed_us",elapsed); field("typed",input); field("keyboard",keyboard?"PASS":"INCOMPLETE");
    const char *names[]={"sample_first","sample_touch","sample_multi","sample_button","sample_malformed"};
    for (unsigned i=0;i<XHCI_TRACKPAD_SAMPLES;i++) {
        char hex[APPLE_TRACKPAD_TYPE4_MAX*2+1]; unsigned n=s->samples[i].length;
        if (n>request_bytes) { overflow=true; return; }
        for (unsigned j=0;j<n;j++) {
            hex[2*j]="0123456789abcdef"[s->samples[i].data[j]>>4];
            hex[2*j+1]="0123456789abcdef"[s->samples[i].data[j]&15];
        }
        hex[2*n]=0; field(names[i],hex);
    }
    bool gesture_exercised=false;
    if (s->pointer_enabled) {
        number("pointer_queue_overflows",s->pointer_queue_overflows);
        number("pointer_motion",s->pointer_motion); number("pointer_buttons",s->pointer_buttons);
        number("pointer_cancels",s->pointer_cancels);
        if (regular_apps) field("desktop_session","apps");
        field("desktop_exit",desktop_exit==0?"PASS":"FAIL");
        bool exercised=coverage(s,keyboard) && desktop_exit==0 && s->pointer_motion &&
            s->pointer_buttons>=2 && !s->pointer_cancels && !s->pointer_queue_overflows;
        if (!s->gestures_enabled || measure_scroll) {
            number("desktop_start_speed",desktop_speed);
            number("desktop_start_options",desktop_options);
            number("desktop_held_motion",s->held_motion);
            /* One click plus a separate press, movement while held, and release. */
            exercised=exercised && s->held_motion && s->pointer_buttons>=4 && !(s->pointer_buttons&1);
        }
        field("pointer_trial",exercised?"EXERCISED":"INCOMPLETE");
        if (s->gestures_enabled) {
            number("gesture_scroll_events",s->scroll_events);
            number("gesture_typing_suppressed",s->typing_suppressed);
            number("gesture_palm_suppressed",s->palm_suppressed);
            number("held_drag_frames",s->drag_frames);number("held_drag_rebases",s->drag_rebases);
            number("held_drag_handoffs",s->drag_handoffs);
            number("tap_primary",s->tap_primary);number("tap_secondary",s->tap_secondary);
            number("gesture_max_touch_major",s->max_touch_major);
            number("gesture_max_touch_minor",s->max_touch_minor);
            bool scrolled=s->scroll_events!=0;
            if (measure_scroll) {
                number("desktop_scroll_positive",s->scroll_positive);
                number("desktop_scroll_negative",s->scroll_negative);
                scrolled=s->scroll_positive && s->scroll_negative;
            }
            gesture_exercised=exercised && scrolled;
            field("gesture_trial",gesture_exercised?"EXERCISED":"INCOMPLETE");
        }
    }
    if(measure_policy) {
        number("input_policy_options",policy_options);
        bool exercised=gesture_exercised && s->tap_primary && s->typing_suppressed;
        if (measure_scroll) {
            number("desktop_secondary_presses",s->secondary_presses);
            number("desktop_vertical_commits",s->vertical_commits);
            number("desktop_tap_pending_frames",s->tap_pending_frames);
            number("desktop_typing_two_frames",s->typing_two_frames);
            exercised=exercised && s->tap_secondary && s->secondary_presses &&
                desktop_speed==4 && desktop_options==15 && policy_options==15;
        } else exercised=exercised && policy_options==14;
        field("tap_typing_trial",exercised?"EXERCISED":"INCOMPLETE");
    }
    if(measure_io) {
        number("io_clock",io_stats.enabled);
        number("io_owner_count",io_stats.io_owner.count);
        number("io_owner_max_us",io_stats.io_owner.max);
        number("io_owner_p95_us",perf_percentile(&io_stats.io_owner,95));
        number("io_gate_count",io_stats.io_gate.count);
        number("io_gate_max_us",io_stats.io_gate.max);
        number("io_gate_p95_us",perf_percentile(&io_stats.io_gate,95));
        number("io_gate_syscall",io_stats.longest_gate_syscall);
        number("io_usb_commands",io_stats.usb_commands);
        number("io_usb_bytes",io_stats.usb_bytes);
        number("io_usb_flushes",io_stats.usb_flushes);
    }
    if(sensor_trial) {
        bool cpu_fresh=temps.state==SRV_THERMAL_ACTIVE && temps.samples>=2 &&
            sensor_end>=temps.sampled_us && sensor_end-temps.sampled_us<=3000000;
        bool fan_fresh=fan.state==SRV_SMC_ACTIVE && fan.samples>=2 && (fan.flags&SRV_SMC_FAN_VALID) &&
            sensor_end>=fan.sampled_us && sensor_end-fan.sampled_us<=3000000;
        number("cpu_state",temps.state);number("cpu_model",temps.cpu_model);
        number("cpu_samples",temps.samples);number("cpu_flags",temps.flags);
        number("cpu_fresh",cpu_fresh);
        /* Record signed Celsius values as magnitudes and explicit signs. */
        number("core_mc",temps.core_mc<0?-temps.core_mc:temps.core_mc);
        number("core_negative",temps.core_mc<0);
        number("package_mc",temps.package_mc<0?-temps.package_mc:temps.package_mc);
        number("package_negative",temps.package_mc<0);
        number("target_mc",temps.target_mc);
        number("fan_state",fan.state);number("fan_count",fan.fan_count);
        number("fan_samples",fan.samples);number("fan_fresh",fan_fresh);
        number("fan_millirpm",fan.fan_millirpm);number("fan_error",fan.error);
        number("lksb_checked",trace.keyboard_checked);number("lksb_match",trace.keyboard_match);
        number("lksb_attributes",trace.keyboard_attributes);
        number("key_f5",keys.kbd_dim);number("key_f6",keys.kbd_raise);
        unsigned required=SRV_THERMAL_CORE_VALID|SRV_THERMAL_PACKAGE_VALID|SRV_THERMAL_TARGET_VALID;
        bool complete=cpu_fresh && temps.cpu_model==0x45 && (temps.flags&required)==required &&
            fan_fresh && fan.fan_count==1 && power_stopped && (power.flags&BATTERY_CACHE_FRESH) &&
            trace.keyboard_match && keys.kbd_dim && keys.kbd_raise && desktop_exit==0;
        field("sensor_trial",complete?"EXERCISED":"INCOMPLETE");
        if(keyboard_light_trial) {
            number("kbd_baseline",trace.light_baseline);
            number("kbd_up",trace.light_up);number("kbd_down",trace.light_down);
            number("kbd_peak",trace.light_peak);number("kbd_level",trace.light_level);
            number("kbd_refused",trace.light_refused);number("kbd_errors",trace.light_errors);
            number("kbd_auto_off",trace.light_auto_off);number("kbd_off",trace.light_off);
            if(range_trial) {
                number("kbd_slider",trace.light_slider);number("kbd_limits",trace.light_limits);
                number("kbd_merged",trace.light_merged);number("kbd_unready",trace.light_unready);
                number("kbd_busy",trace.light_busy);number("kbd_first",trace.light_first);
            }
            bool done=complete && trace.light_baseline &&
                (range_trial?(trace.light_peak==255 && trace.light_slider):trace.light_peak==64) &&
                trace.light_up>=2 && trace.light_down>=2 && !trace.light_errors &&
                !trace.light_level && trace.light_off && !trace.light_auto_off;
            field("keyboard_light_trial",done?"EXERCISED":"INCOMPLETE");
        }
    }
    if(audio_trial) {
        number("audio_state",sound.state); number("audio_error",sound.error);
        number("audio_codec",sound.codec_vendor); number("audio_subsystem",sound.codec_subsystem);
        number("audio_volume",sound.volume); number("audio_output",sound.output);
        number("audio_pending",sound.pending); number("audio_caps",sound.capabilities);
        number("audio_present",sound.headphone_present);
        number("audio_started",sound.tests_started); number("audio_completed",sound.tests_completed);
        number("audio_speaker",sound_stats.speaker_tests); number("audio_headphone",sound_stats.headphone_tests);
        number("audio_muted",sound_stats.muted_tests);
        number("audio_inserted",sound_stats.inserted); number("audio_removed",sound_stats.removed);
        number("audio_changes",sound_stats.volume_changes); number("audio_mutes",sound_stats.mutes);
    }
    if(power_trial) {
        bool fresh=(power.flags&BATTERY_CACHE_FRESH)!=0;
        bool ac=(power.flags&BATTERY_CACHE_AC_PRESENT)!=0;
        number("power_started",power_started);number("power_stopped",power_stopped);
        number("power_state",power.state);number("power_error",power.error);
        number("power_fault_key",trace.fault_key);number("power_fault_code",trace.fault_code);
        number("power_attempts",power.attempts);number("power_rejected",power.rejected);
        number("power_fresh",fresh);number("power_ac",ac);
        number("power_ac_samples",trace.ac_samples);number("power_dc_samples",trace.battery_samples);
        number("power_phase",trace.phase);number("power_soc",power.sample.relative_soc);
        number("power_mv",power.sample.voltage_uv/1000);
        number("power_remaining_mah",power.sample.remaining_capacity/1000);
        number("power_full_mah",power.sample.full_capacity/1000);
        bool cycle=power_started && power_stopped && desktop_exit==0 && fresh && ac &&
                   power.state==BATTERY_SERVICE_ACTIVE && trace.phase==3;
        field("power_trial",cycle?"EXERCISED":"INCOMPLETE");
    }
    if(light_trial) {
        number("pwm_sampled",panel.sampled);number("pwm_bound",panel.bound);
        number("pwm_cpu",panel.cpu);number("pwm_cpu_duty",panel.cpu_duty);
        number("pwm_pch",panel.pch);number("pwm_pch_duty",panel.pch_duty);
        number("brightness_initial",light.initial_duty);number("brightness_final",light.final_duty);
        number("brightness_writes",light.writes);number("brightness_restored",light.restored);
        number("pwm_released",panel.released);
        number("key_dim",keys.dim);number("key_raise",keys.raise);
        number("key_lowered",keys.lowered);number("key_raised",keys.raised);
        bool adjusted=desktop_exit==0 && keyboard && panel.bound && panel.released && light.restored &&
            keys.lowered && keys.raised;
        field("brightness_trial",adjusted?"EXERCISED":"INCOMPLETE");
    }
    field("status",coverage(s,keyboard)?"CAPTURED":"INCOMPLETE");
    number("crc32",crc32((const uint8_t *)report,used));
    field("complete",run);
}
static void screen(const char *run,const struct xhci_trackpad_capture *s,const char *input) {
    console_clear();
    console_write("SrvrOS physical trackpad capture\n\n");
    if (measure_policy && !measure_scroll) {
        console_write("TAP / TYPING CHECKS: taps and typing suppression enabled\n");
        console_write("Tap lightly with one finger, lift; repeat WITHOUT pressing the click.\n");
        console_write("Optional: tap with two fingers, then lift both.\n");
        console_printf("Primary taps=%u secondary taps=%u typing-filter frames=%u\n\n",
            s->tap_primary,s->tap_secondary,s->typing_suppressed);
    }
    if (s->gestures_enabled && !measure_scroll) {
        console_write("LIVE FILTER CHECKS - no timer; take your time\n");
        console_write("1. Hold A while brushing the pad lightly WITHOUT pressing it.\n");
        console_write("   TYPING should change to EXERCISED. Release A and lift fully.\n");
        console_write("2. Without typing, rest a palm edge on the pad, then lift fully.\n");
        console_write("   BROAD may change to EXERCISED; note if it never does.\n");
        console_write("   This provisional filter may miss palms; do not force a pass.\n");
        console_write("3. Swipe with one finger, then two; physically click several times.\n");
        console_write("4. Press Escape to CLEAR the typing below. Type AaZz09, then Enter.\n\n");
        console_printf("TYPING: %s (%u frames)   BROAD: %s (%u frames)\n",
            s->typing_suppressed?"EXERCISED":"NOT YET",s->typing_suppressed,
            s->palm_suppressed?"EXERCISED":"NOT YET",s->palm_suppressed);
        console_printf("Max touch major=%u minor=%u; broad threshold >600 (or >2 contacts)\n",
            (uint64_t)s->max_touch_major,(uint64_t)s->max_touch_minor);
        console_printf("Scroll events=%u motion=%u button edges=%u\n\n",
            s->scroll_events,s->pointer_motion,s->pointer_buttons);
        console_write("Counters cover desktop + this screen; EXERCISED does not mean good feel.\n");
    } else {
    console_write("1. Swipe with ONE finger, then lift it.\n");
    console_write("2. Swipe with TWO fingers, then lift them.\n");
    console_write("3. PRESS the trackpad to click several times (not just tap).\n");
    console_write("4. Type AaZz09 on the built-in keyboard, then press Enter.\n\n");
    }
    console_write(s->pointer_enabled?"Desktop trial ended; complete these checks to save.\n":
        "This captures reports only; the pointer will not move.\n");
    console_write("Enter saves the USB report and HALTS for a manual restart.\n\n");
    console_printf("Run: %s\nDevice found=%u ready=%u reports=%u\n",
        run,(uint64_t)s->found,(uint64_t)s->ready,s->reports);
    console_printf("Touch frames=%u max fingers=%u click frames=%u lifts=%u\n",
        s->contact_reports,(uint64_t)s->max_contacts,s->button_reports,s->lifts);
    console_printf("Malformed=%u transport errors=%u\nTyped: %s\n",s->malformed,s->errors,input);
    console_sync();
}
static void capture(const char *run,const char *release,bool desktop_io,bool policy) {
    measure_policy=policy;policy_options=0;
    measure_scroll=false; measure_io=desktop_io; io_stats=(struct latency_stats){0};
    char request_path[80],result_path[80],done_path[80],request[64]; unsigned n=0;
    path(request_path,run,".req"); path(result_path,run,".txt"); path(done_path,run,".done");
    append(request,&n,"SRVROS-TRACKPAD-V1 "); append(request,&n,run); append(request,&n,"\n");
    if (!workspace_active() || vfs_lookup(result_path) || vfs_lookup(done_path) || !file_equals(request_path,request,n)) {
        console_write("trackpad-test: request absent/consumed, report exists, or workspace unavailable\n"); return;
    }
    n=0; append(request,&n,"STARTED "); append(request,&n,run); append(request,&n,"\n");
    if (!exfat_write_file(request_path,(const uint8_t *)request,n) || !workspace_sync() ||
        !file_equals(request_path,request,n)) {
        console_write("trackpad-test: request consumption/flush FAILED\n"); return;
    }
    struct xhci_trackpad_capture snapshot;
    xhci_trackpad_reset_capture(); xhci_trackpad_snapshot(&snapshot);
    uint64_t before=snapshot.keyboard_reports,start=timer_monotonic_us(),dropped=keyboard_dropped_count();
    char input[32]={0},c; unsigned count=0;
    while (keyboard_scan_char(&c)) {} /* Discard keys left over from boot. */
    int64_t desktop_exit=-1;
    if (snapshot.pointer_enabled) {
        struct mouse_event stale;
        while (mouse_scan(&stale)) {}
        console_write("trackpad-test: starting desktop; Escape returns to capture checks\n");
        char args[64]; unsigned arglen=0;
        bool tune=air62_speed_trial(display_profile_is_air62_board(),&snapshot);
        measure_scroll=tune && snapshot.gestures_enabled;
        append(args,&arglen,regular_apps?"--apps-trace":measure_scroll && policy?"--air62-tap-test":measure_scroll?"--scroll-test":desktop_io?"--io-test ":policy?"--tap-typing-test":snapshot.gestures_enabled?"--gesture-test":"--trackpad-test");
        if (desktop_io) append(args,&arglen,run);
        if(desktop_io) latency_reset();
        unsigned previous_speed,previous_options;
        mouse_trackpad_get_settings(&previous_speed,&previous_options);
        if (tune && !regular_apps) mouse_trackpad_settings(4,SRV_POINTER_ACCELERATION |
            (policy ? SRV_POINTER_TAPS|SRV_POINTER_DISABLE_WHILE_TYPING : 0));
        mouse_trackpad_get_settings(&desktop_speed,&desktop_options);
        if (measure_scroll && policy && !regular_apps) xhci_set_vertical_study(true);
        if(light_trial) {
            panel=laptop_air62_brightness_start();
            if(power_trial) {
                if(sensor_trial) {
                    if(audio_trial && display_profile_is_air62_board()) {
                        gui_light_audio();
                        audio_init_air62(true);
                    } else if(range_trial) gui_light_range();
                    else if(keyboard_light_trial) gui_light_keyboard();
                    else gui_light_sensors();
                    thermal_init();
                    power_started=range_trial?smc_air62_range_init(true):keyboard_light_trial?smc_air62_light_init():smc_air62_sensors_init();
                } else {
                    gui_light_desktop(true);
                    power_started=smc_air62_battery_init();
                }
            } else gui_light_start();
        }
        desktop_exit=process_run_elf_args("/fat/bin/deskd",args)?0:-1;
        if(light_trial) {
            if(power_trial) {
                power_stopped=power_started && smc_quiesce();
                smc_battery_status(&power);
                smc_power_trace_read(&trace);
                if(sensor_trial) {
                    thermal_status(&temps);
                    smc_status(&fan);
                    sensor_end=timer_monotonic_us();
                }
            }
            if(audio_trial) {
                sound_stats=audio_trial_snapshot(&sound);
                if(sound.state==SRV_AUDIO_PLAYING || sound.pending)
                    (void)audio_request(SRV_AUDIO_STOP,0);
            }
            keys=gui_light_stop();
            if(panel.bound) {
                light=backlight_air62_finish();
                panel.released=laptop_air62_brightness_release();
            }
        }
        if (regular_apps) gui_pointer_initial(&desktop_speed,&desktop_options);
        else if (measure_scroll && policy) xhci_set_vertical_study(false);
        if (tune) mouse_trackpad_settings(previous_speed,previous_options);
        if(desktop_io) { latency_snapshot(&io_stats); latency_stop(); }
        while (keyboard_scan_char(&c)) {}
        xhci_trackpad_snapshot(&snapshot);
    }
    /* Compositor cleanup deliberately restores default options. This attended
     * policy trial owns console input next and must explicitly restore them. */
    if(policy && measure_scroll) policy_options=desktop_options;
    else if(policy) {
        mouse_trackpad_settings(3,SRV_POINTER_TAPS|SRV_POINTER_DISABLE_WHILE_TYPING);
        unsigned speed;mouse_trackpad_get_settings(&speed,&policy_options);
        console_write("trackpad-test: tap/typing console options=14\n");
    }
    /* Freeze v11 and Air6,2 scroll counts at desktop exit. The console
     * asks for more clicks and swipes, which must not satisfy that test. */
    uint64_t desktop_motion=snapshot.pointer_motion, desktop_edges=snapshot.pointer_buttons;
    uint64_t primary=snapshot.tap_primary,secondary=snapshot.tap_secondary;
    uint64_t presses=snapshot.secondary_presses,suppressed=snapshot.typing_suppressed;
    uint64_t commits=snapshot.vertical_commits,pending=snapshot.tap_pending_frames;
    uint64_t typing_two=snapshot.typing_two_frames;
    uint64_t desktop_held=snapshot.held_motion;
    uint64_t scroll=snapshot.scroll_events,positive=snapshot.scroll_positive,negative=snapshot.scroll_negative;
    if(light_trial) console_write("air62-light: desktop ended, saving automatically\n");
    else {
        screen(run,&snapshot,input);
        console_write("trackpad-test: ready for gestures\n");
    }
    uint64_t redraw=timer_ticks();
    while (!light_trial) {
        bool finish=false,changed=false;
        /* This screen owns input after the compositor exits. Discard pointer
         * events while observing driver counters, so a long manual check does
         * not fill the bounded desktop queue. */
        struct mouse_event ignored;
        for (unsigned i=0;i<64 && mouse_scan(&ignored);i++) {}
        for (unsigned i=0;i<32 && keyboard_scan_char(&c);i++) {
            if (c=='\n' || c=='\r') { finish=true; break; }
            if (c==27) { count=0; input[0]=0; changed=true; }
            else if ((c==8 || c==127) && count) { input[--count]=0; changed=true; }
            else if (c>=32 && c<=126 && count<sizeof(input)-1) { input[count++]=c; input[count]=0; changed=true; }
        }
        if (finish) break;
        if (changed || timer_ticks()-redraw>=(snapshot.gestures_enabled?10u:100u)) {
            xhci_trackpad_snapshot(&snapshot); screen(run,&snapshot,input); redraw=timer_ticks();
        }
        timer_wait_ticks(1);
    }
    xhci_trackpad_snapshot(&snapshot);
    dropped=keyboard_dropped_count()-dropped;
    if (measure_scroll) {
        if (measure_policy) {
            snapshot.vertical_commits=commits; snapshot.tap_pending_frames=pending;
            snapshot.typing_two_frames=typing_two;
            snapshot.tap_primary=primary; snapshot.tap_secondary=secondary;
            snapshot.secondary_presses=presses; snapshot.typing_suppressed=suppressed;
        }
        snapshot.scroll_events=scroll;
        snapshot.scroll_positive=positive;
        snapshot.scroll_negative=negative;
    }
    if (snapshot.pointer_enabled && (!snapshot.gestures_enabled || measure_scroll)) {
        snapshot.pointer_motion=desktop_motion;
        snapshot.pointer_buttons=desktop_edges;
        snapshot.held_motion=desktop_held;
    }
    build_report(run,release,&snapshot,input,before,dropped,timer_monotonic_us()-start,desktop_exit);
    if(policy && !measure_scroll) mouse_trackpad_settings(3,0);
    bool saved=!overflow && exfat_write_file(result_path,(const uint8_t *)report,used) &&
        workspace_sync() && file_equals(result_path,report,used);
    if (saved) {
        uint32_t crc=crc32((const uint8_t *)report,used);
        n=0; append(request,&n,"COMPLETE "); append(request,&n,run); append(request,&n," ");
        for (int i=7;i>=0;i--) request[n++]="0123456789abcdef"[(crc>>(i*4))&15];
        request[n++]='\n'; request[n]=0;
        saved=exfat_write_file(done_path,(const uint8_t *)request,n) && workspace_sync() && file_equals(done_path,request,n);
    }
    bool unmounted=workspace_unmount();
    console_clear();
    console_printf("trackpad-test: run=%s\n",run);
    bool keyboard=(light_trial?(keys.dim && keys.raise):equal(input,"AaZz09")) &&
        snapshot.keyboard_reports>before && !dropped;
    if(light_trial) {
        if(keyboard_light_trial)
            console_printf("Keyboard F5=%u F6=%u up=%u down=%u off command=%u errors=%u. Check keys are dark.\n",
                (uint64_t)keys.kbd_dim,(uint64_t)keys.kbd_raise,(uint64_t)trace.light_up,(uint64_t)trace.light_down,
                (uint64_t)trace.light_off,(uint64_t)trace.light_errors);
        console_printf("Backlight sampled=%u enabled=%u writes=%u restored=%u mappings released=%u\n",
            (uint64_t)panel.sampled,(uint64_t)panel.bound,(uint64_t)light.writes,(uint64_t)light.restored,(uint64_t)panel.released);
        console_printf("F1=%u F2=%u dimmed=%u brightened=%u\n",
            (uint64_t)keys.dim,(uint64_t)keys.raise,(uint64_t)keys.lowered,(uint64_t)keys.raised);
    }
    if(!light_trial) console_printf("Capture coverage: %s\nKeyboard: %s\n",coverage(&snapshot,keyboard)?"COMPLETE":"INCOMPLETE",keyboard?"PASS":"INCOMPLETE");
    console_printf("Reports=%u touches=%u max fingers=%u clicks=%u lifts=%u\n",snapshot.reports,
        snapshot.contact_reports,(uint64_t)snapshot.max_contacts,snapshot.button_reports,snapshot.lifts);
    console_printf("Malformed=%u errors=%u\n",snapshot.malformed,snapshot.errors);
    if (snapshot.pointer_enabled) console_printf("Desktop exit=%s motion events=%u button edges=%u cancels=%u\n",
        desktop_exit==0?"PASS":"FAIL",snapshot.pointer_motion,snapshot.pointer_buttons,snapshot.pointer_cancels);
    if (snapshot.pointer_enabled && !snapshot.gestures_enabled)
        console_printf("Desktop motion while pressed=%u\n",snapshot.held_motion);
    if (measure_scroll && measure_policy)
        console_printf("Desktop taps primary=%u secondary=%u secondary presses=%u typing filtered=%u\n",
            primary,secondary,presses,suppressed);
    if (measure_scroll)
        console_printf("Desktop vertical scroll events  positive=%u negative=%u\n",
            snapshot.scroll_positive,snapshot.scroll_negative);
    else if (snapshot.gestures_enabled) console_printf("Scroll events=%u typing-filter frames=%u broad-contact frames=%u\n",
        snapshot.scroll_events,snapshot.typing_suppressed,snapshot.palm_suppressed);
    console_printf("Report: %s\nUSB unmounted: %s\n",saved?result_path:"SAVE_FAILED",unmounted?"yes":"NO");
    if (desktop_io) console_write("USB workload: Ubuntu must verify its result, input counts and saved payload.\n");
    console_write("Host must verify the saved report; this is not gesture acceptance.\n");
}
void trackpad_test_boot(const char *cmdline) {
    char run[17],release[17];
    int active=option(cmdline,"srvros.trackpad-run=",run);
    if (!active) return;
    if (active<0 || option(cmdline,"srvros.trackpad-release=",release)!=1)
        console_write("trackpad-test: invalid run identity\n");
    else {
        char io_run[17]; int io=option(cmdline,"srvros.desktop-io=",io_run);
        if (io<0 || (io && !equal(run,io_run))) console_write("trackpad-test: invalid desktop I/O identity\n");
        else {
            char policy_run[17]; int policy=option(cmdline,"srvros.trackpad-policy=",policy_run);
            char apps_run[17]; int apps=option(cmdline,"srvros.trackpad-apps=",apps_run);
            regular_apps=apps==1;
            char light_run[17]; int brightness=option(cmdline,"srvros.trackpad-light=",light_run);
            light_trial=brightness==1;
            char power_run[17]; int battery=option(cmdline,"srvros.trackpad-power=",power_run);
            power_trial=battery==1;
            char sensor_run[17]; int sensors=option(cmdline,"srvros.trackpad-sensors=",sensor_run);
            sensor_trial=sensors==1;
            char keys_run[17]; int keyboard=option(cmdline,"srvros.trackpad-keys=",keys_run);
            keyboard_light_trial=keyboard==1;
            char range_run[17];int range=option(cmdline,"srvros.trackpad-range=",range_run);
            range_trial=range==1;
            char audio_run[17];int audio=option(cmdline,"srvros.trackpad-audio=",audio_run);
            audio_trial=audio==1;
            if(audio<0 || (audio && (range!=1 || !equal(run,audio_run))))
                console_write("trackpad-test: invalid audio trial identity\n");
            else if(range<0 || (range && (keyboard!=1 || !equal(run,range_run))))
                console_write("trackpad-test: invalid range trial identity\n");
            else if(keyboard<0 || (keyboard && (sensors!=1 || !equal(run,keys_run))))
                console_write("trackpad-test: invalid keyboard light trial identity\n");
            else if(sensors<0 || (sensors && (battery!=1 || !equal(run,sensor_run))))
                console_write("trackpad-test: invalid sensor trial identity\n");
            else if(battery<0 || (battery && (brightness!=1 || !equal(run,power_run))))
                console_write("trackpad-test: invalid battery trial identity\n");
            else if(brightness<0 || (brightness && (apps!=1 || !equal(run,light_run))))
                console_write("trackpad-test: invalid brightness trial identity\n");
            else if(apps<0 || (apps && (policy!=1 || !equal(run,apps_run) || !display_profile_is_air62_board())))
                console_write("trackpad-test: invalid regular desktop identity or board\n");
            else if(policy<0 || (policy && (io || !equal(run,policy_run))))
                console_write("trackpad-test: invalid tap/typing identity\n");
            else capture(run,release,io==1,policy==1);
        }
    }
    console_write("trackpad-test: HALTED - photograph if needed; restart manually\n");
    console_sync();
#ifndef SRVROS_TRACKPAD_TEST_HOST
    __asm__ volatile("cli" ::: "memory");
#endif
    halt_forever();
}
