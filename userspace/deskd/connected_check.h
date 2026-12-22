/* Private Air7,1 Home trial. Settings alone owns authentication. */
struct connected_check {
    uint64_t deadline,next,finish,generation,thermal,fan,first_frame,last_frame;
    unsigned samples,moves;
    bool started,panel,keyboard,audio,thermal_live,fan_live,battery_live,passed;
    int light,direction,expected_x,window;
};

static void connected_notice(struct session *s,const char *text) {
    snprintf(s->scene.notice,sizeof s->scene.notice,"%s",text);
    desk_damage_add(&s->damage,(struct desk_rect){0,s->damage.height-112,s->damage.width,36});
}

/* Exercise only the active compositor interfaces. Restore the panel within
 * one turn. Keyboard commands need separate worker turns and an off baseline.
 * On an early exit the ordinary display close still restores both lights. */
static void connected_devices(struct connected_check *c,struct session *s,uint64_t now) {
    struct srv_thermal_status cpu={0};
    struct srv_smc_status fan={0};
    struct srv_audio_status sound={0};
    if(!srv_thermal_status(&cpu) && cpu.version==SRV_THERMAL_VERSION &&
       cpu.state==SRV_THERMAL_ACTIVE && (cpu.flags&(SRV_THERMAL_CORE_VALID|SRV_THERMAL_PACKAGE_VALID)) &&
       cpu.samples && now>=cpu.sampled_us &&
       now-cpu.sampled_us<10000000) {
        if(!c->thermal)c->thermal=cpu.samples;
        c->thermal_live|=cpu.samples>c->thermal;
    }
    if(!srv_smc_status(&fan) && fan.version==SRV_SMC_VERSION && fan.state==SRV_SMC_ACTIVE &&
       (fan.flags&SRV_SMC_FAN_VALID) && fan.samples && now>=fan.sampled_us && now-fan.sampled_us<10000000) {
        if(!c->fan)c->fan=fan.samples;
        c->fan_live|=fan.samples>c->fan;
    }
    if(!s->battery_result && s->battery_status.state==SRV_BATTERY_ACTIVE &&
       (s->battery_status.flags&SRV_BATTERY_FRESH)) {
        uint64_t gen=s->battery_status.generation;
        if(!c->generation)c->generation=gen;
        c->battery_live|=gen>c->generation;
    }
    c->audio|=sound_query(&sound);
    if(!s->air71_range)return;
    if(!c->samples) {
        int old=gui_brightness(0);
        if(old>=5 && old<=100) {
            int changed=gui_brightness(old>95?SRV_LIGHT_DIM:SRV_LIGHT_RAISE);
            if(changed>=5 && changed<=100 && changed!=old) {
                int back=gui_brightness(old);
                c->panel=back==old && gui_brightness(0)==old;
            }
        }
        if(gui_brightness(SRV_LIGHT_KBD_QUERY)==-2 && gui_brightness(SRV_LIGHT_KBD_DIM)==0)
            c->light=1;
    } else if(c->light==1) {
        c->light=gui_brightness(SRV_LIGHT_KBD_QUERY)==0 &&
            gui_brightness(SRV_LIGHT_KBD_RAISE)==16?2:-1;
    } else if(c->light==2) {
        c->light=gui_brightness(SRV_LIGHT_KBD_QUERY)==16 &&
            gui_brightness(SRV_LIGHT_KBD_DIM)==0?3:-1;
    } else if(c->light==3) {
        c->keyboard=gui_brightness(SRV_LIGHT_KBD_QUERY)==0;
        c->light=4;
    }
}

static void connected_tick(struct connected_check *c,struct session *s,uint64_t now,
                           uint64_t frames,bool pointer_busy) {
    if(s->exiting || !c->deadline)return;
    if(c->finish) {
        if(now>=c->finish) {
            c->deadline=0;
            global_menu_action(s,GLOBAL_EXIT);
        }
        return;
    }
    if(!c->started && s->reconnect.phase==REJOIN_DONE && s->reconnect.pid>0) {
        c->started=true;
        c->first_frame=frames;
        c->deadline=now+240000000;
        connected_notice(s,"Testing Wi-Fi, battery, lights and sensors. Home will exit automatically.");
    }
    bool done=s->reconnect.phase==REJOIN_DONE && !s->reconnect.pid;
    if(done || now>=c->deadline) {
        c->passed=done && c->started && s->reconnect.passed && c->battery_live && c->thermal_live &&
            c->fan_live && c->audio && c->panel && c->keyboard && c->moves==120 &&
            frames>=c->first_frame+120 && !s->child_errors;
        desk_log("air71-auto: net=%u battery=%u cpu=%u fan=%u audio=%u panel=%u keyboard=%u moves=%u frames=%llu timeout=%u passed=%u\n",
            (unsigned)(done && s->reconnect.passed),(unsigned)c->battery_live,(unsigned)c->thermal_live,
            (unsigned)c->fan_live,(unsigned)c->audio,(unsigned)c->panel,(unsigned)c->keyboard,
            c->moves,(unsigned long long)(frames-c->first_frame),(unsigned)!done,(unsigned)c->passed);
        connected_notice(s,c->passed?"Checks passed. Returning to Ubuntu.":"Checks incomplete. Returning to Ubuntu.");
        c->finish=now+5000000;
        return;
    }
    if(now>=c->next) {
        c->next=now+1000000;
        if(c->started) {
            connected_devices(c,s,now);
            c->samples++;
        } else if(!s->scene.notice[0])
            connected_notice(s,"Connect to Wi-Fi on channel 161. Keep AC and USB attached. Automatic exit.");
    }
    /* One step per rendered frame, out and back. Stop moving if the
     * operator takes over the window. Never synthesize pointer input. */
    if(!c->started || pointer_busy || c->moves>=120 || frames==c->last_frame)return;
    for(int i=0;i<session_capacity(s);i++) {
        struct desktop_window *w=desktop_window_at(&s->scene,i);
        if(!w->visible || w->minimized || w->maximized || !w->pixels || w->application!=DESK_APP_SETTINGS)continue;
        if(!c->moves) {
            c->window=i;
            c->expected_x=w->frame.x;
            c->direction=w->frame.x+120+w->frame.w<=s->damage.width?1:-1;
            if(c->direction<0 && w->frame.x<120)return;
        }
        if(c->window!=i || w->frame.x!=c->expected_x)return;
        int dx=c->direction*(c->moves<60?2:-2);
        if(w->frame.x+dx<0 || w->frame.x+dx+w->frame.w>s->damage.width)return;
        damage_window(s,i);
        w->frame.x+=dx;
        damage_window(s,i);
        c->expected_x=w->frame.x;
        c->last_frame=frames;
        c->moves++;
        break;
    }
}
