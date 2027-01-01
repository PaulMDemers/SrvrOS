#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdlib.h>
#include <stdint.h>
long srv_futex_wake(uint32_t *word,uint64_t count) { (void)word;(void)count;return 0; }
static void *test_registry_alloc(size_t bytes);
static void test_registry_free(void *p,size_t bytes);
#define DESKD_STORAGE_ALLOC test_registry_alloc
#define DESKD_STORAGE_FREE test_registry_free
#define main desktop_guest_main
#include "../userspace/deskd/deskd.c"
#undef main
long srv_session_scope(unsigned operation,uint64_t token,void *payload) {
    assert(operation==SRV_SCOPE_DESKTOP_OTHERS && !token && !payload);return 0;
}

long srv_write(int fd,const void *p,size_t n){(void)fd;(void)p;(void)n;assert(!"unexpected owner IPC");return -1;}
long srv_read(int fd,void *p,size_t n){(void)fd;(void)p;(void)n;assert(!"unexpected owner IPC");return -1;}
long srv_poll(struct srv_pollfd *p,size_t n,int64_t timeout){(void)p;(void)n;(void)timeout;assert(!"unexpected owner IPC");return -1;}

/* This scene fixture never starts a persistence helper. Final-save helper
 * restart and retirement are exercised by test_preferences_finish.c. */
int desk_file_job_init(struct desk_file_job *job) {(void)job;assert(!"unexpected file helper start");return -1;}
void desk_file_job_close(struct desk_file_job *job) {(void)job;assert(!"unexpected file helper close");}

static unsigned wallpaper_checks,wallpaper_deletes;
static int wallpaper_completed;
int desk_image_job_wallpaper_change(struct desk_image_job *job,const char *home,uint64_t tick,
    enum desk_image_operation operation,unsigned wallpaper,struct desk_wallpaper_file file) {
    (void)tick;
    assert(!strcmp(home,DESK_RAM_HOME) && wallpaper==DESK_WALLPAPER_CUSTOM_FIRST && file.inode==7);
    if(operation==DESK_IMAGE_CHECK_WALLPAPER) wallpaper_checks++;
    else { assert(operation==DESK_IMAGE_REMOVE_WALLPAPER);wallpaper_deletes++; }
    job->busy=1;return 0;
}
int desk_image_job_poll(struct desk_image_job *job,uint64_t tick) {
    (void)tick;
    if(!job->busy || !wallpaper_completed) return 0;
    job->busy=0;wallpaper_completed=0;return 1;
}
static void wallpaper_removal_order(void) {
    static struct session s;
    s.home=DESK_RAM_HOME;s.scene.apps=1;s.scene.focus=0;
    s.scene.windows[0].application=s.scene.windows[1].application=DESK_APP_SETTINGS;
    s.clients[0].pid=41;s.clients[0].identity=1;s.clients[1].pid=42;s.clients[1].identity=2;
    s.preferences.value=desk_preferences_default();s.preferences.value.wallpaper=DESK_WALLPAPER_SAND;
    s.preferences.value.image_wallpaper=DESK_WALLPAPER_CUSTOM_FIRST;
    s.preferences.writable=1;s.preferences.status=DESK_PREF_SAVED;
    struct desk_packet p=desk_packet_new(DESK_WALLPAPER_REMOVE);p.serial=12;p.value=DESK_WALLPAPER_CUSTOM_FIRST;
    const struct desk_wallpaper_file file={7,600,30,12};memcpy(p.text,&file,sizeof(file));
    wallpaper_removal_start(&s,0,&p,1);
    assert(wallpaper_checks==1 && s.wallpaper_removal.phase==WALLPAPER_REMOVAL_CHECK);
    wallpaper_completed=1;wallpaper_removal_tick(&s,2);
    assert(s.wallpaper_removal.phase==WALLPAPER_REMOVAL_SAVE && !s.preferences.value.image_wallpaper);
    assert(s.preferences.value.wallpaper==DESK_WALLPAPER_SAND && s.preferences.dirty && !wallpaper_deletes);
    wallpaper_removal_tick(&s,3);assert(!wallpaper_deletes);
    s.preferences.writable=0;wallpaper_removal_tick(&s,4);
    assert(s.clients[0].wallpaper_reply_status==DESK_WALLPAPER_SAVE_FAILED && !s.clients[0].wallpaper_invalidated);
    assert(s.preferences.value.image_wallpaper==DESK_WALLPAPER_CUSTOM_FIRST && !wallpaper_deletes);
    s.clients[0].wallpaper_reply_serial=0;s.preferences.writable=1;s.preferences.status=DESK_PREF_SAVED;
    wallpaper_removal_start(&s,0,&p,5);
    wallpaper_completed=1;wallpaper_removal_tick(&s,6);assert(!wallpaper_deletes);
    s.preferences.status=DESK_PREF_SAVED;s.preferences.dirty=0;wallpaper_removal_tick(&s,7);
    assert(wallpaper_deletes==1 && s.wallpaper_removal.phase==WALLPAPER_REMOVAL_DELETE);
    wallpaper_completed=1;wallpaper_removal_tick(&s,8);
    assert(!s.wallpaper_removal.phase && s.clients[0].wallpaper_reply_serial==12 &&
           s.clients[0].wallpaper_reply_status==DESK_WALLPAPER_REMOVED && s.clients[0].wallpaper_invalidated==1 &&
           !s.clients[1].wallpaper_reply_serial && s.clients[1].wallpaper_invalidated==1);
    puts("desktop-wallpaper: PASS preference write ordering, save failure retention and gallery invalidation");
}

static unsigned capture_closes,capture_reap_pending;
static unsigned scaled_capture_probe,scaled_capture_snapshots;
int desk_capture_job_snapshot(struct desk_capture_job *j,const uint32_t *pixels,uint32_t width,uint32_t height) {
    assert(scaled_capture_probe && pixels && width==2 && height==2 && j->pixels);
    for(unsigned n=0;n<4;n++)assert(pixels[n]==0x203040);
    memcpy(j->pixels,pixels,16);j->snapshotted=1;scaled_capture_snapshots++;return 0;
}
int desk_capture_job_poll_transfer(struct desk_capture_job *j) {(void)j;assert(!"unexpected UI capture transfer");return -1;}
int desk_capture_job_start(struct desk_capture_job *j,const uint32_t *pixels,uint32_t width,uint32_t height,const char *path) {
    (void)j;(void)pixels;(void)width;(void)height;(void)path;assert(!"unexpected synchronous capture start");return -1;
}

int desk_capture_job_trace(struct desk_capture_job *j,int enabled) {j->transfer.enabled=!!enabled;return 0;}
int desk_capture_job_prepare(struct desk_capture_job *j,uint32_t width,uint32_t height,const char *path) {
    (void)j;(void)width;(void)height;(void)path;assert(!"unexpected capture preparation");return -1;
}
void desk_capture_job_close(struct desk_capture_job *j) {
    capture_closes++;assert(j->pixels && j->reader==10 && j->writer==11);
    j->pixels=NULL;j->reader=j->writer=-1;j->busy=0;j->retiring_pid=j->pid;j->pid=0;
    j->cleanup_us=660000;j->close_us=650000;j->unmap_us=10000;
}
int desk_capture_job_poll(struct desk_capture_job *j) {assert(!j->busy);if(!capture_reap_pending)j->retiring_pid=0;return 0;}
static void capture_cleanup_ownership(void) {
    struct lifecycle_worker w={0};struct desk_capture_job j={.pid=42,.reader=10,.writer=11,.busy=1,.pixels=(void *)1};
    j.request.id=9;j.response.status=DESK_CAPTURE_OK;j.finished_us=100;
    capture_closes=0;capture_reap_pending=1;
    assert(life_capture_submit(&w,&j,1));assert(j.busy && !j.pixels && j.reader==-1 && !capture_closes);
    assert(!life_capture_submit(&w,&j,-1) && !life_capture_take(&w,&j));
    life_capture_work(&w);assert(capture_closes==1 && j.busy && !life_capture_take(&w,&j));
    life_capture_work(&w);assert(capture_closes==1 && life_state(&w.capture.state)==LIFE_QUEUED);
    capture_reap_pending=0;life_capture_work(&w);assert(life_capture_take(&w,&j)==1);
    assert(!j.busy && !j.retiring_pid && j.request.id==9 && j.finished_us==100 && j.cleanup_us>=660000);
    assert(!life_capture_take(&w,&j) && life_state(&w.capture.state)==LIFE_IDLE);
    j=(struct desk_capture_job){.pid=43,.reader=10,.writer=11,.busy=1,.pixels=(void *)1};
    capture_reap_pending=1;assert(life_capture_submit(&w,&j,-1));
    life_capture_work(&w);assert(j.busy && !life_capture_take(&w,&j));
    capture_reap_pending=0;life_capture_work(&w);assert(life_capture_take(&w,&j)==-1);
    assert(!j.busy && !j.retiring_pid && capture_closes==2);
}
static unsigned registry_calls,registry_fail_at,registry_live;
static size_t registry_live_bytes;
static void *test_registry_alloc(size_t bytes) {
    if(++registry_calls==registry_fail_at)return NULL;
    void *p=malloc(bytes);assert(p);registry_live++;registry_live_bytes+=bytes;return p;
}
static void test_registry_free(void *p,size_t bytes) {
    assert(registry_live && registry_live_bytes>=bytes);registry_live--;registry_live_bytes-=bytes;free(p);
}
static struct srv_wifi_snapshot wifi_mock;
long srv_net_status_info(struct srv_net_status_info *out) {
    *out=(struct srv_net_status_info){.abi_version=SRV_NET_ABI_VERSION,.struct_size=sizeof(*out)};
    return 0;
}
long srv_wifi_snapshot(uint64_t owner,struct srv_wifi_snapshot *out) {
    assert(!owner);
    *out=wifi_mock;
    return 0;
}
/* Only the dedicated radio trial may request a connection change.
 * Ordinary session and startup tests must never send either command. */
long srv_wifi_connect(const struct srv_wifi_select *request) {
    (void)request;
    assert(!"unexpected Wi-Fi connect");
    return SRV_WIFI_INVALID;
}
long srv_wifi_disconnect(const struct srv_wifi_select *request) {
    (void)request;
    assert(!"unexpected Wi-Fi disconnect");
    return SRV_WIFI_INVALID;
}
static struct srv_battery_status battery_mock;
static int battery_mock_error;
long srv_battery_status(struct srv_battery_status *out) { *out=battery_mock;return battery_mock_error; }
static unsigned audio_calls;
static struct srv_audio_status *audio_mock;
int gui_audio(unsigned op,unsigned value,struct srv_audio_status *out) {
    if(op) audio_calls++;
    if(audio_mock) {
        if(op==SRV_AUDIO_VOLUME)audio_mock->volume=value;
        if(op==SRV_AUDIO_OUTPUT)audio_mock->output=value;
        *out=*audio_mock;
    } else *out=(struct srv_audio_status){.version=SRV_AUDIO_VERSION,.state=SRV_AUDIO_READY,.volume=25};
    return 0;
}
static void sound_menu_controls(void) {
    struct srv_audio_status audio={.version=SRV_AUDIO_VERSION,.state=SRV_AUDIO_READY,.volume=25,
        .capabilities=SRV_AUDIO_CAP_HEADPHONES|SRV_AUDIO_CAP_JACK_SENSE};
    struct session s={.scene={.focus=-1,.apps=1,.sound_visible=1}};
    audio_mock=&audio;
    desk_damage_init(&s.damage,640,480);desk_menu_init(&s.scene.menu);desk_popup_init(&s.scene.context);
    strcpy(s.scene.clock,"8:30 PM UTC");
    global_menu_rebuild(&s);
    struct desk_rect sound=desktop_sound_rect(s.damage.width,s.scene.clock);
    assert(s.scene.menu.bar.x+s.scene.menu.bar.w<=sound.x);
    assert(global_click(&s,sound.x+5,10) && s.scene.context.opened);
    assert(!strcmp(s.scene.context.items[0].label,"Volume 25%"));
    assert(s.scene.context.items[6].flags&DESK_MENU_DISABLED);
    struct desk_rect row=desk_popup_row(&s.scene.context,2);
    struct desk_widget_event e={.type=DESK_WIDGET_POINTER,.x=row.x+8,.y=row.y+8,.down=1,.pressed=1};
    desktop_context_result(&s,desk_popup_pointer(&s.scene.context,e));
    e.down=e.pressed=0;
    desktop_context_result(&s,desk_popup_pointer(&s.scene.context,e));
    assert(audio.volume==35 && !s.scene.context.opened);
    global_menu_action(&s,GLOBAL_SOUND_MUTE);assert(audio.volume==0);
    global_menu_action(&s,GLOBAL_SOUND_MUTE);assert(audio.volume==35);
    global_menu_action(&s,GLOBAL_SOUND_HEADPHONES);assert(audio.output==SRV_AUDIO_SPEAKERS);
    audio.headphone_present=1;
    global_menu_action(&s,GLOBAL_SOUND_HEADPHONES);assert(audio.output==SRV_AUDIO_HEADPHONES);
    audio.capabilities|=SRV_AUDIO_CAP_PCM_BUSY;
    global_menu_action(&s,GLOBAL_SOUND_MUTE);assert(audio.volume==35);
    global_menu_action(&s,GLOBAL_SOUND);assert(s.scene.context.opened && (s.scene.context.items[2].flags&DESK_MENU_DISABLED));
    audio_mock=NULL;audio_calls=0;
    puts("desktop-sound: PASS top-bar placement, pointer dispatch, reversible mute and route availability");
}
static unsigned brightness_calls;
int gui_brightness(unsigned percent) { brightness_calls++;return percent?(int)percent:14; }
static unsigned pointer_options;
int gui_pointer_config(unsigned speed,unsigned options) { (void)speed;pointer_options=options;return 0; }
static struct gfx_info fake_display_info;
static unsigned fake_mode_calls;
static const struct gfx_mode fake_display_modes[]={
    {.width=1600,.height=1200}, {.width=1280,.height=960}
};
int gfx_mode_count(void) { return (int)(sizeof(fake_display_modes)/sizeof(fake_display_modes[0])); }
int gfx_mode_get(uint64_t index,struct gfx_mode *out) {
    if(index>=(uint64_t)gfx_mode_count())return -1;
    *out=fake_display_modes[index];return 0;
}
int gfx_mode_set(uint64_t index) {
    if(index>=(uint64_t)gfx_mode_count() || !(fake_display_info.flags&GFX_FLAG_MODE_SET))return -1;
    fake_mode_calls++;fake_display_info.width=fake_display_modes[index].width;fake_display_info.height=fake_display_modes[index].height;
    fake_display_info.pitch=fake_display_info.width*4;return 0;
}
int gfx_info(struct gfx_info *out) { *out=fake_display_info;return 0; }
static uint64_t now=1;
static int slow_console_probe;
static unsigned slow_console_calls;
static int capture_loop_log;
static char captured_loop_log[8192];
void srv_puts(const char *text) {
    if(slow_console_probe){slow_console_calls++;now+=60;return;}
    if(capture_loop_log) {
        assert(strlen(text)<1024);
        if(!strncmp(text,"desktop-loop-worst:",19))captured_loop_log[0]=0;
        assert(strlen(captured_loop_log)+strlen(text)<sizeof(captured_loop_log));strcat(captured_loop_log,text);
    }
    else fputs(text,stdout);
}
static void wifi_input_edges(void) {
    struct srv_wifi_snapshot status={.owner=1,.count=1,.flags=SRV_WIFI_CONNECTED};
    assert(!strcmp(wifi_label(&status),"Wi-Fi linked"));
    status.row[0].link=SRV_WIFI_LINK_QUIET;
    assert(!strcmp(wifi_label(&status),"Checking…"));
    status.flags=SRV_WIFI_SCANNING;
    assert(!strcmp(wifi_label(&status),"Scanning…"));
    struct desk_rect w=desktop_wifi_rect(1440,"12:34");
    assert(w.x+w.w<desktop_sound_rect(1440,"12:34").x);
    static struct lifecycle_worker jobs;
    static struct session menu;
    menu.worker=&jobs;menu.scene.apps=1;menu.scene.focus=-1;
    desk_damage_init(&menu.damage,1440,900);desk_menu_init(&menu.scene.menu);
    strcpy(menu.scene.clock,"12:34");
    wifi_mock=(struct srv_wifi_snapshot){.owner=1,.count=1,.flags=SRV_WIFI_CONNECTED};
    wifi_update(&menu);
    assert(!strcmp(menu.scene.wifi,"Wi-Fi linked"));
    global_menu_rebuild(&menu);
    assert(menu.scene.menu.bar.x+menu.scene.menu.bar.w<=w.x);
    assert(global_click(&menu,w.x+8,17) && menu.launch_requests==1);
    assert(jobs.launch[0].application==DESK_APP_SETTINGS && !strcmp(jobs.launch[0].path,"--wifi"));
    wifi_mock=(struct srv_wifi_snapshot){0};
    wifi_update(&menu);
    assert(!*menu.scene.wifi);
    static struct session s;
    s.scene.windows[0].application=DESK_APP_SETTINGS;
    s.scene.windows[1].application=DESK_APP_NETWORK;
    struct desk_packet p=desk_packet_new(DESK_POINTER);
    p.x=12345;p.y=56789;
    capture_loop_log=1;captured_loop_log[0]=0;
    wifi_input_delivered(&s,0,&p);
    s.wifi_input_budget=3;
    wifi_input_delivered(&s,1,&p);
    p.type=DESK_KEY;wifi_input_delivered(&s,0,&p);
    p.type=DESK_POINTER;p.value=DESK_POINTER_HOVER;wifi_input_delivered(&s,0,&p);
    p.value=DESK_POINTER_LEFT;wifi_input_delivered(&s,0,&p);
    assert(!captured_loop_log[0] && s.wifi_input_budget==3);
    p.value|=DESK_POINTER_PRESS;wifi_input_delivered(&s,0,&p);
    p.value=0;wifi_input_delivered(&s,0,&p);
    p.value=DESK_POINTER_CANCEL;wifi_input_delivered(&s,0,&p);
    assert(!s.wifi_input_budget && strstr(captured_loop_log,"edge=down") &&
           strstr(captured_loop_log,"edge=up") && strstr(captured_loop_log,"edge=cancel"));
    assert(!strstr(captured_loop_log,"12345") && !strstr(captured_loop_log,"56789"));
    capture_loop_log=0;captured_loop_log[0]=0;
}
static int alive=1,queue_full,copy_failure,allocations,frees,killed,sends,reaped,alloc_fail;
static unsigned kill_delay;
static int terminal_snapshot,defer_reap;static unsigned worker_reaps;
static uint64_t waited_status;
long srv_proc_list(uint64_t index,struct srv_process_info *info) {
    if(!terminal_snapshot || index)return 0;
    *info=(struct srv_process_info){.pid=42,.parent_pid=4};strcpy(info->state,"exited");return 1;
}
static uint32_t sent[128],sent_values[128];
static uint64_t sent_serials[128],sent_windows[128];
static int send_allow=-1;
static long execute_result=-1;
static char executed_path[160],executed_role[32],executed_argument[160];
static struct desk_file_identity launched_identity;
static uint64_t launch_device=19;
long srv_stat(const char *path,struct srv_stat *st) {
    assert(*path=='/');*st=(struct srv_stat){.device=launch_device,.inode=57};return 0;
}
long srv_exec(const struct srv_exec_request *request) {
    launched_identity=(struct desk_file_identity){0};
    if(request->envp)for(unsigned i=0;request->envp[i];i++)
        if(!strncmp(request->envp[i],DESK_DOCUMENT_ID_ENV "=",sizeof(DESK_DOCUMENT_ID_ENV)))
            assert(!desk_identity_parse(request->envp[i]+sizeof(DESK_DOCUMENT_ID_ENV),&launched_identity));
    snprintf(executed_path,sizeof(executed_path),"%s",request->path);
    snprintf(executed_role,sizeof(executed_role),"%s",request->argv[1]);
    snprintf(executed_argument,sizeof(executed_argument),"%s",request->argv[2]);return execute_result;
}
static long eligible_bytes=-1;
static unsigned pressure_queries;
long srv_user_memory_available(void) { ++pressure_queries;return eligible_bytes; }
long srv_ticks(void) { return (long)now; }
long srv_monotonic_us(void) { return (long)(now*10000); }
long srv_getpid(void) { return 4; }
long srv_realtime_us(void) { return 1792326896000000L; }
int desk_process_alive(uint64_t pid) { return pid==42 && alive; }
long srv_kill(int64_t pid) { assert(pid==42); alive=0; killed++; now+=kill_delay; return 0; }
long srv_wait(uint64_t pid,uint64_t *status,uint64_t flags) {
    if(defer_reap) {
        if(flags&SRV_WAIT_NOHANG)return 0;
        assert(terminal_snapshot && pid==42);worker_reaps++;*status=0;return 42;
    }
    *status=waited_status;return !alive?(reaped?-1:(long)pid):0;
}
static void pro112_wifi_startup(void) {
    static struct lifecycle_worker jobs;
    static struct session s;
    s.worker=&jobs;s.pro112_home=true;s.scene.apps=1;s.scene.focus=-1;
    desk_damage_init(&s.damage,1440,900);desk_menu_init(&s.scene.menu);
    strcpy(s.scene.clock,"12:34");
    struct desk_rect w=desktop_wifi_rect(1440,s.scene.clock);
    wifi_mock=(struct srv_wifi_snapshot){.owner=1,.adapter="Broadcom BCM4360",.flags=SRV_WIFI_SCANNING};
    wifi_update(&s);
    assert(global_click(&s,w.x+8,17) && global_click(&s,w.x+8,17));
    assert(s.wifi_requested && !s.launch_requests && !strcmp(s.scene.wifi,"Opening…"));
    s.retina_wifi=s.retina_wifi_prompt=true;
    wifi_update(&s);
    wifi_mock.flags=SRV_WIFI_READY|SRV_WIFI_PROFILES|SRV_WIFI_CONNECTING;
    wifi_update(&s);
    assert(!s.launch_requests && !s.pro112_ready && s.retina_wifi_prompt);
    wifi_mock.flags=SRV_WIFI_READY|SRV_WIFI_PROFILES|SRV_WIFI_CONNECTED;
    s.gateway_started=true;s.gateway_pid=42;
    alive=1;
    wifi_update(&s);
    assert(!s.launch_requests && !s.pro112_ready && !s.retina_wifi_prompt);
    alive=0;
    wifi_update(&s);
    assert(!s.gateway_pid && s.launch_requests==1 && s.pro112_ready && !s.wifi_requested);
    assert(jobs.launch[0].application==DESK_APP_SETTINGS && !strcmp(jobs.launch[0].path,"--wifi"));
    assert(global_click(&s,w.x+8,17));
    wifi_update(&s);
    assert(s.launch_requests==1);
    wifi_mock.flags=SRV_WIFI_DISCONNECTING;
    wifi_update(&s);
    assert(s.pro112_ready); /* Keep polling during the lid disconnect. */
    life_publish(&jobs.launch[0].state,LIFE_IDLE);
    s.retina_wifi_prompt=true;
    wifi_mock.flags=SRV_WIFI_READY|SRV_WIFI_PROFILES|SRV_WIFI_FAILED;
    assert(global_click(&s,w.x+8,17));
    wifi_update(&s);
    assert(s.launch_requests==2 && !s.wifi_requested && !s.retina_wifi_prompt);
    alive=1;
    wifi_mock=(struct srv_wifi_snapshot){0};
    puts("PASS Pro11,2 early Wi-Fi click, autojoin, gateway and single Settings launch");
}
static void asynchronous_client_termination(void) {
    struct lifecycle_worker w={0};struct session s={.worker=&w};
    alive=1;now=602;kill_delay=250;int before=killed;
    s.scene.focus=-1;s.clients[0]=(struct client){.pid=42,.awaiting=1,.progress=1};
    service(&s);assert(killed==before && alive && now==602 && s.clients[0].pid==42);
    for(unsigned n=0;n<100;n++)service(&s);
    assert(now==602 && killed==before && life_terminate_pending(&w,42));
    life_work(&w);assert(now==852 && killed==before+1 && !alive);
    assert(s.clients[0].pid==42 && w.terminate[0].elapsed==2500000);
    service(&s);assert(!s.clients[0].pid && !life_terminate_pending(&w,42));
    service(&s);assert(killed==before+1);
    /* Full/stopped queues keep live UI clients for retry; no direct kill. */
    alive=1;now=1000;s.clients[0]=(struct client){.pid=42,.awaiting=1,.progress=1};
    for(unsigned n=0;n<LIFE_TERMINATE_SLOTS;n++)assert(life_terminate_submit(&w,500+n));
    service(&s);assert(killed==before+1 && alive && s.clients[0].pid==42);
    life_publish(&w.terminate[0].state,LIFE_IDLE);service(&s);
    assert(life_terminate_pending(&w,42) && killed==before+1);
    w=(struct lifecycle_worker){.stop=1};service(&s);
    assert(alive && s.clients[0].pid==42 && killed==before+1);
    kill_delay=0;
    puts("desktop-termination: PASS blocked syscall outside UI, duplicate/full/stopped queues, delayed client retirement");
}
static void asynchronous_child_reap(void) {
    struct lifecycle_worker w={0};struct session s={.worker=&w};s.children[0]=42;
    terminal_snapshot=defer_reap=1;alive=0;worker_reaps=0;
    service(&s);assert(s.children[0]==42 && life_reap_pending(&w,42) && !worker_reaps);
    service(&s);assert(s.children[0]==42 && !s.child_reaped);
    life_work(&w);assert(worker_reaps==1 && s.children[0]==42);
    service(&s);assert(!s.children[0] && s.child_reaped==1 && !s.child_errors);
    service(&s);assert(worker_reaps==1 && !life_reap_pending(&w,42));
    terminal_snapshot=defer_reap=0;
    int saved_reaped=reaped;
    reaped=0;waited_status=WAYLAND_STARTUP_NOMEM;
    s.children[0]=42;s.child_editor[0]=2;
    service(&s);
    assert(!s.children[0] && !s.child_errors && s.launch_refused==1);
    assert(strstr(s.scene.notice,"Qt Editor") && strstr(s.scene.notice,"Not enough memory"));
    s.children[0]=42;s.child_last_window[0]=1;
    service(&s);
    assert(!s.children[0] && s.child_errors==1 && s.launch_refused==1);
    s.children[0]=42;s.child_editor[0]=0;
    service(&s);
    assert(!s.children[0] && s.child_errors==2 && s.launch_refused==1);
    reaped=saved_reaped;waited_status=0;alive=1;
    puts("desktop-child-reap: PASS deferred NOHANG, retained PID, worker-owned blocking wait and one result consumption");
}
uint32_t *desk_pixels_alloc(uint32_t w,uint32_t h) { if(alloc_fail && allocations==alloc_fail) return NULL; allocations++; return malloc((size_t)w*h*4); }
void desk_pixels_free(uint32_t *p,uint32_t w,uint32_t h) {
    (void)w; (void)h; if (p) { frees++; free(p); }
}
struct desk_packet desk_packet_new(uint32_t type) {
    return (struct desk_packet){.window=DESK_DEFAULT_WINDOW,.type=type,.version=DESK_PROTOCOL_VERSION,.size=sizeof(struct desk_packet)};
}
static unsigned view_count;
static struct desk_output_view delivered_view;
int desk_send(uint64_t target,const struct desk_packet *p) {
    assert(target==42);
    if (queue_full || !send_allow) return -1;
    if(send_allow>0) send_allow--;
    if(p->type==DESK_OUTPUT_VIEW) {
        memcpy(&delivered_view,p->text,sizeof(delivered_view));
        view_count++;
    }
    assert(sends<128);sent_windows[sends]=p->window;sent_serials[sends]=p->serial;sent_values[sends]=p->value;sent[sends++]=p->type; return 0;
}
static unsigned patch_scale,patch_value;
int gui_surface_copy(uint64_t id,uint64_t x,uint64_t y,uint64_t w,uint64_t h,uint32_t *p,uint64_t stride) {
    assert(id==7 && stride==w);
    if(patch_scale) {
        assert(x==3*patch_scale && y==4*patch_scale && w==5*patch_scale && h==6*patch_scale);
        for(uint64_t i=0;i<w*h;i++) {
            p[i]=patch_value;
            if(copy_failure && i==w*h/2)return -1;
        }
        return 0;
    }
    assert(!x && !y);
    for (uint64_t i=0;i<w*h/2;i++) p[i]=0x123456;
    if (copy_failure) return -1;
    for (uint64_t i=w*h/2;i<w*h;i++) p[i]=0x123456;
    return 0;
}
static void profile_transfer_diagnostic_launch(void) {
    struct session s={.home=DESK_RAM_HOME,.profile_transfer_stop="identity"};
    assert(srv_profile_session_init(&s.profile,s.home,NULL));execute_result=42;
    assert(profile_transfer_stop_valid("export-partial") && profile_transfer_stop_valid("commit-ready") && profile_transfer_stop_valid("published"));
    assert(!profile_transfer_stop_valid(NULL) && !profile_transfer_stop_valid("") && !profile_transfer_stop_valid("anything"));
    spawn_app(&s,DESK_APP_PROFILES,"");
    assert(s.children[0]==42 && !strcmp(executed_role,"profiles") && !strcmp(executed_argument,"--stop-after=identity"));
    s.children[0]=0;spawn_app(&s,DESK_APP_TEXT,"");assert(!executed_argument[0]);
    s.children[0]=0;s.profile_transfer_stop=NULL;spawn_app(&s,DESK_APP_PROFILES,"");assert(!executed_argument[0]);
    s.children[0]=0;s.profile_transfer_stop="invalid";spawn_app(&s,DESK_APP_PROFILES,"");assert(!executed_argument[0]);
    s.children[0]=0;s.profile_transfer_stop="identity";spawn_app(&s,DESK_APP_PROFILES,"explicit-path");assert(!strcmp(executed_argument,"explicit-path"));
    struct lifecycle_worker worker={0};s.children[0]=0;s.worker=&worker;
    spawn_app(&s,DESK_APP_PROFILES,"");life_work(&worker);
    assert(!strcmp(executed_argument,"--stop-after=identity"));
}
static void asynchronous_lifecycle(void) {
    static struct session s;
    static struct lifecycle_worker worker;
    s.worker=&worker;s.home=DESK_RAM_HOME;assert(srv_profile_session_init(&s.profile,s.home,NULL));s.scene.apps=1;s.scene.focus=-1;
    desk_damage_init(&s.damage,1280,800);alive=1;send_allow=-1;queue_full=0;
    char argument[32]="copied-path";strcpy(executed_path,"unchanged");execute_result=42;
    spawn_app(&s,DESK_APP_TEXT,argument);strcpy(argument,"mutated");
    assert(!strcmp(executed_path,"unchanged") && !s.children[0] && child_slot(&s)==1);
    /* A child can send OPEN before the worker publishes its exec result.
     * Defer that packet; never admit a process not registered as our child. */
    struct desk_packet open=desk_packet_new(DESK_OPEN);open.width=400;open.height=280;
    incoming(&s,42,&open);assert(s.pending_opens==1 && !s.clients[0].pid);
    life_work(&worker);assert(!strcmp(executed_argument,"copied-path") && !s.children[0]);
    lifecycle_poll(&s);assert(s.children[0]==42 && s.last_launch_pid==42);
    lifecycle_deliver(&s);assert(!s.pending_opens && s.clients[0].pid==42 && s.clients[0].configure);
    int before=allocations;service(&s);assert(allocations==before && s.clients[0].configure);
    life_work(&worker);service(&s);assert(!s.clients[0].configure && allocations==before+1);
    uint32_t *front=cache_prepare(&s,0,400,280);assert(front);
    s.scene.windows[0].pixels=front;s.scene.windows[0].width=400;s.scene.windows[0].height=280;s.clients[0].awaiting=0;
    struct desk_rect old_frame=s.scene.windows[0].frame;uint64_t old_generation=s.clients[0].generation;
    alloc_fail=allocations;assert(configure(&s,0,500,300));life_work(&worker);service(&s);
    assert(s.scene.windows[0].pixels==front && s.scene.windows[0].frame.w==old_frame.w && s.clients[0].generation==old_generation && !s.clients[0].closing);
    life_work(&worker);lifecycle_poll(&s);alloc_fail=0;
    assert(!cache_prepare(&s,0,400,280) && s.cache_pending);
    /* Close during a queued allocation: retain both reservations until the
     * worker has finished and unmapped them, including the unpublished one. */
    uint64_t held=s.cache_bytes;cache_retire(&s,0);assert(s.cache_bytes==held);
    life_work(&worker);assert(s.cache_bytes==held);lifecycle_poll(&s);assert(!s.cache_bytes);
    s.scene.windows[0].pixels=NULL;
    alloc_fail=allocations;assert(!cache_prepare(&s,0,500,300) && s.cache_pending);
    life_work(&worker);assert(!cache_prepare(&s,0,500,300) && !s.cache_pending);
    life_work(&worker);lifecycle_poll(&s);assert(!s.cache_bytes);alloc_fail=0;
    s.children[0]=0;execute_result=SRV_ERR_NOMEM;spawn_app(&s,DESK_APP_FILES,"");
    assert(!s.last_launch_pid);life_work(&worker);lifecycle_poll(&s);
    assert(!s.children[0] && strstr(s.scene.notice,"could not open"));
    s.exiting=1;strcpy(executed_path,"unchanged");spawn_app(&s,DESK_APP_TEXT,"");life_work(&worker);
    assert(!strcmp(executed_path,"unchanged"));
    memset(&s,0,sizeof(s));assert(srv_profile_session_init(&s.profile,DESK_RAM_HOME,NULL));memset(&worker,0,sizeof(worker));s.worker=&worker;
    /* Fill the 96 MiB budget with sixteen front/spare pairs. Reclaiming
     * spares must defer admission without granting credit before unmap. */
    for(int i=0;i<16;i++) {
        assert(!cache_prepare(&s,i,1024,768) && s.cache_pending);life_work(&worker);
        s.scene.windows[i].pixels=cache_prepare(&s,i,1024,768);assert(s.scene.windows[i].pixels);
        assert(!cache_prepare(&s,i,1024,768) && s.cache_pending);life_work(&worker);
        assert(cache_prepare(&s,i,1024,768));
    }
    assert(s.cache_bytes==DESKD_CACHE_BUDGET);
    cache_forget(&s,15);s.scene.windows[15].pixels=NULL;
    assert(s.retained_cache[0].job && s.retained_cache[1].job && s.cache_bytes==DESKD_CACHE_BUDGET);
    assert(!cache_prepare(&s,0,1280,768) && s.cache_pending && s.cache_bytes==DESKD_CACHE_BUDGET);
    life_work(&worker);assert(s.cache_bytes==DESKD_CACHE_BUDGET);lifecycle_poll(&s);
    assert(s.cache_bytes==16ull*1024*768*4 && !s.retained_cache[0].job && !s.retained_cache[1].job);
    assert(!cache_prepare(&s,0,1280,768) && s.cache_pending && s.cache_bytes<=DESKD_CACHE_BUDGET);
    life_work(&worker);assert(cache_prepare(&s,0,1280,768));
    cache_free(&s);life_work(&worker);lifecycle_poll(&s);assert(!s.cache_bytes);
    memset(&s,0,sizeof(s));assert(srv_profile_session_init(&s.profile,DESK_RAM_HOME,NULL));memset(&worker,0,sizeof(worker));execute_result=-1;sends=0;
}
static void runtime_pressure(void) {
    static struct session s;
    static struct lifecycle_worker worker;
    uint64_t original=now;
    now=200;
    s.worker=&worker;
    cache_seed(&s,&worker);
    const uint64_t one=760ull*500*4;
    uint32_t *front=cache_prepare(&s,0,720,480);
    assert(front);
    s.scene.windows[0].pixels=front;
    *front=123;
    uint32_t *spare=cache_prepare(&s,0,720,480);
    assert(spare && spare!=front);
    assert(!cache_prepare(&s,1,400,300) && s.cache_pending);
    uint64_t total=s.cache_bytes;
    cache_pressure_poll(&s,0);
    assert(!s.memory_low && pressure_queries==1);
    eligible_bytes=8L<<20;
    cache_pressure_poll(&s,499999);
    assert(!s.memory_low && pressure_queries==1);
    s.clients[0].awaiting=1;
    cache_pressure_poll(&s,500000);
    assert(s.memory_low && pressure_queries==2 && cache_prepare(&s,0,720,480)==spare);
    s.clients[0].awaiting=0;
    s.clients[0].progress=now;
    eligible_bytes=24L<<20;
    cache_pressure_poll(&s,1000000);
    assert(s.memory_low && cache_prepare(&s,0,720,480)==spare);
    now+=50;
    cache_pressure_poll(&s,1500000);
    assert(s.cache_bytes==total && *front==123);
    life_work(&worker);lifecycle_poll(&s);
    assert(s.cache_bytes==total-one && *front==123 && cache_prepare(&s,1,400,300));
    cache_forget(&s,1);
    assert(!s.retained_cache[0].job && !s.retained_cache[1].job);
    eligible_bytes=32L<<20;
    cache_pressure_poll(&s,2000000);
    assert(!s.memory_low && *front==123);
    cache_forget(&s,0);
    assert(s.retained_cache[0].pixels==front);
    s.scene.windows[0].pixels=NULL;
    eligible_bytes=0;
    cache_pressure_poll(&s,2500000);
    assert(!s.retained_cache[0].job);
    life_work(&worker);lifecycle_poll(&s);
    assert(!s.cache_bytes);
    eligible_bytes=-1;now=original;
    puts("desktop-pressure: PASS idle spares, front and pending job preservation, deferred accounting and recovery");
}
static void seeded_cache_reuse(void) {
    static struct session s;static struct lifecycle_worker worker;
    for(unsigned partial=0;partial<2;partial++) {
        s=(struct session){.worker=&worker};worker=(struct lifecycle_worker){0};
        int before=allocations,freed=frees;
        alloc_fail=partial?allocations+1:0;cache_seed(&s,&worker);alloc_fail=0;
        unsigned count=partial?1:2;
        assert(allocations==before+(int)count && s.cache_bytes==count*760ull*500*4);
        uint32_t *pixels=cache_prepare(&s,0,720,480);
        assert(pixels && allocations==before+(int)count && s.cache_reuses==1);
        cache_free(&s);assert(s.cache_bytes==count*760ull*500*4);
        life_work(&worker);lifecycle_poll(&s);
        assert(!s.cache_bytes && frees==freed+(int)count);
    }
    memset(&s,0,sizeof(s));assert(srv_profile_session_init(&s.profile,DESK_RAM_HOME,NULL));memset(&worker,0,sizeof(worker));
    puts("desktop-cache-seed: PASS initial/partial reserve, reuse without helper mapping, deferred worker release and zero final budget");
}
static void seeded_cache_system_after_smaller_windows(void) {
    static struct session s;
    static struct lifecycle_worker worker;
    s=(struct session){.worker=&worker};
    worker=(struct lifecycle_worker){0};
    const uint64_t reserved=2ull*760*500*4;
    int before=allocations,freed=frees;
    cache_seed(&s,&worker);

    /* Keep the allocation worker idle, as when it is parked on a foreign
     * storage commit. A front/spare swap must preserve both reservations. */
    static const unsigned sizes[][2]={{720,480},{720,480},{760,500}};
    for(unsigned cycle=0;cycle<6;cycle++) {
        unsigned width=sizes[cycle%3][0],height=sizes[cycle%3][1];
        uint32_t *first=cache_prepare(&s,0,width,height);
        assert(first && !s.cache_pending);
        s.scene.windows[0].pixels=first;
        uint32_t *second=cache_prepare(&s,0,width,height);
        assert(second && second!=first && !s.cache_pending);
        s.scene.windows[0].pixels=second;
        cache_trim(&s,0,(uint64_t)width*height*4);
        cache_forget(&s,0);
        s.scene.windows[0].pixels=NULL;
        assert(allocations==before+2 && frees==freed);
    }
    assert(s.cache_bytes==reserved && s.cache_peak==reserved);
    assert(s.retained_cache[0].job && s.retained_cache[1].job);
    cache_free(&s);
    assert(s.cache_bytes==reserved);
    life_work(&worker);
    lifecycle_poll(&s);
    assert(!s.cache_bytes && frees==freed+2);
    puts("desktop-cache-seed: PASS System first frame after Text/Files with the allocation worker parked");
}
static void retired_cache_reuse(void) {
    static struct session s;static struct lifecycle_worker worker;
    s=(struct session){.worker=&worker};worker=(struct lifecycle_worker){0};
    int before=allocations,freed=frees;alive=1;copy_failure=0;
    assert(!cache_prepare(&s,0,400,280) && s.cache_pending);life_work(&worker);
    uint32_t *pixels=cache_prepare(&s,0,400,280);assert(pixels && allocations==before+1);
    for(unsigned n=0;n<100;n++) {
        s.scene.windows[0].pixels=pixels;
        cache_forget(&s,0);s.scene.windows[0].pixels=NULL;
        assert(s.cache_bytes==400u*280u*4u && frees==freed);
        struct operation_trace t=operation_snapshot(&s,100+n);
        assert(t.cache_retained==1 && t.cache_retained_bytes==s.cache_bytes && t.cache_reuses==n);
        assert(cache_prepare(&s,0,400,280)==pixels && !s.cache_pending);
        assert(!s.scene.windows[0].pixels && allocations==before+1 && frees==freed);
    }
    /* A reused staging buffer must not publish old or partially copied pixels. */
    s.clients[0]=(struct client){.pid=42,.window=1,.generation=1,.awaiting=1};
    s.scene.windows[0].frame=(struct desk_rect){20,60,402,325};
    for(unsigned n=0;n<400u*280u;n++)pixels[n]=0xaabbcc;
    struct desk_packet p=desk_packet_new(DESK_COMMIT);p.generation=1;p.serial=1;p.surface=7;p.width=400;p.height=280;
    copy_failure=1;incoming(&s,42,&p);assert(!s.scene.windows[0].pixels && s.clients[0].closing);
    s.clients[0].closing=0;s.clients[0].release.type=0;copy_failure=0;p.serial=2;
    incoming(&s,42,&p);assert(s.scene.windows[0].pixels==pixels);
    for(unsigned n=0;n<400u*280u;n++)assert(pixels[n]==0x123456);
    cache_forget(&s,0);s.scene.windows[0].pixels=NULL;
    cache_free(&s);assert(s.cache_bytes==400u*280u*4u); /* Still reserved until unmap. */
    life_work(&worker);assert(s.cache_bytes==400u*280u*4u);lifecycle_poll(&s);
    assert(!s.cache_bytes && frees==freed+1 && allocations==before+1 && s.cache_reuses==100);
    /* A queued allocation is discarded, never pooled before publication. */
    assert(!cache_prepare(&s,0,400,280));cache_forget(&s,0);
    assert(!s.retained_cache[0].job && !s.retained_cache[1].job);
    life_work(&worker);lifecycle_poll(&s);assert(!s.cache_bytes);
    memset(&s,0,sizeof(s));assert(srv_profile_session_init(&s.profile,DESK_RAM_HOME,NULL));memset(&worker,0,sizeof(worker));
    puts("desktop-cache-reuse: PASS100 retire/reopen transfers, unchanged reservation, no new mappings, partial-copy isolation and full shutdown");
}
static void delayed_control_delivery(void) {
    static struct session s;
    cache_free(&s);memset(&s,0,sizeof(s));assert(srv_profile_session_init(&s.profile,DESK_RAM_HOME,NULL));alive=1;queue_full=0;sends=0;send_allow=-1;
    s.clients[0].pid=42;s.clients[0].window=DESK_DEFAULT_WINDOW;s.clients[0].progress=now;
    s.clients[0].release=desk_packet_new(DESK_RELEASE);
    now+=601;service(&s);
    assert(alive && s.clients[0].pid==42 && !s.clients[0].release.type);

    queue_full=1;queue_input(&s,0,desk_packet_new(DESK_KEY));service(&s);
    assert(s.clients[0].input_blocked);
    now+=601;queue_full=0;send_allow=1;
    s.clients[0].release=desk_packet_new(DESK_RELEASE);service(&s);
    assert(alive && !s.clients[0].closing && s.clients[0].input_count==1 && s.clients[0].input_since==now);
    send_allow=-1;service(&s);assert(!s.clients[0].input_count);

    s.clients[0].configure=s.clients[0].awaiting=1;s.clients[0].progress=now;
    s.scene.windows[0].frame=(struct desk_rect){0,0,402,345};
    now+=601;service(&s);assert(alive && !s.clients[0].configure);
    now+=400;service(&s);assert(alive);
    now+=101;service(&s);assert(!alive && !s.clients[0].pid);

    cache_free(&s);memset(&s,0,sizeof(s));assert(srv_profile_session_init(&s.profile,DESK_RAM_HOME,NULL));alive=1;queue_full=1;
    s.clients[0].pid=42;s.clients[0].window=DESK_DEFAULT_WINDOW;s.clients[0].progress=now;
    s.clients[0].release=desk_packet_new(DESK_RELEASE);
    now+=601;service(&s);assert(alive && s.clients[0].release.type);
    now+=400;service(&s);assert(alive);
    queue_full=0;now+=200;service(&s);assert(alive && !s.clients[0].release.type);

    s.clients[0].configure=s.clients[0].awaiting=1;s.clients[0].progress=now;
    queue_full=1;service(&s);now+=501;service(&s);assert(!alive && !s.clients[0].pid);

    cache_free(&s);memset(&s,0,sizeof(s));assert(srv_profile_session_init(&s.profile,DESK_RAM_HOME,NULL));alive=1;queue_full=0;
    s.clients[0].pid=42;s.clients[0].window=DESK_DEFAULT_WINDOW;close_client(&s,0);now+=601;
    int before=sends;service(&s);assert(alive && sends==before+1 && sent[sends-1]==DESK_CLOSE);
    now+=400;service(&s);assert(alive && sends==before+1); /* No close-message flood. */
    now+=101;service(&s);assert(!alive && !s.clients[0].pid);
}
static void pointer_cancel_keeps_keyboard(void) {
    static struct session s;
    cache_free(&s);memset(&s,0,sizeof(s));assert(srv_profile_session_init(&s.profile,DESK_RAM_HOME,NULL));alive=1;queue_full=0;sends=0;send_allow=-1;
    s.clients[0].pid=42;s.clients[0].window=DESK_DEFAULT_WINDOW;s.clients[0].generation=1;
    for(unsigned i=0;i<DESK_INPUT_QUEUE;i++) {
        struct desk_packet p=desk_packet_new(i&1?DESK_TEXT:DESK_KEY);
        p.serial=i+1;queue_input(&s,0,p);
    }
    cancel_input(&s,0);
    assert(s.clients[0].input_count==DESK_INPUT_QUEUE && !s.clients[0].closing);
    queue_full=1;service(&s);now+=400;service(&s);
    assert(alive && s.clients[0].input_count==DESK_INPUT_QUEUE && !sends);
    queue_full=0;
    while(s.clients[0].input_count) service(&s);
    assert(sends==DESK_INPUT_QUEUE+1 && sent[0]==DESK_POINTER && sent_values[0]==DESK_POINTER_CANCEL);
    for(unsigned i=0;i<DESK_INPUT_QUEUE;i++) {
        assert(sent[i+1]==(i&1?DESK_TEXT:DESK_KEY));
        assert(sent_serials[i+1]==i+1);
    }
    sends=0;s.clients[0].input_head=63;
    struct desk_packet key=desk_packet_new(DESK_KEY);key.serial=91;
    queue_input(&s,0,key);queue_input(&s,0,desk_packet_new(DESK_POINTER));
    queue_input(&s,0,desk_packet_new(DESK_SCROLL));key.serial=92;queue_input(&s,0,key);
    cancel_input(&s,0);cancel_input(&s,0);service(&s);
    assert(sends==3 && sent_values[0]==DESK_POINTER_CANCEL);
    assert(sent_serials[1]==91 && sent_serials[2]==92);
    sends=0;now=1;
}
static void pro112_battery_ui(void) {
    static struct session s;
    s.pro112_home=true;
    desk_damage_init(&s.damage,1440,900);
    battery_mock=(struct srv_battery_status){.size=sizeof(battery_mock),.version=SRV_BATTERY_VERSION,
        .state=SRV_BATTERY_ACTIVE,.flags=SRV_BATTERY_VALID|SRV_BATTERY_FRESH,
        .valid=SRV_BATTERY_SOC_VALID|SRV_BATTERY_CURRENT_VALID|SRV_BATTERY_VOLTAGE_VALID|SRV_BATTERY_CAPACITY_VALID,
        .epoch=1,.soc=75,.voltage_uv=12000000,.current_ua=-1500000,
        .capacity_unit=SRV_BATTERY_CAPACITY_UAH,.remaining_capacity=5400000,.full_capacity=7200000};
    for(unsigned i=1;i<=11;i++) {
        battery_mock.sampled_us=i*1000000ull;
        battery_mock.generation=i;
        battery_update(&s,1);
        if(i==1)assert(!strcmp(s.scene.battery,"75% 18.0 W"));
    }
    assert(!strcmp(s.scene.battery,"75% ~3h36m") && s.estimate_samples==1);
    battery_mock.flags|=SRV_BATTERY_AC_PRESENT;
    battery_update(&s,1);
    assert(!strcmp(s.scene.battery,"AC · 75%") && !s.runtime.mw && !s.runtime.minutes);
    battery_mock=(struct srv_battery_status){0};
    puts("PASS Pro11,2 battery watts, runtime estimate and AC reset");
}

static void battery_ui_notifications(void) {
    static struct session s;
    cache_free(&s);memset(&s,0,sizeof(s));assert(srv_profile_session_init(&s.profile,DESK_RAM_HOME,NULL));s.scene.apps=1;s.scene.focus=-1;
    desk_damage_init(&s.damage,1280,800);desktop_notice_view_init(&s.scene.notifications);
    strcpy(s.scene.clock,"12:00");
    battery_mock=(struct srv_battery_status){.size=sizeof(battery_mock),.version=SRV_BATTERY_VERSION,
        .state=SRV_BATTERY_ACTIVE,.flags=SRV_BATTERY_VALID|SRV_BATTERY_FRESH,
        .valid=SRV_BATTERY_SOC_VALID,.soc=20};
    battery_update(&s,1);
    assert(!strcmp(s.scene.battery,"20%") && s.scene.notifications.store.count==1);
    assert(!strcmp(s.scene.notifications.store.records[0].text.title,"Battery low"));
    assert(s.scene.notifications.store.records[0].application==DESK_APP_SYSTEM && s.scene.focus==-1);
    for(int i=0;i<20;i++)battery_update(&s,1);
    assert(s.scene.notifications.store.count==1);
    battery_mock.soc=5;battery_update(&s,1);assert(s.scene.notifications.store.count==2);
    assert(!strcmp(s.scene.notifications.store.records[1].text.title,"Battery very low"));
    battery_mock.flags|=SRV_BATTERY_STALE;battery_update(&s,1);
    assert(!strcmp(s.scene.battery,"Battery stale") && s.scene.notifications.store.count==2);
    battery_mock_error=-1;battery_update(&s,1);assert(!strcmp(s.scene.battery,"Battery —"));
    assert(s.scene.notifications.store.count==2);battery_mock_error=0;
    struct desk_rect r=desktop_battery_rect(1280,s.scene.clock);execute_result=42;
    assert(global_click(&s,r.x+5,10));assert(!strcmp(executed_role,"system"));
    assert(s.children[0]==42 && s.child_apps[0]==DESK_APP_SYSTEM);
    execute_result=-1;
}
static void idle_admission(void) {
    struct session s={0};memset(&clipboard,0,sizeof(clipboard));
    assert(session_quiescent(&s));
    s.children[0]=42;assert(!session_quiescent(&s));
    s.clients[0].pid=42;s.clients[0].window=DESK_DEFAULT_WINDOW;s.clients[0].awaiting=1;assert(!session_quiescent(&s));
    s.clients[0].awaiting=0;s.clients[0].release=desk_packet_new(DESK_RELEASE);
    assert(!session_quiescent(&s));
    alive=1;queue_full=1;service(&s);assert(!session_quiescent(&s));
    queue_full=0;sends=0;send_allow=-1;service(&s);assert(session_quiescent(&s));
    s.preferences.job.busy=1;assert(!session_quiescent(&s));s.preferences.job.busy=0;
    s.preferences.dirty=1;assert(!session_quiescent(&s));s.preferences.dirty=0;
    s.capture.busy=1;assert(!session_quiescent(&s));s.capture.busy=0;
    s.capture_pending=1;assert(!session_quiescent(&s));s.capture_pending=0;
    s.pointer_pid=42;s.pointer_window=DESK_DEFAULT_WINDOW;assert(!session_quiescent(&s));s.pointer_pid=0;
    clipboard.writer=&s.clients[0].clipboard;assert(!session_quiescent(&s));clipboard.writer=0;
    s.clients[0].clipboard.reply=desk_packet_new(DESK_CLOSE);
    assert(!session_quiescent(&s));memset(&s.clients[0].clipboard,0,sizeof(s.clients[0].clipboard));
    assert(session_quiescent(&s));sends=0;
}
static void buffer_budget(void) {
    struct session s={0};int balance=allocations-frees;
    assert(!cache_init(&s) && !s.cache_bytes);
    for(int i=0;i<DESKD_WINDOWS;i++) {
        uint32_t *p=cache_prepare(&s,i,DESK_MAX_WIDTH,DESK_MAX_HEIGHT);assert(p);
        p[0]=100+i;s.scene.windows[i].pixels=p;
    }
    assert(s.cache_bytes==(uint64_t)DESKD_WINDOWS*DESK_MAX_WIDTH*DESK_MAX_HEIGHT*4);
    for(int i=0;i<3;i++) { assert(cache_prepare(&s,i,DESK_MAX_WIDTH,DESK_MAX_HEIGHT));s.clients[i].awaiting=1; }
    uint64_t before=s.cache_bytes;
    assert(!cache_prepare(&s,3,DESK_MAX_WIDTH,DESK_MAX_HEIGHT) && s.cache_bytes==before);
    for(int i=0;i<DESKD_WINDOWS;i++)assert(s.scene.windows[i].pixels[0]==100u+(unsigned)i);
    s.clients[3].pid=42;s.clients[3].window=DESK_DEFAULT_WINDOW;s.clients[3].generation=7;s.clients[3].present_input=12;
    s.scene.windows[3].frame=(struct desk_rect){0,0,DESK_MAX_WIDTH+2,DESK_MAX_HEIGHT+45};
    struct desk_packet commit=desk_packet_new(DESK_COMMIT);
    commit.generation=7;commit.width=DESK_MAX_WIDTH;commit.height=DESK_MAX_HEIGHT;
    commit.surface=7;commit.serial=99;commit.input_serial=13;
    incoming(&s,42,&commit);
    assert(s.clients[3].release.type==DESK_RELEASE && s.clients[3].release.value==DESK_RELEASE_RETRY);
    assert(!s.clients[3].closing && s.clients[3].present_input==12 && s.scene.windows[3].pixels[0]==103);
    s.clients[0].awaiting=0;
    assert(cache_prepare(&s,3,DESK_MAX_WIDTH,DESK_MAX_HEIGHT) && s.cache_bytes<=DESKD_CACHE_BUDGET);
    cache_free(&s);assert(!s.cache_bytes && allocations-frees==balance);
}
static void resize_hit_stacking(void) {
    struct session s={.scene={.focus=1}};unsigned e=0;
    s.clients[0].pid=42;s.clients[0].window=1;s.clients[0].identity=1;
    s.clients[1].pid=42;s.clients[1].window=2;s.clients[1].identity=2;
    s.scene.windows[0]=(struct desktop_window){.visible=1,.frame={100,100,500,400},.z=1};
    s.scene.windows[1]=(struct desktop_window){.visible=1,.frame={90,150,300,300},.z=2};
    assert(resize_hit(&s,99,200,&e)==-1 && !e); /* upper body occludes lower halo */
    s.scene.windows[1].minimized=1;
    assert(resize_hit(&s,99,200,&e)==0 && e==DESKTOP_RESIZE_LEFT);
    s.scene.windows[0].maximized=1;assert(resize_hit(&s,99,200,&e)==-1 && !e);
    s.scene.windows[0].maximized=0;s.clients[0].closing=1;
    assert(resize_hit(&s,99,200,&e)==-1 && !e);
    s.clients[0].closing=0;s.scene.focus=0;s.scene.menu.open=-1;
    struct desk_rect expected=s.scene.windows[0].frame;
    assert(resize_capture_valid(&s,0,1,expected));
    s.scene.focus=1;assert(!resize_capture_valid(&s,0,1,expected));s.scene.focus=0;
    s.scene.windows[0].minimized=1;assert(!resize_capture_valid(&s,0,1,expected));s.scene.windows[0].minimized=0;
    s.scene.windows[0].visible=0;assert(!resize_capture_valid(&s,0,1,expected));s.scene.windows[0].visible=1;
    s.scene.windows[0].maximized=1;assert(!resize_capture_valid(&s,0,1,expected));s.scene.windows[0].maximized=0;
    s.clients[1].parent_window=1;assert(!resize_capture_valid(&s,0,1,expected));s.clients[1].parent_window=0;
    s.scene.launcher_open=1;assert(!resize_capture_valid(&s,0,1,expected));s.scene.launcher_open=0;
    s.scene.windows[0].frame.x++;assert(!resize_capture_valid(&s,0,1,expected));s.scene.windows[0].frame.x--;
    assert(!resize_capture_valid(&s,0,2,expected));
    desk_damage_init(&s.damage,800,600);s.scene.cursor_x=99;s.scene.cursor_y=200;
    cursor_shape(&s,DESKTOP_RESIZE_LEFT);assert(s.scene.cursor_shape==DESKTOP_RESIZE_LEFT && s.damage.count);
    desk_damage_init(&s.damage,800,600);cursor_shape(&s,0);assert(!s.scene.cursor_shape && s.damage.count);
}
static void overlapping_resize_refusal(void) {
    struct session s={.scene={.focus=0}};desk_damage_init(&s.damage,800,600);
    struct client *c=&s.clients[0];
    struct desktop_window *w=&s.scene.windows[0];
    c->pid=42;c->window=DESK_DEFAULT_WINDOW;
    w->frame=(struct desk_rect){30,70,402,325};
    uint32_t *old=cache_prepare(&s,0,400,280);assert(old);old[0]=99;
    w->pixels=old;w->width=400;w->height=280;
    assert(resize_apply(&s,0,(struct desk_rect){30,70,402,345}));
    struct desk_packet commit=desk_packet_new(DESK_COMMIT);
    commit.generation=c->generation;commit.width=400;commit.height=300;
    commit.surface=7;commit.serial=1;
    assert(resize_apply(&s,0,(struct desk_rect){30,70,402,365}));
    incoming(&s,42,&commit); /* 300 high client canvas never became the front. */
    assert(c->release.type==DESK_RELEASE && w->pixels==old && c->awaiting);
    c->release.type=0;c->configure=0;c->sent_generation=c->generation;
    struct desk_packet p=desk_packet_new(DESK_RESIZE_REFUSED);
    p.generation=c->generation;p.width=400;p.height=300;p.value=1;
    incoming(&s,42,&p);
    assert(c->configure && c->generation==p.generation+1 && w->frame.h==325);
    assert(w->pixels==old && old[0]==99);
    c->configure=0;c->sent_generation=c->generation;
    p.generation=c->generation;incoming(&s,42,&p);
    assert(!c->configure && c->generation==p.generation); /* no refusal loop */
    commit.generation=c->generation;commit.height=280;commit.serial++;
    incoming(&s,42,&commit);
    assert(!c->awaiting && w->pixels!=old && w->pixels[0]==0x123456);
    cache_free(&s);
}
static void resize_refusal(void) {
    struct session s={.scene={.focus=0}};desk_damage_init(&s.damage,800,600);
    s.clients[0].pid=42;s.clients[0].window=DESK_DEFAULT_WINDOW;s.scene.windows[0].frame=(struct desk_rect){30,70,402,325};
    uint32_t *old=cache_prepare(&s,0,400,280);assert(old);old[0]=99;
    s.scene.windows[0].pixels=old;s.scene.windows[0].width=400;s.scene.windows[0].height=280;
    assert(resize_apply(&s,0,(struct desk_rect){8,65,602,445}));
    struct desk_packet p=desk_packet_new(DESK_RESIZE_REFUSED);p.generation=s.clients[0].generation;p.width=400;p.height=280;
    uint64_t generation=p.generation;incoming(&s,42,&p);
    assert(s.clients[0].generation==generation+1 && s.scene.windows[0].frame.x==30 && s.scene.windows[0].frame.w==402);
    assert(s.scene.windows[0].pixels==old && old[0]==99 && !s.clients[0].closing);
    incoming(&s,42,&p);assert(s.clients[0].generation==generation+1); /* Stale refusal. */
    s.clients[0].awaiting=0;s.scene.windows[0].visible=1;s.clients[0].identity=1;s.scene.menu.open=-1;
    struct desk_rect original=s.scene.windows[0].frame,target;
    assert(desktop_window_placement(800,600,original,DESKTOP_TILE_LEFT,&target));
    assert(snap_apply(&s,0,DESKTOP_TILE_LEFT,target,original));
    assert(drag_capture_valid(&s,0,1,target));
    p.generation=s.clients[0].generation;incoming(&s,42,&p);
    assert(!memcmp(&s.scene.windows[0].frame,&original,sizeof(original)) && !s.scene.windows[0].maximized);
    assert(!memcmp(&s.scene.windows[0].restore,&s.clients[0].resize_restore,sizeof(original)));
    assert(!drag_capture_valid(&s,0,1,target));
    cache_free(&s);
    struct session failed={.scene={.focus=0}};desk_damage_init(&failed.damage,800,600);
    failed.clients[0].pid=42;failed.scene.windows[0].frame=original;
    failed.scene.windows[0].restore=(struct desk_rect){9,10,420,330};
    struct desk_rect saved_restore=failed.scene.windows[0].restore;
    alloc_fail=allocations;assert(alloc_fail);
    assert(!snap_apply(&failed,0,DESKTOP_TILE_LEFT,target,original));alloc_fail=0;
    assert(!memcmp(&failed.scene.windows[0].frame,&original,sizeof(original)));
    assert(!memcmp(&failed.scene.windows[0].restore,&saved_restore,sizeof(saved_restore)) && !failed.scene.windows[0].maximized);
    cache_free(&failed);
}
static void clipboard_client_retirement(void) {
    struct session s={.scene={.focus=-1,.apps=1},.children={42}};
    memset(&clipboard,0,sizeof(clipboard));alive=1;queue_full=0;sends=0;
    desk_damage_init(&s.damage,800,600);
    struct desk_packet q=desk_packet_new(DESK_OPEN);q.width=400;q.height=280;
    incoming(&s,42,&q);assert(s.clients[0].clipboard.pid==42);
    assert(!desk_clipboard_write_local(&clipboard,"retained",8));
    q=desk_packet_new(DESK_CLIPBOARD_SET);q.serial=81;q.width=100;q.height=3;memcpy(q.text,"new",3);
    incoming(&s,42,&q);assert(clipboard.writer==&s.clients[0].clipboard);
    /* Client close retires clipboard ownership before clearing its storage. */
    q=desk_packet_new(DESK_CLOSE);incoming(&s,42,&q);
    assert(!clipboard.writer && !s.clients[0].clipboard.pid && !s.clients[0].clipboard.reply.type);
    assert(clipboard.length==8 && !memcmp(clipboard.data,"retained",8));
    q=desk_packet_new(DESK_OPEN);q.width=400;q.height=280;incoming(&s,42,&q);
    assert(s.clients[0].clipboard.pid==42 && !s.clients[0].clipboard.request);
    q=desk_packet_new(DESK_CLIPBOARD_GET);q.serial=82;incoming(&s,42,&q);
    assert(s.clients[0].clipboard.reading);
    queue_full=1;desk_clipboard_service(&clipboard,&s.clients[0].clipboard,now);
    assert(s.clients[0].clipboard.reading && !s.clients[0].clipboard.offset);
    forget(&s,0);assert(!s.clients[0].clipboard.reading && !s.clients[0].clipboard.pid);
    queue_full=0;sends=0;memset(&clipboard,0,sizeof(clipboard));
}
static void output_view_tests(void) {
    struct session s={.scene={.focus=-1,.apps=1},.children={42},.child_apps={DESK_APP_TEXT}};
    alive=1;queue_full=0;send_allow=-1;sends=0;
    desk_damage_init(&s.damage,1280,800);
    struct desk_packet q=desk_packet_new(DESK_OPEN);
    q.value=DESK_OPEN_CONNECTION|DESK_OPEN_OUTPUT_VIEW;q.width=400;q.height=280;
    incoming(&s,42,&q);service(&s);
    assert(view_count==1 && delivered_view.x==33 && delivered_view.y==108);
    assert(delivered_view.width==400 && delivered_view.height==280 && delivered_view.canvas_width==1280);
    service(&s);assert(view_count==1);
    queue_full=1;s.scene.windows[0].frame.x=350;service(&s);
    assert(view_count==1);
    queue_full=0;s.scene.windows[0].frame.x=700;service(&s);
    assert(view_count==2 && delivered_view.x==701 && s.clients[0].generation==1);
    forget(&s,0);
}
static void commit_damage_tests(void) {
    for(unsigned scale=1;scale<=2;scale++) {
        struct session s={.scene={.focus=-1},.children={42},.scale=scale};
        assert(srv_profile_session_init(&s.profile,DESK_RAM_HOME,NULL));
        alive=1;queue_full=copy_failure=sends=0;send_allow=-1;
        desk_damage_init(&s.damage,1280,800);
        struct desk_packet p=desk_packet_new(DESK_OPEN);p.width=400;p.height=280;
        incoming(&s,42,&p);service(&s);
        struct desktop_window *w=&s.scene.windows[0];
        struct desk_rect body=desktop_body(w->frame);
        p=desk_packet_new(DESK_COMMIT);p.generation=1;p.surface=7;p.value=scale;
        p.width=400;p.height=280;
        struct desk_commit_rect r={DESK_COMMIT_RECT_V1,3,4,5,6};
        for(unsigned pass=0;pass<4;pass++) {
            /* First frame and overflow both force complete copies. */
            if(pass==1)r.width=UINT32_MAX;
            else r.width=5;
            memcpy(p.text,&r,sizeof(r));
            const uint32_t *before=w->pixels;
            patch_scale=pass>=2?scale:0;
            patch_value=pass==2?0xabcdef:0x101010;
            copy_failure=pass==3;p.serial++;s.damage.count=0;
            incoming(&s,42,&p);
            if(pass<2)assert(w->pixels && w->pixels!=before);
            else {
                assert(w->pixels==before);
                if(pass==2) {
                    struct desk_rect clip=s.damage.rects[0];
                    assert(s.damage.count==1 && clip.x==body.x+3 && clip.y==body.y+4 && clip.w==5 && clip.h==6);
                } else assert(s.clients[0].closing);
                for(unsigned y=0;y<280*scale;y++)for(unsigned x=0;x<400*scale;x++) {
                    int changed=x>=3*scale && x<8*scale && y>=4*scale && y<10*scale;
                    assert(before[y*400*scale+x]==(changed?0xabcdef:0x123456));
                }
            }
            service(&s);
        }
        patch_scale=copy_failure=0;forget(&s,0);cache_free(&s);
    }
    puts("desktop-damage: PASS bounds, scaled cache patches and failed copy isolation");
}

static void pointer_image_tests(void) {
    struct session s={.scene={.focus=-1},.children={42}};
    desk_damage_init(&s.damage,800,600);
    int before=allocations-frees;
    struct client *c=&s.clients[0];
    c->pid=42;c->window=1;c->generation=3;c->report_state=1;
    struct desk_packet p=desk_packet_new(DESK_WINDOW_REQUEST);
    p.width=DESK_WINDOW_BITMAP;p.value=DESK_SHAPE_BITMAP;
    p.generation=3;p.serial=10;p.x=-2;p.y=-3;
    struct desk_pointer_chunk block={.width=7,.height=3,.pixels={0xff204060}};
    memcpy(p.text,&block,sizeof(block));
    incoming(&s,43,&p);assert(!c->upload.pixels);
    p.generation=2;incoming(&s,42,&p);assert(!c->upload.pixels);
    p.generation=3;incoming(&s,42,&p);
    assert(c->upload.pixels && !c->bitmap.pixels);
    p.height=19;incoming(&s,42,&p);assert(!c->bitmap.pixels);
    p.height=20;p.serial=11;incoming(&s,42,&p);assert(!c->bitmap.pixels);
    p.serial=10;incoming(&s,42,&p);
    assert(!c->upload.pixels && c->bitmap.pixels && c->bitmap.pixels[20]==block.pixels[0]);
    assert(c->pointer_shape==DESK_SHAPE_BITMAP && c->bitmap.x==-2 && c->bitmap.y==-3);
    s.scene.pointer_image=&c->bitmap;
    p.serial=12;p.height=0;p.value=DESK_SHAPE_DRAG;
    incoming(&s,42,&p);assert(c->upload.pixels && c->bitmap.pixels && c->pointer_shape==DESK_SHAPE_BITMAP);
    p.width=DESK_WINDOW_CURSOR;p.value=DESK_SHAPE_ARROW;incoming(&s,42,&p);
    assert(!s.scene.pointer_image && !c->bitmap.pixels && !c->upload.pixels);
    p.width=DESK_WINDOW_BITMAP;p.value=DESK_SHAPE_BITMAP;
    block.width=DESK_BITMAP_LIMIT+1;memcpy(p.text,&block,sizeof(block));
    incoming(&s,42,&p);assert(!c->upload.pixels);
    block.width=7;memcpy(p.text,&block,sizeof(block));
    incoming(&s,42,&p);assert(c->upload.pixels);
    forget(&s,0);assert(allocations-frees==before);
    puts("desktop-pointer: PASS sender, generation, atomic upload, replacement and retirement");
}

static void nested_window_tests(void) {
    struct session s={.scene={.focus=-1,.apps=1},.children={42},.child_apps={DESK_APP_TEXT}};
    alive=1;queue_full=0;send_allow=-1;sends=0;
    desk_damage_init(&s.damage,1280,800);
    struct desk_packet q=desk_packet_new(DESK_OPEN);
    q.value=DESK_OPEN_CONNECTION|DESK_OPEN_WINDOW_STATE;q.width=400;q.height=280;
    for(int n=0;n<3;n++) {
        q.window=n+1;q.generation=n;
        incoming(&s,42,&q);service(&s);
        assert(s.clients[n].pid==42 && s.scene.focus==n && window_root(&s,n)==0);
        q.value|=DESK_OPEN_MODAL;
    }
    q.window=4;q.generation=3;
    incoming(&s,42,&q);service(&s);
    assert(!s.clients[3].pid);
    minimize(&s,2);assert(s.scene.focus<0);
    for(int n=0;n<3;n++)assert(s.scene.windows[n].minimized);
    focus(&s,0);assert(s.scene.focus==2);
    for(int n=0;n<3;n++)assert(!s.scene.windows[n].minimized);
    forget(&s,2);assert(s.scene.focus==1);
    forget(&s,1);assert(s.scene.focus==0);
    forget(&s,0);
}

static void window_state_tests(void) {
    struct session s={.scene={.focus=-1,.apps=1},.children={42},.child_apps={DESK_APP_TEXT}};
    alive=1;queue_full=0;send_allow=-1;sends=0;
    desk_damage_init(&s.damage,1280,800);
    struct desk_packet q=desk_packet_new(DESK_OPEN);
    q.value=DESK_OPEN_CONNECTION|DESK_OPEN_WINDOW_STATE;q.width=400;q.height=280;
    q.surface=DESK_WINDOW_MAXIMIZED;
    incoming(&s,42,&q);service(&s);
    struct desktop_window *w=&s.scene.windows[0];
    struct client *c=&s.clients[0];
    assert(w->maximized==DESK_WINDOW_MAXIMIZED && w->restore.w==402 && w->restore.h==325);
    assert(sent[1]==DESK_CONFIGURE && sent_serials[1]==DESK_WINDOW_MAXIMIZED);
    struct desk_rect placed=w->frame,normal=w->restore;
    w->visible=1;c->awaiting=0;
    q=desk_packet_new(DESK_WINDOW_REQUEST);
    q.width=q.value=DESK_WINDOW_FULLSCREEN;
    incoming(&s,43,&q);assert(w->maximized==DESK_WINDOW_MAXIMIZED);
    incoming(&s,42,&q);
    assert(w->maximized==(DESK_WINDOW_FULLSCREEN|DESK_WINDOW_MAXIMIZED));
    struct desk_rect body=desktop_body(w->frame);
    assert(!body.x && !body.y && body.w==1280 && body.h==800);
    assert(desktop_fullscreen_at(&s.scene,0,0) && hit(&s,1279,799)==0);
    assert(!global_click(&s,640,780));
    uint64_t generation=c->generation;
    incoming(&s,42,&q);assert(generation==c->generation);
    q.value=0;incoming(&s,42,&q);
    assert(!memcmp(&w->frame,&placed,sizeof(placed)) && w->maximized==DESK_WINDOW_MAXIMIZED);
    q.width=DESK_WINDOW_MAXIMIZED;incoming(&s,42,&q);
    assert(!w->maximized && !memcmp(&w->frame,&normal,sizeof(normal)));
    service(&s);c->awaiting=0;
    s.pointer_buttons=MOUSE_LEFT;
    pointer_at(&s,120,160,MOUSE_LEFT,1);
    assert(c->press_serial);
    q.width=0;q.height=10;q.serial=c->press_serial+1;q.generation=c->generation;
    incoming(&s,42,&q);assert(!s.requested_edges);
    q.serial=c->press_serial;q.height=7;
    incoming(&s,42,&q);assert(!s.requested_edges);
    q.height=10;incoming(&s,42,&q);
    assert(s.requested_edges==(DESKTOP_RESIZE_RIGHT|DESKTOP_RESIZE_BOTTOM));
    s.requested_edges=0;incoming(&s,42,&q);assert(!s.requested_edges);
    pointer_cancel(&s);
    q=desk_packet_new(DESK_WINDOW_REQUEST);
    q.width=q.value=DESK_WINDOW_MINIMIZE;
    incoming(&s,42,&q);assert(w->minimized && s.scene.focus<0);
    focus(&s,0);assert(!w->minimized);
    forget(&s,0);
}

static void toolkit_launcher(void) {
    static struct lifecycle_worker worker;
    struct session s={.scene={.focus=-1,.apps=1},.worker=&worker};
    desk_palette_init(&s.scene.launcher);
    launcher_catalog(&s);
    assert(s.scene.launcher.count==DESK_APP_COUNT);
    s.toolkit_mask=3;
    launcher_catalog(&s);
    assert(s.scene.launcher.count==DESK_APP_COUNT+2);
    s.toolkit_mask=7;
    s.bundle_catalog.count=SRV_BUNDLE_PROFILE_MAX;
    for(unsigned i=0;i<SRV_BUNDLE_PROFILE_MAX;i++) {
        snprintf(s.bundle_catalog.items[i].id,SRV_BUNDLE_ID,"org.example.app%u",i);
        strcpy(s.bundle_catalog.items[i].name,"Profile app");
    }
    launcher_catalog(&s);
    assert(s.scene.launcher.count==LAUNCHER_APP_SLOTS);
    /* A duplicate profile ID must not redirect the system editor. */
    strcpy(s.bundle_catalog.items[0].id,"srvros.gtkeditor");
    launcher_catalog(&s);
    assert(s.scene.launcher.count==LAUNCHER_APP_SLOTS-1);
    assert(!strcmp(s.scene.launcher.items[DESK_APP_COUNT].label,"GTK Editor"));
    assert(!strcmp(s.scene.launcher.items[DESK_APP_COUNT+1].label,"Qt Editor"));
    launcher_result(&s,(struct desk_palette_result){.id=bundle_launcher_id("srvros.gtkeditor")});
    assert(life_state(&worker.launch[0].state)==LIFE_QUEUED);
    assert(!strcmp(worker.launch[0].bundle,"/fat/apps/GtkEditor.app"));
    const struct document_handler qt={.id="srvros.qteditor"};
    open_with_handler(&s,&qt,"/fat/home/Notes sample.TXT",DESK_APP_TEXT,(struct desk_file_identity){0});
    assert(life_state(&worker.launch[1].state)==LIFE_QUEUED);
    assert(!strcmp(worker.launch[1].bundle,"/fat/apps/QtEditor.app"));
    assert(!strcmp(worker.launch[1].path,"/fat/home/Notes sample.TXT"));
    assert(worker.launch[1].document_fallback==DESK_APP_TEXT);
    assert(!strcmp(s.scene.launcher.items[DESK_APP_COUNT+2].label,"Image Viewer"));
    launcher_result(&s,(struct desk_palette_result){.id=bundle_launcher_id("srvros.imageviewer")});
    assert(!strcmp(worker.launch[2].bundle,"/fat/apps/ImageViewer.app"));
    const struct document_handler viewer={.id="srvros.imageviewer"};
    open_with_handler(&s,&viewer,"/fat/home/Sample.PNG",DESK_APP_PREVIEW,(struct desk_file_identity){0});
    assert(!strcmp(worker.launch[3].bundle,"/fat/apps/ImageViewer.app"));
    assert(!strcmp(worker.launch[3].path,"/fat/home/Sample.PNG"));
    assert(worker.launch[3].document_fallback==DESK_APP_PREVIEW);
    assert(!toolkit_by_id(viewer.id)->text_drop);
    s.toolkit_mask=0;
    launcher_catalog(&s);
    assert(s.scene.launcher.count==DESK_APP_COUNT+SRV_BUNDLE_PROFILE_MAX);
    assert(!strcmp(s.scene.launcher.items[DESK_APP_COUNT].label,"Profile app"));
}

static void connection_lifetime(void) {
    struct session s={.scene={.focus=-1,.apps=1},.children={42},.child_apps={DESK_APP_TEXT}};
    memset(&clipboard,0,sizeof(clipboard));alive=1;queue_full=0;send_allow=-1;sends=0;
    desk_damage_init(&s.damage,1280,800);
    struct desk_packet q=desk_packet_new(DESK_OPEN);q.value=DESK_OPEN_CONNECTION;q.width=400;q.height=280;
    incoming(&s,42,&q);assert(s.clients[0].managed && s.child_reply[0].type==DESK_OPEN_REPLY);
    queue_full=1;now+=600;service(&s);assert(alive && s.clients[0].configure && s.child_reply[0].type);
    queue_full=0;service(&s);assert(sent[0]==DESK_OPEN_REPLY && !sent_values[0] && sent_windows[0]==1);
    assert(sent[1]==DESK_CONFIGURE && sent_windows[1]==1 && !s.clients[0].configure);
    q.window=2;incoming(&s,42,&q);service(&s);assert(s.clients[1].pid==42 && s.clients[1].window==2);
    assert(s.scene.focus==1 && s.clients[0].clipboard.window==1 && s.clients[1].clipboard.window==2);
    desk_palette_init(&s.scene.launcher);launcher_catalog(&s);
    uint64_t retired_identity=s.clients[0].identity;
    assert(retired_identity && s.clients[1].identity!=retired_identity);
    launcher_result(&s,(struct desk_palette_result){.id=retired_identity+DESK_APP_COUNT});
    assert(s.scene.focus==0);
    launcher_result(&s,(struct desk_palette_result){.id=s.clients[1].identity+DESK_APP_COUNT});
    assert(s.scene.focus==1); /* Sibling windows share a PID, not an action. */
    s.pointer_pid=42;s.pointer_window=2;
    unsigned before=s.clients[0].input_count;pointer_cancel(&s);
    assert(s.clients[0].input_count==before && s.clients[1].input_count);
    struct desk_packet *cancel=&s.clients[1].input[(s.clients[1].input_head+s.clients[1].input_count-1)%DESK_INPUT_QUEUE];
    assert(cancel->window==2 && cancel->type==DESK_POINTER && cancel->value==DESK_POINTER_CANCEL);
    q=desk_packet_new(DESK_NOTIFY);q.serial=1;
    struct desk_notification note={.title="Window notice",.message="Same serial, different window"};memcpy(q.text,&note,sizeof(note));
    incoming(&s,42,&q);q.window=2;incoming(&s,42,&q);
    assert(s.scene.notifications.store.count==2 && s.scene.notifications.store.records[0].window==1 && s.scene.notifications.store.records[1].window==2);
    s.clients[0].release=desk_packet_new(DESK_RELEASE);s.clients[0].release.surface=7;
    q=desk_packet_new(DESK_CLOSE);incoming(&s,42,&q);assert(s.clients[0].retiring);
    sends=0;queue_full=1;service(&s);assert(s.clients[0].pid && s.clients[1].pid);
    queue_full=0;send_allow=1;service(&s);
    assert(sends==1 && sent[0]==DESK_RELEASE && sent_windows[0]==1 && s.clients[0].pid);
    send_allow=-1;sends=0;service(&s);
    assert(sent[0]==DESK_CLOSE_ACK && sent_windows[0]==1 && !s.clients[0].pid && s.clients[1].pid==42 && !s.clients[1].closing);
    q=desk_packet_new(DESK_OPEN);q.value=DESK_OPEN_CONNECTION;q.width=400;q.height=280;
    incoming(&s,42,&q);assert(s.child_reply[0].value==DESK_OPEN_INVALID && !s.clients[0].pid);service(&s);
    q.window=3;alloc_fail=allocations;incoming(&s,42,&q);alloc_fail=0;
    assert(s.child_reply[0].value==DESK_OPEN_MEMORY && !s.clients[0].pid && s.clients[1].pid);service(&s);
    q.window=4;incoming(&s,42,&q);service(&s);assert(s.clients[0].window==4);
    assert(s.clients[0].identity!=retired_identity);focus(&s,1);
    launcher_result(&s,(struct desk_palette_result){.id=retired_identity+DESK_APP_COUNT});
    assert(s.scene.focus==1); /* A stale launcher result cannot select a reused slot. */
    q=desk_packet_new(DESK_CLOSE);incoming(&s,42,&q);assert(!s.clients[0].retiring && !s.clients[1].retiring);
    /* Refusal remains deliverable even with no free window records. */
    for(int i=2;i<DESKD_WINDOWS;i++) { s.clients[i].pid=42;s.clients[i].window=100+i; }
    q=desk_packet_new(DESK_OPEN);q.value=DESK_OPEN_CONNECTION;q.window=5;q.width=400;q.height=280;
    incoming(&s,42,&q);assert(s.child_reply[0].value==DESK_OPEN_CAPACITY && s.child_last_window[0]==5);
    for(int i=2;i<DESKD_WINDOWS;i++)memset(&s.clients[i],0,sizeof(s.clients[i]));
    sends=0;service(&s);assert(sent[0]==DESK_OPEN_REPLY && sent_values[0]==DESK_OPEN_CAPACITY && sent_windows[0]==5);
    alive=0;service(&s);assert(!s.clients[0].pid && !s.clients[1].pid && !s.cache_bytes && !s.children[0]);
    assert(!s.child_mode[0] && !s.child_last_window[0]);alive=1;sends=0;s.pointer_pid=0;
    puts("desktop-connection: PASS acknowledged admission/refusal, sibling capture/notices, release-before-close, monotonic IDs, allocation failure and process retirement");
}
static void shutdown_dialog_lifetime(void) {
    struct session s={.scene={.focus=-1,.apps=1},.children={42},.child_apps={DESK_APP_TEXT}};
    memset(&clipboard,0,sizeof(clipboard));alive=1;queue_full=0;send_allow=-1;sends=0;
    desk_damage_init(&s.damage,1280,800);
    struct desk_packet q=desk_packet_new(DESK_OPEN);q.value=DESK_OPEN_CONNECTION;q.width=400;q.height=280;
    incoming(&s,42,&q);service(&s);
    global_menu_action(&s,GLOBAL_EXIT);
    assert(s.exiting && s.clients[0].close_requested && !s.clients[0].closing);
    q.window=2;q.value|=DESK_OPEN_MODAL;q.generation=1;
    incoming(&s,42,&q);
    /* Saving/canceling needs the newly admitted owned dialog to remain alive. */
    assert(s.clients[1].parent_window==1 && !s.clients[1].closing);
    global_menu_action(&s,GLOBAL_EXIT);
    assert(!s.clients[1].close_requested && !s.clients[1].closing);
    service(&s);
    q=desk_packet_new(DESK_CANCEL_CLOSE);incoming(&s,42,&q);
    assert(!s.exiting && !s.clients[0].close_requested);
    /* A root arriving from a launch already in flight participates through
     * the same close request; it must not be forced closed either. */
    global_menu_action(&s,GLOBAL_EXIT);
    q=desk_packet_new(DESK_OPEN);q.window=3;q.value=DESK_OPEN_CONNECTION;q.width=400;q.height=280;
    incoming(&s,42,&q);
    assert(s.clients[2].pid==42 && s.clients[2].close_requested && !s.clients[2].closing);
    service(&s);
    alive=0;service(&s);assert(!s.cache_bytes && !s.children[0]);alive=1;sends=0;
    puts("desktop-shutdown: PASS owned prompts survive exit, repeated exit skips modal children, cancel retains desktop and late roots close cooperatively");
}
static unsigned sleep_requests;
static long sleep_result;
long srv_poweroff(unsigned op) {
    if(op==SRV_SLEEP_REQUEST)++sleep_requests;
    return sleep_result;
}
static bool sleep_visible(struct session *s) {
    global_menu_rebuild(s);
    for(unsigned i=0;i<s->scene.menu.count;i++)
        if(s->scene.menu.items[i].id==GLOBAL_SLEEP)return true;
    return false;
}
static void sleep_menu_policy(void) {
    struct session s={.scene={.focus=-1,.apps=1},.usb_home=true};
    desk_damage_init(&s.damage,1280,800);
    desk_menu_init(&s.scene.menu);
    desk_palette_init(&s.scene.launcher);
    assert(!sleep_visible(&s));
    global_menu_action(&s,GLOBAL_SLEEP);
    s.sleep_profile=true;
    wifi_mock=(struct srv_wifi_snapshot){.owner=1,.count=1,.flags=SRV_WIFI_CONNECTED};
    sleep_result=SRV_ERR_NOTSUP;
    wifi_update(&s);
    assert(!sleep_visible(&s));
    sleep_result=0;
    wifi_update(&s);
    assert(sleep_visible(&s));
    wifi_mock=(struct srv_wifi_snapshot){0};
    s.capture_pending=true;
    global_menu_action(&s,GLOBAL_SLEEP);
    s.capture_pending=false;
    s.exiting=true;
    global_menu_action(&s,GLOBAL_SLEEP);
    s.exiting=false;
    assert(!sleep_requests);
    sleep_result=SRV_ERR_BUSY;
    global_menu_action(&s,GLOBAL_SLEEP);
    assert(sleep_requests==1 && s.sleep_available && !s.exiting && strstr(s.scene.notice,"Sleep unavailable"));
    sleep_result=0;
    global_menu_action(&s,GLOBAL_SLEEP);
    global_menu_action(&s,GLOBAL_SLEEP);
    assert(sleep_requests==2 && !sleep_visible(&s) && !s.exiting && !s.end_action);
    struct sleep_check check={.start=1};
    wifi_mock=(struct srv_wifi_snapshot){.adapter="Broadcom BCM4360",.owner=2,.generation=1,.count=1,.flags=SRV_WIFI_CONNECTED};
    wifi_update(&s);
    sleep_check_tick(&s,&check,1);
    sleep_result=SRV_ERR_BUSY;
    sleep_check_tick(&s,&check,5000001);
    assert(!check.requested && !s.exiting);
    sleep_result=0;
    sleep_check_tick(&s,&check,6000001);
    sleep_check_tick(&s,&check,11000001);
    assert(check.requested && !s.exiting && sleep_requests==4);
    sleep_check_tick(&s,&check,18000001);
    assert(!check.since && !s.exiting);
    wifi_mock.generation=2;
    wifi_update(&s);
    sleep_check_tick(&s,&check,20000001);
    assert(!check.since);
    wifi_mock.owner++;
    sleep_check_tick(&s,&check,21000001);
    sleep_check_tick(&s,&check,26000001);
    assert(check.requested==2 && !check.done && !s.exiting && sleep_requests==5);
    sleep_check_tick(&s,&check,32000001);
    assert(!check.since && !s.exiting);
    wifi_mock.generation=3;
    sleep_check_tick(&s,&check,32500001);
    assert(!check.since && !s.exiting);
    wifi_mock.owner++;
    sleep_check_tick(&s,&check,33000001);
    sleep_check_tick(&s,&check,38000001);
    assert(check.done && s.exiting && sleep_requests==5);
    s.exiting=false;
    check=(struct sleep_check){.start=1};
    sleep_check_tick(&s,&check,90000001);
    assert(s.exiting && !check.requested && check.done && sleep_requests==5);
    wifi_mock=(struct srv_wifi_snapshot){0};
    puts("desktop-sleep: PASS bounded automatic menu request, busy retry, two fresh owners and three leases before exit");
    puts("desktop-sleep: PASS hidden, busy, exiting, refused and queued once without closing Home");
}
static void supervised_shutdown_policy(void) {
    struct session s={.session_child=1,.scene={.focus=-1,.apps=1},.children={42},.child_apps={DESK_APP_TEXT}};
    memset(&clipboard,0,sizeof(clipboard));alive=1;reaped=0;queue_full=0;send_allow=-1;sends=0;
    desk_damage_init(&s.damage,1280,800);desk_menu_init(&s.scene.menu);desk_palette_init(&s.scene.launcher);
    global_menu_action(&s,GLOBAL_SHUTDOWN);assert(!s.exiting);
    global_menu_action(&s,GLOBAL_SWITCH_PROFILE);assert(s.exiting && s.end_action==DESKTOP_SESSION_SWITCH);
    s.poweroff_available=1;global_menu_action(&s,GLOBAL_SHUTDOWN);
    assert(s.end_action==DESKTOP_SESSION_SWITCH); /* an in-flight action is not replaced */
    waited_status=137;service(&s);assert(s.exiting && s.children[0]==42); /* no wait result yet */
    alive=0;service(&s);
    assert(!s.exiting && !s.end_action && !s.children[0] && s.child_errors==1 && strstr(s.scene.notice,"an app failed"));
    global_menu_action(&s,GLOBAL_SWITCH_PROFILE);assert(s.exiting); /* acknowledged prior failure is not sticky */
    s.children[0]=42;waited_status=0;service(&s);assert(s.exiting && !s.children[0]);
    s.exiting=0;s.children[0]=42;waited_status=17;service(&s);assert(!s.exiting && !s.children[0]);
    global_menu_action(&s,GLOBAL_SHUTDOWN);assert(s.exiting && s.end_action==DESKTOP_SESSION_SHUTDOWN);
    global_menu_action(&s,GLOBAL_CANCEL_END);assert(!s.exiting && !s.end_action);
    global_menu_action(&s,GLOBAL_SWITCH_PROFILE);assert(s.exiting); /* historical command/app errors do not poison retry */
    s.children[0]=42;s.child_apps[0]=0;service(&s);assert(s.exiting); /* not a registered GUI app */
    s.session_child=0;s.children[0]=42;s.child_apps[0]=DESK_APP_TEXT;service(&s);assert(s.exiting); /* legacy diagnostic policy */
    waited_status=0;alive=1;sends=0;

    s=(struct session){.session_child=1,.scene={.focus=0,.apps=1},.exiting=1};
    desk_damage_init(&s.damage,1280,800);desk_menu_init(&s.scene.menu);desk_palette_init(&s.scene.launcher);
    for(int i=0;i<2;i++) {
        s.clients[i]=(struct client){.pid=42,.window=(uint64_t)i+1,.identity=(uint64_t)i+1};
        s.scene.windows[i]=(struct desktop_window){.visible=1,.application=DESK_APP_TEXT,.z=i+1,.frame={32,64,402,325}};
    }
    launcher_open(&s);assert(!s.scene.launcher_open); /* new app launcher stays paused */
    struct srv_key_event tab={.flags=SRV_KEY_DOWN_EVENT,.usage=SRV_KEY_TAB,.modifiers=SRV_KEY_ALT};
    assert(navigation_key(&s,&tab) && s.switching && s.scene.launcher_open);
    struct srv_key_event release={.usage=0xe2};
    assert(navigation_key(&s,&release) && !s.switching && s.scene.focus==1 && s.exiting);
    strcpy(executed_path,"paused");spawn_app(&s,DESK_APP_TEXT,"");assert(!strcmp(executed_path,"paused"));
    puts("desktop-supervised-shutdown: PASS confirmed app failure retains session, retry, ordinary statuses and keyboard focus while launches pause");
}
static void dynamic_registry(void) {
    static struct session s;
    s=(struct session){.dynamic=1,.registry_budget=DESK_REGISTRY_BYTES,.scene={.apps=1,.focus=-1}};
    desk_damage_init(&s.damage,1280,800);desk_menu_init(&s.scene.menu);desk_palette_init(&s.scene.launcher);
    alive=1;queue_full=0;send_allow=-1;sends=0;alloc_fail=0;
    /* Refuse at either mapping without changing capacity, tables or accounting. */
    for(unsigned fail=1;fail<=2;fail++) {
        registry_fail_at=registry_calls+fail;
        assert(!windows_grow(&s) && session_capacity(&s)==16 && !s.records && !s.registry_bytes && !registry_live);
    }
    registry_fail_at=0;assert(windows_grow(&s) && session_capacity(&s)==32);
    struct client *held=session_client(&s,31);struct desktop_window *held_window=desktop_window_at(&s.scene,31);
    held->pid=42;held->identity=32;held->clipboard.pid=42;clipboard.writer=&held->clipboard;
    assert(windows_grow(&s) && windows_grow(&s) && session_capacity(&s)==128);
    assert(session_client(&s,31)==held && desktop_window_at(&s.scene,31)==held_window && clipboard.writer==&held->clipboard);
    clipboard.writer=NULL;
    for(int i=0;i<128;i++) {
        struct client *c=session_client(&s,i);struct desktop_window *w=desktop_window_at(&s.scene,i);
        c->pid=42;c->window=i+1;c->identity=i+1;
        w->visible=1;w->z=i+1;w->frame=(struct desk_rect){40,80,282,285};
        snprintf(w->title,sizeof(w->title),"Document %03d",i+1);
    }
    s.window_serial=128;s.scene.focus=127;s.children[0]=42;s.child_mode[0]=2;
    global_menu_rebuild(&s);launcher_catalog(&s);
    assert(s.scene.menu.count>128 && s.scene.launcher.count==128+DESK_APP_COUNT);
    for(int i=0;i<128;i++) {
        unsigned found=0;for(unsigned j=0;j<s.scene.menu.count;j++)found+=s.scene.menu.items[j].id==GLOBAL_WINDOW+(unsigned)i+1;
        assert(found==1);
    }
    desk_text_buffer_set(&s.scene.launcher.text,"Document 128",12);desk_palette_filter(&s.scene.launcher);
    assert(s.scene.launcher.list.count==1 && s.scene.launcher.visible[0].id==128+DESK_APP_COUNT);
    assert(hit(&s,80,120)==127);
    global_menu_action(&s,GLOBAL_WINDOW+100);assert(s.scene.focus==99);
    assert(window_lifetime_valid(&s,99,100));
    session_client(&s,99)->identity=1000;
    assert(!window_lifetime_valid(&s,99,100));
    s.scene.focus=127;global_menu_action(&s,GLOBAL_WINDOW+100);assert(s.scene.focus==127);
    s.scene.launcher_open=1;s.overlay_return=99;s.overlay_identity=100;launcher_close(&s);assert(s.scene.focus==127);
    /* Child records grow independently; window records/clipboard remain stable. */
    for(int i=0;i<16;i++)s.children[i]=42+i;
    assert(child_slot(&s)==16 && children_capacity(&s)==32 && session_capacity(&s)==128);
    *session_children(&s,31)=999;
    uint64_t *child= session_children(&s,31);
    assert(children_grow(&s) && children_capacity(&s)==64 && session_children(&s,31)==child && *child==999);
    uint64_t before=s.registry_bytes;unsigned calls=registry_calls;
    s.registry_budget=before;
    assert(!windows_grow(&s) && !children_grow(&s) && registry_calls==calls && s.registry_bytes==before);
    s.children[0]=42;s.child_mode[0]=2;s.child_last_window[0]=128;s.child_reply[0]=(struct desk_packet){0};
    struct desk_packet open=desk_packet_new(DESK_OPEN);open.window=129;open.value=DESK_OPEN_CONNECTION;
    incoming(&s,42,&open);
    assert(s.child_reply[0].value==DESK_OPEN_CAPACITY && session_capacity(&s)==128 && session_client(&s,31)==held);
    s.registry_budget=DESK_REGISTRY_BYTES;
    for(unsigned fail=1;fail<=2;fail++) {
        registry_fail_at=registry_calls+fail;
        assert(!windows_grow(&s) && s.registry_bytes==before && session_capacity(&s)==128 && session_client(&s,31)==held);
    }
    registry_fail_at=0;
    assert(registry_live_bytes==s.registry_bytes);
    cache_free(&s);registry_destroy(&s);
    assert(!s.registry_bytes && !registry_live && !registry_live_bytes && session_capacity(&s)==16);
    puts("desktop-registry: PASS 128 stable records, independent child growth, full menu/search, stale identities, quota/mapping failure and complete retirement");
}

/* Exercise the compositor as the routing authority, independently of the
 * client receiver tests and the successful real-app VM route. */
static struct session *route_fixture(void) {
    static struct session s;
    memset(&s,0,sizeof(s));assert(srv_profile_session_init(&s.profile,DESK_RAM_HOME,NULL));memset(&clipboard,0,sizeof(clipboard));
    alive=1;queue_full=0;send_allow=-1;sends=0;execute_result=-1;
    strcpy(executed_path,"untouched");executed_argument[0]=0;
    s.scene.apps=1;s.scene.focus=0;s.home=DESK_RAM_HOME;assert(srv_profile_session_init(&s.profile,s.home,NULL));
    desk_damage_init(&s.damage,1280,800);
    for(int i=0;i<2;i++) {
        s.clients[i].pid=42;s.clients[i].window=i+1;s.clients[i].identity=i+1;
        s.clients[i].progress=now;
        s.scene.windows[i].visible=1;s.scene.windows[i].frame=(struct desk_rect){20+i*50,60,402,325};
    }
    s.scene.windows[0].application=DESK_APP_TEXT;
    s.scene.windows[1].application=DESK_APP_FILES;
    struct desk_packet p=desk_packet_new(DESK_APP_SERVICE);p.value=DESK_SERVICE_OPEN_DOCUMENT;
    incoming(&s,42,&p);assert(s.clients[0].service_bits==DESK_SERVICE_OPEN_DOCUMENT);
    p.window=2;incoming(&s,42,&p);assert(!s.clients[1].service_bits);
    return &s;
}
static void route_from_files(struct session *s,const char *path) {
    size_t length=strlen(path)+1;
    for(size_t offset=0;offset<length;) {
        struct desk_packet p=desk_packet_new(DESK_LAUNCH);p.window=2;p.value=DESK_APP_TEXT;
        desk_handoff_set(&p,(struct desk_file_identity){19,57});
        size_t n=length-offset>sizeof(p.text)?sizeof(p.text):length-offset;
        p.serial=offset;p.height=n;p.width=offset+n==length;
        memcpy(p.text,path+offset,n);incoming(s,42,&p);offset+=n;
    }
}
static void text_drop_routing(void) {
    struct session *s=route_fixture();
    s->scene.focus=1;
    s->clients[0].pid=s->children[0]=77;s->children[1]=42;
    s->scene.windows[0].frame.x=620;
    for(int i=0;i<2;i++) {
        s->scene.windows[i].application=0;
        s->child_editor[i]=i+1;
        strcpy(s->child_extensions[i]," txt ");
    }
    struct desk_packet packet=desk_packet_new(DESK_TEXT_DROP);
    packet.window=2;packet.width=90;packet.value=DESK_DROP_MOVE;
    memset(packet.text,'a',sizeof(packet.text));
    s->modifiers=SRV_KEY_SHIFT;
    struct client *dest=&s->clients[0];
    for(int attempt=0;attempt<4;attempt++) {
        pointer_at(s,140,200,MOUSE_LEFT,1);pointer_at(s,700,200,0,0);
        assert(s->drop.source==2 && s->drop.target==1 && s->drop.action==DESK_DROP_MOVE);
        packet.serial=s->drop.serial;packet.height=0;
        incoming(s,42,&packet);
        assert(!dest->input_count);
        packet.height=attempt==0?87:88;
        if(attempt==1)packet.text[0]=(char)0xff;
        if(attempt==2)dest->identity++;
        incoming(s,42,&packet);
        if(attempt==2)dest->identity--;
        packet.text[0]='a';
        if(attempt!=3)assert(!dest->input_count);
    }
    assert(dest->input_count==2 && dest->input[1].height==88);
    assert(dest->input[0].x==79 && dest->input[0].y==96);
    struct desk_packet ack=desk_packet_new(DESK_TEXT_DROP);
    ack.value=DESK_DROP_MOVE;ack.serial=packet.serial;ack.window=2;
    incoming(s,42,&ack);assert(s->drop.source && s->scene.focus==1);
    ack.window=1;incoming(s,77,&ack);
    assert(!s->drop.source && s->scene.focus==0);
    unsigned count=s->clients[1].input_count;
    incoming(s,77,&ack);assert(count==s->clients[1].input_count);
    puts("text-drop: PASS validated chunks, destination coordinates, authenticated completion and replay");
}

static void editor_drop_routing(void) {
    struct session *s=route_fixture();
    s->scene.focus=1;
    s->scene.windows[0].application=0;
    s->scene.windows[0].frame.x=620;
    s->clients[0].pid=s->children[0]=77;
    s->clients[0].service_bits=0;
    strcpy(s->child_extensions[0]," txt md ");
    struct desk_packet path=desk_packet_new(DESK_LAUNCH);
    path.surface=DESK_LAUNCH_DOCUMENT_DROP;path.window=2;path.width=1;
    strcpy(path.text,"/fat/notes.TXT");path.height=strlen(path.text)+1;
    path.value=1;incoming(s,42,&path);assert(!s->clients[0].open_request);
    pointer_at(s,140,200,MOUSE_LEFT,1);
    pointer_cancel(s);pointer_at(s,700,200,0,0);
    assert(!s->drop.source);
    pointer_at(s,140,200,MOUSE_LEFT,1);pointer_at(s,700,65,0,0);
    assert(!s->drop.source); /* title bar */
    pointer_at(s,140,200,MOUSE_LEFT,1);pointer_at(s,700,200,0,0);
    assert(s->drop.source==2 && s->drop.target==1);
    path.value=s->drop.serial;
    s->clients[0].identity++;incoming(s,42,&path);
    assert(!s->clients[0].open_request && !s->drop.source);
    pointer_at(s,140,200,MOUSE_LEFT,1);pointer_at(s,700,200,0,0);
    path.value=s->drop.serial;now+=101;incoming(s,42,&path);
    assert(!s->clients[0].open_request);
    pointer_at(s,140,200,MOUSE_LEFT,1);pointer_at(s,700,200,0,0);
    path.value=s->drop.serial;strcpy(path.text,"/fat/notes.bin");incoming(s,42,&path);
    assert(!s->clients[0].open_request);
    strcpy(path.text,"/fat/notes.TXT");
    pointer_at(s,140,200,MOUSE_LEFT,1);pointer_at(s,700,200,0,0);
    incoming(s,42,&path);assert(!s->clients[0].open_request); /* previous serial */
    path.value=s->drop.serial;incoming(s,42,&path);
    assert(s->clients[0].open_request && !strcmp(s->clients[0].open_path,path.text));
    assert(!s->drop.source && !s->scene.focus);
    s->clients[0].open_request=0;s->scene.focus=1;
    incoming(s,42,&path);assert(!s->clients[0].open_request); /* replay */
    static struct lifecycle_worker worker;
    s->worker=&worker;s->child_editor[0]=2;
    for(unsigned trial=0;trial<4;trial++) {
        pointer_at(s,140,200,MOUSE_LEFT,1);pointer_at(s,700,200,0,0);
        desk_handoff_set(&path,(struct desk_file_identity){19,57});
        path.value=s->drop.serial|(1u<<DESK_DROP_SHIFT);
        strcpy(path.text,"/fat/notes.TXT");incoming(s,42,&path);
        assert(!s->clients[0].open_request && worker.launch[0].state==LIFE_IDLE);
        if(trial==3)desk_handoff_set(&path,(struct desk_file_identity){20,57});
        if(trial!=0)path.value=s->drop.serial;
        if(trial!=1)strcpy(path.text,trial==2?"/fat/other.bin":"/fat/other.txt");
        incoming(s,42,&path);
        if(trial!=3)assert(!s->clients[0].open_request && !s->drop.source && worker.launch[0].state==LIFE_IDLE);
    }
    assert(s->clients[0].open_request && !strcmp(s->clients[0].open_path,"/fat/notes.TXT"));
    assert(worker.launch[0].state==LIFE_QUEUED && !strcmp(worker.launch[0].path,"/fat/other.txt"));
    assert(!strcmp(worker.launch[0].bundle,"/fat/apps/QtEditor.app"));
    assert(s->clients[0].open_identity.device==19 && s->clients[0].open_identity.inode==57);
    assert(worker.launch[0].identity.device==20 && worker.launch[0].identity.inode==57);
    puts("editor-drop: PASS capture, cancellation, targeting, expiry, replay and validated file batches");
}
static void document_routing_failures(void) {
    struct session *s=route_fixture();
    s->clients[0].input_head=DESK_INPUT_QUEUE-1; /* Chunk pair wraps the ring. */
    char path[160];memset(path,'a',sizeof(path));path[0]='/';path[159]=0;
    route_from_files(s,path);
    struct client *c=&s->clients[0];uint64_t request=c->open_request;
    assert(request && c->input_count==2 && !strcmp(c->open_path,path));
    char assembled[160];unsigned length=0;
    for(unsigned n=0;n<c->input_count;n++) {
        const struct desk_packet *p=&c->input[(c->input_head+n)%DESK_INPUT_QUEUE];
        assert(p->type==DESK_OPEN_DOCUMENT && p->window==1 && p->input_serial==request);
        assert(desk_handoff_get(p).device==19 && desk_handoff_get(p).inode==57);
        assert(p->serial==length && p->width==(n+1==c->input_count));
        assert(p->height && p->height<=sizeof(p->text));
        memcpy(assembled+length,p->text,p->height);length+=p->height;
    }
    assert(length==sizeof(path) && !memcmp(assembled,path,sizeof(path)));
    strcpy(path,"/changed-after-send");assert(strcmp(c->open_path,path));
    assert(!route_document(s,DESK_APP_TEXT,"/second.txt",(struct desk_file_identity){0}) && c->open_request==request);
    struct desk_packet reply=desk_packet_new(DESK_OPEN_DOCUMENT_REPLY);reply.serial=request;
    incoming(s,777,&reply);assert(c->open_request==request); /* Different owner. */
    reply.window=2;incoming(s,42,&reply);assert(c->open_request==request); /* Same-PID sibling. */
    reply.window=1;reply.serial=request+1;incoming(s,42,&reply);assert(c->open_request==request);
    reply.serial=request;reply.value=2;incoming(s,42,&reply);assert(c->open_request==request);
    reply.value=0;incoming(s,42,&reply);assert(!c->open_request && !strcmp(executed_path,"untouched"));
    reply.value=1;incoming(s,42,&reply);assert(!strcmp(executed_path,"untouched")); /* Late duplicate. */

    /* Only a matching explicit refusal permits a new instance, with the copied
     * original path. A stale reply cannot refuse a newer request. */
    route_from_files(s,"/refused.txt");request=c->open_request;assert(request>reply.serial);
    incoming(s,42,&reply);assert(c->open_request==request && !strcmp(executed_path,"untouched"));
    reply.serial=request;incoming(s,42,&reply);
    assert(!c->open_request && !strcmp(executed_argument,"/refused.txt"));
    assert(launched_identity.device==19 && launched_identity.inode==57);
    strcpy(executed_path,"untouched");incoming(s,42,&reply);assert(!strcmp(executed_path,"untouched"));

    /* Same inode on a different device must not reach exec on fallback. */
    s=route_fixture();s->clients[0].service_bits=0;
    launch_device=20;route_from_files(s,"/changed.txt");launch_device=19;
    assert(!strcmp(executed_path,"untouched") && !s->clients[0].open_request);
    struct desk_packet part=desk_packet_new(DESK_LAUNCH);
    part.value=DESK_APP_TEXT;part.height=1;part.text[0]='/';
    desk_handoff_set(&part,(struct desk_file_identity){19,57});
    assert(!launch_segment(&s->clients[1],42,&part));
    part.serial=1;part.width=1;part.text[0]=0;
    desk_handoff_set(&part,(struct desk_file_identity){20,57});
    assert(launch_segment(&s->clients[1],42,&part)<0 && !s->clients[1].launch_length);

    /* Queue headroom refuses routing without consuming an ID or closing an
     * existing document. It must not partially enqueue a long path. */
    s=route_fixture();c=&s->clients[0];
    for(unsigned n=0;n<DESK_INPUT_QUEUE-4;n++)queue_input(s,0,desk_packet_new(DESK_KEY));
    unsigned queued=c->input_count;uint64_t serial=s->activation_serial;
    assert(!route_document(s,DESK_APP_TEXT,"/pressure.txt",(struct desk_file_identity){0}));
    assert(c->input_count==queued && !c->open_request && !c->closing && s->activation_serial==serial);
    c->input_count=0;s->activation_serial=UINT64_MAX;
    assert(!route_document(s,DESK_APP_TEXT,"/exhausted.txt",(struct desk_file_identity){0}) && !c->open_request);
    s->activation_serial=0;assert(!route_document(s,DESK_APP_TEXT,"relative.txt",(struct desk_file_identity){0}));
    char oversized[161];memset(oversized,'x',sizeof(oversized));oversized[0]='/';oversized[160]=0;
    assert(!route_document(s,DESK_APP_TEXT,oversized,(struct desk_file_identity){0}) && !s->activation_serial);

    /* A timeout is uncertain delivery, never permission to replay an Open.
     * Even a subsequent refusal of the old request cannot spawn a duplicate. */
    s=route_fixture();c=&s->clients[0];route_from_files(s,"/uncertain.txt");
    reply.serial=c->open_request;reply.value=1;now+=1001;service(s);
    assert(!c->open_request && !c->service_bits && !c->closing);
    assert(strstr(s->scene.notice,"not confirmed") && !strcmp(executed_path,"untouched"));
    incoming(s,42,&reply);assert(!strcmp(executed_path,"untouched"));
    assert(!route_document(s,DESK_APP_TEXT,"/next.txt",(struct desk_file_identity){0}));

    /* Closing/exiting must not resurrect a refused target behind shutdown.
     * Incoming file-launch messages are ignored once desktop exit begins. */
    s=route_fixture();c=&s->clients[0];route_from_files(s,"/exit.txt");
    reply.serial=c->open_request;s->exiting=1;incoming(s,42,&reply);
    assert(!c->open_request && !strcmp(executed_path,"untouched"));
    route_from_files(s,"/after-exit.txt");assert(!c->open_request && !strcmp(executed_path,"untouched"));
    s=route_fixture();c=&s->clients[0];route_from_files(s,"/close.txt");
    reply.serial=c->open_request;c->closing=1;incoming(s,42,&reply);
    assert(!c->open_request && !strcmp(executed_path,"untouched"));
    assert(!route_document(s,DESK_APP_TEXT,"/closing.txt",(struct desk_file_identity){0}));

    /* Fragment errors reset the sender's assembler without publishing an
     * incomplete path or spawning a fallback with untrusted trailing bytes. */
    s=route_fixture();c=&s->clients[0];
    struct desk_packet fragment=desk_packet_new(DESK_LAUNCH);fragment.window=2;
    fragment.value=DESK_APP_TEXT;fragment.height=5;memcpy(fragment.text,"/part",5);
    incoming(s,42,&fragment);assert(s->clients[1].launch_length==5 && !c->open_request);
    fragment.serial=4;fragment.width=1;fragment.height=2;memcpy(fragment.text,"x",2);
    incoming(s,42,&fragment);assert(!s->clients[1].launch_length && !c->open_request);
    fragment.serial=0;fragment.height=5;memcpy(fragment.text,"/a\0b",5);
    incoming(s,42,&fragment);assert(!c->open_request && !strcmp(executed_path,"untouched"));
    c->parent_window=99;assert(!route_document(s,DESK_APP_TEXT,"/dialog.txt",(struct desk_file_identity){0}));
    c->parent_window=0;c->service_bits=0;assert(!route_document(s,DESK_APP_TEXT,"/unregistered.txt",(struct desk_file_identity){0}));

    s=route_fixture();route_from_files(s,"/retired.txt");forget(s,0);
    assert(!s->clients[0].pid && strstr(s->scene.notice,"before confirming"));
    assert(!strcmp(executed_path,"untouched"));
    sends=0;execute_result=-1;
    puts("desktop-document-route: PASS copied chunks, authenticated replies, pressure, uncertainty and shutdown without replay");
}

static void persistent_render_timing(void) {
    struct loop_trace t={0};loop_trace_begin(&t,100,2,3,1);
    struct loop_render_record *r=&t.current.render;
    render_record_begin(r,200);r->damage=1;r->scale=1;
    render_record_mark(r,1,300);
    render_record_rect(r,0,310,500,100);render_record_rect(r,1,510,600,100);
    render_record_mark(r,2,700);render_record_mark(r,3,800);render_record_mark(r,4,900);
    assert(render_record_complete(r));
    t.current.capture=(struct loop_capture_record){.begin=1000,.end=1200,.valid=1,.id_before=2,.id_after=2};
    loop_trace_end(&t,700100,2,3,1);
    struct loop_record retained=t.worst;
    for(unsigned n=0;n<1000;n++) {
        uint64_t now=800000+n*1000;loop_trace_begin(&t,now,3,4,1);
        t.current.render.valid=99;t.current.capture.id_after=99;
        loop_trace_end(&t,now+10,3,4,1);assert(!memcmp(&t.worst,&retained,sizeof(retained)));
    }
    struct loop_render_record good=retained.render,bad=good;
    bad.next=2;render_record_rect(&bad,0,599,610,1);assert(!bad.valid);
    bad=good;bad.next=2;render_record_rect(&bad,0,610,600,1);assert(!bad.valid);
    bad=good;bad.next=2;bad.compose_us=UINT64_MAX;render_record_rect(&bad,0,610,620,1);assert(!bad.valid);
    bad=good;bad.next=2;bad.compose_pixels=UINT64_MAX;render_record_rect(&bad,0,610,620,1);assert(!bad.valid);
    bad=good;bad.next=2;render_record_mark(&bad,2,599);assert(!bad.valid);
    bad=good;bad.next=2;render_record_mark(&bad,3,700);assert(!bad.valid);
    bad=good;bad.upload_calls=0;assert(!render_record_complete(&bad));
    bad=good;bad.compose_us=401;assert(!render_record_complete(&bad));
    render_record_begin(&bad,0);assert(!bad.valid);
    render_record_begin(&bad,UINT64_MAX);assert(!bad.valid);
    capture_loop_log=1;loop_trace_report(&t,1);
    assert(strstr(captured_loop_log,"desktop-loop-render: seq=1 version=1 valid=1"));
    assert(strstr(captured_loop_log,"desktop-loop-capture: seq=1 version=1 valid=1"));
    capture_loop_log=0;
    puts("desktop-render-timing: PASS bounded callbacks, bad clocks/counts/overflow and retained same-loop attribution");
}

static void persistent_loop_timing(void) {
    struct loop_trace t={0};
    loop_trace_end(&t,100,0,0,0);assert(!t.samples);
    loop_trace_begin(&t,100,2,41,1);
    loop_trace_mark(&t,LOOP_WAIT,200);
    loop_trace_end(&t,500100,3,0,0);
    assert(t.worst.gap==500000 && !t.over_limit && t.worst.stage_us[LOOP_WAIT]==499900);
    uint64_t at=600100;
    loop_trace_begin(&t,at,3,42,3);
    for(unsigned stage=1;stage<LOOP_STAGE_COUNT;stage++) {
        at+=stage*10;loop_trace_mark(&t,stage,at);
    }
    t.current.wait=(struct loop_wait_record){.valid=1,.begin=at,.sleep_begin=at+10,
        .sleep_end=at+640000,.end=at+640010,.scheduler={.version=1,.ready_us=620000,.max_ready_us=620000}};
    at+=650000;loop_trace_end(&t,at,4,0,0);
    struct loop_record retained=t.worst;
    assert(retained.sequence==2 && retained.cycle==3 && retained.pid==42 && retained.phase==3);
    assert(retained.end_cycle==4 && retained.end_phase==0 && t.over_limit==1);
    uint64_t sum=0;for(unsigned n=0;n<LOOP_STAGE_COUNT;n++)sum+=retained.stage_us[n];
    assert(sum==retained.gap && sum==retained.end-retained.start);
    /* Shorter loops and repeated emission cannot erase a historical maximum. */
    capture_loop_log=1;
    for(unsigned n=0;n<1000;n++) {
        loop_trace_begin(&t,at,4+n,43+n,0);loop_trace_mark(&t,LOOP_MESSAGES,at+10);
        at+=1000;loop_trace_end(&t,at,5+n,0,0);loop_trace_report(&t,0);
        assert(!memcmp(&retained,&t.worst,sizeof(retained)) && t.over_limit==1);
        assert(strstr(captured_loop_log,"wait_us=650000 final=0\n"));
        assert(strstr(captured_loop_log,"desktop-loop-wait: seq=2 valid=1"));
        assert(strstr(captured_loop_log,"ready_us=620000"));
    }
    assert(t.samples==1002 && !t.invalid);
    /* A final early break still accounts the unfinished stage and full gap. */
    loop_trace_begin(&t,at,1004,2000,1);loop_trace_mark(&t,LOOP_RENDER,at+100);
    at+=800000;loop_trace_end(&t,at,1004,2000,1);loop_trace_report(&t,1);
    assert(t.worst.gap==800000 && t.worst.stage_us[LOOP_RENDER]==799900 && t.over_limit==2);
    assert(strstr(captured_loop_log,"render_us=799900 post_us=0 wait_us=0 final=1\n"));
    retained=t.worst;
    loop_trace_begin(&t,at,0,0,0);loop_trace_mark(&t,LOOP_INPUT,at-1);
    loop_trace_end(&t,at+900000,0,0,0);assert(t.invalid==1 && !memcmp(&retained,&t.worst,sizeof(retained)));
    loop_trace_begin(&t,at,0,0,0);loop_trace_end(&t,at-1,0,0,0);assert(t.invalid==2);
    memset(&t,255,sizeof(t));loop_trace_report(&t,1);
    assert(strstr(captured_loop_log,"wait_us=18446744073709551615 final=1\n"));
    assert(strstr(captured_loop_log,"desktop-loop-sched: seq=18446744073709551615"));
    assert(strstr(captured_loop_log,"late_ticks=18446744073709551615 final=1"));
    capture_loop_log=0;
    puts("desktop-loop-timing: PASS exact bound, conserved stages, 1000-loop retention, periodic/final records, partial exit, invalid clock and bounded formatting");
}
static void asynchronous_loop_report(void) {
    struct lifecycle_worker w={0};struct loop_trace trace={0};struct operation_trace operations={0};
    capture_loop_log=1;captured_loop_log[0]=0;
    assert(!life_report_submit(&w,&trace,&operations));
    loop_trace_begin(&trace,100,1,42,2);loop_trace_end(&trace,100100,1,42,2);
    assert(life_report_submit(&w,&trace,&operations));assert(!captured_loop_log[0]);
    loop_trace_begin(&trace,200000,2,43,1);loop_trace_end(&trace,800001,2,43,1);
    assert(!life_report_submit(&w,&trace,&operations));
    life_report_work(&w);assert(life_state(&w.report_state)==LIFE_IDLE);
    assert(strstr(captured_loop_log,"gap_us=100000 cycle=1 pid=42 phase=2"));
    assert(life_report_submit(&w,&trace,&operations));life_report_work(&w);
    assert(strstr(captured_loop_log,"over_limit=1") && strstr(captured_loop_log,"gap_us=600001 cycle=2 pid=43 phase=1"));
    capture_loop_log=0;puts("desktop-loop-report: PASS asynchronous immutable snapshot, busy refusal, retry and retained limit violation");
}
static void retained_operations(void) {
    struct lifecycle_worker w={0};struct session s={.worker=&w,.exiting=1,.exit_started_us=100,.launch_requests=3,.launch_started=1};
    s.capture.request.id=7;s.capture.started_us=100;s.capture.last_progress_us=250;s.capture.busy=1;s.capture.phase=CAPTURE_TEMP_VERIFY;
    s.capture.phase_us[CAPTURE_WRITE]=80;s.capture.sent=400;s.capture.progress_bytes=300;
    w.launch[0]=(struct life_launch){.state=LIFE_QUEUED,.application=DESK_APP_FILES,.queued_us=200};
    w.reap[0]=(struct life_reap){.state=LIFE_QUEUED,.pid=42,.queued_us=200,.begin_us=999,.end_us=999};
    s.clients[0]=(struct client){.pid=42,.window=2,.close_requested=1};
    s.message=(struct message_trace){.begin=100,.received=110,.end=450,.pid=42,.type=DESK_COMMIT,.result=1,
        .scheduler={.ready_us=300,.dispatches=2}};
    struct operation_trace t=operation_snapshot(&s,500);
    s.message.end=499;
    assert(t.message.end==450 && t.message.scheduler.ready_us==300);
    capture_loop_log=1;captured_loop_log[0]=0;operation_trace_report(&t,1);
    assert(strstr(captured_loop_log,"desktop-message-worst: version=1 snapshot_us=500 begin_us=100 received_us=110 end_us=450 pid=42"));
    assert(strstr(captured_loop_log,"ready_us=300 dispatches=2 exclusions=0 invalid=0 final=1"));
    capture_loop_log=0;
    assert(t.queued==1 && t.launch_age_us==300 && t.oldest_app==DESK_APP_FILES);
    assert(t.reap_queued==1 && t.reap_pid==42 && t.reap_queue_age_us==300 && !t.reap_run_age_us && !t.reap_completed_us);
    w.reap[0].begin_us=300;life_publish(&w.reap[0].state,LIFE_RUNNING);
    struct operation_trace running=operation_snapshot(&s,500);
    assert(running.reap_running==1 && !running.reap_queued && running.reap_run_age_us==200 && !running.reap_completed_us);
    w.reap[0].end_us=450;life_publish(&w.reap[0].state,LIFE_DONE);
    struct operation_trace done=operation_snapshot(&s,500);
    assert(done.reap_done==1 && !done.reap_running && done.reap_completed_us==150);
    assert(t.exiting && t.exit_age_us==400 && t.close_pid==42 && t.close_requested==1);
    assert(t.capture.id==7 && t.capture.busy && t.capture.age_us==400 && t.capture.progress_age_us==250 && t.capture.phases[CAPTURE_WRITE]==80);
    struct loop_trace trace={0};loop_trace_begin(&trace,1,0,0,0);loop_trace_end(&trace,2,0,0,0);
    assert(life_report_submit(&w,&trace,&t));s.capture.sent=900;w.launch[0].state=LIFE_IDLE;
    w.reap[0].state=LIFE_IDLE;w.reap[0].queued_us=499;
    assert(w.operations.capture.sent==400 && w.operations.queued==1); /* Frozen until worker consumes. */
    assert(w.operations.reap_queued==1 && w.operations.reap_queue_age_us==300 && !w.operations.reap_run_age_us);
    puts("desktop-operations: PASS pending capture/launch/close ages and immutable retained snapshot");
}
static struct capture_trace completion_trace(unsigned id,uint64_t start,uint64_t finish) {
    struct capture_trace c={.id=id,.started_us=start,.finished_us=finish,.status=DESK_CAPTURE_OK};
    c.phases[CAPTURE_RECEIVE]=10;c.phases[CAPTURE_WRITE]=finish-start-10;return c;
}
static void retained_capture_history(void) {
    struct session s={0};
    struct capture_trace c=completion_trace(1,100,140);
    capture_history_record(&s.capture_history,&c,42,150,1);
    c=completion_trace(2,200,260);capture_history_record(&s.capture_history,&c,43,270,1);
    c=completion_trace(3,300,400);capture_history_record(&s.capture_history,&c,44,410,1);
    assert(s.capture_history.count==3 && s.capture_history.completed==3 && !s.capture_history.invalid && !s.capture_history.dropped);
    assert(s.capture_history.rows[0].pid==42 && s.capture_history.rows[1].pid==43 && s.capture_history.rows[2].pid==44);
    assert(s.capture_history.rows[0].phases[CAPTURE_WRITE]==30 && s.capture_history.rows[1].phases[CAPTURE_WRITE]==50 && s.capture_history.rows[2].phases[CAPTURE_WRITE]==90);
    struct operation_trace t=operation_snapshot(&s,500);
    c.phases[CAPTURE_WRITE]=0;s.capture_history.rows[1].phases[CAPTURE_WRITE]=999;
    assert(t.capture_history.rows[1].phases[CAPTURE_WRITE]==50); /* Middle completion survives job reuse. */
    capture_loop_log=1;captured_loop_log[0]=0;capture_history_report(&t.capture_history,500,1);
    assert(strstr(captured_loop_log,"desktop-capture-history: version=1 snapshot_us=500 completed=3 count=3 dropped=0 invalid=0 final=1"));
    assert(strstr(captured_loop_log,"index=1 id=2 pid=43 started_us=200 finished_us=260 retired_us=270 result=1 status=0"));
    assert(strstr(captured_loop_log,"index=2 id=3 pid=44"));capture_loop_log=0;
    struct capture_history before=t.capture_history;
    c=completion_trace(4,500,600);capture_history_record(&t.capture_history,&c,45,610,1);
    assert(t.capture_history.completed==4 && t.capture_history.dropped==1 && t.capture_history.count==3 && !t.capture_history.invalid);
    assert(!memcmp(t.capture_history.rows,before.rows,sizeof(before.rows))); /* No eviction or behavior change after three. */
    struct capture_history bad={0};c=completion_trace(1,100,140);
    capture_history_record(&bad,&c,42,150,1);capture_history_record(&bad,&c,42,150,1);assert(bad.invalid);
    bad=(struct capture_history){0};capture_history_record(&bad,&c,0,150,1);assert(bad.invalid);
    bad=(struct capture_history){0};capture_history_record(&bad,&c,42,130,1);assert(bad.invalid);
    bad=(struct capture_history){0};c.retiring=42;capture_history_record(&bad,&c,42,150,1);assert(bad.invalid);c.retiring=0;
    bad=(struct capture_history){0};c.phases[CAPTURE_WRITE]=UINT64_MAX;capture_history_record(&bad,&c,42,150,1);assert(bad.invalid);
    bad=(struct capture_history){.completed=UINT64_MAX};c=completion_trace(1,100,140);
    capture_history_record(&bad,&c,42,150,-1);assert(bad.invalid && bad.completed==UINT64_MAX && bad.rows[0].result==-1);
    /* Every maximum-width output row must remain below the atomic1KiB writer
     * bound. Values here intentionally model malformed timing, not a pass. */
    struct capture_history wide={.count=3,.completed=UINT64_MAX,.dropped=UINT64_MAX,.invalid=1};
    for(unsigned i=0;i<3;i++) {
        struct capture_completion *q=&wide.rows[i];
        q->id=q->status=UINT32_MAX;q->pid=q->started_us=q->finished_us=q->retired_us=UINT64_MAX;q->result=-1;
        for(unsigned j=1;j<CAPTURE_PHASE_COUNT;j++)q->phases[j]=UINT64_MAX;
    }
    capture_loop_log=1;captured_loop_log[0]=0;capture_history_report(&wide,UINT64_MAX,1);capture_loop_log=0;
    puts("desktop-capture-history: PASS three terminal immutable identities/phases, retained middle, copied reports, overflow/drop/clock rejection and bounded rows");
}
static struct srv_key_event navigation_event(unsigned usage,unsigned modifiers,unsigned flags) {
    return (struct srv_key_event){.usage=usage,.modifiers=modifiers,.flags=flags};
}
static void window_navigation(void) {
    static struct session s;
    s=(struct session){.dynamic=1,.registry_budget=DESK_REGISTRY_BYTES,.scene={.apps=1,.focus=-1}};
    desk_damage_init(&s.damage,1280,800);desk_menu_init(&s.scene.menu);desk_palette_init(&s.scene.launcher);
    while(session_capacity(&s)<128)assert(windows_grow(&s));
    for(int i=0;i<80;i++) {
        *session_client(&s,i)=(struct client){.pid=42,.identity=i+1,.window=i+1};
        *desktop_window_at(&s.scene,i)=(struct desktop_window){.visible=1,.application=i%2?DESK_APP_FILES:DESK_APP_TEXT,.z=i+1,.frame={32,64,602,365}};
        snprintf(desktop_window_at(&s.scene,i)->title,96,"Document %d",i+1);
    }
    s.scene.stack_serial=80;focus(&s,79);
    struct srv_key_event key=navigation_event(SRV_KEY_TAB,SRV_KEY_ALT,SRV_KEY_DOWN_EVENT);
    assert(navigation_key(&s,&key) && s.switching && s.scene.focus==-1 && s.scene.launcher.list.count==80);
    assert(s.scene.launcher.visible[s.scene.launcher.list.selected].id==79+DESK_APP_COUNT);
    uint64_t first=s.scene.launcher.visible[0].id;global_menu_rebuild(&s);focus(&s,3);
    assert(s.overlay_return==79 && s.scene.launcher.visible[0].id==first); /* No focus steal or reorder. */
    for(int n=0;n<78;n++)assert(navigation_key(&s,&key));
    assert(s.scene.launcher.visible[s.scene.launcher.list.selected].id==1+DESK_APP_COUNT);
    key.flags=0;key.usage=0xe2;key.modifiers=0;
    assert(navigation_key(&s,&key) && !s.switching && s.scene.focus==0); /* Commit on modifier release. */
    key=navigation_event(SRV_KEY_TAB,SRV_KEY_ALT,SRV_KEY_DOWN_EVENT);navigation_key(&s,&key);
    assert(s.scene.launcher.visible[s.scene.launcher.list.selected].id==80+DESK_APP_COUNT); /* MRU previous. */
    key=navigation_event(SRV_KEY_ESCAPE,SRV_KEY_ALT,SRV_KEY_DOWN_EVENT);assert(navigation_key(&s,&key) && s.scene.focus==0);
    key=navigation_event(SRV_KEY_TAB,SRV_KEY_ALT|SRV_KEY_SHIFT,SRV_KEY_DOWN_EVENT);navigation_key(&s,&key);
    assert(s.scene.launcher.visible[s.scene.launcher.list.selected].id==2+DESK_APP_COUNT);
    key=navigation_event(0,0,SRV_KEY_CANCEL);navigation_key(&s,&key);assert(!s.switching && s.scene.focus==0);
    /* A reused slot cannot activate the old snapshot identity. */
    key=navigation_event(SRV_KEY_TAB,SRV_KEY_ALT,SRV_KEY_DOWN_EVENT);navigation_key(&s,&key);
    session_client(&s,79)->identity=1000;
    key=navigation_event(0xe2,0,0);navigation_key(&s,&key);assert(s.scene.focus==0);
    /* Same-app order visits all roots in both directions, skipping other apps. */
    key=navigation_event(0x35,SRV_KEY_META,SRV_KEY_DOWN_EVENT);navigation_key(&s,&key);assert(s.scene.focus==2);
    navigation_key(&s,&key);assert(s.scene.focus==4);
    key.modifiers|=SRV_KEY_SHIFT;navigation_key(&s,&key);assert(s.scene.focus==2);
    /* A modal is one task with its parent; minimization hides the whole group. */
    *session_client(&s,80)=(struct client){.pid=42,.identity=81,.window=81,.parent_window=3};
    *desktop_window_at(&s.scene,80)=(struct desktop_window){.visible=1,.dialog=1,.application=DESK_APP_TEXT,.frame={80,100,400,300}};
    focus(&s,2);assert(s.scene.focus==80);
    unsigned checked=0;for(unsigned n=0;n<s.scene.menu.count;n++)if(s.scene.menu.items[n].id==GLOBAL_WINDOW+3)checked=(s.scene.menu.items[n].flags&DESK_MENU_CHECKED)!=0;
    assert(checked);launcher_catalog(&s);assert(s.scene.launcher.count==80+DESK_APP_COUNT); /* No extra modal task. */
    unsigned input_before=session_client(&s,80)->input_count;
    key=navigation_event(0x1a,SRV_KEY_META,SRV_KEY_DOWN_EVENT);assert(navigation_key(&s,&key));
    assert(session_client(&s,80)->close_requested && session_client(&s,80)->input_count==input_before+1);
    assert(session_client(&s,80)->input[(session_client(&s,80)->input_head+input_before)%DESK_INPUT_QUEUE].type==DESK_CLOSE_REQUEST);
    navigation_key(&s,&key);assert(session_client(&s,80)->input_count==input_before+1); /* Repeated press deduplicated. */
    key.modifiers=SRV_KEY_CTRL;assert(!navigation_key(&s,&key));
    session_client(&s,80)->close_requested=0;
    key=navigation_event(0x10,SRV_KEY_META,SRV_KEY_DOWN_EVENT);navigation_key(&s,&key);
    assert(desktop_window_at(&s.scene,2)->minimized && desktop_window_at(&s.scene,80)->minimized && s.scene.focus==4);
    focus(&s,2);assert(s.scene.focus==80 && !desktop_window_at(&s.scene,2)->minimized);
    forget(&s,80);assert(s.scene.focus==2); /* Modal closure restores its own parent. */
    focus(&s,6);focus(&s,8);desktop_window_at(&s.scene,6)->minimized=1;
    forget(&s,8);assert(s.scene.focus==2 && desktop_window_at(&s.scene,6)->minimized); /* No hidden resurrection. */
    key=navigation_event(SRV_KEY_F2,SRV_KEY_CTRL,SRV_KEY_DOWN_EVENT);assert(navigation_key(&s,&key) && s.scene.menu.open==0);
    key=navigation_event(SRV_KEY_ESCAPE,0,SRV_KEY_DOWN_EVENT);assert(desk_menu_key(&s.scene.menu,&key).consumed);
    for(int j=0;j<session_capacity(&s);j++)if(session_client(&s,j)->pid)desktop_window_at(&s.scene,j)->minimized=1;
    char minimized_label[96];window_label(&s,2,minimized_label,sizeof(minimized_label));assert(!strncmp(minimized_label,"[Minimized] ",12));
    memset(desktop_window_at(&s.scene,2)->title,'a',94);memcpy(desktop_window_at(&s.scene,2)->title+82,"\xc3\xa9",3);
    window_label(&s,2,minimized_label,sizeof(minimized_label));assert(desk_text_utf8_valid(minimized_label,strlen(minimized_label)) && strlen(minimized_label)==94);
    focus_best(&s);assert(s.scene.focus==-1);
    key=navigation_event(SRV_KEY_TAB,SRV_KEY_ALT,SRV_KEY_DOWN_EVENT);navigation_key(&s,&key);
    assert(s.switching && s.scene.launcher.choose_only && !s.scene.launcher.query.enabled && s.scene.launcher.list.count==79);
    key=navigation_event(0xe2,0,0);navigation_key(&s,&key);assert(s.scene.focus>=0 && !desktop_window_at(&s.scene,s.scene.focus)->minimized);
    registry_destroy(&s);assert(!registry_live);
    puts("desktop-navigation: PASS 80-entry stable MRU/reverse/cancel, stale identity refusal, same-app cycle, grouped minimize, focus fallback and keyboard menu");
}
static void deferred_ui_diagnostics(void) {
    struct lifecycle_worker w={0};struct session s={.worker=&w,.trace=1,.startup_trace=1,.scene={.focus=-1}};
    s.children[0]=42;desk_damage_init(&s.damage,800,600);
    struct desk_packet p=desk_packet_new(DESK_OPEN);p.window=1;p.width=720;p.height=480;strcpy(p.text,"Backpressure");
    slow_console_probe=1;slow_console_calls=0;uint64_t start=now;
    struct lifecycle_worker baseline_worker={0};
    struct session baseline={.worker=&baseline_worker,.trace=1,.startup_trace=1,.scene={.focus=-1}};
    baseline.children[0]=42;desk_damage_init(&baseline.damage,800,600);
    incoming(&baseline,42,&p);assert(baseline.clients[0].pid==42 && now-start>=60 && slow_console_calls);
    start=now;slow_console_calls=0;ui_logger=&w;
    incoming(&s,42,&p);
    assert(s.clients[0].pid==42 && s.clients[0].configure && now==start && !slow_console_calls);
    /* Formatting and queueing never call the stalled backend; the worker owns
     * all console delay and cannot overwrite a record still being emitted. */
    life_log_work(&w);assert(slow_console_calls && now>start);
    for(unsigned n=0;n<LIFE_LOG_SLOTS;n++)assert(life_log_submit(&w,"retained\n"));
    unsigned at=w.log_write;assert(!life_log_submit(&w,"overflow\n") && w.log_dropped==1);
    assert(!strcmp(w.logs[at].text,"retained\n"));
    unsigned calls=slow_console_calls;life_report_work(&w);assert(slow_console_calls-calls==LIFE_LOG_SLOTS);
    assert(life_state(&w.logs[w.log_read].state)==LIFE_IDLE && life_log_submit(&w,"after drain\n"));
    life_log_work(&w);ui_logger=NULL;slow_console_probe=0;now=1;
    puts("desktop-ui-log: PASS controlled600ms backend, window-open returns without console delay, FIFO ownership, wrap, full refusal, drain and recovery");
}
static void live_layout_tests(void) {
    struct session s={0};
    struct gfx_info info={.width=1600,.height=1200,.flags=GFX_FLAG_LIVE_OUTPUTS};
    struct desk_canvas canvas={.width=1600,.height=1200};
    s.display.canvas=&canvas;s.display.info=&info;s.scale=1;
    s.scene.apps=1;s.preferences.initialized=1;s.preferences.value=desk_preferences_default();
    desktop_notice_view_init(&s.scene.notifications);desk_damage_init(&s.damage,1600,1200);
    fake_display_info=info;
    struct srv_display_rect *r=fake_display_info.layout.outputs;
    r[0]=(struct srv_display_rect){0,0,1600,600};
    r[4]=(struct srv_display_rect){200,600,1400,600};
    assert(display_refresh(&s) && s.display.changed);
    s.display.changed=0;
    assert(display_refresh(&s) && !s.display.changed);
    struct client *c=&s.clients[0];struct desktop_window *w=&s.scene.windows[0];
    c->pid=42;c->window=1;c->identity=99;
    w->frame=(struct desk_rect){300,700,500,345};
    r[0].y=600;r[4].y=0;
    assert(display_refresh(&s) && w->frame.x==300 && w->frame.y==100);
    w->restore=w->frame;w->maximized=1;
    assert(desktop_place_in(s.layout.views[4],w->restore,DESKTOP_TILE_RIGHT,&w->frame));
    r[4]=(struct srv_display_rect){0};r[0].y=0;r[0].height=1200;
    assert(display_refresh(&s) && c->configure && c->awaiting);
    struct desk_rect target;
    assert(desktop_place_in(s.layout.views[0],w->restore,DESKTOP_TILE_RIGHT,&target));
    assert(!memcmp(&target,&w->frame,sizeof(target)) && w->restore.x==100);
    fake_display_info.width=800;
    assert(!display_refresh(&s) && info.width==1600);
    puts("desktop-layout: PASS idle snapshot, connector reorder, unplug, tile and restore");
}
/* Exercise display transactions without changing a host display. */
static void display_transaction_tests(void) {
    struct session s={0};struct gfx_info info={.width=1600,.height=1200,.pitch=6400,.flags=GFX_FLAG_MODE_SET};
    struct desk_canvas canvas={0};fake_display_info=info;fake_mode_calls=0;
    uint32_t *pixels=desk_pixels_alloc(1600,1200);assert(pixels);
    assert(!desk_canvas_init_scaled(&canvas,pixels,1600,1200,1600,1));
    s.display.canvas=&canvas;s.display.info=&info;s.display.restore_done=1;s.scale=1;
    s.scene.apps=1;s.scene.focus=0;s.preferences.initialized=1;s.preferences.value=desk_preferences_default();
    desktop_notice_view_init(&s.scene.notifications);desk_damage_init(&s.damage,1600,1200);
    struct client *c=&s.clients[0];struct desktop_window *w=&s.scene.windows[0];
    c->pid=42;c->window=1;c->identity=99;c->generation=5;
    w->application=DESK_APP_SETTINGS;w->frame=(struct desk_rect){800,300,500,345};w->restore=(struct desk_rect){50,80,400,300};
    struct desk_rect original=w->frame,original_restore=w->restore;
    s.preferences.value.clock_flags|=DESK_CLOCK_DATE;clock_update(&s,1);
    char dated_clock[64],short_clock[64];strcpy(dated_clock,s.scene.clock);
    struct desk_preferences short_preferences=s.preferences.value;short_preferences.clock_flags&=~DESK_CLOCK_DATE;
    desk_clock_format(short_clock,sizeof(short_clock),srv_realtime_us()/1000000,&short_preferences);
    assert(strcmp(dated_clock,short_clock));
    global_menu_rebuild(&s);
    assert(s.scene.menu.bar.w==1022 && s.scene.menu.bounds.w==1600 && s.scene.menu.bounds.h==1200);
    s.scene.menu.open=0;global_menu_rebuild(&s);assert(s.scene.menu.open==0); /* Same bounds preserve interaction. */
    struct desk_packet p=desk_packet_new(DESK_DISPLAY);p.serial=1;p.value=DESK_DISPLAY_APPLY;p.width=1280;p.height=960;p.x=2;
    info.flags=0;fake_display_info.flags=0;display_received(&s,0,&p);
    assert(c->display_reply.value==DESK_DISPLAY_UNSUPPORTED && !s.display.trial && !fake_mode_calls && canvas.pixels==pixels);
    info.flags=GFX_FLAG_MODE_SET;fake_display_info.flags=GFX_FLAG_MODE_SET;
    c->input_count=2;c->input[0]=desk_packet_new(DESK_POINTER);c->input[0].generation=5;
    c->input[1]=desk_packet_new(DESK_KEY);s.pointer_buttons=MOUSE_LEFT;
    display_received(&s,0,&p);
    assert(c->display_reply.value==DESK_DISPLAY_OK && s.display.trial && canvas.width==640 && canvas.height==480 && s.scale==2);
    assert(s.scene.focus==0 && s.scene.menu.bar.w==212 && s.scene.menu.bounds.w==640 && s.scene.menu.bounds.h==480);
    assert(!strcmp(s.scene.clock,short_clock));
    s.scene.menu.open=0;struct desk_rect popup=desk_menu_popup(&s.scene.menu);
    assert(popup.w>0 && popup.h>0 && popup.x>=0 && popup.y>=0 && popup.x+popup.w<=640 && popup.y+popup.h<=480);
    assert(c->generation==6 && c->configure && c->awaiting && c->pointer_cancel_pending && s.pointer_blocked);
    assert(c->input_count==1 && c->input[c->input_head].type==DESK_KEY);
    assert(s.display.previous_canvas.pixels==pixels && w->frame.x!=original.x);
    uint64_t token=s.display.token;
    p.value=DESK_DISPLAY_KEEP;p.generation=token+1;p.serial++;
    display_received(&s,0,&p);assert(c->display_reply.value==DESK_DISPLAY_INVALID && s.display.trial);
    p.generation=token;s.display.owner++;display_received(&s,0,&p);
    assert(c->display_reply.value==DESK_DISPLAY_INVALID && s.display.trial);s.display.owner--;
    display_received(&s,0,&p);assert(c->display_reply.value==DESK_DISPLAY_BUSY && s.display.trial && !s.preferences.dirty);
    p.value=DESK_DISPLAY_REVERT;display_received(&s,0,&p);
    assert(c->display_reply.value==DESK_DISPLAY_OK && !s.display.trial && canvas.pixels==pixels && s.scale==1);
    assert(s.scene.focus==0 && s.scene.menu.bar.w==1022 && s.scene.menu.bounds.w==1600 && s.scene.menu.bounds.h==1200);
    assert(!strcmp(s.scene.clock,dated_clock));
    s.scene.menu.open=0;popup=desk_menu_popup(&s.scene.menu);
    assert(popup.w>0 && popup.h>0 && popup.x>=0 && popup.y>=0 && popup.x+popup.w<=1600 && popup.y+popup.h<=1200);
    assert(!memcmp(&w->frame,&original,sizeof(original)) && !memcmp(&w->restore,&original_restore,sizeof(original_restore)));
    c->configure=c->awaiting=0;s.pointer_buttons=0;s.pointer_blocked=0;
    p.value=DESK_DISPLAY_APPLY;p.generation=0;p.serial++;display_received(&s,0,&p);assert(s.display.trial);
    p.value=DESK_DISPLAY_KEEP;p.generation=s.display.token;p.serial++;c->configure=c->awaiting=0;
    display_received(&s,0,&p);assert(!s.display.trial && s.preferences.dirty && (s.preferences.dirty_mask&DESK_PREF_DISPLAY));
    assert(s.preferences.value.display_width==1280 && s.preferences.value.display_height==960 && s.preferences.value.display_scale==2);
    /* Timeout and owner disappearance both restore the previous exact frame. */
    c->configure=c->awaiting=0;p.value=DESK_DISPLAY_APPLY;p.width=1600;p.height=1200;p.x=1;p.serial++;
    struct desk_rect before=w->frame;display_received(&s,0,&p);assert(s.display.trial);
    desk_palette_init(&s.scene.launcher);launcher_open(&s);assert(s.scene.launcher_open && s.scene.focus==-1);
    s.switching=1; /* Held Alt-Tab owns the open launcher until released. */
    now+=1501;display_tick(&s);assert(!s.display.trial && s.scale==2 && !memcmp(&w->frame,&before,sizeof(before)));
    assert(!s.scene.launcher_open && !s.switching && s.scene.focus==0);
    c->configure=c->awaiting=0;display_received(&s,0,&p);assert(s.display.trial);
    c->closing=1;display_tick(&s);assert(!s.display.trial && s.scale==2 && !memcmp(&w->frame,&before,sizeof(before)));
    c->closing=0;c->configure=c->awaiting=0;
    s.preferences.value.display_width=0;s.preferences.value.display_height=0;s.preferences.value.display_scale=1;
    s.display.restore_done=0;display_tick(&s);
    assert(s.display.restore_done && !s.display.trial && s.scale==2);
    /* Startup restoration is provisional until clients settle; an allocation
     * failure leaves the old canvas, while a client refusal rolls it back. */
    s.preferences.value.display_width=1600;s.preferences.value.display_height=1200;s.preferences.value.display_scale=1;
    s.display.restore_done=0;s.preferences.loading=1;display_tick(&s);assert(!s.display.restore_done && !s.display.trial);s.preferences.loading=0;
    uint32_t *prior=canvas.pixels;alloc_fail=allocations;
    display_tick(&s);assert(!s.display.trial && canvas.pixels==prior && s.scale==2);alloc_fail=0;
    s.display.restore_done=0;display_tick(&s);assert(s.display.trial && s.display.startup && s.scale==1);
    s.display.abort=1;display_tick(&s);assert(!s.display.trial && canvas.pixels==prior && s.scale==2);
    c->configure=c->awaiting=0;
    p.value=DESK_DISPLAY_APPLY;p.generation=0;p.width=1600;p.height=1200;p.x=DESK_SCALE_150;p.serial++;
    display_received(&s,0,&p);
    assert(s.display.trial && session_output_scale(&s)==DESK_SCALE_150 && s.scale==2);
    assert(canvas.width==1067 && canvas.height==800 && s.display.fractional_band);
    p.value=DESK_DISPLAY_REVERT;p.generation=s.display.token;p.serial++;
    display_received(&s,0,&p);
    assert(!s.display.trial && session_output_scale(&s)==2 && canvas.pixels==prior);
    desk_pixels_free(s.display.fractional_band,DESKTOP_OUTPUT_WIDTH_MAX,DESKTOP_OUTPUT_BAND_ROWS);
    display_cleanup(&s);desk_pixels_free(canvas.pixels,desk_canvas_pixel_width(&canvas),desk_canvas_pixel_height(&canvas));
    now=1;
    puts("desktop-display: PASS mode admission, transaction ownership, cancellation, keep, timeout and disconnect rollback");
}
static int control_api_active,control_api_fail_begin,control_api_fail_end;
static unsigned control_api_ends;
long srv_sched_trace(unsigned operation,struct srv_sched_trace *out) {
    if(operation==SRV_SCHED_TRACE_BEGIN) {
        if(control_api_fail_begin || control_api_active)return -1;
        control_api_active=1;*out=(struct srv_sched_trace){.version=1,.start_us=now*10000};return 0;
    }
    assert(operation==SRV_SCHED_TRACE_END);control_api_ends++;
    if(control_api_fail_end || !control_api_active)return -1;
    control_api_active=0;out->end_us=now*10000;return 0;
}
static void control_producer_tests(void) {
    struct loop_trace t={0};loop_trace_begin(&t,100,1,2,2);control_record_begin(&t.current.control,100);
    control_api_active=1;unsigned ends=control_api_ends;
    control_region_begin(&t,CONTROL_REPORT);assert(!t.current.control.valid && !t.current.control.tracing);
    control_region_end(&t,CONTROL_REPORT);assert(control_api_active && control_api_ends==ends);
    control_api_active=0;
    memset(&t,0,sizeof(t));loop_trace_begin(&t,100,1,2,2);control_record_begin(&t.current.control,100);
    control_region_begin(&t,CONTROL_REPORT);assert(control_api_active && t.current.control.tracing==1);
    control_api_fail_end=1;control_region_end(&t,CONTROL_REPORT);assert(!t.current.control.valid);
    control_api_fail_end=control_api_active=0;
    memset(&t,0,sizeof(t));loop_trace_begin(&t,100,1,2,2);control_record_begin(&t.current.control,100);
    control_region_begin(&t,CONTROL_REPORT);assert(control_api_active);
    control_trace_abort(&t);assert(!control_api_active && !t.current.control.tracing && !t.current.control.valid);
    struct loop_control_record c;control_record_begin(&c,100);control_record_mark(&c,1,99);assert(!c.valid);
    control_record_begin(&c,100);control_record_mark(&c,2,101);assert(!c.valid);
    control_record_begin(&c,100);
    for(unsigned i=1;i<5;i++)control_record_mark(&c,i,100+i);
    assert(control_record_complete(&c));c.tracing=1;assert(!control_record_complete(&c));
}
static void control_shift_scheduler(struct srv_sched_trace *q,uint64_t shift) {
    q->start_us+=shift;q->end_us+=shift;
    if(q->wake_us)q->wake_us+=shift;
    if(q->run_us)q->run_us+=shift;
    q->start_tick+=200000;q->end_tick+=200000;
    if(q->wake_tick)q->wake_tick+=200000;
    if(q->deadline_tick)q->deadline_tick+=200000;
}
static int control_proof_fixture(int wide) {
    control_producer_tests();
    struct loop_trace t={0};loop_trace_begin(&t,100,4,13,2);
    struct loop_control_record *c=&t.current.control;control_record_begin(c,100);
    control_record_mark(c,1,200);control_record_mark(c,2,1200);control_record_mark(c,3,411200);control_record_mark(c,4,411986);
    c->due=c->state_checked=c->snapshot_called=c->submit_called=c->accepted=1;
    c->snapshot_begin=250;c->snapshot_end=450;c->submit_begin=500;c->submit_end=800;
    c->audio_enabled=c->wait_called=c->notice_called=1;c->child_before=c->child_after=c->wait_pid=8;c->wait_flags=SRV_WAIT_NOHANG;
    c->wait_begin=1500;c->wait_end=410900;c->notice_begin=410950;c->notice_end=411000;
    c->scheduler[CONTROL_REPORT]=(struct srv_sched_trace){.version=1,.start_us=210,.end_us=1190};
    c->scheduler[CONTROL_AUDIO]=(struct srv_sched_trace){.version=1,.start_us=1210,.end_us=411190,.end_tick=42,.blocked_us=120000,.ready_us=280000,.blocks=1,.signals=1,.dispatches=1,.max_ready_us=280000,.wake_us=130000,.run_us=410000,.wake_tick=13,.reason=1};
    c->scheduler[CONTROL_IO]=(struct srv_sched_trace){.version=1,.start_us=411210,.end_us=411976,.end_tick=42};
    assert(control_record_complete(c));loop_trace_mark(&t,LOOP_MESSAGES,411986);loop_trace_mark(&t,LOOP_WAIT,411986);
    t.current.wait=(struct loop_wait_record){.valid=1,.begin=411996,.sleep_begin=412016,.sleep_end=420019,.end=420039,
        .scheduler={.version=1,.start_us=412006,.end_us=420029,.end_tick=43,.blocked_us=1000,.ready_us=1000,.blocks=1,.signals=1,.dispatches=1,.max_ready_us=1000,.wake_us=414000,.run_us=415000,.wake_tick=41,.reason=1}};
    loop_trace_end(&t,420079,4,13,3);
    struct loop_control_record saved=t.worst.control;
    struct lifecycle_worker worker={0};struct operation_trace operations={0};
    assert(life_report_submit(&worker,&t,&operations));
    loop_trace_begin(&t,500000,5,14,1);t.current.control.wait_begin=123;loop_trace_end(&t,500100,5,14,2);
    assert(!memcmp(&t.worst.control,&saved,sizeof(saved)) && !memcmp(&worker.report.worst.control,&saved,sizeof(saved)));
    t.worst.control.wait_result=-99;assert(worker.report.worst.control.wait_result==0);t.worst.control=saved;
    if(wide==2) {
        uint64_t shift=2000000000ull;t.worst.start+=shift;t.worst.end+=shift;
        t.worst.sequence=50000;t.samples=50001;
        for(unsigned i=0;i<5;i++)t.worst.control.at[i]+=shift;
        uint64_t *clocks[]={&t.worst.control.snapshot_begin,&t.worst.control.snapshot_end,&t.worst.control.submit_begin,&t.worst.control.submit_end,&t.worst.control.wait_begin,&t.worst.control.wait_end,&t.worst.control.notice_begin,&t.worst.control.notice_end,&t.worst.wait.begin,&t.worst.wait.end,&t.worst.wait.sleep_begin,&t.worst.wait.sleep_end};
        for(unsigned i=0;i<sizeof(clocks)/sizeof(clocks[0]);i++)*clocks[i]+=shift;
        for(unsigned i=0;i<CONTROL_REGIONS;i++)control_shift_scheduler(&t.worst.control.scheduler[i],shift);
        control_shift_scheduler(&t.worst.wait.scheduler,shift);loop_trace_report(&t,1);
    } else if(wide) {
        memset(&t.worst.control,255,sizeof(t.worst.control));t.worst.sequence=UINT64_MAX;
        t.worst.control.next=5;t.worst.control.tracing=0;t.worst.control.wait_result=INT64_MIN;
        control_trace_report(&t.worst,1);
    } else loop_trace_report(&t,1);
    return 0;
}
static int render_proof_fixture(void) {
    struct loop_trace t={0};loop_trace_begin(&t,100,4,13,3);
    loop_trace_mark(&t,LOOP_RENDER,1100);
    struct loop_render_record *r=&t.current.render;
    render_record_begin(r,1101);r->damage=1;r->scale=1;r->capture_id=2;r->capture_busy=1;
    render_record_mark(r,1,1200);render_record_rect(r,0,1210,531210,100);
    render_record_rect(r,1,532000,539000,100);render_record_mark(r,2,540000);
    render_record_mark(r,3,540100);render_record_mark(r,4,541000);assert(render_record_complete(r));
    r->scheduler=(struct srv_sched_trace){.version=1,.start_us=1110,.end_us=540990,.end_tick=60,
        .blocked_us=2000,.ready_us=1000,.blocks=1,.signals=1,.dispatches=1,.max_ready_us=1000,
        .wake_us=2000,.run_us=3000,.wake_tick=1,.reason=1};
    loop_trace_mark(&t,LOOP_POST,541100);
    t.current.capture=(struct loop_capture_record){.begin=541101,.end=551000,.valid=1,.id_before=2,.id_after=2,.busy_before=1,
        .scheduler={.version=1,.start_us=541110,.end_us=550990,.end_tick=60,.ready_us=1000,.dispatches=1,
        .max_ready_us=1000,.wake_us=542000,.run_us=543000,.wake_tick=1,.reason=1}};
    loop_trace_mark(&t,LOOP_WAIT,551100);
    t.current.wait=(struct loop_wait_record){.valid=1,.begin=551110,.sleep_begin=551130,.sleep_end=559040,.end=559060,
        .scheduler={.version=1,.start_us=551120,.end_us=559050,.end_tick=60,.blocked_us=1000,.ready_us=1000,
        .blocks=1,.signals=1,.dispatches=1,.max_ready_us=1000,.wake_us=552500,.run_us=553500,.wake_tick=1,.reason=1}};
    loop_trace_end(&t,559100,4,13,3);loop_trace_report(&t,1);return 0;
}
static void scaled_capture_preparation(void) {
    struct capture_worker owner={0};struct session s={.capture_owner=&owner};
    uint32_t physical[16],snapshot[4];for(unsigned n=0;n<16;n++)physical[n]=0x203040;
    struct desk_canvas canvas={.pixels=physical,.width=2,.height=2,.stride=4,.scale=2};
    s.damage.width=s.damage.height=2;s.capture.busy=1;
    owner.job=(struct desk_capture_job){.pid=42,.reader=10,.writer=11,.busy=1,.pixels=snapshot};
    owner.job.request.width=owner.job.request.height=2;strcpy(owner.job.request.path,"/proof.bmp");
    int before_allocations=allocations,before_frees=frees;
    capture_owner_publish(&owner,CAPTURE_OWNER_PREPARING);capture_tick_scaled(&s,&canvas);
    assert(allocations==before_allocations && frees==before_frees && !scaled_capture_snapshots);
    scaled_capture_probe=1;capture_owner_publish(&owner,CAPTURE_OWNER_PREPARED);capture_tick_scaled(&s,&canvas);scaled_capture_probe=0;
    assert(scaled_capture_snapshots==1 && allocations==before_allocations+1 && frees==before_frees+1 &&
        capture_owner_state(&owner)==CAPTURE_OWNER_TRANSFERRING && !s.capture.pixels && s.capture.reader==-1);
}
int main(int argc,char **argv) {
    if(argc==2 && !strcmp(argv[1],"--lifecycle-cycle-fixture")) {
        capture_loop_log=0;
        life_cycle_log(0,42,20,30,0);
        life_cycle_log(1,43,40,50,0);
        return 0;
    }
    if(argc==2 && (!strcmp(argv[1],"--capture-history-fixture") || !strcmp(argv[1],"--capture-transfer-fixture") || !strcmp(argv[1],"--capture-transfer-periodic-fixture"))) {
        struct capture_history h={0};
        for(unsigned i=0;i<3;i++) {
            struct capture_trace c=completion_trace(i+1,100+i*100,140+i*120);
            if(strcmp(argv[1],"--capture-history-fixture")) {
                uint64_t begin=c.started_us,end=c.finished_us;
                c.frames=2;
                c.transfer=(struct desk_capture_transfer_timing){.enabled=1,.valid=1,.total=4272,
                    .polls=5,.begin_us=begin,.end_us=end,.poll_us=10,.gap_us=end-begin-10,.gap_max_us=20,
                    .write_calls=2,.write_ok=2,.write_bytes=4272,.write_first_us=begin+1,.write_last_us=begin+11,
                    .write_us=4,.write_gap_us=6,.write_gap_max_us=6,.request_done_us=begin+3,.pixels_done_us=begin+11,
                    .read_calls=5,.read_bytes=128,.read_again=1,
                    .worker_receive_us=begin+4,.worker_allocated_us=begin+8,.worker_read_done_us=begin+14,.worker_final_us=end-2};
            }
            capture_history_record(&h,&c,42+i,150+i*120,1);
        }
        capture_loop_log=0;capture_history_report(&h,500,strcmp(argv[1],"--capture-transfer-periodic-fixture")!=0);return 0;
    }
    if(argc==2 && !strcmp(argv[1],"--control-proof"))return control_proof_fixture(0);
    if(argc==2 && !strcmp(argv[1],"--control-late"))return control_proof_fixture(2);
    if(argc==2 && !strcmp(argv[1],"--control-wide"))return control_proof_fixture(1);
    if(argc==2 && !strcmp(argv[1],"--render-proof"))return render_proof_fixture();
    live_layout_tests();
    display_transaction_tests();
    deferred_ui_diagnostics();
    seeded_cache_system_after_smaller_windows();
    runtime_pressure();
    seeded_cache_reuse();
    retained_operations();retained_capture_history();window_navigation();
    persistent_render_timing();persistent_loop_timing();asynchronous_loop_report();
    /* A timeout breaks before the next loop header. Its final interval still
     * counts against the same responsiveness limit. */
    uint64_t loop_last=0,loop_max=0;
    assert(loop_sample(&loop_last,&loop_max,100)==0);
    assert(loop_sample(&loop_last,&loop_max,100100)==100000);
    assert(loop_sample(&loop_last,&loop_max,800100)==700000);
    assert(loop_max==700000);
    buffer_budget();resize_refusal();overlapping_resize_refusal();resize_hit_stacking();
    idle_admission();
    pro112_battery_ui();
    battery_ui_notifications();
    pointer_cancel_keeps_keyboard();
    struct session s={.scene={.focus=-1},.children={42}};assert(srv_profile_session_init(&s.profile,DESK_RAM_HOME,NULL));
    assert(cache_init(&s)==0 && !s.cache_bytes);
    desk_damage_init(&s.damage,800,600);
    struct desk_packet p=desk_packet_new(DESK_OPEN); p.width=400; p.height=280;
    strcpy(p.text,"Test"); incoming(&s,42,&p); service(&s);
    assert(s.clients[0].awaiting && !s.clients[0].configure && sends==1 && sent[0]==DESK_CONFIGURE);
    assert(s.clients[0].clipboard.pid==42 && s.clients[0].clipboard.window==DESK_DEFAULT_WINDOW);
    struct desk_packet foreign=desk_packet_new(DESK_CLOSE);foreign.window=2;
    incoming(&s,42,&foreign);assert(s.clients[0].pid==42);
    p=desk_packet_new(DESK_COMMIT); p.generation=1; p.surface=7; p.serial=1; p.width=400; p.height=280; p.input_serial=5;
    incoming(&s,42,&p);
    assert(s.scene.windows[0].pixels && !s.clients[0].awaiting && s.clients[0].present_input==5);
    const uint32_t *front=s.scene.windows[0].pixels;
    assert(s.cache_bytes==400u*280*4 && allocations-frees==1);

    queue_full=1; service(&s);
    assert(s.clients[0].release.type==DESK_RELEASE && sends==1);
    queue_full=0; service(&s); assert(sent[1]==DESK_RELEASE);
    p.serial=2; incoming(&s,42,&p);
    assert(s.scene.windows[0].pixels!=front && allocations-frees==2);
    front=s.scene.windows[0].pixels; service(&s);
    configure(&s,0,450,300);
    p.serial=3; p.input_serial=6; incoming(&s,42,&p); /* Old generation still gets released. */
    assert(s.scene.windows[0].pixels==front && s.clients[0].awaiting);
    assert(s.clients[0].present_input==5); /* Stale frame cannot acknowledge text. */
    service(&s); assert(sent[3]==DESK_RELEASE && sent[4]==DESK_CONFIGURE);
    p.generation=2; p.width=450; p.height=300; p.serial=4;
    copy_failure=1; incoming(&s,42,&p);
    assert(s.clients[0].closing && s.scene.windows[0].pixels==front && front[0]==0x123456);
    assert(s.clients[0].present_input==5); /* Nor can a partial copy. */
    service(&s); assert(sent[5]==DESK_RELEASE && sent[6]==DESK_CLOSE);
    now+=501; service(&s);
    assert(killed==1 && !s.clients[0].pid && !s.children[0] && !s.cache_bytes);
    /* A live process that never answers CONFIGURE is also bounded. */
    alive=1; s.children[0]=42; copy_failure=0; reaped=1;
    p=desk_packet_new(DESK_OPEN); p.width=400; p.height=280;
    incoming(&s,42,&p); service(&s); now+=501; service(&s);
    assert(killed==2 && !s.clients[0].pid && !s.children[0] && !s.cache_bytes);
    cache_free(&s); assert(allocations==frees);
    /* Scroll targets content under the cursor, keeps focus, and retries the
     * same recipient when the transport queue is full. */
    cache_free(&s);memset(&s,0,sizeof(s));assert(srv_profile_session_init(&s.profile,DESK_RAM_HOME,NULL)); s.scene.focus=1;
    s.clients[0].pid=42;s.clients[0].window=DESK_DEFAULT_WINDOW; s.scene.windows[0].visible=1;
    s.scene.windows[0].frame=(struct desk_rect){20,60,400,300};
    alive=1; queue_full=1;
    scroll_at(&s,60,70,0,120); assert(!s.clients[0].input_count); /* Title bar. */
    scroll_at(&s,60,150,0,120); scroll_at(&s,60,150,0,40);
    scroll_at(&s,60,150,0,-20);
    assert(s.scene.focus==1 && s.clients[0].input_count==2);
    assert(s.clients[0].input[0].y==160 && s.clients[0].input[1].y==-20);
    service(&s); assert(s.clients[0].input_count==2);
    queue_full=0; service(&s); assert(!s.clients[0].input_count && sent[sends-1]==DESK_SCROLL);
    /* Reproduce the former scroll/hover alternation while the client cannot
     * accept IPC. The app must survive and later receive its ordered release. */
    s.scene.apps=1;queue_full=1;
    for(unsigned n=0;n<4*DESK_INPUT_QUEUE;n++) {
        scroll_at(&s,60,150,0,n%2?40:-40);
        pointer_at(&s,60,150,0,0);
    }
    assert(s.clients[0].input_count==DESK_INPUT_QUEUE && s.clients[0].input_dropped && !s.clients[0].closing);
    p=desk_packet_new(DESK_POINTER);p.value=0;queue_input(&s,0,p);
    assert(s.clients[0].input_count==DESK_INPUT_QUEUE && !s.clients[0].closing);
    unsigned tail_index=(s.clients[0].input_head+s.clients[0].input_count-1)%DESK_INPUT_QUEUE;
    assert(s.clients[0].input[tail_index].type==DESK_POINTER && !s.clients[0].input[tail_index].value);
    queue_full=0;sends=0;
    while(s.clients[0].input_count) service(&s);
    assert(!s.clients[0].closing && sent[sends-1]==DESK_POINTER);
    /* Same-direction wheel packets at one target remain one bounded entry. */
    for(unsigned n=0;n<1024;n++) scroll_at(&s,60,150,0,1);
    assert(s.clients[0].input_count==1 && s.clients[0].input[s.clients[0].input_head].y==1024);
    scroll_at(&s,70,150,0,1);assert(s.clients[0].input_count==2);
    s.scene.apps=0;
    scroll_at(&s,60,150,0,80); forget(&s,0); assert(!s.clients[0].input_count);
    cache_free(&s);memset(&s,0,sizeof(s));assert(srv_profile_session_init(&s.profile,DESK_RAM_HOME,NULL)); s.scene.focus=0;
    s.clients[0].pid=42;s.clients[0].window=DESK_DEFAULT_WINDOW; s.clients[0].generation=1; s.scene.windows[0].visible=1;
    s.scene.windows[0].frame=(struct desk_rect){20,60,400,300};
    pointer_at(&s,400,200,MOUSE_LEFT,1);
    pointer_at(&s,780,500,MOUSE_LEFT,0); pointer_at(&s,790,510,MOUSE_LEFT,0);
    assert(s.pointer_pid==42 && s.clients[0].input_count==2);
    assert(s.clients[0].input[0].value==(DESK_POINTER_LEFT|DESK_POINTER_PRESS));
    assert(s.clients[0].input[0].x==379 && s.clients[0].input[0].y==96);
    assert(s.clients[0].input[1].x==769 && s.clients[0].input[1].y==406);
    pointer_at(&s,790,510,0,0);
    assert(!s.pointer_pid && s.clients[0].input_count==3 && !s.clients[0].input[2].value);
    queue_full=1; service(&s); assert(s.clients[0].input_count==3);
    queue_full=0; service(&s); service(&s); service(&s); assert(!s.clients[0].input_count);
    pointer_at(&s,400,200,MOUSE_LEFT,1); pointer_at(&s,400,200,0,0);
    cancel_input(&s,0);
    assert(!s.pointer_pid && !s.clients[0].input_count && s.clients[0].pointer_cancel_pending);
    service(&s);
    pointer_at(&s,400,200,MOUSE_LEFT,1); focus(&s,-1);
    assert(!s.pointer_pid && s.pointer_blocked && s.clients[0].input_count==2);
    unsigned tail=(s.clients[0].input_head+1)%DESK_INPUT_QUEUE;
    assert(s.clients[0].input[tail].value==DESK_POINTER_CANCEL);
    pointer_at(&s,400,200,MOUSE_LEFT,0); assert(!s.pointer_pid);
    pointer_at(&s,400,200,0,0); assert(!s.pointer_blocked);
    focus(&s,0); pointer_at(&s,400,200,MOUSE_LEFT,1);
    configure(&s,0,400,300); assert(!s.pointer_pid && s.pointer_blocked);
    pointer_at(&s,400,200,0,0); s.clients[0].awaiting=0;
    pointer_at(&s,400,200,MOUSE_LEFT,1); forget(&s,0);
    assert(!s.pointer_pid && s.pointer_blocked && !s.clients[0].input_count);
    cache_free(&s);memset(&s,0,sizeof(s));assert(srv_profile_session_init(&s.profile,DESK_RAM_HOME,NULL)); s.clients[0].pid=42;s.clients[0].window=DESK_DEFAULT_WINDOW; s.pointer_pid=42;s.pointer_window=DESK_DEFAULT_WINDOW;
    p=desk_packet_new(DESK_POINTER); p.value=DESK_POINTER_PRESS|DESK_POINTER_LEFT;
    for (int i=0;i<DESK_INPUT_QUEUE;i++) queue_input(&s,0,p);
    assert(s.clients[0].input_count==DESK_INPUT_QUEUE && !s.clients[0].closing);
    queue_input(&s,0,p);
    assert(s.clients[0].closing && !s.pointer_pid && s.pointer_blocked);
    /* Slow rendering still drains an ordered batch. Partial IPC capacity keeps
     * the first unsent edge at the head, without duplication or reordering. */
    cache_free(&s);memset(&s,0,sizeof(s));assert(srv_profile_session_init(&s.profile,DESK_RAM_HOME,NULL));s.clients[0].pid=42;s.clients[0].window=DESK_DEFAULT_WINDOW;sends=0;
    for(unsigned i=0;i<24;i++) { p=desk_packet_new(DESK_KEY);p.serial=i+1;queue_input(&s,0,p); }
    service(&s);assert(sends==DESK_INPUT_BATCH&&s.clients[0].input_count==24-DESK_INPUT_BATCH);
    send_allow=3;service(&s);assert(sends==DESK_INPUT_BATCH+3);
    unsigned blocked_count=s.clients[0].input_count;service(&s);assert(s.clients[0].input_count==blocked_count);
    send_allow=-1;while(s.clients[0].input_count) service(&s);
    assert(sends==24&&!s.clients[0].closing);
    for(unsigned i=0;i<24;i++) assert(sent[i]==DESK_KEY&&sent_serials[i]==i+1);
    /* Reproduce a compositor pause longer than the old queue-age timeout.
     * A healthy client can accept this ordered key and must not be closed. */
    cache_free(&s);memset(&s,0,sizeof(s));assert(srv_profile_session_init(&s.profile,DESK_RAM_HOME,NULL));s.clients[0].pid=42;s.clients[0].window=DESK_DEFAULT_WINDOW;sends=0;
    p=desk_packet_new(DESK_KEY);p.serial=101;queue_input(&s,0,p);
    now+=601;service(&s);
    assert(sends==1 && sent[0]==DESK_KEY && sent_serials[0]==101 && !s.clients[0].closing);
    /* First failed attempt after a long server pause gets a fresh deadline.
     * Partial progress also resets the deadline, preserving ordered edges. */
    queue_full=1;queue_input(&s,0,p);now+=601;service(&s);
    assert(s.clients[0].input_blocked && !s.clients[0].closing);
    now+=400;service(&s);assert(!s.clients[0].closing);
    queue_full=0;now+=200;service(&s);
    assert(!s.clients[0].input_count && !s.clients[0].input_blocked && !s.clients[0].closing);
    /* A client which really refuses input across repeated service attempts
     * still reaches the bounded close path; the change is not an infinite wait. */
    queue_full=1;queue_input(&s,0,p);service(&s);now+=501;service(&s);
    assert(s.clients[0].closing);queue_full=0;
    cache_free(&s);memset(&s,0,sizeof(s));assert(srv_profile_session_init(&s.profile,DESK_RAM_HOME,NULL));s.scene.apps=1;s.scene.focus=0;desk_damage_init(&s.damage,1280,800);
    s.clients[0].pid=42;s.clients[0].window=DESK_DEFAULT_WINDOW;s.scene.windows[0].visible=1;s.scene.windows[0].application=DESK_APP_TEXT;
    s.scene.windows[0].frame=(struct desk_rect){32,64,602,365};
    struct desk_rect original=s.scene.windows[0].frame;
    maximize(&s,0);assert(s.scene.windows[0].maximized && s.clients[0].generation==1);
    assert(s.scene.windows[0].frame.x==8 && s.scene.windows[0].frame.w==1264 && s.scene.windows[0].frame.h==668);
    maximize(&s,0);assert(!s.scene.windows[0].maximized && !memcmp(&original,&s.scene.windows[0].frame,sizeof(original)));
    arrange_window(&s,0,DESKTOP_TILE_LEFT);assert(s.scene.windows[0].maximized && s.scene.windows[0].frame.x==8 && !memcmp(&original,&s.scene.windows[0].restore,sizeof(original)));
    uint64_t arranged_generation=s.clients[0].generation;arrange_window(&s,0,DESKTOP_TILE_LEFT);assert(s.clients[0].generation==arranged_generation);
    s.pointer_pid=42;s.pointer_window=DESK_DEFAULT_WINDOW;arrange_window(&s,0,DESKTOP_TILE_RIGHT);assert(!s.pointer_pid && s.pointer_blocked);s.pointer_blocked=0;assert(s.scene.windows[0].frame.x>s.damage.width/2 && !memcmp(&original,&s.scene.windows[0].restore,sizeof(original)));
    maximize(&s,0);assert(!s.scene.windows[0].maximized && !memcmp(&original,&s.scene.windows[0].frame,sizeof(original)));
    arrange_window(&s,0,DESKTOP_TILE_LEFT);arrange_window(&s,0,DESKTOP_CENTER);assert(!s.scene.windows[0].maximized && s.scene.windows[0].frame.w==original.w && s.scene.windows[0].frame.h==original.h);
    s.scene.windows[0].frame=original;
    desk_damage_init(&s.damage,1440,900);
    maximize(&s,0);
    assert(s.scene.windows[0].frame.x==8 && s.scene.windows[0].frame.y==52 && s.scene.windows[0].frame.w==1424 && s.scene.windows[0].frame.h==768);
    maximize(&s,0);assert(!memcmp(&original,&s.scene.windows[0].frame,sizeof(original)));
    desk_damage_init(&s.damage,1280,800);
    s.scene.windows[0].frame=original;
    /* A spanning window follows its center, then keeps its restore frame. */
    s.side_by_side=1;
    s.scene.windows[0].frame.x=350;
    maximize(&s,0);
    assert(s.scene.windows[0].frame.x==648 && s.scene.windows[0].frame.w==624);
    arrange_window(&s,0,DESKTOP_TILE_RIGHT);
    assert(s.scene.windows[0].frame.x==964 && s.scene.windows[0].frame.w==308);
    maximize(&s,0);
    assert(s.scene.windows[0].frame.x==350 && s.scene.windows[0].frame.w==original.w);
    s.side_by_side=0;
    s.scene.windows[0].frame=original;
    struct srv_key_event placement_key={.usage=SRV_KEY_LEFT,.modifiers=SRV_KEY_META|SRV_KEY_ALT,.flags=SRV_KEY_DOWN_EVENT};
    assert(arrange_shortcut(&placement_key)==GLOBAL_TILE_LEFT);placement_key.flags|=SRV_KEY_REPEAT;assert(!arrange_shortcut(&placement_key));placement_key.flags=0;assert(!arrange_shortcut(&placement_key));
    placement_key.flags=SRV_KEY_DOWN_EVENT;placement_key.modifiers|=SRV_KEY_CTRL;assert(!arrange_shortcut(&placement_key));
    /* Snap transactions share configure rollback and preserve the restore frame. */
    s.clients[0].awaiting=0;s.clients[0].identity=101;s.scene.menu.open=-1;s.scene.windows[0].frame=original;
    struct desk_rect snap_target;assert(desktop_window_placement(1280,800,original,DESKTOP_TILE_LEFT,&snap_target));
    assert(snap_apply(&s,0,DESKTOP_TILE_LEFT,snap_target,original));
    assert(s.scene.windows[0].maximized && !memcmp(&s.scene.windows[0].restore,&original,sizeof(original)));
    assert(drag_capture_valid(&s,0,101,snap_target));
    snap_preview(&s,DESKTOP_TILE_LEFT,snap_target);assert(s.scene.snap_preview==DESKTOP_TILE_LEFT);
    snap_preview(&s,0,(struct desk_rect){0});assert(!s.scene.snap_preview);
    s.scene.windows[0].minimized=1;assert(!drag_capture_valid(&s,0,101,snap_target));s.scene.windows[0].minimized=0;
    s.clients[0].awaiting=0;s.scene.windows[0].frame=original;s.scene.windows[0].maximized=0;
    minimize(&s,0);assert(s.scene.windows[0].minimized && s.scene.focus==-1 && hit(&s,80,120)==-1);
    focus(&s,0);assert(!s.scene.windows[0].minimized && s.scene.focus==0);
    /* Dock clicks select actual main windows, cycle all siblings and preserve
     * modal focus. A closing app must not become a duplicate launch. */
    s.scene.stack_serial=10;s.scene.windows[0].z=10;s.clients[0].identity=101;
    s.clients[1].pid=42;s.clients[1].window=2;s.clients[1].identity=102;
    s.scene.windows[1]=(struct desktop_window){.visible=1,.application=DESK_APP_TEXT,.frame=original,.z=8,.minimized=1};
    s.clients[2].pid=42;s.clients[2].window=3;s.clients[2].identity=103;
    s.scene.windows[2]=(struct desktop_window){.visible=1,.application=DESK_APP_TEXT,.frame=original,.z=9};
    assert(dock_activate(&s,DESK_APP_TEXT)==1 && s.scene.focus==1 && !s.scene.windows[1].minimized);
    assert(dock_activate(&s,DESK_APP_TEXT)==2 && s.scene.focus==2);
    assert(dock_activate(&s,DESK_APP_TEXT)==0 && s.scene.focus==0);
    s.clients[3].pid=42;s.clients[3].window=4;s.clients[3].identity=104;s.clients[3].parent_window=2;
    s.scene.windows[3]=(struct desktop_window){.visible=1,.dialog=1,.application=DESK_APP_TEXT,.frame=original,.z=20,.minimized=1};
    assert(dock_activate(&s,DESK_APP_TEXT)==1 && s.scene.focus==3 && !s.scene.windows[3].minimized);
    s.clients[1].closing=1;assert(dock_activate(&s,DESK_APP_TEXT)==2);
    char prior_executed[sizeof(executed_path)];strcpy(prior_executed,executed_path);
    s.clients[0].closing=s.clients[2].closing=1;strcpy(executed_path,"dock-unchanged");
    assert(dock_activate(&s,DESK_APP_TEXT)==-1 && !strcmp(executed_path,"dock-unchanged"));
    s.clients[0].closing=s.clients[2].closing=0;strcpy(executed_path,prior_executed);
    desk_palette_init(&s.scene.launcher);s.scene.launcher_open=0;s.launcher_application=DESK_APP_TEXT;
    launcher_catalog(&s);assert(s.scene.launcher.count==3); /* Two main windows plus New app; no dialog/closing entry. */
    s.launcher_application=0;
    for(unsigned i=1;i<4;i++){memset(&s.clients[i],0,sizeof(s.clients[i]));memset(&s.scene.windows[i],0,sizeof(s.scene.windows[i]));}
    focus(&s,0);
    s.preferences.value=desk_preferences_default();
    p=desk_packet_new(DESK_BRIGHTNESS);p.serial=1;p.value=50;
    unsigned bc=brightness_calls;
    incoming(&s,42,&p);
    assert(brightness_calls==bc); /* Existing client is not Settings. */
    int old_app=s.scene.windows[0].application,old_focus=s.scene.focus;
    s.scene.windows[0].application=DESK_APP_SETTINGS;s.scene.focus=0;
    incoming(&s,42,&p);assert(brightness_calls==bc+1 && s.clients[0].brightness_reply.value==50);
    s.scene.focus=-1;incoming(&s,42,&p);assert(brightness_calls==bc+1);
    p.value=0;incoming(&s,42,&p);assert(brightness_calls==bc+2 && s.clients[0].brightness_reply.value==14);
    p.value=101;incoming(&s,42,&p);assert(brightness_calls==bc+2);
    int was_configuring=s.clients[0].configure;s.clients[0].configure=0;
    queue_full=1;service(&s);assert(s.clients[0].brightness_reply.type==DESK_BRIGHTNESS);
    queue_full=0;service(&s);assert(!s.clients[0].brightness_reply.type);
    s.clients[0].configure=was_configuring;
    s.clients[0].brightness_reply.type=0;s.scene.windows[0].application=old_app;s.scene.focus=old_focus;
    p=desk_packet_new(DESK_AUDIO);p.serial=4;p.value=SRV_AUDIO_TEST;
    incoming(&s,42,&p);assert(!audio_calls && s.clients[0].audio_reply.value==1);
    s.scene.windows[0].application=DESK_APP_SETTINGS;s.scene.focus=0;
    incoming(&s,42,&p);assert(audio_calls==1 && !s.clients[0].audio_reply.value);
    s.scene.focus=-1;incoming(&s,42,&p);assert(audio_calls==1);
    p.value=SRV_AUDIO_QUERY;incoming(&s,42,&p);assert(audio_calls==1);
    s.clients[0].configure=0;queue_full=1;service(&s);assert(s.clients[0].audio_reply.type==DESK_AUDIO);
    queue_full=0;service(&s);assert(!s.clients[0].audio_reply.type);
    s.clients[0].configure=was_configuring;s.scene.windows[0].application=old_app;s.scene.focus=old_focus;
    p=desk_packet_new(DESK_PREFERENCES_SET);p.value=DESK_PREF_TEXT;
    struct desk_preferences changed=desk_preferences_default();changed.text_size=20;memcpy(p.text,&changed,sizeof(changed));
    incoming(&s,42,&p);assert(s.preferences.value.text_size==16);
    s.scene.windows[0].application=DESK_APP_SETTINGS;incoming(&s,42,&p);assert(s.preferences.value.text_size==20 && s.clients[0].preferences_dirty);
    changed.disable_while_typing=1;memcpy(p.text,&changed,sizeof(changed));p.value=DESK_PREF_DISABLE_WHILE_TYPING;
    incoming(&s,42,&p);assert(s.preferences.value.disable_while_typing==1 && pointer_options==(SRV_POINTER_ACCELERATION|SRV_POINTER_DISABLE_WHILE_TYPING|SRV_POINTER_TAPS));
    changed.disable_while_typing=0;memcpy(p.text,&changed,sizeof(changed));incoming(&s,42,&p);
    assert(!s.preferences.value.disable_while_typing && pointer_options==(SRV_POINTER_ACCELERATION|SRV_POINTER_TAPS));
    changed.tap_to_click=0;memcpy(p.text,&changed,sizeof(changed));p.value=DESK_PREF_TAP_CLICK;
    incoming(&s,42,&p);assert(pointer_options==(SRV_POINTER_ACCELERATION|SRV_POINTER_TWO_FINGER_TAP));
    changed.two_finger_tap=0;memcpy(p.text,&changed,sizeof(changed));p.value=DESK_PREF_TWO_FINGER_TAP;
    incoming(&s,42,&p);assert(pointer_options==SRV_POINTER_ACCELERATION);
    s.clients[0].preferences_dirty=0;
    p.value=8192;incoming(&s,42,&p);assert(s.preferences.value.text_size==20 && s.clients[0].preferences_dirty);
    changed.theme_accent=2;changed.glass_level=2;p.value=DESK_PREF_ACCENT|DESK_PREF_GLASS;
    memcpy(p.text,&changed,sizeof(changed));s.damage.count=0;
    incoming(&s,42,&p);assert(s.scene.theme.accent==0x16776e && s.scene.theme.glass_alpha==184 && s.damage.count);
    assert(s.preferences.value.theme_accent==2 && s.preferences.value.glass_level==2);
    for(unsigned style=1;style<=2;style++) {
        changed.theme_style=style;p.value=DESK_PREF_STYLE;
        memcpy(p.text,&changed,sizeof(changed));s.damage.count=0;s.clients[0].preferences_dirty=0;
        incoming(&s,42,&p);
        assert(s.preferences.value.theme_style==style && (unsigned)s.scene.theme.style==style);
        assert(s.damage.count && s.clients[0].preferences_dirty);
    }
    changed.theme_style=3;memcpy(p.text,&changed,sizeof(changed));s.damage.count=0;
    incoming(&s,42,&p);assert(s.preferences.value.theme_style==2 && !s.damage.count);
    changed.theme_style=2;p.value=DESK_PREF_ACCENT;
    s.scene.focus=-1;changed.theme_accent=1;memcpy(p.text,&changed,sizeof(changed));s.clients[0].preferences_dirty=0;
    incoming(&s,42,&p);assert(s.preferences.value.theme_accent==2 && s.clients[0].preferences_dirty);
    s.scene.focus=old_focus;
    request_close(&s,0);assert(s.clients[0].close_requested && !s.clients[0].closing);
    p=desk_packet_new(DESK_CANCEL_CLOSE);incoming(&s,42,&p);assert(!s.clients[0].close_requested);
    const struct desk_menu_item menu[]={ {0,DESK_MENU_HEADING,"File",""},{7,0,"New","Ctrl-N"} };
    p=desk_packet_new(DESK_MENU_SET);p.serial=19;p.width=2;
    memcpy(p.text,&menu[0],sizeof(menu[0]));incoming(&s,42,&p);assert(!s.clients[0].menus.revision);
    p.generation=1;p.value=1;memcpy(p.text,&menu[1],sizeof(menu[1]));incoming(&s,42,&p);
    assert(s.clients[0].menus.revision==19 && s.scene.menu.groups==4);
    unsigned system_actions[]={GLOBAL_ABOUT,GLOBAL_SETTINGS,GLOBAL_PROFILES,GLOBAL_LAUNCHER,GLOBAL_FIND,GLOBAL_CALENDAR,GLOBAL_TEXT,GLOBAL_TERMINAL,GLOBAL_HELP,GLOBAL_NOTIFICATIONS,GLOBAL_CAPTURE,GLOBAL_SHUTDOWN,GLOBAL_EXIT};
    for(unsigned i=0;i<sizeof(system_actions)/sizeof(*system_actions);i++) {
        unsigned found=0;for(unsigned j=0;j<s.scene.menu.count;j++) found+=s.scene.menu.items[j].id==system_actions[i];assert(found==1);
    }
    struct desk_menu_store saved_menus=s.clients[0].menus;
    const char *headings[]={"File","Edit","Search","Tools"};
    s.clients[0].menus.count=32;
    for(unsigned i=0;i<32;i++) {
        struct desk_menu_item *item=&s.clients[0].menus.items[i];memset(item,0,sizeof(*item));
        if(!(i%8)) { item->flags=DESK_MENU_HEADING;strcpy(item->label,headings[i/8]); }
        else { item->id=i;snprintf(item->label,sizeof(item->label),"Action %u",i); }
    }
    for(unsigned i=0;i<DESKD_WINDOWS;i++) { s.clients[i].pid=42+i;s.clients[i].identity=i+1;s.clients[i].parent_window=0;s.scene.windows[i].visible=1; }
    global_menu_rebuild(&s);assert(s.scene.menu.count==61+DESKD_WINDOWS && s.scene.menu.groups==7 && desk_menu_valid(s.scene.menu.items,s.scene.menu.count));
    for(unsigned i=0;i<DESKD_WINDOWS;i++) { unsigned found=0;for(unsigned j=0;j<s.scene.menu.count;j++) found+=s.scene.menu.items[j].id==GLOBAL_WINDOW+s.clients[i].identity;assert(found==1); }
    s.clients[0].menus=saved_menus;for(unsigned i=1;i<DESKD_WINDOWS;i++) s.clients[i].pid=0;global_menu_rebuild(&s);
    global_menu_action(&s,GLOBAL_FIND);assert(!strcmp(executed_path,"/fat/bin/deskfind") && !strcmp(executed_role,"find"));
    global_menu_action(&s,GLOBAL_PROFILES);assert(!strcmp(executed_path,"/fat/bin/deskprofiles") && !strcmp(executed_role,"profiles"));
    unsigned before_input=s.clients[0].input_count;global_menu_action(&s,7);
    assert(s.clients[0].input_count==before_input+1);
    struct desk_packet *command=&s.clients[0].input[(s.clients[0].input_head+before_input)%DESK_INPUT_QUEUE];
    assert(command->type==DESK_MENU_ACTION && command->value==7 && command->serial==19);
    global_menu_action(&s,GLOBAL_MINIMIZE);assert(s.scene.focus==-1 && s.scene.menu.groups==3);
    global_menu_action(&s,GLOBAL_WINDOW+s.clients[0].identity);assert(s.scene.focus==0 && s.scene.menu.groups==4);
    global_menu_action(&s,GLOBAL_ABOUT);
    assert(!strcmp(executed_path,"/fat/bin/deskhelp") && !strcmp(executed_role,"help") && !strcmp(executed_argument,"about"));
    s.scene.windows[0].application=DESK_APP_TEXT;global_menu_action(&s,GLOBAL_HELP);
    assert(!strcmp(executed_argument,"text"));
    for(unsigned mods=0;mods<256;mods++) {
        struct srv_key_event key={.flags=SRV_KEY_DOWN_EVENT,.usage=17,.modifiers=mods};
        assert(!!notifications_shortcut(&key)==!!((mods&0x88) && (mods&0x22) && !(mods&0x55)));
        key.usage=32;assert(!!capture_shortcut(&key)==!!((mods&0x88) && (mods&0x22) && !(mods&0x55)));
        key.flags|=SRV_KEY_REPEAT;assert(!capture_shortcut(&key));key.usage=17;assert(!notifications_shortcut(&key));
        key.flags=0;assert(!notifications_shortcut(&key));
    }
    /* An exec/resource refusal must not silently close the launcher. Keep the
     * existing clients intact and publish a warning without trace mode. */
    desktop_notice_view_init(&s.scene.notifications);desktop_notice_view_configure(&s.scene.notifications,800,600);
    s.launch_notice_serial=0;execute_result=SRV_ERR_AGAIN;
    uint64_t existing=s.clients[0].pid;
    spawn_app(&s,DESK_APP_TEXT,"");
    assert(s.clients[0].pid==existing && strstr(s.scene.notice,"Text could not open") && s.scene.notifications.store.count==1);
    uint64_t warning=s.scene.notifications.toast_id;
    spawn_app(&s,DESK_APP_TEXT,"");assert(s.scene.notifications.store.count==1 && s.scene.notifications.toast_id==warning);
    now+=101;execute_result=SRV_ERR_NOENT;spawn_app(&s,DESK_APP_HELP,"");
    assert(strstr(s.scene.notice,"Help could not open") && s.scene.notifications.store.count==2);
    execute_result=-1;
    desktop_notice_view_init(&s.scene.notifications);desktop_notice_view_configure(&s.scene.notifications,800,600);
    p=desk_packet_new(DESK_NOTIFY);p.serial=1;p.value=1;
    struct desk_notification notice={.title="Timer finished",.message="A completed timer."};memcpy(p.text,&notice,sizeof(notice));
    s.clients[0].progress=s.clients[0].input_since=now;
    now+=100;incoming(&s,43,&p);assert(!s.scene.notifications.store.count);
    incoming(&s,42,&p);assert(s.scene.notifications.store.count==1 && s.scene.focus==0 && !s.clients[0].notice_ack_result);
    uint64_t notice_id=s.scene.notifications.toast_id;incoming(&s,42,&p);assert(s.scene.notifications.store.count==1 && s.scene.notifications.toast_id==notice_id);
    s.scene.notifications.store.count=0;incoming(&s,42,&p);assert(!s.scene.notifications.store.count && !s.clients[0].notice_ack_result);
    p.serial=2;incoming(&s,42,&p);assert(!s.scene.notifications.store.count && s.clients[0].notice_ack_result);
    now+=100;p.serial=3;incoming(&s,42,&p);assert(s.scene.notifications.store.count==1 && !s.clients[0].notice_ack_result);
    now+=100;p.serial=4;p.width=1;incoming(&s,42,&p);assert(s.clients[0].notice_ack_result && s.scene.notifications.store.count==1);p.width=0;
    p.serial=1;incoming(&s,42,&p);assert(s.clients[0].notice_ack_result && s.clients[0].notice_last==4);
    queue_full=1;service(&s);assert(s.clients[0].notice_ack_pending);queue_full=0;service(&s);assert(!s.clients[0].notice_ack_pending);
    notifications_open(&s);assert(s.scene.notifications.opened && s.scene.focus==-1 && !desktop_notifications_unread(&s.scene.notifications.store));
    notifications_close(&s);assert(!s.scene.notifications.opened && s.scene.focus==0);
    struct desktop_notice_action target={.owner=42,.application=DESK_APP_FILES};strcpy(target.target,DESK_CAPTURE_FOLDER);
    notifications_apply(&s,target);assert(!strcmp(executed_argument,DESK_CAPTURE_FOLDER));
    global_menu_action(&s,GLOBAL_CAPTURE);assert(s.capture_pending);s.capture_pending=0;s.capture.busy=1;
    global_menu_action(&s,GLOBAL_CAPTURE);assert(!s.capture_pending);s.capture.busy=0;
    s.clients[0].input_count=0;s.clients[0].awaiting=0;s.pointer_blocked=0;
    context_at(&s,80,120,0);unsigned last=(s.clients[0].input_head+s.clients[0].input_count-1)%DESK_INPUT_QUEUE;
    assert(s.clients[0].input[last].type==DESK_CONTEXT && s.clients[0].input[last].x==47 && s.clients[0].input[last].y==12);
    s.clients[0].input_count=0;context_at(&s,80,80,0);assert(!s.clients[0].input_count);
    context_at(&s,0,0,1);assert(s.clients[0].input_count==1 && s.clients[0].input[s.clients[0].input_head].value==1);
    s.clients[0].input_count=0;pointer_at(&s,80,120,0,0);pointer_at(&s,90,130,0,0);
    assert(s.clients[0].input_count==1 && s.clients[0].input[s.clients[0].input_head].value==DESK_POINTER_HOVER);
    assert(s.clients[0].input[s.clients[0].input_head].x==57 && s.scene.focus==0);
    struct srv_key_event contextual={.flags=SRV_KEY_DOWN_EVENT,.usage=SRV_KEY_F10,.modifiers=2};assert(context_key(&contextual));
    contextual.modifiers=32;assert(context_key(&contextual));contextual.modifiers=0;assert(!context_key(&contextual));
    contextual.usage=0x65;assert(context_key(&contextual));contextual.flags|=SRV_KEY_REPEAT;assert(!context_key(&contextual));
    context_at(&s,760,550,0);assert(s.scene.context.opened && s.scene.focus==0);
    notifications_open(&s);assert(!desk_popup_active(&s.scene.context));notifications_close(&s);
    forget(&s,0);assert(s.scene.menu.groups==3 && s.scene.focus==-1);
    global_menu_action(&s,GLOBAL_HELP);assert(!strcmp(executed_argument,"welcome"));
    struct session failed={0};assert(srv_profile_session_init(&failed.profile,DESK_RAM_HOME,NULL)); alloc_fail=allocations+1;
    assert(cache_init(&failed)==0 && !failed.cache_bytes);
    uint32_t *kept=cache_prepare(&failed,0,100,100);assert(kept);
    failed.scene.windows[0].pixels=kept;
    failed.scene.windows[0].frame=(struct desk_rect){20,60,102,145};
    failed.clients[0].pid=42;
    assert(!configure(&failed,0,200,200));
    assert(failed.scene.windows[0].pixels==kept && failed.scene.windows[0].frame.w==102 && !failed.clients[0].generation);
    cache_free(&failed);assert(!failed.cache_bytes);alloc_fail=0;
    memset(&failed,0,sizeof(failed));assert(srv_profile_session_init(&failed.profile,DESK_RAM_HOME,NULL));
    /* Refusal must not spawn or replace a child, and successful slot reuse
     * clears the now-obsolete capacity/error message. */
    for(int i=0;i<DESKD_WINDOWS;i++) failed.children[i]=100+i;
    strcpy(executed_path,"untouched");spawn_app(&failed,DESK_APP_TEXT,"");
    assert(!strcmp(executed_path,"untouched") && strstr(failed.scene.notice,"Close an app"));
    failed.children[4]=0;execute_result=-1;spawn_app(&failed,DESK_APP_TEXT,"");
    assert(!failed.children[4] && strstr(failed.scene.notice,"Text could not open"));
    execute_result=42;spawn_app(&failed,DESK_APP_TEXT,"");
    assert(failed.children[4]==42 && failed.child_apps[4]==DESK_APP_TEXT && !failed.scene.notice[0]);
    capture_cleanup_ownership();
    scaled_capture_preparation();
    asynchronous_client_termination();
    asynchronous_child_reap();
    profile_transfer_diagnostic_launch();
    asynchronous_lifecycle();
    retired_cache_reuse();
    clipboard_client_retirement();
    delayed_control_delivery();
    output_view_tests();window_state_tests();nested_window_tests();commit_damage_tests();pointer_image_tests();
    toolkit_launcher();
    connection_lifetime();
    shutdown_dialog_lifetime();
    supervised_shutdown_policy();
    sleep_menu_policy();
    dynamic_registry();
    document_routing_failures();
    editor_drop_routing();
    text_drop_routing();
    wallpaper_removal_order();
    wifi_input_edges();
    pro112_wifi_startup();
    sound_menu_controls();
    puts("desktop-session: PASS stale resize release, queue retry, partial-copy isolation, dead/unresponsive/already-reaped client cleanup");
    return 0;
}
