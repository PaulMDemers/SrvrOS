#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <srvros/sys.h>
#include <srvros/audio_abi.h>
#include <srvros/brightness_keys.h>

struct desk_rect { int x,y,w,h; };
struct desktop_window { bool visible,minimized,maximized,pixels; int application; struct desk_rect frame; };
struct session {
    struct { int width,height; } damage;
    struct { char notice[96]; struct desktop_window w; } scene;
    struct { int phase,pid,passed; } reconnect;
    struct srv_battery_status battery_status;
    int exiting,child_errors,battery_result,air71_range;
};
enum { REJOIN_DONE=1, DESK_APP_SETTINGS, GLOBAL_EXIT };
static int panel,light,exits,logged;
static uint64_t clock_us;
static bool stale;
long srv_thermal_status(struct srv_thermal_status *s) {
    s->version=SRV_THERMAL_VERSION;s->state=SRV_THERMAL_ACTIVE;
    s->samples=clock_us;s->sampled_us=clock_us;
    s->flags=SRV_THERMAL_CORE_VALID;
    return 0;
}
long srv_smc_status(struct srv_smc_status *s) {
    s->version=SRV_SMC_VERSION;s->state=SRV_SMC_ACTIVE;
    s->samples=stale?1:clock_us;s->sampled_us=clock_us;s->flags=SRV_SMC_FAN_VALID;
    return 0;
}
static int gui_brightness(unsigned cmd) {
    if(cmd==SRV_LIGHT_KBD_QUERY)return light;
    if(cmd==SRV_LIGHT_KBD_DIM)return light=0;
    if(cmd==SRV_LIGHT_KBD_RAISE){assert(!light);return light=16;}
    if(cmd==SRV_LIGHT_RAISE)return panel+=5;
    if(cmd==SRV_LIGHT_DIM)return panel-=5;
    if(cmd){assert(cmd<=100);panel=cmd;}
    return panel;
}
static bool sound_query(struct srv_audio_status *a) { (void)a;return true; }
static void global_menu_action(struct session *s,int action) {
    assert(action==GLOBAL_EXIT && !exits);exits++;s->exiting=1;
}
#define desk_log(...) (++logged)
#define desk_damage_add(...) ((void)0)
#define damage_window(...) ((void)0)
#define session_capacity(s) 1
#define desktop_window_at(scene,i) (&(scene)->w)
#include "../userspace/deskd/connected_check.h"

int main(void) {
    for(int mode=0;mode<8;mode++) {
        int start=mode?100:40;
        panel=start;light=-2;exits=logged=0;stale=mode==2;
        struct session s={.damage={1366,768},.air71_range=1,
            .scene.w={.visible=true,.pixels=true,.application=DESK_APP_SETTINGS,.frame={40,80,640,400}},
            .battery_status={.state=SRV_BATTERY_ACTIVE,.flags=SRV_BATTERY_FRESH}};
        struct connected_check c={.deadline=240000000};
        for(int i=1;i<=252;i++) {
            clock_us=i*1000000ull;
            if(i==2 && mode!=3)s.reconnect.phase=s.reconnect.pid=1;
            if(i==125 && mode!=4){s.reconnect.pid=0;s.reconnect.passed=mode!=5;}
            if(mode!=6)s.battery_status.generation++;
            connected_tick(&c,&s,clock_us,i,mode==7);
            assert(panel==start);
            if(i<130)assert(!exits);
        }
        assert(exits==1 && logged==1 && c.passed==(mode<2));
        assert(s.scene.w.frame.x==40 && light==(mode==3?-2:0));
    }
    puts("PASS combined Home success, sensor stall, timeout, failed client, stale battery and busy pointer");
}
