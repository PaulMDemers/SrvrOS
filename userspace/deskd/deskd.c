#include <dirent.h>
#include <sys/stat.h>
#include <fcntl.h>
#include "power_trial.h"
#include "../wayland/startup.h"
#include "trial_wait.h"
#include "pro121_keys.h"
#include <srvros/desk_battery.h>
#include "battery_trial.h"
#include "battery_dim.h"
#include "volume_keys.h"
#include "battery_runtime.h"
#include <srvros/desk_log.h>
#include <srvros/desk_paths.h>
#include <srvros/desk_image_job.h>
#include <srvros/desktop_wallpaper.h>
#include <srvros/desktop_apps.h>
#include <srvros/desktop_drop.h>
#include <srvros/desk_handoff.h>
#include "scene.h"
#include <srvros/brightness_keys.h>
#include "presentation.h"
#include "clipboard.h"
#include "menus.h"
#include "preferences.h"
#include "profile_startup.h"
#include "profile_chooser.h"
#include "session_supervisor.h"
#include <srvros/desk_searchbar.h>
#include <srvros/desk_text.h>
#include "io_trial.h"
#include "input_timing.h"
#include "loop_timing.h"
#include <srvros/desk_capture_job.h>
#include <srvros/desktop.h>
#include <srvros/conio.h>
#include <srvros/gfx.h>
#include <srvros/gui.h>
#include <srvros/mouse.h>
#include <srvros/mouse_position.h>
#include <srvros/sys.h>
#include <srvros/memory_pressure.h>
#include <srvros/process_credentials.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>
#include "../playwav/io_stress_volume.h"
#include <sys/mman.h>
#include <srvros/calendar.h>

#include <srvros/account_lock.h>
#include <srvros/retina_trace.h>

/* Wall times overlap scheduler times. Accumulate through unpainted loops. */
enum { RETINA_LIMIT=3700 };
struct retina_gap {
    uint64_t span,blocked,ready,gui,service,loops,dispatches;
};
struct retina_drag_sample {
    struct retina_gap gap;
    uint64_t seq,input,compose,upload,present,kib;
};

#include "pro121_launch.h"
_Static_assert(DESK_DAMAGE_MAX==16,"Pro update declaration must cover every clip");
struct present_frame {
    struct desk_canvas *canvas;
    const struct desktop_scene *scene;
    const int *order;
    unsigned scale;
    uint64_t physical_width,physical_height;
    struct loop_render_record *timing;
    uint32_t *fractional_band;
    uint64_t *first_upload;
    int translate,reused;
    struct launch_wait wait;
};
static void compose_frame_rect(void *context,struct desk_rect rect) {
    struct present_frame *f=context;
    uint64_t begin=f->timing?(uint64_t)srv_monotonic_us():0;
    desk_clip(f->canvas,rect);
    if(f->translate && desktop_draw_translation(f->canvas,f->scene,f->order))f->reused=1;
    else desktop_draw_ordered(f->canvas,f->scene,f->order,1);
    if(f->timing)render_record_rect(f->timing,0,begin,(uint64_t)srv_monotonic_us(),(uint64_t)rect.w*rect.h);
}
static int upload_frame_rect(void *context,struct desk_rect r) {
    struct present_frame *f=context;struct desk_canvas *c=f->canvas;
    uint64_t begin=f->timing?(uint64_t)srv_monotonic_us():0;
    if(f->first_upload && !*f->first_upload) *f->first_upload=(uint64_t)srv_monotonic_us();
    struct desk_rect p=desktop_output_rect(r,f->scale,f->physical_width,f->physical_height);
    if(!p.w || !p.h)return 0;
    int result=0;
    if(desk_scale_fractional(f->scale)) {
        if(!f->fractional_band)return -1;
        for(int y=p.y;y<p.y+p.h;y+=DESKTOP_OUTPUT_BAND_ROWS) {
            struct desk_rect band={p.x,y,p.w,p.y+p.h-y};
            if(band.h>DESKTOP_OUTPUT_BAND_ROWS)band.h=DESKTOP_OUTPUT_BAND_ROWS;
            desktop_fractional_band(c,band,f->scale,f->fractional_band);
            if(blitrect(band.x,band.y,band.w,band.h,f->fractional_band,band.w))result=-1;
        }
    } else {
        const uint32_t *pixels=c->pixels+(size_t)p.y*c->stride+p.x;
        result=f->wait.left ? launch_rect(&f->wait,p,pixels,c->stride) :
                             blitrect(p.x,p.y,p.w,p.h,pixels,c->stride);
    }
    if(f->timing)render_record_rect(f->timing,1,begin,(uint64_t)srv_monotonic_us(),(uint64_t)p.w*p.h);
    return result;
}

/* Stress-only setup, before the measured loop or PCM owner exists. */
static int stress_volume_request(void) {
    FILE *f=fopen("/work/srvros-work/audio-io-volume.conf","r");
    if(!f)return errno==ENOENT?0:-1;
    char text[96];size_t n=fread(text,1,sizeof(text)-1,f);int error=ferror(f);fclose(f);text[n]=0;
    unsigned percent=0;long realtime=srv_realtime_us();
    int selected=error || n==sizeof(text)-1?-1:io_stress_volume(text,realtime>0?(uint64_t)realtime/1000000:0,&percent);
    if(selected<=0)return selected;
    struct srv_audio_status status={0};
    if(gui_audio(SRV_AUDIO_VOLUME,percent,&status)<0)return -1;
    return (int)percent;
}
static struct desk_clipboard_store clipboard;
#define DESK_INPUT_BATCH 8

static void control_trace_report(const struct loop_record *w,unsigned final) {
    const struct loop_control_record *c=&w->control;char text[1024];int length;
#define U(v) (unsigned long long)(v)
#define EMIT_CONTROL() do { if(length>0 && (unsigned)length<sizeof(text))srv_puts(text);else srv_puts("desktop-loop-control: invalid=record-overflow\n"); }while(0)
    uint64_t flags=c->due|(c->state_checked<<1)|(c->snapshot_called<<2)|(c->submit_called<<3)|
        (c->accepted<<4)|(c->audio_enabled<<5)|(c->finished_before<<6)|(c->finished_after<<7)|
        (c->wait_called<<8)|(c->notice_called<<9)|(c->io_enabled<<10);
    /* Relative inner clocks and fixed positional scheduler vectors save log
     * bytes, not evidence. Flags distinguish uncalled from zero-duration work. */
    int valid=control_record_complete(c);
    const uint64_t bits[]={c->due,c->state_checked,c->snapshot_called,c->submit_called,c->accepted,c->audio_enabled,c->finished_before,c->finished_after,c->wait_called,c->notice_called,c->io_enabled};
    for(unsigned i=0;i<sizeof(bits)/sizeof(bits[0]);i++)if(bits[i]>1)valid=0;
    uint64_t base=c->at[0];
    const uint64_t pairs[][3]={{c->snapshot_called,c->snapshot_begin,c->snapshot_end},{c->submit_called,c->submit_begin,c->submit_end},{c->wait_called,c->wait_begin,c->wait_end},{c->notice_called,c->notice_begin,c->notice_end}};
    for(unsigned i=0;i<4;i++)if(pairs[i][0]?(pairs[i][1]<base || pairs[i][2]<pairs[i][1]):(pairs[i][1] || pairs[i][2]))valid=0;
#define OFFSET(v) ((v)>=base?(v)-base:0)
    if((c->snapshot_called && c->snapshot_begin<base) || (c->submit_called && c->submit_begin<base) ||
       (c->wait_called && c->wait_begin<base) || (c->notice_called && c->notice_begin<base))valid=0;
    length=snprintf(text,sizeof(text),"desktop-loop-control: seq=%llu version=1 valid=%u base_us=%llu edges=%llu,%llu,%llu,%llu flags=%llu state=%llu snapshot=%llu,%llu submit=%llu,%llu wait=%llu,%llu notice=%llu,%llu child=%llu,%llu waited=%llu wait_flags=%llu result=%lld final=%u\n",
        U(w->sequence),valid,U(base),U(OFFSET(c->at[1])),U(OFFSET(c->at[2])),U(OFFSET(c->at[3])),U(OFFSET(c->at[4])),U(flags),U(c->report_state),
        U(c->snapshot_called?OFFSET(c->snapshot_begin):0),U(c->snapshot_called?OFFSET(c->snapshot_end):0),
        U(c->submit_called?OFFSET(c->submit_begin):0),U(c->submit_called?OFFSET(c->submit_end):0),
        U(c->wait_called?OFFSET(c->wait_begin):0),U(c->wait_called?OFFSET(c->wait_end):0),
        U(c->notice_called?OFFSET(c->notice_begin):0),U(c->notice_called?OFFSET(c->notice_end):0),U(c->child_before),U(c->child_after),U(c->wait_pid),U(c->wait_flags),(long long)c->wait_result,final);EMIT_CONTROL();
#undef OFFSET
    for(unsigned region=0;region<CONTROL_REGIONS;region++) {
        const struct srv_sched_trace *q=&c->scheduler[region];
        length=snprintf(text,sizeof(text),"desktop-loop-control-sched: seq=%llu version=1 region=%u data=%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu final=%u\n",
            U(w->sequence),region,U(q->version),U(q->start_us),U(q->end_us),U(q->start_tick),U(q->end_tick),U(q->blocked_us),U(q->ready_us),U(q->blocks),U(q->signals),U(q->timeouts),U(q->dispatches),U(q->exclusions),U(q->invalid),U(q->max_ready_us),U(q->wake_us),U(q->run_us),U(q->wake_tick),U(q->deadline_tick),U(q->reason),U(q->ready_exclusions),U(q->late_ticks),final);EMIT_CONTROL();
    }
#undef EMIT_CONTROL
#undef U
}
static void loop_trace_report(const struct loop_trace *,unsigned);
static void life_launch_log(int application,int64_t pid,uint64_t elapsed) {
    desk_log("desktop-launch: app=%d pid=%lld exec_us=%llu async=yes\n",
        application,(long long)pid,(unsigned long long)elapsed);
}
static void life_terminate_log(uint64_t pid,uint64_t elapsed,long result) {
    desk_log("desktop-terminate: version=1 pid=%llu elapsed_us=%llu result=%lld async=yes\n",
        (unsigned long long)pid,(unsigned long long)elapsed,(long long)result);
}
#include "operation_trace.h"
#include "lifecycle_worker.h"
#include "capture_worker.h"
/* Worker implementations above use direct console output. Only the UI thread
 * calls these wrappers; stop routing before joining/draining the report worker. */
static struct lifecycle_worker *ui_logger;
static void ui_puts(const char *text) {
    if(ui_logger) { (void)life_log_submit(ui_logger,text);return; }
    srv_puts(text);
}
static void ui_log(const char *format,...) {
    char text[LIFE_LOG_BYTES];va_list args;va_start(args,format);
    int length=vsnprintf(text,sizeof(text),format,args);va_end(args);
    if(length<0 || (unsigned)length>=sizeof(text)) {
        if(ui_logger)ui_logger->log_dropped++;
        return;
    }
    ui_puts(text);
}
#define desk_log(...) ui_log(__VA_ARGS__)
#ifdef SRVROS_PRO121_AUTO
#include "pro121_timer.h"
#endif
/* Keep both observed durations together in one bounded console record. A saved
 * bootlog tail can retain close after the original ready row has rolled out. */
static void life_cycle_log(unsigned cycle,uint64_t pid,uint64_t ready_elapsed,
        uint64_t closed_elapsed,unsigned errors) {
    desk_log("desktop-life-cycle: version=1 cycle=%u pid=%llu ready_elapsed_us=%llu closed_elapsed_us=%llu errors=%u\n",
        cycle,(unsigned long long)pid,(unsigned long long)ready_elapsed,
        (unsigned long long)closed_elapsed,errors);
}
struct pixel_cache {
    uint32_t *pixels,width,height;
    struct life_memory *job;
    bool startup_reserve;
};
#define DESKD_CACHE_BUDGET DESK_CACHE_BYTES
#define DESKD_STARTUP_WIDTH 760u
#define DESKD_STARTUP_HEIGHT 500u
struct client {
    uint64_t pid,window,identity,generation,progress,present_input,parent_window;
    int managed,retiring,cooperative_close;
    int report_view,report_state,state_dirty;
    unsigned pointer_shape;
    struct desktop_bitmap bitmap,upload;
    unsigned upload_offset,upload_shape;
    uint64_t upload_serial,upload_generation,bitmap_generation;
    uint64_t press_serial;
    struct desk_output_view sent_view;
    int configure,awaiting,closing,close_requested,close_request_pending,preferences_dirty;
    struct desk_packet release,brightness_reply,audio_reply,display_reply;
    uint64_t wallpaper_reply_serial;
    unsigned wallpaper_reply_status,wallpaper_invalidated;
    struct desk_packet input[DESK_INPUT_QUEUE];
    unsigned input_head,input_count,input_dropped;
    struct desk_rect resize_origin,resize_restore;
    int resize_maximized;
    uint64_t sent_generation;
    struct desk_rect sent_frame,sent_restore;
    int sent_maximized;
    uint64_t input_since,close_request_us;
    int input_blocked;
    uint64_t control_since;
    int control_blocked,close_sent,pointer_cancel_pending;
    struct desk_menu_store menus;
    struct desk_clipboard_peer clipboard;
    struct desk_file_identity launch_identity,open_identity;
    char launch_path[160];
    unsigned launch_length,launch_application,launch_intent,service_bits;
    uint64_t launch_source;
    uint64_t open_request,open_since;char open_path[160];
    uint64_t notice_last,notice_at,notice_ack_serial;
    unsigned notice_last_result,notice_ack_result;
    int notice_ack_pending,notice_has_time;
};
struct window_record { struct client client;struct desktop_window window;struct pixel_cache cache[2]; };
struct window_chunk { struct window_chunk *next;size_t bytes;struct window_record records[]; };
struct child_record { unsigned editor;char extensions[sizeof(((struct desk_packet *)0)->text)];uint64_t pid,last_window,reply_since;unsigned mode,reply_blocked,cooperative_close;struct desk_packet reply;int application; };
struct child_chunk { struct child_chunk *next;size_t bytes;struct child_record records[]; };
struct display_window_backup { uint64_t identity;struct desk_rect frame,restore;int maximized; };
struct display_runtime {
    struct desk_canvas *canvas,previous_canvas;struct gfx_info *info,previous_info;
    uint32_t *fractional_band;
    struct display_window_backup *windows;size_t windows_bytes;int window_count;
    uint64_t token,deadline,owner;unsigned scale,previous_scale;
    unsigned applied_scales,kept_scales,reverted_scales,timed_out_scales;
    int trial,startup,abort,changed,fatal,restore_done,explicit_scale;
};
enum wallpaper_removal_phase { WALLPAPER_REMOVAL_IDLE, WALLPAPER_REMOVAL_CHECK, WALLPAPER_REMOVAL_SAVE, WALLPAPER_REMOVAL_DELETE };
struct wallpaper_removal {
    struct desk_image_job job;
    struct desk_wallpaper_file file;
    uint64_t owner,serial,save_deadline;
    unsigned id;
    enum wallpaper_removal_phase phase;
    unsigned changed_preferences;
    struct desk_preferences previous_preferences;
};
struct wallpaper_target { unsigned image;struct desk_daylight_mix daylight; };
enum wallpaper_daylight_fallback { DAYLIGHT_RENDER,DAYLIGHT_STATIC_FALLBACK,DAYLIGHT_GRADIENT_FALLBACK };
#include "wifi_reconnect.h"
#include "radio_check.h"
struct session {
    int side_by_side;
    struct desktop_layout layout;
    int gap_x,gap_y;
    struct wifi_reconnect reconnect;
    struct radio_check radio;
    const char *home,*profile_transfer_stop;
    struct srv_profile_session profile;
    struct lifecycle_worker *worker;
    struct capture_worker *capture_owner;
    int startup_trace;
    unsigned wifi_input_budget;
    struct lifetime_trace current_lifetime,ready_worst,close_worst;
    struct message_trace message;
    struct {uint64_t pid;struct desk_packet packet;} pending_open[LIFE_LAUNCH_SLOTS];
    unsigned pending_opens;
    int cache_pending;
    unsigned scale,pointer_buttons,requested_edges;
    uint64_t press_serial,resizing_identity;
    struct display_runtime display;
    struct desktop_scene scene;
    struct desk_image_job wallpaper_job;
    struct wallpaper_target wallpaper_request,wallpaper_shown;
    int wallpaper_request_valid;
    uint64_t slideshow_due;
    unsigned slideshow_mask,slideshow_minutes,slideshow_cursor,slideshow_target,slideshow_failed;
    struct desk_daylight_mix daylight;
    uint64_t daylight_clock_tick;
    unsigned daylight_style;
    int daylight_offset;
    enum wallpaper_daylight_fallback daylight_fallback;
    struct wallpaper_removal wallpaper_removal;
    struct desk_damage damage;
    struct desk_rect menu_visible;
    uint64_t menu_owner,menu_window;
    uint64_t window_serial,overlay_identity,activation_serial;
    struct window_record **records;
    struct window_chunk *window_chunks;
    void *window_table;size_t window_table_bytes;
    struct desk_menu_item *menu_build;
    struct desk_palette_item *palette_build;
    struct srv_bundle_catalog bundle_catalog;
    unsigned toolkit_mask;
    unsigned child_editor[DESKD_WINDOWS];
    char child_extensions[DESKD_WINDOWS][sizeof(((struct desk_packet *)0)->text)];
    struct {
        int start_x,start_y,x,y;
        uint32_t serial;
        unsigned count,remaining;
        unsigned action,total,received,delivered;
        char text[DESK_DROP_TEXT_BYTES];
        struct desk_file_identity identities[DESK_DROP_MAX];
        char paths[DESK_DROP_MAX][SRV_BUNDLE_PATH];
        uint64_t source,target,since;
    } drop;
    struct desk_file_identity document_identity;
    char document_path[SRV_BUNDLE_PATH];
    struct document_choices document_options;
    struct child_record **child_records;
    struct child_chunk *child_chunks;
    size_t child_table_bytes;
    int child_capacity,dynamic,refuse_dialogs;
    uint64_t registry_bytes,registry_peak,registry_budget;
    struct client clients[DESKD_WINDOWS];
    uint64_t children[DESKD_WINDOWS];
    uint64_t child_last_window[DESKD_WINDOWS],child_reply_since[DESKD_WINDOWS];
    unsigned child_mode[DESKD_WINDOWS],child_reply_blocked[DESKD_WINDOWS];
    unsigned child_cooperative_close[DESKD_WINDOWS];
    struct desk_packet child_reply[DESKD_WINDOWS];
    unsigned home_loaded,home_accent,home_wallpaper;
    bool air61_light,air71_range,light_trial,light_keys,power_trial,sensor_trial,keyboard_light_trial,range_trial,keyboard_range,audio_trial,speaker_keys;
    int child_apps[DESKD_WINDOWS],exiting,ram_text,session_child,end_action,end_committed,poweroff_available,account_session;
    int parked,park_requested;
    unsigned idle_lock_minutes;
    uint64_t battery_tick,battery_reads,battery_first,battery_last;
    unsigned battery_initial_ac,battery_latest_ac,battery_changes;
    unsigned wifi_flags;
    bool sleep_profile,sleep_available;
    long gateway_pid;
    bool gateway_started,gateway_passed,retina_wifi,retina_wifi_prompt;
    bool pro112_home,pro112_ready,wifi_requested;
    uint64_t wifi_settings_pid;
    uint64_t gateway_notice_until;
    struct srv_battery_status battery_status;
    int battery_result;
    struct desk_runtime runtime;
    unsigned estimate_samples,last_minutes,last_mw;
    struct desk_battery_alert battery_alert;
    uint64_t battery_notice_serial;
    uint64_t launch_notice_serial,launch_notice_at,last_launch_pid;
    struct desktop_preferences_store preferences;
    bool usb_home, save_failed, discard_settings;
    uint64_t clock_tick,exit_wait,exit_started_us,launch_requests,launch_started,launch_refused,last_exec_us;
    int64_t wall_clock_us;
    unsigned sound_last_volume;
    int trace,pointer_blocked,overlay_return,overlay_down;
    unsigned launcher_application;
    int switching; /* Launcher storage holds an immutable MRU identity snapshot. */
    uint64_t pointer_pid,pointer_window;
    int notice_visible,context_down;
    unsigned child_reaped,child_errors;
    unsigned modifiers;
    struct io_trial io;
    struct desk_capture_job capture;
    int capture_pending,capture_success;
    unsigned capture_finished;
    uint64_t capture_serial;
    struct capture_trace slowest_capture;
    struct capture_history capture_history;
    uint64_t capture_worker_pid;
    struct pixel_cache cache[DESKD_WINDOWS][2];
    struct pixel_cache retained_cache[2];
    uint64_t cache_reuses;
    uint64_t cache_bytes,cache_peak,memory_notice_at,memory_notice_serial;
    uint64_t pressure_next_us;
    int memory_low;
};

static unsigned session_scale(const struct session *s) {return s->scale?s->scale:1;}
static unsigned session_output_scale(const struct session *s) {return s->display.scale?s->display.scale:session_scale(s);}

#define session_client(s,i) ((i)<DESKD_WINDOWS?&(s)->clients[(i)]:&(s)->records[(i)]->client)
#define session_cache(s,i) ((i)<DESKD_WINDOWS?(s)->cache[(i)]:(s)->records[(i)]->cache)
static int session_capacity(const struct session *s) { return desktop_capacity(&s->scene); }
static int children_capacity(const struct session *s) { return s->child_capacity?s->child_capacity:DESKD_WINDOWS; }
#define session_children(s,i) ((i)<DESKD_WINDOWS?&(s)->children[(i)]:&(s)->child_records[(i)]->pid)
#define session_child_last_window(s,i) ((i)<DESKD_WINDOWS?&(s)->child_last_window[(i)]:&(s)->child_records[(i)]->last_window)
#define session_child_reply_since(s,i) ((i)<DESKD_WINDOWS?&(s)->child_reply_since[(i)]:&(s)->child_records[(i)]->reply_since)
#define session_child_mode(s,i) ((i)<DESKD_WINDOWS?&(s)->child_mode[(i)]:&(s)->child_records[(i)]->mode)
#define session_child_reply_blocked(s,i) ((i)<DESKD_WINDOWS?&(s)->child_reply_blocked[(i)]:&(s)->child_records[(i)]->reply_blocked)
#define session_child_reply(s,i) ((i)<DESKD_WINDOWS?&(s)->child_reply[(i)]:&(s)->child_records[(i)]->reply)
#define session_child_editor(s,i) ((i)<DESKD_WINDOWS?&(s)->child_editor[(i)]:&(s)->child_records[(i)]->editor)
#define session_child_extensions(s,i) ((i)<DESKD_WINDOWS?(s)->child_extensions[(i)]:(s)->child_records[(i)]->extensions)
#define session_child_apps(s,i) ((i)<DESKD_WINDOWS?&(s)->child_apps[(i)]:&(s)->child_records[(i)]->application)
#define session_child_cooperative(s,i) ((i)<DESKD_WINDOWS?&(s)->child_cooperative_close[(i)]:&(s)->child_records[(i)]->cooperative_close)
/* Once a process joins a cooperative close, cancellation cannot make an
 * outstanding accepted close eligible for timeout-based termination. */
static int cooperative_process(struct session *s,uint64_t pid) {
    if(!s->session_child)return 0;
    if(s->exiting)return 1;
    for(int i=0;i<children_capacity(s);i++)
        if(*session_children(s,i)==pid && *session_child_cooperative(s,i))return 1;
    for(int i=0;i<session_capacity(s);i++)
        if(session_client(s,i)->pid==pid && session_client(s,i)->cooperative_close)return 1;
    return 0;
}

#include "registry.h"

static int client_send(const struct client *c,const struct desk_packet *packet) {
    struct desk_packet p=*packet;p.window=c->window?c->window:DESK_DEFAULT_WINDOW;
    return desk_send(c->pid,&p);
}
static int child_index(const struct session *s,uint64_t pid) {
    for(int i=0;i<children_capacity(s);i++)if((*session_children(s,i))==pid)return i;
    return -1;
}
static uint64_t loop_sample(uint64_t *last,uint64_t *maximum,uint64_t now) {
    uint64_t gap=*last?now-*last:0;
    if(gap>*maximum)*maximum=gap;
    *last=now;return gap;
}
static void loop_trace_stamp(struct loop_trace *t,unsigned stage) {
    if(t->active)loop_trace_mark(t,stage,(uint64_t)srv_monotonic_us());
}
/* Control traces are disjoint on the UI thread. The report worker owns its
 * separate immutable copy; no emission, allocation or admission changes here. */
static void control_region_begin(struct loop_trace *t,unsigned region) {
    if(!t->active)return;
    struct loop_control_record *r=&t->current.control;
    control_record_mark(r,region+1,(uint64_t)srv_monotonic_us());
    if(!r->valid)return;
    if(srv_sched_trace(SRV_SCHED_TRACE_BEGIN,&r->scheduler[region]))r->valid=0;
    else r->tracing|=1ull<<region;
}
static void control_region_end(struct loop_trace *t,unsigned region) {
    if(!t->active || !(t->current.control.tracing&(1ull<<region)))return;
    t->current.control.tracing&=~(1ull<<region);
    if(srv_sched_trace(SRV_SCHED_TRACE_END,&t->current.control.scheduler[region]))t->current.control.valid=0;
}
static void control_trace_abort(struct loop_trace *t) {
    if(!t->active || !t->current.control.tracing)return;
    t->current.control.valid=0;
    for(unsigned region=0;region<CONTROL_REGIONS;region++)control_region_end(t,region);
}
static void control_messages_begin(struct loop_trace *t) {
    if(!t->active)return;
    control_region_end(t,CONTROL_IO);
    uint64_t now=(uint64_t)srv_monotonic_us();
    control_record_mark(&t->current.control,4,now);
    loop_trace_mark(t,LOOP_MESSAGES,now);
}
static void render_scheduler_report(const char *kind,uint64_t sequence,const struct srv_sched_trace *q,unsigned final) {
    char text[1024];
    int length=snprintf(text,sizeof(text),"desktop-loop-%s-sched: seq=%llu version=%llu start_us=%llu end_us=%llu start_tick=%llu end_tick=%llu blocked_us=%llu ready_us=%llu blocks=%llu signals=%llu timeouts=%llu dispatches=%llu exclusions=%llu invalid=%llu max_ready_us=%llu wake_us=%llu run_us=%llu wake_tick=%llu deadline_tick=%llu reason=%llu ready_exclusions=%llu late_ticks=%llu final=%u\n",
        kind,(unsigned long long)sequence,(unsigned long long)q->version,
        (unsigned long long)q->start_us,(unsigned long long)q->end_us,(unsigned long long)q->start_tick,(unsigned long long)q->end_tick,
        (unsigned long long)q->blocked_us,(unsigned long long)q->ready_us,(unsigned long long)q->blocks,
        (unsigned long long)q->signals,(unsigned long long)q->timeouts,(unsigned long long)q->dispatches,
        (unsigned long long)q->exclusions,(unsigned long long)q->invalid,(unsigned long long)q->max_ready_us,
        (unsigned long long)q->wake_us,(unsigned long long)q->run_us,(unsigned long long)q->wake_tick,
        (unsigned long long)q->deadline_tick,(unsigned long long)q->reason,(unsigned long long)q->ready_exclusions,
        (unsigned long long)q->late_ticks,final);
    if(length>0 && (unsigned)length<sizeof(text))srv_puts(text);
    else srv_puts("desktop-loop-attribution: invalid=record-overflow\n");
}
static void render_trace_report(const struct loop_record *w,unsigned final) {
    char text[1024];const struct loop_render_record *r=&w->render;
    int length=snprintf(text,sizeof(text),"desktop-loop-render: seq=%llu version=1 valid=%llu begin_us=%llu present_begin_us=%llu fence_begin_us=%llu finish_begin_us=%llu end_us=%llu damage=%llu scale=%llu capture_id=%llu capture_busy=%llu compose_us=%llu upload_us=%llu compose_calls=%llu upload_calls=%llu compose_pixels=%llu upload_pixels=%llu final=%u\n",
        (unsigned long long)w->sequence,(unsigned long long)r->valid,(unsigned long long)r->at[0],
        (unsigned long long)r->at[1],(unsigned long long)r->at[2],(unsigned long long)r->at[3],(unsigned long long)r->at[4],
        (unsigned long long)r->damage,(unsigned long long)r->scale,(unsigned long long)r->capture_id,
        (unsigned long long)r->capture_busy,(unsigned long long)r->compose_us,(unsigned long long)r->upload_us,
        (unsigned long long)r->compose_calls,(unsigned long long)r->upload_calls,(unsigned long long)r->compose_pixels,
        (unsigned long long)r->upload_pixels,final);
    if(length>0 && (unsigned)length<sizeof(text))srv_puts(text);else srv_puts("desktop-loop-render: invalid=record-overflow\n");
    render_scheduler_report("render",w->sequence,&r->scheduler,final);
    const struct loop_capture_record *c=&w->capture;
    length=snprintf(text,sizeof(text),"desktop-loop-capture: seq=%llu version=1 valid=%llu begin_us=%llu end_us=%llu id_before=%llu id_after=%llu busy_before=%llu busy_after=%llu pending_before=%llu pending_after=%llu final=%u\n",
        (unsigned long long)w->sequence,(unsigned long long)c->valid,(unsigned long long)c->begin,(unsigned long long)c->end,
        (unsigned long long)c->id_before,(unsigned long long)c->id_after,(unsigned long long)c->busy_before,
        (unsigned long long)c->busy_after,(unsigned long long)c->pending_before,(unsigned long long)c->pending_after,final);
    if(length>0 && (unsigned)length<sizeof(text))srv_puts(text);else srv_puts("desktop-loop-capture: invalid=record-overflow\n");
    render_scheduler_report("capture",w->sequence,&c->scheduler,final);
}
static void loop_trace_report(const struct loop_trace *t,unsigned final) {
    if(!t->samples)return;
    const struct loop_record *w=&t->worst;
    /* One bounded console record; the ordinary 384-byte desk_log buffer is
     * too short for a complete worst-loop receipt. No heap/stdio buffering. */
    char text[1024];
    int length=snprintf(text,sizeof(text),"desktop-loop-worst: version=2 samples=%llu over_limit=%llu invalid=%llu seq=%llu start_us=%llu end_us=%llu gap_us=%llu cycle=%llu pid=%llu phase=%llu end_cycle=%llu end_pid=%llu end_phase=%llu control_us=%llu messages_us=%llu lifecycle_us=%llu service_us=%llu trial_us=%llu input_us=%llu render_us=%llu post_us=%llu wait_us=%llu final=%u\n",
        (unsigned long long)t->samples,(unsigned long long)t->over_limit,(unsigned long long)t->invalid,
        (unsigned long long)w->sequence,(unsigned long long)w->start,(unsigned long long)w->end,(unsigned long long)w->gap,
        (unsigned long long)w->cycle,(unsigned long long)w->pid,(unsigned long long)w->phase,
        (unsigned long long)w->end_cycle,(unsigned long long)w->end_pid,(unsigned long long)w->end_phase,
        (unsigned long long)w->stage_us[LOOP_CONTROL],(unsigned long long)w->stage_us[LOOP_MESSAGES],
        (unsigned long long)w->stage_us[LOOP_LIFECYCLE],(unsigned long long)w->stage_us[LOOP_SERVICE],
        (unsigned long long)w->stage_us[LOOP_TRIAL],(unsigned long long)w->stage_us[LOOP_INPUT],
        (unsigned long long)w->stage_us[LOOP_RENDER],(unsigned long long)w->stage_us[LOOP_POST],
        (unsigned long long)w->stage_us[LOOP_WAIT],final);
    if(length>0 && (unsigned)length<sizeof(text))srv_puts(text);
    else srv_puts("desktop-loop-worst: invalid=record-overflow\n");
    const struct loop_wait_record *v=&w->wait;
    length=snprintf(text,sizeof(text),"desktop-loop-wait: seq=%llu valid=%llu begin_us=%llu gui_begin_us=%llu gui_end_us=%llu sleep_begin_us=%llu sleep_end_us=%llu end_us=%llu gui_result=%lld sleep_result=%lld final=%u\n",
        (unsigned long long)w->sequence,(unsigned long long)v->valid,(unsigned long long)v->begin,
        (unsigned long long)v->gui_begin,(unsigned long long)v->gui_end,
        (unsigned long long)v->sleep_begin,(unsigned long long)v->sleep_end,(unsigned long long)v->end,
        (long long)v->gui_result,(long long)v->sleep_result,final);
    if(length>0 && (unsigned)length<sizeof(text))srv_puts(text);
    else srv_puts("desktop-loop-wait: invalid=record-overflow\n");
    const struct srv_sched_trace *q=&v->scheduler;
    length=snprintf(text,sizeof(text),"desktop-loop-sched: seq=%llu version=%llu start_us=%llu end_us=%llu start_tick=%llu end_tick=%llu blocked_us=%llu ready_us=%llu blocks=%llu signals=%llu timeouts=%llu dispatches=%llu exclusions=%llu invalid=%llu max_ready_us=%llu wake_us=%llu run_us=%llu wake_tick=%llu deadline_tick=%llu reason=%llu ready_exclusions=%llu late_ticks=%llu final=%u\n",
        (unsigned long long)w->sequence,(unsigned long long)q->version,
        (unsigned long long)q->start_us,(unsigned long long)q->end_us,
        (unsigned long long)q->start_tick,(unsigned long long)q->end_tick,
        (unsigned long long)q->blocked_us,(unsigned long long)q->ready_us,
        (unsigned long long)q->blocks,(unsigned long long)q->signals,(unsigned long long)q->timeouts,
        (unsigned long long)q->dispatches,(unsigned long long)q->exclusions,(unsigned long long)q->invalid,
        (unsigned long long)q->max_ready_us,(unsigned long long)q->wake_us,(unsigned long long)q->run_us,
        (unsigned long long)q->wake_tick,(unsigned long long)q->deadline_tick,(unsigned long long)q->reason,
        (unsigned long long)q->ready_exclusions,(unsigned long long)q->late_ticks,final);
    if(length>0 && (unsigned)length<sizeof(text))srv_puts(text);
    else srv_puts("desktop-loop-sched: invalid=record-overflow\n");
    render_trace_report(w,final);
    control_trace_report(w,final);
}
static int window_lifetime_valid(const struct session *s,int i,uint64_t identity) {
    return i>=0 && i<session_capacity(s) && session_client(s,i)->pid &&
        !session_client(s,i)->closing && session_client(s,i)->identity==identity;
}
static int pointer_owned(const struct session *s,int i) {
    return s->pointer_pid && s->pointer_pid==session_client(s,i)->pid &&
        s->pointer_window==session_client(s,i)->window;
}
/* Trace the separate owners rather than interpreting a launch count as memory. */
static void resource_trace(const struct session *s,const char *reason) {
    if(!s->trace) return;
    unsigned clients=0,children=0,peers=0;
    for(int i=0;i<session_capacity(s);i++) {
        clients+=session_client(s,i)->pid!=0;
        peers+=session_client(s,i)->clipboard.pid!=0;
    }
    for(int i=0;i<children_capacity(s);i++)children+=*session_children(s,i)!=0;
    desk_log("deskd: resources reason=%s clients=%u children=%u clipboard_peers=%u window_capacity=%u cache_bytes=%llu cache_budget=%llu gui_queue_budget=%llu gui_queue_depth=%u gui_surface_record_budget=%llu gui_surface_pixel_budget=%llu\n",
        reason,clients,children,peers,session_capacity(s),(unsigned long long)s->cache_bytes,
        (unsigned long long)DESKD_CACHE_BUDGET,(unsigned long long)DESK_GUI_QUEUE_BYTES,DESK_GUI_QUEUE_DEPTH,(unsigned long long)DESK_GUI_SURFACE_RECORD_BYTES,(unsigned long long)DESK_GUI_PIXEL_BYTES);
}
/* A private spare receives each whole frame; published pixels remain untouched
 * until copy succeeds. Budget includes live, retained and retiring buffers. */
static void cache_release(struct session *s,struct pixel_cache *c) {
    if(c->job) { life_queue(s->worker,&c->job->discard,1);*c=(struct pixel_cache){0};return; }
    if(c->pixels) {
        s->cache_bytes-=(uint64_t)c->width*c->height*4;
        desk_pixels_free(c->pixels,c->width,c->height);*c=(struct pixel_cache){0};
    }
}
/* Reserve two buffers for the largest default tool window (System, 760x500)
 * before clients and storage start. The allocation worker can wait on a
 * storage commit when it needs a cold mapping. Larger windows still use it. */
static void cache_seed(struct session *s,struct lifecycle_worker *worker) {
    for(unsigned n=0;n<2;n++) {
        unsigned scale=session_scale(s);
        const unsigned width=DESKD_STARTUP_WIDTH*scale,height=DESKD_STARTUP_HEIGHT*scale;
        uint64_t bytes=(uint64_t)width*height*4;
        if(bytes>DESKD_CACHE_BUDGET-s->cache_bytes)break;
        uint32_t *pixels=desk_pixels_alloc(width,height);
        if(!pixels)break;
        struct life_memory *m=&worker->memory[n];
        *m=(struct life_memory){.state=LIFE_DONE,.width=width,.height=height,.pixels=pixels};
        s->retained_cache[n]=(struct pixel_cache){
            .pixels=pixels,.width=width,.height=height,.job=m,.startup_reserve=true
        };
        s->cache_bytes+=bytes;if(s->cache_bytes>s->cache_peak)s->cache_peak=s->cache_bytes;
    }
}
static void cache_drop(struct session *s,int i,int j) { cache_release(s,&session_cache(s,i)[j]); }
static void cache_retire(struct session *s,int i) {
    for(int j=0;j<2;j++)cache_drop(s,i,j);
}
static void cache_forget(struct session *s,int i) {
    for(int j=0;j<2;j++) {
        struct pixel_cache *c=&session_cache(s,i)[j];
        if(s->worker && !s->exiting && !s->memory_low && c->job && c->pixels &&
           life_state(&c->job->state)==LIFE_DONE && c->pixels==c->job->pixels && !life_state(&c->job->discard)) {
            for(unsigned n=0;n<2;n++)if(!s->retained_cache[n].job) {
                s->retained_cache[n]=*c;*c=(struct pixel_cache){0};break;
            }
        }
        cache_drop(s,i,j);
    }
}
static void cache_free(struct session *s) {
    for(int i=0;i<session_capacity(s);i++)cache_retire(s,i);
    for(unsigned n=0;n<2;n++)cache_release(s,&s->retained_cache[n]);
}
static int cache_init(struct session *s) { (void)s;return 0; }
static void cache_reclaim(struct session *s,int keep) {
    for(unsigned n=0;n<2;n++)cache_release(s,&s->retained_cache[n]);
    for(int i=0;i<session_capacity(s);i++)if(i!=keep && !session_client(s,i)->awaiting)for(int j=0;j<2;j++)
        if(session_cache(s,i)[j].pixels!=desktop_window_at(&s->scene,i)->pixels)cache_drop(s,i,j);
}
/* Poll on the existing maintenance loop. Keep fronts and pending jobs.
 * Released worker mappings remain charged until lifecycle_poll sees unmap. */
static void cache_pressure_poll(struct session *s,uint64_t now_us) {
    if(s->exiting || now_us<s->pressure_next_us)return;
    s->pressure_next_us=now_us+500000;
    long available=srv_user_memory_available();
    int low=srv_memory_pressure_update(s->memory_low,available);
    if(low!=s->memory_low) {
        s->memory_low=low;
        desk_log("deskd: memory-pressure low=%d available=%ld\n",low,available);
    }
    if(!low)return;
    for(unsigned n=0;n<2;n++)cache_release(s,&s->retained_cache[n]);
    uint64_t tick=srv_ticks();
    for(int i=0;i<session_capacity(s);i++) {
        const struct client *c=session_client(s,i);
        if(c->configure || c->awaiting || c->release.type || tick-c->progress<50)continue;
        const uint32_t *front=desktop_window_at(&s->scene,i)->pixels;
        for(int j=0;j<2;j++) {
            struct pixel_cache *spare=&session_cache(s,i)[j];
            if(!spare->pixels || spare->pixels==front)continue;
            if(spare->job && life_state(&spare->job->state)!=LIFE_DONE)continue;
            cache_drop(s,i,j);
        }
    }
}
static uint32_t *cache_prepare(struct session *s,int i,unsigned width,unsigned height) {
    s->cache_pending=0;
    if(!width || !height || width>DESK_MAX_WIDTH || height>DESK_MAX_HEIGHT)return NULL;
    width*=session_scale(s);height*=session_scale(s);
    int j=desktop_window_at(&s->scene,i)->pixels==session_cache(s,i)[0].pixels?1:0;
    struct pixel_cache *c=&session_cache(s,i)[j];uint64_t bytes=(uint64_t)width*height*4;
    if(c->job) {
        unsigned state=life_state(&c->job->state);
        if(state!=LIFE_DONE) {s->cache_pending=1;return NULL;}
        c->pixels=c->job->pixels;
        if(!c->pixels){cache_drop(s,i,j);return NULL;}
    }
    if(c->pixels && (uint64_t)c->width*c->height*4>=bytes)return c->pixels;
    for(unsigned n=0;n<2;n++) {
        struct pixel_cache *saved=&s->retained_cache[n];
        if(saved->pixels && (uint64_t)saved->width*saved->height*4>=bytes) {
            cache_drop(s,i,j);*c=*saved;*saved=(struct pixel_cache){0};
            s->cache_reuses++;return c->pixels;
        }
    }
    if(bytes>DESKD_CACHE_BUDGET-s->cache_bytes)cache_reclaim(s,i);
    if(bytes>DESKD_CACHE_BUDGET-s->cache_bytes) {
        /* Dropping a spare transfers ownership, not free-byte credit. Wait
         * for enough pending releases; reserve only after completed unmaps. */
        uint64_t retiring=0;
        if(s->worker)for(unsigned n=0;n<LIFE_MEMORY_SLOTS;n++) {
            const struct life_memory *m=&s->worker->memory[n];
            if(life_state(&m->state)!=LIFE_IDLE && life_state(&m->discard))retiring+=(uint64_t)m->width*m->height*4;
        }
        if(bytes<=DESKD_CACHE_BUDGET-s->cache_bytes+retiring)s->cache_pending=1;
        return NULL;
    }
    if(s->worker) {
        for(unsigned n=0;n<LIFE_MEMORY_SLOTS;n++) {
            struct life_memory *m=&s->worker->memory[n];
            if(life_state(&m->state)!=LIFE_IDLE)continue;
            cache_drop(s,i,j);m->width=width;m->height=height;m->pixels=NULL;m->discard=0;
            *c=(struct pixel_cache){.width=width,.height=height,.job=m};
            s->cache_bytes+=bytes;if(s->cache_bytes>s->cache_peak)s->cache_peak=s->cache_bytes;
            life_queue(s->worker,&m->state,LIFE_QUEUED);s->cache_pending=1;return NULL;
        }
        if(s->retained_cache[0].job || s->retained_cache[1].job) {
            for(unsigned n=0;n<2;n++)cache_release(s,&s->retained_cache[n]);
            s->cache_pending=1;
        }
        return NULL;
    }
    uint32_t *pixels=desk_pixels_alloc(width,height);
    if(!pixels) { cache_reclaim(s,i);pixels=desk_pixels_alloc(width,height); }
    if(!pixels)return NULL;
    cache_drop(s,i,j);
    *c=(struct pixel_cache){.pixels=pixels,.width=width,.height=height};s->cache_bytes+=bytes;
    if(s->cache_bytes>s->cache_peak)s->cache_peak=s->cache_bytes;
    return pixels;
}
static void cache_trim(struct session *s,int i,uint64_t bytes) {
    const uint32_t *front=desktop_window_at(&s->scene,i)->pixels;
    unsigned scale=session_scale(s);
    for(int j=0;j<2;j++) {
        const struct pixel_cache *cache=&session_cache(s,i)[j];
        /* A smaller Text or Files frame may borrow either startup buffer.
         * Retain the pair for the next window, subject to normal reclamation. */
        if(cache->startup_reserve && cache->width==DESKD_STARTUP_WIDTH*scale &&
           cache->height==DESKD_STARTUP_HEIGHT*scale)continue;
        if(cache->pixels!=front && (uint64_t)cache->width*cache->height*4>bytes)cache_drop(s,i,j);
    }
}
static int clamp(int64_t v,int lo,int hi) { return v<lo?lo:v>hi?hi:v; }
static void close_client(struct session *s,int i);
static void global_menu_rebuild(struct session *s);
static void sound_open(struct session *s,int keyboard);
static void launcher_catalog(struct session *s);
static void launcher_open(struct session *s);
static void launcher_close(struct session *s);
static void document_poll(struct session *s);
static void open_builtin_document(struct session *s,unsigned application,const char *path,struct desk_file_identity identity);
static void calendar_open(struct session *s);
static void calendar_close(struct session *s);
static void calendar_today_update(struct session *s,long utc);
static void notifications_open(struct session *s);
static void notifications_close(struct session *s);
static void notifications_damage(struct session *s);
static void context_close(struct session *s);
static void capture_request(struct session *s);
static int disposable_input(const struct desk_packet *p) {
    return p->type==DESK_SCROLL || (p->type==DESK_POINTER &&
        (p->value==DESK_POINTER_HOVER || p->value==DESK_POINTER_LEFT));
}
/* Distinguish a missed Settings click from a rejected Wi-Fi request.
 * Only count delivered button edges, never coordinates, motion or keys. */
static void wifi_input_delivered(struct session *s,int i,const struct desk_packet *p) {
    if(!s->wifi_input_budget || p->type!=DESK_POINTER ||
       desktop_window_at(&s->scene,i)->application!=DESK_APP_SETTINGS)return;
    const char *edge=p->value==DESK_POINTER_CANCEL?"cancel":p->value==0?"up":
        p->value==(DESK_POINTER_PRESS|DESK_POINTER_LEFT)?"down":NULL;
    if(!edge)return;
    s->wifi_input_budget--;
    desk_log("deskd: wifi-settings-input edge=%s focused=%d tick=%llu\n",
        edge,s->scene.focus==i,(unsigned long long)srv_ticks());
}
static void queue_input(struct session *s,int i,struct desk_packet p) {
    struct client *c=session_client(s,i);
    if (c->closing) return;
    p.window=c->window?c->window:DESK_DEFAULT_WINDOW;
    if (c->input_count) {
        struct desk_packet *last=&c->input[(c->input_head+c->input_count-1)%DESK_INPUT_QUEUE];
        if (p.type==DESK_POINTER && (p.value==DESK_POINTER_LEFT || p.value==DESK_POINTER_HOVER) &&
            last->type==p.type && last->value==p.value && last->generation==p.generation) {
            *last=p; return;
        }
        if (p.type==DESK_SCROLL && last->type==p.type &&
            last->generation==p.generation && last->width==p.width && last->height==p.height &&
            (!p.x || !last->x || (p.x>0)==(last->x>0)) &&
            (!p.y || !last->y || (p.y>0)==(last->y>0))) {
            last->x=clamp((int64_t)last->x+p.x,-16384,16384);
            last->y=clamp((int64_t)last->y+p.y,-16384,16384); return;
        }
    }
    if (c->input_count==DESK_INPUT_QUEUE) {
        /* Slow drawing is not a reason to close a document. Bound replaceable
         * motion/scroll traffic; preserve ordered key, button and focus edges. */
        unsigned discard=DESK_INPUT_QUEUE;
        if (!disposable_input(&p)) {
            for (unsigned n=0;n<c->input_count;n++)
                if(disposable_input(&c->input[(c->input_head+n)%DESK_INPUT_QUEUE])) { discard=n;break; }
        }
        if (disposable_input(&p) || discard<DESK_INPUT_QUEUE) {
            if (!c->input_dropped++) desk_log("deskd: input pressure pid=%llu; dropping motion, keeping app open\n",(unsigned long long)c->pid);
            if (disposable_input(&p)) return;
            for(unsigned n=discard;n+1<c->input_count;n++)
                c->input[(c->input_head+n)%DESK_INPUT_QUEUE]=c->input[(c->input_head+n+1)%DESK_INPUT_QUEUE];
            c->input_count--;
        } else {
            desk_log("deskd: closing pid=%llu reason=ordered-input-overflow\n",(unsigned long long)c->pid);
            close_client(s,i); return;
        }
    }
    if (!c->input_count) { c->input_since=srv_ticks(); c->input_blocked=0; }
    c->input[(c->input_head+c->input_count++)%DESK_INPUT_QUEUE]=p;
}
static void pointer_cancel(struct session *s) {
    uint64_t pid=s->pointer_pid,window=s->pointer_window;
    s->pointer_pid=0;s->pointer_window=0;
    if (!pid) return;
    if (io_trial_active(&s->io)) s->io.cancels++;
    s->pointer_blocked=1;
    for (int i=0;i<session_capacity(s);i++) if (session_client(s,i)->pid==pid && session_client(s,i)->window==window) {
        struct desk_packet p=desk_packet_new(DESK_POINTER);
        p.value=DESK_POINTER_CANCEL; p.generation=session_client(s,i)->generation;
        queue_input(s,i,p); break;
    }
}
static void cancel_input(struct session *s,unsigned buttons) {
    s->pointer_pid=0; s->pointer_blocked=(buttons&MOUSE_LEFT)!=0;
    for (int i=0;i<session_capacity(s);i++) if (session_client(s,i)->pid) {
        /* Drop uncertain pointer actions, retaining ordered text/keys and other
         * input. Keep cancellation outside the bounded queue so a full keyboard
         * queue can still be canceled without data loss or closing the client. */
        struct client *c=session_client(s,i);
        unsigned kept=0;
        for(unsigned n=0;n<c->input_count;n++) {
            struct desk_packet p=c->input[(c->input_head+n)%DESK_INPUT_QUEUE];
            if(p.type==DESK_POINTER || p.type==DESK_SCROLL) continue;
            c->input[(c->input_head+kept++)%DESK_INPUT_QUEUE]=p;
        }
        c->input_count=kept;c->input_blocked=0;c->pointer_cancel_pending=1;
    }
}
static void damage_window(struct session *s,int i) {
    struct desk_rect r=desktop_window_at(&s->scene,i)->frame; r.w+=6; r.h+=8;
    desk_damage_add(&s->damage,r);
}
static int modal_child(const struct session *s,int parent) {
    if(parent<0)return -1;
    const struct client *p=session_client(s,parent);
    if(!p->pid || !p->window)return -1;
    for(int j=0;j<session_capacity(s);j++) {
        const struct client *c=session_client(s,j);
        if(c->pid==p->pid && c->parent_window==p->window && !c->closing)return j;
    }
    return -1;
}
static int modal_parent(const struct session *s,int i) {
    if(i<0)return -1;
    const struct client *child=session_client(s,i);
    if(child->parent_window)for(int j=0;j<session_capacity(s);j++)
        if(session_client(s,j)->pid==child->pid && session_client(s,j)->window==child->parent_window)return j;
    return -1;
}
/* Parent IDs always predate children. Only state-aware connections can
 * nest a second modal, and every task remains rooted at its first window. */
static int window_root(const struct session *s,int i) {
    int parent;
    while((parent=modal_parent(s,i))>=0)i=parent;
    return i;
}
static void focus(struct session *s,int i) {
    int child;
    while((child=modal_child(s,i))>=0)i=child;
    if(s->scene.launcher_open || s->scene.calendar_open || s->scene.notifications.opened) {
        /* New admissions still change dock counts while the overlay owns focus. */
        if(s->scene.apps)desk_damage_add(&s->damage,(struct desk_rect){0,s->damage.height-96,s->damage.width,96});
        if(s->switching)return;
        s->overlay_return=i;s->overlay_identity=i>=0?session_client(s,i)->identity:0;
        if(s->scene.launcher_open)launcher_catalog(s);
        return;
    }
    int previous=s->scene.focus;
    if (previous!=i) {
        s->drop.source=0;
        pointer_cancel(s);
        if((s->scene.apps || s->ram_text) && previous>=0 && session_client(s,previous)->pid) {
            struct desk_packet p=desk_packet_new(DESK_FOCUS);p.value=0;queue_input(s,previous,p);
        }
    }
    if (previous>=0) damage_window(s,previous);
    s->scene.focus=i;
    if (i>=0) {
        desktop_window_at(&s->scene,i)->minimized=0;
        for(int j=window_root(s,i);j>=0 && j!=i;j=modal_child(s,j)) {
            desktop_window_at(&s->scene,j)->minimized=0;damage_window(s,j);
            desktop_window_at(&s->scene,j)->z=++s->scene.stack_serial;
        }
        desktop_window_at(&s->scene,i)->z=++s->scene.stack_serial;
        damage_window(s,i);
        if((s->scene.apps || s->ram_text) && previous!=i) {
            struct desk_packet p=desk_packet_new(DESK_FOCUS);p.value=1;queue_input(s,i,p);
        }
    }
    if(s->trace && previous!=i && i>=0)desk_log("deskd: focused pid=%llu window=%llu identity=%llu\n",(unsigned long long)session_client(s,i)->pid,(unsigned long long)session_client(s,i)->window,(unsigned long long)session_client(s,i)->identity);
    if(s->scene.apps) {
        global_menu_rebuild(s);
        desk_damage_add(&s->damage,(struct desk_rect){0,0,s->damage.width,44});
        desk_damage_add(&s->damage,(struct desk_rect){0,s->damage.height-96,s->damage.width,96});
    }
}
static int focus_candidate(const struct session *s,int i,int hidden) {
    const struct client *c=session_client(s,i);const struct desktop_window *w=desktop_window_at(&s->scene,i);
    return c->pid && !c->closing && !c->parent_window && w->visible && (hidden || !w->minimized);
}
/* Menu and launcher task labels share UTF-8-safe, bounded state markers. */
static void window_label(const struct session *s,int i,char *label,size_t capacity) {
    if(!capacity)return;
    const struct desktop_window *w=desktop_window_at(&s->scene,i);
    const char *prefix=w->minimized?"[Minimized] ":"",*title=w->title[0]?w->title:"Window";
    size_t prefix_length=strlen(prefix);if(prefix_length>=capacity)prefix_length=capacity-1;
    memcpy(label,prefix,prefix_length);
    size_t length=strlen(title);if(length>=capacity-prefix_length)length=capacity-prefix_length-1;
    while(length && !desk_text_utf8_valid(title,length))length--;
    memcpy(label+prefix_length,title,length);label[prefix_length+length]=0;
}
static void focus_best(struct session *s) {
    int best=-1;
    for(int j=0;j<session_capacity(s);j++)if(focus_candidate(s,j,0) &&
        (best<0 || desktop_window_at(&s->scene,j)->z>desktop_window_at(&s->scene,best)->z))best=j;
    focus(s,best);
}
static void bitmap_free(struct desktop_bitmap *b) {
    if(b->pixels)desk_pixels_free(b->pixels,b->width,b->height);
    *b=(struct desktop_bitmap){0};
}

static void clear_bitmap(struct session *s,struct client *c) {
    if(s->scene.pointer_image==&c->bitmap) {
        desk_damage_add(&s->damage,desktop_cursor_bounds(&s->scene));
        s->scene.pointer_image=NULL;
    }
    bitmap_free(&c->bitmap);
}

static void forget(struct session *s,int i) {
    clear_bitmap(s,session_client(s,i));
    bitmap_free(&session_client(s,i)->upload);
    uint64_t parent=session_client(s,i)->parent_window,pid=session_client(s,i)->pid;
    if(session_client(s,i)->open_request) {
        strcpy(s->scene.notice,"App closed before confirming Open. Check its windows before retrying.");
        desk_log("deskd: document-route owner retired before confirmation pid=%llu\n",(unsigned long long)pid);
        desk_damage_add(&s->damage,(struct desk_rect){0,s->damage.height-112,s->damage.width,112});
    }
    if((s->scene.launcher_open || s->scene.calendar_open || s->scene.notifications.opened) && s->overlay_return==i) s->overlay_return=-1;
    desk_clipboard_forget(&clipboard,&session_client(s,i)->clipboard);
    if (pointer_owned(s,i)) {
        s->pointer_pid=0; s->pointer_blocked=1;
    }
    struct desktop_window *w=desktop_window_at(&s->scene,i);
    damage_window(s,i);
    desk_log("deskd: retired pid=%llu\n",(unsigned long long)session_client(s,i)->pid);
    cache_forget(s,i);
    memset(w,0,sizeof(*w)); memset(session_client(s,i),0,sizeof((*session_client(s,i))));
    resource_trace(s,"retired");
    if(s->scene.apps) desk_damage_add(&s->damage,(struct desk_rect){0,s->damage.height-96,s->damage.width,96});
    if (s->scene.focus==i) {
        focus(s,-1);
        int restore=-1;
        for(int j=0;j<session_capacity(s);j++)if(session_client(s,j)->pid==pid && session_client(s,j)->window==parent && !session_client(s,j)->closing)restore=j;
        if(restore>=0)focus(s,restore);
        else focus_best(s);
    }
    global_menu_rebuild(s);
}
static void memory_notice(struct session *s) {
    if(!s->scene.apps)return;
    uint64_t now=srv_ticks();
    if(s->memory_notice_serial && now-s->memory_notice_at<100)return;
    s->memory_notice_at=now;
    struct desk_notification text={0};strcpy(text.title,"Window memory");
    strcpy(text.message,"Memory is low. Close a window and try again.");
    uint64_t id;long us=srv_monotonic_us();
    if(desktop_notification_add(&s->scene.notifications.store,UINT64_MAX-2,DESK_APP_SYSTEM,
       ++s->memory_notice_serial,us<0?0:(uint64_t)us,DESK_NOTICE_WARNING,&text,&id)>0) {
        desktop_notice_view_arrived(&s->scene.notifications,id,us<0?0:(uint64_t)us);notifications_damage(s);
    }
}
static int configure(struct session *s,int i,int width,int height) {
    if(!cache_prepare(s,i,width,height) && !s->cache_pending) {
        snprintf(s->scene.notice,sizeof(s->scene.notice),"Not enough memory to resize this window.");memory_notice(s);
        desk_log("deskd: resize refused pid=%llu reason=cache-memory bytes=%llu\n",(unsigned long long)session_client(s,i)->pid,(unsigned long long)s->cache_bytes);
        return 0;
    }
    if(!session_client(s,i)->awaiting) {
        session_client(s,i)->resize_origin=desktop_window_at(&s->scene,i)->frame;
        session_client(s,i)->resize_restore=desktop_window_at(&s->scene,i)->restore;
        session_client(s,i)->resize_maximized=desktop_window_at(&s->scene,i)->maximized;
    }
    if (pointer_owned(s,i)) pointer_cancel(s);
    struct client *c=session_client(s,i);
    struct desktop_window *w=desktop_window_at(&s->scene,i);
    damage_window(s,i);
    w->frame.w=width+2; w->frame.h=height+45;
    c->generation++; c->configure=1; c->awaiting=1; c->progress=srv_ticks();
    damage_window(s,i);return 1;
}
static int resize_apply(struct session *s,int i,struct desk_rect target) {
    struct desktop_window *w=desktop_window_at(&s->scene,i);
    if(w->frame.x==target.x && w->frame.y==target.y && w->frame.w==target.w && w->frame.h==target.h)return 1;
    if(!configure(s,i,target.w-2,target.h-45))return 0;
    damage_window(s,i);w->frame.x=target.x;w->frame.y=target.y;damage_window(s,i);return 1;
}
static void minimize(struct session *s,int i) {
    i=window_root(s,i);if(i<0 || !focus_candidate(s,i,1))return;
    for(int j=i;j>=0;j=modal_child(s,j)) {
        damage_window(s,j);desktop_window_at(&s->scene,j)->minimized=1;
    }
    focus(s,-1);focus_best(s);
    if(s->trace)desk_log("deskd: minimized identity=%llu next=%llu\n",(unsigned long long)session_client(s,i)->identity,(unsigned long long)(s->scene.focus>=0?session_client(s,s->scene.focus)->identity:0));
}
static struct desk_rect viewport_at(struct session *s,int x,int y) {
    struct desk_rect view=s->layout.views[desktop_nearest(&s->layout,x,y)];
    return view.w?view:desktop_viewport(s->damage.width,s->damage.height,s->side_by_side,x);
}

static struct desk_rect window_viewport(struct session *s,struct desk_rect frame) {
    return viewport_at(s,frame.x+frame.w/2,frame.y+frame.h/2);
}

static void maximize(struct session *s,int i) {
    struct desktop_window *w=desktop_window_at(&s->scene,i);damage_window(s,i);
    if(w->maximized) {
        struct desk_rect restore=w->restore;
        if(!configure(s,i,restore.w-2,restore.h-45))return;
        w->frame.x=restore.x;w->frame.y=restore.y;w->maximized=0;
    } else {
        struct desk_rect original=w->frame;
        struct desk_rect view=window_viewport(s,original);
        struct desk_rect target;
        if(!desktop_place_in(view,original,DESKTOP_MAXIMIZE_PLACEMENT,&target) ||
           !configure(s,i,target.w-2,target.h-45))return;
        w->restore=original;w->frame.x=target.x;w->frame.y=target.y;w->maximized=1;
    }
    global_menu_rebuild(s);
    if(s->trace) desk_log("deskd: zoom pid=%llu maximized=%d frame=%d,%d,%d,%d\n",(unsigned long long)session_client(s,i)->pid,w->maximized,w->frame.x,w->frame.y,w->frame.w,w->frame.h);
}
/* Fullscreen uses the same content origin as a decorated frame. The
 * scene clips off its margins, so input, damage and surface allocation
 * all keep using the normal client coordinates. */
static void window_modes(struct session *s,int i,unsigned mask,unsigned value) {
    struct desktop_window *w=desktop_window_at(&s->scene,i);
    unsigned modes=((w->maximized&~mask)|(mask&value))&
        (DESK_WINDOW_FULLSCREEN|DESK_WINDOW_MAXIMIZED);
    if(modes!=(unsigned)w->maximized) {
        struct desk_rect original=w->maximized?w->restore:w->frame;
        struct desk_rect view=window_viewport(s,w->frame),target=original;
        if(modes&DESK_WINDOW_FULLSCREEN) {
            if(view.w<280 || view.h<240 || view.w>DESK_MAX_WIDTH || view.h>DESK_MAX_HEIGHT)return;
            target=(struct desk_rect){view.x-1,view.y-44,view.w+2,view.h+45};
        } else if(modes && !desktop_place_in(view,original,DESKTOP_MAXIMIZE_PLACEMENT,&target))return;
        if(!resize_apply(s,i,target))return;
        w->restore=original;
        w->maximized=modes;
        global_menu_rebuild(s);
    }
    if((mask&value&DESK_WINDOW_MINIMIZE) && s->scene.focus==i)minimize(s,i);
}

/* Keep partial transfers separate from the displayed bitmap. Admission
 * and routing have already checked the sender PID and window lifetime. */
static void bitmap_packet(struct session *s,struct client *c,const struct desk_packet *p) {
    struct desk_pointer_chunk chunk;
    memcpy(&chunk,p->text,sizeof(chunk));
    if(p->generation!=c->generation || !p->serial ||
       (p->value!=DESK_SHAPE_BITMAP && p->value!=DESK_SHAPE_DRAG) ||
       p->x < -DESK_BITMAP_LIMIT || p->x > DESK_BITMAP_LIMIT ||
       p->y < -DESK_BITMAP_LIMIT || p->y > DESK_BITMAP_LIMIT ||
       !chunk.width || chunk.width>DESK_BITMAP_LIMIT ||
       !chunk.height || chunk.height>DESK_BITMAP_LIMIT)return;
    struct desktop_bitmap *b=&c->upload;
    if(!p->height) {
        bitmap_free(b);
        *b=(struct desktop_bitmap){desk_pixels_alloc(chunk.width,chunk.height),
                                  p->x,p->y,chunk.width,chunk.height};
        c->upload_serial=p->serial;c->upload_generation=p->generation;
        c->upload_offset=0;c->upload_shape=p->value;
    }
    if(!b->pixels || p->height!=c->upload_offset || p->serial!=c->upload_serial ||
       c->upload_generation!=p->generation || p->value!=c->upload_shape ||
       b->width!=chunk.width || b->height!=chunk.height || b->x!=p->x || b->y!=p->y)return;
    unsigned count=b->width*b->height-c->upload_offset;
    if(count>DESK_BITMAP_CHUNK)count=DESK_BITMAP_CHUNK;
    memcpy(b->pixels+c->upload_offset,chunk.pixels,count*sizeof(uint32_t));
    c->upload_offset+=count;
    if(c->upload_offset==b->width*b->height) {
        clear_bitmap(s,c);
        c->bitmap=*b;*b=(struct desktop_bitmap){0};
        c->bitmap_generation=p->generation;c->pointer_shape=p->value;
    }
}

static void window_request(struct session *s,int i,const struct desk_packet *p) {
    struct client *c=session_client(s,i);
    struct desktop_window *w=desktop_window_at(&s->scene,i);
    if(!c->report_state || c->closing)return;
    if(p->width==DESK_WINDOW_BITMAP) {bitmap_packet(s,c,p);return;}
    if(p->width==DESK_WINDOW_CURSOR) {
        unsigned shape=p->value;
        if(p->generation==c->generation && !p->height &&
           ((shape<=10 && shape!=7) || shape==12 || shape==DESK_SHAPE_HIDDEN ||
            (shape>=DESK_SHAPE_TEXT && shape<=DESK_SHAPE_DRAG))) {
            clear_bitmap(s,c);
            bitmap_free(&c->upload);
            c->pointer_shape=shape;
        }
        return;
    }
    c->state_dirty=1;
    if(c->parent_window || modal_child(s,i)>=0 || w->minimized)return;
    if(!p->height) {
        if(!(p->width&~DESK_WINDOW_MODES) && !(p->value&~p->width))
            window_modes(s,i,p->width,p->value);
        return;
    }
    /* xdg edges encode vertical bits first. The desktop uses horizontal
     * bits first. Never start capture on a late or replayed press. */
    unsigned e=p->height;
    if(p->width || p->value || e>10 || (e&3)==3 || w->maximized || c->awaiting ||
       s->scene.focus!=i || !pointer_owned(s,i) || !(s->pointer_buttons&MOUSE_LEFT) ||
       p->generation!=c->generation || !p->serial || p->serial!=c->press_serial)return;
    s->requested_edges=((e&3)<<2)|(e>>2);
    c->press_serial=0;
}

static unsigned window_state(const struct session *s,int i) {
    return desktop_window_at(&s->scene,i)->maximized |
        (s->resizing_identity==session_client(s,i)->identity?DESK_WINDOW_RESIZING:0);
}

static void arrange_window(struct session *s,int i,unsigned placement) {
    struct desktop_window *w=desktop_window_at(&s->scene,i);struct desk_rect target;
    struct desk_rect original=w->maximized?w->restore:w->frame;
    if(!desktop_place_in(window_viewport(s,w->frame),original,placement,&target)) return;
    if(pointer_owned(s,i)) pointer_cancel(s);
    damage_window(s,i);
    struct desk_rect restore=w->maximized?w->restore:w->frame;
    int resize=w->frame.w!=target.w || w->frame.h!=target.h;
    if(resize && !configure(s,i,target.w-2,target.h-45))return;
    w->restore=restore;w->frame.x=target.x;w->frame.y=target.y;w->maximized=placement!=DESKTOP_CENTER;
    damage_window(s,i);
    global_menu_rebuild(s);
    if(s->trace) desk_log("deskd: arranged pid=%llu mode=%u frame=%d,%d,%d,%d generation=%llu\n",
        (unsigned long long)session_client(s,i)->pid,placement,w->frame.x,w->frame.y,w->frame.w,w->frame.h,(unsigned long long)session_client(s,i)->generation);
}
static void spawn_client(struct session *s) {
    if(s->exiting)return;
    int i=child_slot(s);if(i>=0) {
        *session_child_cooperative(s,i)=0;
        long pid=spawn_bg("/fat/bin/deskclient");
        if (pid>0) (*session_children(s,i))=(uint64_t)pid;
        else ui_puts("deskd: launch failed\n");
        return;
    }
}
/* Diagnostic Text uses either RAM only or its normal asynchronous file worker. */
static void spawn_capture_text(struct session *s,int files) {
    char *argv[]={"/fat/bin/desktools","text",files==4?"--coexist-control-files-cancel":files==3?"--coexist-control-files":files==2?"--coexist-workspace":files?"--coexist-files":"--coexist-capture",NULL};
    char *env[]={"HOME=" DESK_RAM_HOME,"SRVROS_DESKTOP_HOME=" DESK_RAM_HOME,NULL};
    struct srv_exec_request request={.path=argv[0],.argv=argv,.envp=env,.flags=SRV_EXEC_BACKGROUND,
        .stdin_fd=-1,.stdout_fd=-1,.stderr_fd=-1};
    long pid=srv_exec(&request);
    if(pid>0) { (*session_children(s,0))=pid;(*session_child_apps(s,0))=DESK_APP_TEXT; }
}
static struct srv_key_event capture_key(unsigned step) {
    /* Twelve ordered editing operations, repeated five times; each ends in AA.
     * Clipboard operations retain the normal asynchronous IPC path. */
    static const struct {unsigned usage,modifiers,codepoint;} script[]={
        {4,SRV_KEY_CTRL,0},{SRV_KEY_BACKSPACE,0,0},{4,SRV_KEY_SHIFT,'A'},
        {5,0,'b'},{SRV_KEY_LEFT,0,0},{SRV_KEY_DELETE,0,0},
        {SRV_KEY_END,0,0},{4,SRV_KEY_CTRL,0},{6,SRV_KEY_CTRL,0},
        {SRV_KEY_END,0,0},{25,SRV_KEY_CTRL,0},{SRV_KEY_RIGHT,0,0}};
    unsigned i=step%12;
    return (struct srv_key_event){.abi_version=SRV_KEY_EVENT_VERSION,.struct_size=sizeof(struct srv_key_event),.usage=script[i].usage,.modifiers=script[i].modifiers,
        .codepoint=script[i].codepoint,.flags=SRV_KEY_DOWN_EVENT};
}
static void launch_failed_named(struct session *s,unsigned application,long error,const char *title) {
    s->launch_refused++;
    int resource=error==SRV_ERR_AGAIN || error==SRV_ERR_NOMEM;
    const char *reason=error==SRV_ERR_NOMEM?"Not enough memory. Close an app and try again.":
        resource?"Resources are busy. Close an app and try again.":"Please try opening the application again.";
    snprintf(s->scene.notice,sizeof(s->scene.notice),"%s could not open. %s",title,reason);
    desk_log("deskd: launch-failed application=%u error=%lld resource=%u\n",application,(long long)error,(unsigned)resource);
    uint64_t now=srv_ticks();
    if(s->launch_notice_serial && now-s->launch_notice_at<100)return;
    s->launch_notice_at=now;
    struct desk_notification text={0};
    /* Leave room for the full app name after the System prefix. */
    if(error==SRV_ERR_NOMEM)snprintf(text.title,sizeof(text.title),"%s",title);
    else snprintf(text.title,sizeof(text.title),"Cannot open %s",title);
    snprintf(text.message,sizeof(text.message),"%s",reason);
    uint64_t id;long us=srv_monotonic_us();
    if(desktop_notification_add(&s->scene.notifications.store,UINT64_MAX-3,DESK_APP_SYSTEM,
       ++s->launch_notice_serial,us<0?0:(uint64_t)us,DESK_NOTICE_WARNING,&text,&id)>0) {
        desktop_notice_view_arrived(&s->scene.notifications,id,us<0?0:(uint64_t)us);notifications_damage(s);
    }
}
static void launch_failed(struct session *s,unsigned application,long error) {
    const struct desk_application_info *info=desk_application_info(application);
    launch_failed_named(s,application,error,info?info->title:"Application");
}
static int profile_transfer_stop_valid(const char *value) {
    static const char *stops[]={"journal","directories","copy-partial","document","identity","commit-ready","export-partial","published"};
    if(!value)return 0;
    for(unsigned i=0;i<sizeof(stops)/sizeof(*stops);i++)if(!strcmp(value,stops[i]))return 1;
    return 0;
}
static int spawn_app_request_with_fallback(struct session *s,int application,const char *path,const char *bundle,
                                           unsigned document_fallback,struct desk_file_identity identity) {
    s->launch_requests++;
    if(s->exiting){s->launch_refused++;return -1;}
    if(!desk_application_info(application) && !*bundle) return -1;
    /* Explicit test-only startup intent uses the ordinary owned-child route.
     * It never changes admission, environment inheritance or other apps. */
    char profile_test[64];
    if(application==DESK_APP_PROFILES && profile_transfer_stop_valid(s->profile_transfer_stop) && (!path || !*path)) {
        snprintf(profile_test,sizeof(profile_test),"--stop-after=%s",s->profile_transfer_stop);path=profile_test;
    }
    s->last_launch_pid=0;
    int i=child_slot(s);if(i>=0) {
        *session_child_cooperative(s,i)=0;
        if(s->worker) {
            for(unsigned n=0;n<LIFE_LAUNCH_SLOTS;n++) {
                struct life_launch *j=&s->worker->launch[n];
                if(life_state(&j->state)!=LIFE_IDLE)continue;
                if(strlen(path?path:"")>=sizeof(j->path) || strlen(s->home?s->home:DESK_RAM_HOME)>=sizeof(j->home) ||
                   strlen(bundle)>=sizeof(j->bundle))break;
                j->application=application;j->child_slot=i;j->document_fallback=document_fallback;j->identity=identity;
                j->queued_us=(uint64_t)srv_monotonic_us();j->begin_us=j->end_us=0;
                strcpy(j->path,path?path:"");strcpy(j->home,s->home?s->home:DESK_RAM_HOME);
                strcpy(j->bundle,bundle);j->profile=s->profile;
                s->last_launch_pid=0;life_queue(s->worker,&j->state,LIFE_QUEUED);return 0;
            }
            launch_failed(s,application,SRV_ERR_AGAIN);return -1;
        }
        uint64_t began=(uint64_t)srv_monotonic_us();
        long pid=desktop_launch_application(NULL,&application,path?path:"",bundle,&s->profile,identity);
        s->last_launch_pid=pid>0?(uint64_t)pid:0;
        desk_log("desktop-launch: app=%d pid=%lld exec_us=%llu\n",application,(long long)pid,(unsigned long long)((uint64_t)srv_monotonic_us()-began));
        if(pid>0) { (*session_children(s,i))=pid;(*session_child_apps(s,i))=application;if(!s->light_trial) s->scene.notice[0]=0; }
        else { launch_failed(s,application,pid);resource_trace(s,"process-launch"); }
        desk_damage_add(&s->damage,(struct desk_rect){0,s->damage.height-96,s->damage.width,96});
        return pid>0?0:-1;
    }
    resource_trace(s,"launch-capacity");
    launch_failed(s,application,SRV_ERR_NOMEM);
    desk_damage_add(&s->damage,(struct desk_rect){0,s->damage.height-96,s->damage.width,96});
    return -1;
}
static int spawn_app_request(struct session *s,int application,const char *path,const char *bundle) {
    return spawn_app_request_with_fallback(s,application,path,bundle,0,(struct desk_file_identity){0});
}
static void spawn_app(struct session *s,int application,const char *path) {
    spawn_app_request(s,application,path,"");
}
static void lifecycle_poll(struct session *s) {
    if(!s->worker)return;
    if(life_state(&s->worker->catalog.state)==LIFE_DONE) {
        s->bundle_catalog=s->worker->catalog.result;
        s->toolkit_mask=s->worker->catalog.toolkit_mask;
        life_publish(&s->worker->catalog.state,LIFE_IDLE);
        if(s->scene.launcher_open)launcher_catalog(s);
    }
    for(unsigned n=0;n<LIFE_MEMORY_SLOTS;n++) {
        struct life_memory *m=&s->worker->memory[n];
        if(life_state(&m->state)==LIFE_RETIRED) {
            s->cache_bytes-=(uint64_t)m->width*m->height*4;life_publish(&m->state,LIFE_IDLE);
        }
    }
    for(unsigned n=0;n<LIFE_LAUNCH_SLOTS;n++) {
        struct life_launch *j=&s->worker->launch[n];
        if(life_state(&j->state)!=LIFE_DONE)continue;
        s->last_exec_us=j->elapsed;
        if(j->pid>0 && s->current_lifetime.begin_us && !s->current_lifetime.pid && j->queued_us>=s->current_lifetime.begin_us) {
            s->current_lifetime.pid=(uint64_t)j->pid;
            s->current_lifetime.launch_begin_us=j->begin_us;s->current_lifetime.launch_end_us=j->end_us;
        }
        if(j->pid>0) {
            s->launch_started++;
            *session_children(s,j->child_slot)=(uint64_t)j->pid;
            if(s->session_child && s->exiting)*session_child_cooperative(s,j->child_slot)=1;
            strcpy(session_child_extensions(s,j->child_slot),j->extensions);
            *session_child_editor(s,j->child_slot)=0;
            for(unsigned t=0;t<TOOLKIT_COUNT;t++)if(!strcmp(j->bundle,toolkit_apps[t].root))
                *session_child_editor(s,j->child_slot)=t+1;
            *session_child_apps(s,j->child_slot)=j->application;s->last_launch_pid=j->pid;
            if(s->retina_wifi && j->application==DESK_APP_SETTINGS && !strcmp(j->path,"--wifi")) {
                s->wifi_settings_pid=(uint64_t)j->pid;
                strcpy(s->scene.notice,"Use Save & join for automatic Wi-Fi. Keep USB attached. SrvrOS > Return to console to exit.");
            } else if(!s->light_trial)s->scene.notice[0]=0;
        } else if(j->document_fallback && j->pid==SRV_ERR_INVAL && !s->exiting) {
            char path[SRV_BUNDLE_PATH];strcpy(path,j->path);
            unsigned fallback=j->document_fallback;
            struct desk_file_identity identity=j->identity;
            life_publish(&j->state,LIFE_IDLE);
            open_builtin_document(s,fallback,path,identity);continue;
        } else launch_failed(s,j->application,j->pid);
        life_publish(&j->state,LIFE_IDLE);
    }
    document_poll(s);
}
static int deliver_document(struct session *s,int i,const char *path,struct desk_file_identity identity) {
    struct client *c=session_client(s,i);
    unsigned application=desktop_window_at(&s->scene,i)->application;
    size_t length=strlen(path)+1;
    if(path[0]!='/' || length>sizeof(c->open_path) || s->activation_serial==UINT64_MAX)return 0;
    size_t chunk=sizeof(((struct desk_packet *)0)->text);
    if(c->open_request || c->input_count+(length+chunk-1)/chunk+4>DESK_INPUT_QUEUE)return 0;
    c->open_identity=identity;
    c->open_request=++s->activation_serial;c->open_since=srv_ticks();strcpy(c->open_path,path);
    focus(s,i);
    for(size_t offset=0;offset<length;) {
        struct desk_packet p=desk_packet_new(DESK_OPEN_DOCUMENT);
        unsigned n=length-offset>sizeof(p.text)?sizeof(p.text):(unsigned)(length-offset);
        desk_handoff_set(&p,identity);
        p.serial=offset;p.height=n;p.width=offset+n==length;p.input_serial=c->open_request;
        memcpy(p.text,path+offset,n);queue_input(s,i,p);offset+=n;
    }
    desk_log("deskd: document-route request=%llu pid=%llu application=%u\n",
        (unsigned long long)c->open_request,(unsigned long long)c->pid,application);
    return 1;
}
static int route_document(struct session *s,unsigned application,const char *path,struct desk_file_identity identity) {
    for(int i=0;i<session_capacity(s);i++) {
        struct client *c=session_client(s,i);
        if(c->pid && !c->closing && !c->parent_window && (c->service_bits&DESK_SERVICE_OPEN_DOCUMENT) &&
           (unsigned)desktop_window_at(&s->scene,i)->application==application && deliver_document(s,i,path,identity))return 1;
    }
    return 0;
}
static void receive_file_drop(struct session *s,int source,unsigned serial,const char *path,struct desk_file_identity identity);
static void receive_text_drop(struct session *s,int sender,const struct desk_packet *p);
static void open_builtin_document(struct session *s,unsigned application,const char *path,struct desk_file_identity identity) {
    if(application && !route_document(s,application,path,identity))
        spawn_app_request_with_fallback(s,application,path,"",0,identity);
}
static void open_with_handler(struct session *s,const struct document_handler *handler,const char *path,unsigned fallback,struct desk_file_identity identity) {
    if(!*handler->id)open_builtin_document(s,desk_application_for_path(path),path,identity);
    else if(handler->application && handler->application!=DESK_APP_SKETCH)
        open_builtin_document(s,handler->application,path,identity);
    else {
        const struct toolkit_app *toolkit=toolkit_by_id(handler->id);
        const char *bundle=toolkit?toolkit->root:
            handler->application==DESK_APP_SKETCH?SRV_BUNDLE_SKETCH:handler->id;
        spawn_app_request_with_fallback(s,handler->application,path,bundle,fallback,identity);
    }
}
static void request_close(struct session *s,int i) {
    if(!s->scene.apps) { close_client(s,i);return; }
    if(session_client(s,i)->close_requested || !session_client(s,i)->pid) return;
    if(session_client(s,i)->input_count==DESK_INPUT_QUEUE) {
        session_client(s,i)->close_request_pending=1;return;
    }
    desk_log("deskd: close-request pid=%llu tick=%llu\n",(unsigned long long)session_client(s,i)->pid,(unsigned long long)srv_ticks());
    struct desk_packet p=desk_packet_new(DESK_CLOSE_REQUEST);
    session_client(s,i)->close_requested=1;session_client(s,i)->close_request_pending=0;
    queue_input(s,i,p);session_client(s,i)->close_request_us=(uint64_t)srv_monotonic_us();
}
/* Creation identity ordering makes repeated immediate commands visit every
 * root, even though focus changes stacking order. Alt-Tab uses an MRU snapshot. */
static void cycle_windows(struct session *s,int reverse,unsigned application) {
    int origin=window_root(s,s->scene.focus),best=-1,wrap=-1;
    uint64_t current=origin>=0?session_client(s,origin)->identity:0;
    for(int i=0;i<session_capacity(s);i++) {
        if(!focus_candidate(s,i,1) || (application && desktop_window_at(&s->scene,i)->application!=(int)application))continue;
        uint64_t id=session_client(s,i)->identity;
        if(wrap<0 || (reverse?id>session_client(s,wrap)->identity:id<session_client(s,wrap)->identity))wrap=i;
        if((reverse?id<current:id>current) && (best<0 || (reverse?id>session_client(s,best)->identity:id<session_client(s,best)->identity)))best=i;
    }
    if(best<0)best=wrap;
    if(best>=0) {focus(s,best);if(s->trace)desk_log("deskd: window-cycle application=%u identity=%llu window=%llu\n",application,(unsigned long long)session_client(s,best)->identity,(unsigned long long)session_client(s,best)->window);}
}
static void cycle_focus(struct session *s,int reverse) {cycle_windows(s,reverse,0);}
enum global_action { GLOBAL_ABOUT=65536,GLOBAL_SETTINGS,GLOBAL_TEXT,GLOBAL_TERMINAL,GLOBAL_EXIT,
    GLOBAL_MINIMIZE,GLOBAL_ZOOM,GLOBAL_NEXT,GLOBAL_LAUNCHER,GLOBAL_CALENDAR,GLOBAL_HELP,GLOBAL_NOTIFICATIONS,GLOBAL_FILES,GLOBAL_SYSTEM,GLOBAL_CAPTURE,GLOBAL_FIND,GLOBAL_TILE_LEFT,GLOBAL_TILE_RIGHT,GLOBAL_CENTER,GLOBAL_PREVIOUS,GLOBAL_SAME_APP,GLOBAL_CLOSE,GLOBAL_PROFILES,GLOBAL_SWITCH_PROFILE,GLOBAL_CANCEL_END,
    GLOBAL_SOUND,GLOBAL_SOUND_LEVEL,GLOBAL_SOUND_SPEAKERS,GLOBAL_SOUND_HEADPHONES,GLOBAL_SOUND_DOWN,GLOBAL_SOUND_UP,GLOBAL_SOUND_MUTE,GLOBAL_SHUTDOWN,GLOBAL_RESTART,GLOBAL_MANAGE_USERS,GLOBAL_CHANGE_PASSWORD,GLOBAL_SWITCH_USER,GLOBAL_LOCK_SCREEN,GLOBAL_RETRY_SETTINGS,GLOBAL_DISCARD_SETTINGS,GLOBAL_DIAGNOSTICS,GLOBAL_SLEEP,GLOBAL_WINDOW=65792 };
static unsigned arrange_shortcut(const struct srv_key_event *key) {
    if(!(key->flags&SRV_KEY_DOWN_EVENT) || (key->flags&SRV_KEY_REPEAT) ||
       !(key->modifiers&SRV_KEY_META) || !(key->modifiers&SRV_KEY_ALT) || (key->modifiers&(SRV_KEY_CTRL|SRV_KEY_SHIFT))) return 0;
    return key->usage==SRV_KEY_LEFT?GLOBAL_TILE_LEFT:key->usage==SRV_KEY_RIGHT?GLOBAL_TILE_RIGHT:
        key->usage==SRV_KEY_UP?GLOBAL_CENTER:key->usage==SRV_KEY_DOWN?GLOBAL_ZOOM:0;
}
static void global_menu_damage(struct session *s) {
    desk_damage_add(&s->damage,(struct desk_rect){0,0,s->damage.width,44});
    if(s->menu_visible.w>0) desk_damage_add(&s->damage,s->menu_visible);
    s->menu_visible=desk_menu_popup(&s->scene.menu);
    if(s->menu_visible.w>0) {
        s->menu_visible.w+=3;s->menu_visible.h+=4;desk_damage_add(&s->damage,s->menu_visible);
    }
}
static const char *wifi_label(const struct srv_wifi_snapshot *v) {
    if(!v->owner)return "";
    if(v->flags&SRV_WIFI_SCANNING)return "Scanning…";
    if(v->flags&SRV_WIFI_CONNECTING)return "Joining…";
    if(v->flags&SRV_WIFI_DISCONNECTING)return "Leaving…";
    if(v->flags&SRV_WIFI_CONNECTED) {
        if(v->selected<v->count && v->count<=SRV_WIFI_ROWS &&
           v->row[v->selected].link==SRV_WIFI_LINK_QUIET)return "Checking…";
        return "Wi-Fi linked";
    }
    if(v->flags&SRV_WIFI_FAILED)return "Join failed";
    return "Wi-Fi idle";
}
/* Keep the Air6,1 shortcut and brief Air6,2 check asynchronous. Run
 * network calls off the compositor and reap at the existing status cadence. */
static void gateway_start(struct session *s,bool quick) {
    struct srv_wifi_snapshot view;
    if(s->gateway_started || s->exiting || srv_wifi_snapshot(0,&view)!=SRV_WIFI_OK ||
       !(view.flags&SRV_WIFI_CONNECTED) || strcmp(view.adapter,"Broadcom BCM4360"))return;
    char *args[]={"/init",quick?"--air-gateway-quick":"--air-gateway",NULL};
    struct srv_exec_request request={.path=args[0],.argv=args,.flags=SRV_EXEC_BACKGROUND,
        .stdin_fd=0,.stdout_fd=1,.stderr_fd=2};
    long pid=srv_exec(&request);
    s->gateway_started=true;
    if(pid>0)s->gateway_pid=pid;
    else s->gateway_notice_until=srv_ticks()+600;
    desk_log("air61-gateway: started=%u\n",(unsigned)(pid>0));
}

/* A click during discovery and the initial join prompt share one window. */
static void pro112_wifi_open(struct session *s) {
    if(s->wifi_settings_pid && child_index(s,s->wifi_settings_pid)>=0) {
        for(int i=0;i<session_capacity(s);i++) {
            struct client *c=session_client(s,i);
            if(c->pid!=s->wifi_settings_pid || c->closing)continue;
            damage_window(s,i);
            desktop_window_at(&s->scene,i)->minimized=0;
            focus(s,i);
            return;
        }
        return; /* The child may still be creating its window. */
    }
    if(s->worker)for(unsigned n=0;n<LIFE_LAUNCH_SLOTS;n++) {
        struct life_launch *j=&s->worker->launch[n];
        if(life_state(&j->state)!=LIFE_IDLE && j->application==DESK_APP_SETTINGS &&
           !strcmp(j->path,"--wifi"))return;
    }
    desk_log("pro112-wifi-menu: opening flags=%u\n",s->wifi_flags);
    spawn_app(s,DESK_APP_SETTINGS,"--wifi");
}

static void wifi_update(struct session *s) {
    if(!s->scene.apps || s->damage.width<800)return;
    struct srv_wifi_snapshot v;
    int available=srv_wifi_snapshot(0,&v)==SRV_WIFI_OK;
    s->wifi_flags=available?v.flags:0;
    bool sleep=s->sleep_profile && (s->wifi_flags&SRV_WIFI_CONNECTED) && srv_poweroff(SRV_SLEEP_QUERY)==0;
    if(sleep!=s->sleep_available) {
        s->sleep_available=sleep;
        if(s->scene.menu.font)global_menu_rebuild(s);
    }
    bool busy=s->wifi_flags&(SRV_WIFI_SCANNING|SRV_WIFI_CONNECTING|SRV_WIFI_DISCONNECTING|SRV_WIFI_REFRESH_PENDING);
    /* Let the controller finish discovery and any saved join before
     * asking for a network. A successful autojoin needs no Settings window. */
    if(s->retina_wifi_prompt && !s->exiting && available && !strcmp(v.adapter,"Broadcom BCM4360") &&
       (v.flags&SRV_WIFI_PROFILES) && !busy) {
        s->retina_wifi_prompt=false;
        if(!(v.flags&SRV_WIFI_CONNECTED)) {
            if(s->pro112_home)s->wifi_requested=true;
            else spawn_app(s,DESK_APP_SETTINGS,"--wifi");
        }
    }
    if((s->usb_home || s->retina_wifi) && !s->gateway_started && (s->wifi_flags&SRV_WIFI_CONNECTED) &&
       !strcmp(v.adapter,"Broadcom BCM4360"))gateway_start(s,true);
    const char *label=available?wifi_label(&v):"";
    if(s->gateway_pid) {
        uint64_t status=1;
        long done=srv_wait(s->gateway_pid,&status,SRV_WAIT_NOHANG);
        if(done==s->gateway_pid) {
            s->gateway_pid=0;
            s->gateway_passed=status==0;
            s->gateway_notice_until=srv_ticks()+600;
            desk_log("air61-gateway: exited=1 status=%llu\n",(unsigned long long)status);
        }
    }
    if(s->radio.phase && s->radio.phase<RADIO_DONE && s->retina_wifi && !s->exiting) {
        unsigned previous=s->radio.phase;
        int ac=!s->battery_result && desk_battery_view(&s->battery_status).fresh?
            (int)s->battery_latest_ac:-1;
        uint64_t now=srv_monotonic_us();
        radio_check_step(&s->radio,available?&v:NULL,s->gateway_passed,ac,now);
        if(previous!=s->radio.phase) {
            desk_log("pro112-radio: phase=%u ac=%d at_us=%llu\n",
                (unsigned)s->radio.phase,ac,(unsigned long long)now);
            if(s->radio.phase==RADIO_LEAVING)s->gateway_notice_until=0;
            if(s->radio.phase==RADIO_DONE) {
                s->gateway_started=s->gateway_passed=false;
                gateway_start(s,true);
            }
        }
    }
    /* Wait for Text and a fresh status sample. Latch once so a later
     * disconnect for sleep cannot suppress detection of an early reopen. */
    if(s->pro112_home && s->retina_wifi && !s->exiting && !busy && !s->gateway_pid) {
        s->pro112_ready=true;
        if(s->wifi_requested) {
            s->wifi_requested=false;
            pro112_wifi_open(s);
        }
    }
    if(s->wifi_requested)label="Opening…";
    else if(s->gateway_pid)label="Pinging";
    else if(s->gateway_notice_until && (uint64_t)srv_ticks()<s->gateway_notice_until)
        label=s->gateway_passed?"Ping OK":"Ping failed";
    label=reconnect_update(&s->reconnect,available?&v:NULL,label,s->exiting);
    if(!strcmp(label,s->scene.wifi))return;
    int layout=!s->scene.wifi[0]!=!label[0];
    strcpy(s->scene.wifi,label);
    if(layout && s->scene.menu.font)global_menu_rebuild(s);
    desk_damage_add(&s->damage,(struct desk_rect){0,0,s->damage.width,44});
}
static uint64_t home_panel_clock(void) { return (uint64_t)srv_monotonic_us(); }

static bool home_idle_begin(void) {
    return gui_brightness(SRV_LIGHT_IDLE_BEGIN)==0;
}

static void home_idle_minimum(void) {
    bool ok=gui_brightness(SRV_LIGHT_IDLE_MINIMUM)==0;
    desk_log("pro112-minimum: ok=%u at_us=%llu\n",(unsigned)ok,(unsigned long long)srv_monotonic_us());
}

static bool home_idle_dim(bool dim) {
    return gui_brightness(dim?SRV_LIGHT_IDLE_DIM:SRV_LIGHT_RESTORE)==0;
}

static void battery_update(struct session *s,int force) {
    uint64_t now=srv_ticks();
    if(!force && now-s->battery_tick<100)return;
    s->battery_tick=now;
    wifi_update(s);
    struct srv_battery_status value={0};
    long result=srv_battery_status(&value);
    s->battery_status=value;s->battery_result=(int)result;
    struct desk_battery_view view=desk_battery_view(result?NULL:&value);
    if(view.fresh) {
        s->battery_reads++;
        unsigned ac=!!(value.flags&SRV_BATTERY_AC_PRESENT);
        if(!s->battery_first) {
            s->battery_first=value.generation;
            s->battery_initial_ac=ac;
        } else if(value.generation>s->battery_last && ac!=s->battery_latest_ac) {
            s->battery_changes++;
        }
        s->battery_latest_ac=ac;
        s->battery_last=value.generation;
    }
    if(s->air61_light || s->pro112_home) {
        uint64_t previous=s->runtime.generation;
        desk_runtime_update(&s->runtime,view.fresh?&value:NULL);
        unsigned minutes=s->runtime.minutes;
        if(minutes) {
            snprintf(view.label,sizeof(view.label),"%u%% ~%uh%02um",value.soc,minutes/60,minutes%60);
            if(s->runtime.generation!=previous) {
                s->estimate_samples++;
                s->last_minutes=minutes;
                s->last_mw=s->runtime.mw;
            }
        } else if(s->runtime.mw) {
            unsigned tenths=(s->runtime.mw+50)/100;
            snprintf(view.label,sizeof(view.label),"%u%% %u.%u W",value.soc,tenths/10,tenths%10);
        }
    }
    unsigned warning=desk_battery_alert_update(&s->battery_alert,result?NULL:&value);
    if(warning && s->scene.apps && !s->exiting) {
        struct desk_notification text={0};
        strcpy(text.title,warning==2?"Battery very low":"Battery low");
        snprintf(text.message,sizeof(text.message),"%u%% remaining. %s",value.soc,
            warning==2?"Connect power now and save your work.":"Connect power soon.");
        uint64_t id;long us=srv_monotonic_us();
        if(desktop_notification_add(&s->scene.notifications.store,UINT64_MAX-1,DESK_APP_SYSTEM,
            ++s->battery_notice_serial,us<0?0:(uint64_t)us,DESK_NOTICE_WARNING,&text,&id)>0) {
            desktop_notice_view_arrived(&s->scene.notifications,id,us<0?0:(uint64_t)us);
            notifications_damage(s);
            desk_log("deskd: battery notice level=%u soc=%u\n",warning,value.soc);
        }
    }
    if(strcmp(view.label,s->scene.battery)) {
        strcpy(s->scene.battery,view.label);
        desk_damage_add(&s->damage,(struct desk_rect){0,0,s->damage.width,44});
    }
}
static int menu_bar_width(const struct session *s) {
    int width=s->damage.width-(s->damage.width<1000?428:578);
    if(s->scene.sound_visible) {
        int edge=desktop_sound_rect(s->damage.width,s->scene.clock).x-10;
        if(edge<width)width=edge;
    }
    if(s->scene.wifi[0]) {
        int edge=desktop_wifi_rect(s->damage.width,s->scene.clock).x-10;
        if(edge<width)width=edge;
    }
    return width;
}
static void clock_update(struct session *s,int force) {
    if(!s->scene.apps) return;
    uint64_t now=srv_ticks();
    if(!force && now-s->clock_tick<100) return;
    s->clock_tick=now;
    struct desk_preferences p=s->preferences.value;
    if(s->damage.width<1000) p.clock_flags&=~DESK_CLOCK_DATE;
    long us=srv_realtime_us();s->wall_clock_us=us;char clock[64]="Clock unavailable";
    desk_clock_format(clock,sizeof(clock),us<0?-1:us/1000000,&p);
    calendar_today_update(s,us<0?-1:us/1000000);
    if(strcmp(clock,s->scene.clock)) {
        strcpy(s->scene.clock,clock);
        int reserve=s->damage.width<1000?428:578;
        if(s->scene.sound_visible || s->scene.wifi[0]) {
            int sound_x=s->scene.wifi[0]?desktop_wifi_rect(s->damage.width,clock).x:desktop_sound_rect(s->damage.width,clock).x;
            if(s->scene.menu.font && menu_bar_width(s)!=s->scene.menu.bar.w)global_menu_rebuild(s);
            if(s->damage.width-sound_x>reserve)reserve=s->damage.width-sound_x;
        }
        desk_damage_add(&s->damage,(struct desk_rect){s->damage.width-reserve,0,reserve,44});
    }
}
static void cursor_damage(struct session *s) {
    desk_damage_add(&s->damage,desktop_cursor_bounds(&s->scene));
}
static void pointer_preferences(struct session *s) {
    const struct desk_preferences *p=&s->preferences.value;
    gui_pointer_config(p->pointer_speed,(p->pointer_acceleration?SRV_POINTER_ACCELERATION:0)|
        (p->disable_while_typing?SRV_POINTER_DISABLE_WHILE_TYPING:0)|
        (p->tap_to_click?SRV_POINTER_TAP_CLICK:0)|(p->two_finger_tap?SRV_POINTER_TWO_FINGER_TAP:0));
}
static void preferences_changed(struct session *s) {
    struct desk_theme theme=desk_theme_silver;
    (void)desk_theme_configure_style(&theme,s->preferences.value.theme_style,s->preferences.value.theme_accent,
        s->preferences.value.glass_level,s->preferences.value.text_size);
    if(!s->scene.theme.body || s->scene.theme.style!=theme.style || s->scene.theme.accent!=theme.accent ||
       s->scene.theme.glass_alpha!=theme.glass_alpha || s->scene.theme.body!=theme.body) {
        s->scene.theme=theme;
        desk_damage_add(&s->damage,(struct desk_rect){0,0,s->damage.width,s->damage.height});
    }
    pointer_preferences(s);
    if(s->scene.cursor_icon!=s->preferences.value.cursor_icon ||
       s->scene.cursor_scale!=s->preferences.value.cursor_scale) {
        cursor_damage(s);
        s->scene.cursor_icon=s->preferences.value.cursor_icon;
        s->scene.cursor_scale=s->preferences.value.cursor_scale;
        cursor_damage(s);
    }
    if(s->scene.wallpaper!=(int)s->preferences.value.wallpaper ||
       s->scene.wallpaper_layout!=s->preferences.value.wallpaper_layout) {
        s->scene.wallpaper=s->preferences.value.wallpaper;
        s->scene.wallpaper_layout=s->preferences.value.wallpaper_layout;
        desk_damage_add(&s->damage,(struct desk_rect){0,0,s->damage.width,s->damage.height});
    }
    clock_update(s,1);
    for(int n=0;n<session_capacity(s);n++) if(session_client(s,n)->pid) session_client(s,n)->preferences_dirty=1;
    if(s->usb_home && !s->air61_light && s->preferences.status==DESK_PREF_SAVED)
        desk_log("air62-home: applied accent=%u cursor=%u\n",
            s->preferences.value.theme_accent,s->scene.cursor_icon);
    if(s->trace) desk_log("deskd: preferences revision=%llu status=%u text=%u offset=%d flags=%u wallpaper=%u pointer_speed=%u acceleration=%u disable_while_typing=%u tap_to_click=%u two_finger_tap=%u theme_accent=%u glass_level=%u theme_style=%u cursor_icon=%u cursor_scale=%u wallpaper_layout=%u\n",
        (unsigned long long)s->preferences.revision,s->preferences.status,s->preferences.value.text_size,
        s->preferences.value.utc_offset_minutes,s->preferences.value.clock_flags,s->preferences.value.wallpaper,
        s->preferences.value.pointer_speed,s->preferences.value.pointer_acceleration,s->preferences.value.disable_while_typing,
        s->preferences.value.tap_to_click,s->preferences.value.two_finger_tap,
        s->preferences.value.theme_accent,s->preferences.value.glass_level,s->preferences.value.theme_style,
        s->preferences.value.cursor_icon,s->preferences.value.cursor_scale,s->preferences.value.wallpaper_layout);
}
static void wallpaper_clear(struct session *s) {
    desk_image_pixels_release((uint32_t *)s->scene.wallpaper_pixels,s->scene.wallpaper_width,s->scene.wallpaper_height);
    s->scene.wallpaper_pixels=NULL;
    s->scene.wallpaper_width=s->scene.wallpaper_height=0;
    s->wallpaper_shown=(struct wallpaper_target){0};
}
static void wallpaper_damage(struct session *s) {
    desk_damage_add(&s->damage,(struct desk_rect){0,0,s->damage.width,s->damage.height});
}
/* Return 1 when the target is displayed, 0 while loading, or -1 on failure. */
static int wallpaper_decode(struct session *s,struct wallpaper_target target,uint64_t now,int keep) {
    struct desk_image_job *job=&s->wallpaper_job;
    int changed=!s->wallpaper_request_valid || memcmp(&target,&s->wallpaper_request,sizeof(target));
    if(changed && job->busy) {
        desk_image_job_cancel(job);
        s->wallpaper_request_valid=0;
    }
    int result=desk_image_job_poll(job,now);
    if(changed) {
        if(job->retiring_pid) return 0;
        s->wallpaper_request=target;s->wallpaper_request_valid=1;
        if((!keep || (!target.image && !target.daylight.style)) && s->scene.wallpaper_pixels &&
           memcmp(&target,&s->wallpaper_shown,sizeof(target))) {
            wallpaper_clear(s);
            wallpaper_damage(s);
        }
        if(!memcmp(&target,&s->wallpaper_shown,sizeof(target))) return 1;
        if(target.daylight.style) return desk_image_job_daylight(job,&target.daylight,now)?-1:0;
        char path[DESK_IMAGE_PATH];
        if(!desk_wallpaper_image_path(path,sizeof(path),s->home,target.image) && !desk_image_job_start(job,path,now)) return 0;
        desk_log("deskd: wallpaper unavailable id=%u\n",target.image);
        return -1;
    }
    if(!result) return job->busy?0:memcmp(&target,&s->wallpaper_shown,sizeof(target))?-1:1;
    uint32_t *pixels=desk_image_job_take(job);
    if(!pixels) {
        if(target.image) desk_log("deskd: wallpaper unavailable id=%u\n",target.image);
        return -1;
    }
    wallpaper_clear(s);
    s->wallpaper_shown=target;
    s->scene.wallpaper_pixels=pixels;
    s->scene.wallpaper_width=job->response.width;
    s->scene.wallpaper_height=job->response.height;
    wallpaper_damage(s);
    if(target.image) desk_log("deskd: wallpaper loaded id=%u width=%u height=%u\n",target.image,job->response.width,job->response.height);
    else if(s->trace) desk_log("deskd: daylight style=%u first=%u second=%u weight=%u elapsed_ticks=%llu\n",
        target.daylight.style,target.daylight.first,target.daylight.second,target.daylight.weight,
        (unsigned long long)(now-job->started));
    return 1;
}
static void wallpaper_daylight_tick(struct session *s,const struct desk_preferences *prefs,uint64_t now) {
    unsigned style=prefs->daylight_wallpaper;
    if(style!=s->daylight_style || s->daylight_clock_tick!=s->clock_tick || s->daylight_offset!=prefs->utc_offset_minutes) {
        struct desk_daylight_mix mix=desk_daylight_at(style,s->wall_clock_us,prefs->utc_offset_minutes);
        if(style!=s->daylight_style || memcmp(&mix,&s->daylight,sizeof(mix))) s->daylight_fallback=DAYLIGHT_RENDER;
        s->daylight=mix;s->daylight_style=style;s->daylight_clock_tick=s->clock_tick;s->daylight_offset=prefs->utc_offset_minutes;
    }
    if(s->daylight_fallback==DAYLIGHT_GRADIENT_FALLBACK) {
        (void)wallpaper_decode(s,(struct wallpaper_target){0},now,1);
    } else if(!s->daylight.style || s->daylight_fallback==DAYLIGHT_STATIC_FALLBACK) {
        if(wallpaper_decode(s,(struct wallpaper_target){.image=style},now,1)<0)
            s->daylight_fallback=DAYLIGHT_GRADIENT_FALLBACK;
    } else if(wallpaper_decode(s,(struct wallpaper_target){.daylight=s->daylight},now,1)<0) {
        s->daylight_fallback=DAYLIGHT_STATIC_FALLBACK;
        desk_log("deskd: daylight unavailable style=%u\n",style);
    }
}
static void wallpaper_tick(struct session *s,uint64_t now) {
    if(s->preferences.loading) return;
    const struct desk_preferences *prefs=&s->preferences.value;
    unsigned mask=prefs->wallpaper_mode==DESK_WALLPAPER_SLIDESHOW?prefs->slideshow_mask:0;
    if(mask!=s->slideshow_mask || prefs->slideshow_minutes!=s->slideshow_minutes) {
        s->slideshow_mask=mask;s->slideshow_minutes=prefs->slideshow_minutes;
        s->slideshow_due=now;s->slideshow_failed=s->slideshow_cursor=s->slideshow_target=0;
    }
    if(prefs->wallpaper_mode==DESK_WALLPAPER_DAYLIGHT) { wallpaper_daylight_tick(s,prefs,now);return; }
    if(s->daylight_style) {
        s->daylight_style=0;
        if(s->wallpaper_job.request.operation==DESK_IMAGE_DAYLIGHT) {
            desk_image_job_cancel(&s->wallpaper_job);
            s->wallpaper_request_valid=0;
        }
    }
    if(!mask) { (void)wallpaper_decode(s,(struct wallpaper_target){.image=prefs->image_wallpaper},now,0);return; }
    if(now<s->slideshow_due) return;
    if(!s->slideshow_target)
        s->slideshow_target=desk_wallpaper_slideshow_next(mask & ~s->slideshow_failed,s->slideshow_cursor);
    unsigned target=s->slideshow_target;
    int result=wallpaper_decode(s,(struct wallpaper_target){.image=target},now,1);
    if(!result) return;
    s->slideshow_cursor=target;s->slideshow_target=0;
    if(result<0 && target) {
        s->slideshow_failed|=desk_wallpaper_image_bit(target);
        return;
    }
    s->slideshow_failed=0;
    s->slideshow_due=now+(uint64_t)s->slideshow_minutes*6000;
    if(s->trace) desk_log("deskd: slideshow image=%u minutes=%u\n",target,s->slideshow_minutes);
}
static void wallpaper_removal_finish(struct session *s,unsigned status,int invalidate) {
    struct wallpaper_removal *r=&s->wallpaper_removal;
    for(int i=0;i<session_capacity(s);i++) {
        struct client *c=session_client(s,i);
        if(!c->pid || c->closing || desktop_window_at(&s->scene,i)->application!=DESK_APP_SETTINGS) continue;
        if(invalidate) c->wallpaper_invalidated|=1u<<(r->id-DESK_WALLPAPER_CUSTOM_FIRST);
        if(c->identity==r->owner) {
            c->wallpaper_reply_serial=r->serial;
            c->wallpaper_reply_status=status;
        }
    }
    if(status==DESK_WALLPAPER_REMOVED) desk_log("deskd: wallpaper removed id=%u fallback=%u image=%u\n",
        r->id,s->preferences.value.wallpaper,s->preferences.value.image_wallpaper);
    r->phase=WALLPAPER_REMOVAL_IDLE;
}
static void wallpaper_removal_start(struct session *s,int window,const struct desk_packet *p,uint64_t now) {
    struct client *c=session_client(s,window);
    struct wallpaper_removal *r=&s->wallpaper_removal;
    if(!p->serial || c->wallpaper_reply_serial || !s->scene.apps ||
       desktop_window_at(&s->scene,window)->application!=DESK_APP_SETTINGS) return;
    if(r->phase || s->exiting || s->preferences.loading || s->scene.focus!=window || c->close_requested) {
        if(!r->phase || r->owner!=c->identity) {
            c->wallpaper_reply_serial=p->serial;c->wallpaper_reply_status=DESK_WALLPAPER_BUSY;
        }
        return;
    }
    struct desk_wallpaper_file file;memcpy(&file,p->text,sizeof(file));
    if(desk_image_job_wallpaper_change(&r->job,s->home,now,DESK_IMAGE_CHECK_WALLPAPER,p->value,file)) {
        c->wallpaper_reply_serial=p->serial;c->wallpaper_reply_status=DESK_WALLPAPER_REMOVE_FAILED;
        return;
    }
    r->owner=c->identity;r->serial=p->serial;r->id=p->value;r->file=file;r->phase=WALLPAPER_REMOVAL_CHECK;
}
static void wallpaper_removal_tick(struct session *s,uint64_t now) {
    struct wallpaper_removal *r=&s->wallpaper_removal;
    int result=desk_image_job_poll(&r->job,now);
    if(!r->phase) return;
    if(r->phase!=WALLPAPER_REMOVAL_SAVE) {
        if(!result) return;
        unsigned status=r->job.response.status;
        if(result<0 || status) {
            int changed=result>0 && (status==DESK_IMAGE_NOT_FOUND || status==DESK_IMAGE_WALLPAPER_CHANGED);
            wallpaper_removal_finish(s,changed?DESK_WALLPAPER_CHANGED:DESK_WALLPAPER_REMOVE_FAILED,
                                     changed || r->phase==WALLPAPER_REMOVAL_DELETE);
            return;
        }
        if(r->phase==WALLPAPER_REMOVAL_DELETE) {
            wallpaper_removal_finish(s,DESK_WALLPAPER_REMOVED,1);
            return;
        }
        struct desk_preferences fallback=s->preferences.value;
        r->previous_preferences=fallback;r->changed_preferences=0;
        if(fallback.image_wallpaper==r->id) {
            fallback.image_wallpaper=0;r->changed_preferences|=DESK_PREF_IMAGE_WALLPAPER;
        }
        unsigned bit=desk_wallpaper_image_bit(r->id);
        if(fallback.slideshow_mask & bit) {
            fallback.slideshow_mask &= ~bit;r->changed_preferences|=DESK_PREF_WALLPAPER_CYCLE;
            if(fallback.wallpaper_mode==DESK_WALLPAPER_SLIDESHOW && !desk_wallpaper_slideshow_ready(fallback.slideshow_mask)) {
                fallback.wallpaper_mode=DESK_WALLPAPER_PICTURE;
                fallback.image_wallpaper=desk_wallpaper_slideshow_next(fallback.slideshow_mask,0);
                r->changed_preferences|=DESK_PREF_IMAGE_WALLPAPER;
            }
        }
        /* An inactive image can still be the saved image if the next
         * selection is in flight. Let that write finish before unlink. */
        int selection_pending=s->preferences.dirty && (s->preferences.dirty_mask&(DESK_PREF_IMAGE_WALLPAPER|DESK_PREF_WALLPAPER_CYCLE));
        if(r->changed_preferences || selection_pending) {
            if(!s->preferences.writable) { wallpaper_removal_finish(s,DESK_WALLPAPER_SAVE_FAILED,0);return; }
            if(r->changed_preferences) {
                (void)desktop_preferences_set(&s->preferences,&fallback,r->changed_preferences,now);
                preferences_changed(s);
            }
            r->phase=WALLPAPER_REMOVAL_SAVE;r->save_deadline=now+1000;
            return;
        }
    } else if(!s->preferences.writable || now>=r->save_deadline) {
        if(r->changed_preferences) {
            (void)desktop_preferences_set(&s->preferences,&r->previous_preferences,r->changed_preferences,now);
            preferences_changed(s);
        }
        wallpaper_removal_finish(s,DESK_WALLPAPER_SAVE_FAILED,0);
        return;
    } else if(s->preferences.status!=DESK_PREF_SAVED) return;
    /* For an active image, the file is still available until the fallback is
     * durable. Recheck the file identity at unlink to guard against replacement. */
    if(desk_image_job_wallpaper_change(&r->job,s->home,now,DESK_IMAGE_REMOVE_WALLPAPER,r->id,r->file))
        wallpaper_removal_finish(s,DESK_WALLPAPER_REMOVE_FAILED,0);
    else r->phase=WALLPAPER_REMOVAL_DELETE;
}
static const char *session_action_name(int action) {
    switch(action) {
    case DESKTOP_SESSION_SWITCH:return "switch";
    case DESKTOP_SESSION_SHUTDOWN:return "shutdown";
    case DESKTOP_SESSION_RESTART:return "restart";
    default:return "console";
    }
}
static bool session_can_poweroff(const struct session *s) {
    return s->poweroff_available && (!s->account_session || srv_session_scope(SRV_SCOPE_DESKTOP_OTHERS,0,NULL)==0);
}
static void global_menu_rebuild(struct session *s) {
    if(!s->scene.apps) return;
    unsigned launching=s->exiting?DESK_MENU_DISABLED:0;
    const struct desk_menu_item system_items[]={
        {0,DESK_MENU_HEADING,"SrvrOS",""},{GLOBAL_ABOUT,launching,"About SrvrOS",""},
        {GLOBAL_SETTINGS,launching,"Settings",""},
        {GLOBAL_DIAGNOSTICS,launching,"Desktop Diagnostics",""},{GLOBAL_PROFILES,launching,"Profiles…",""},
        {GLOBAL_LAUNCHER,launching,"Open application or window…","Cmd-Space"},
        {GLOBAL_FIND,launching,"Find Files…","Cmd-Shift-F"},
        {GLOBAL_CALENDAR,launching,"Calendar",""},{GLOBAL_TEXT,launching,"New Text document",""},
        {GLOBAL_TERMINAL,launching,"New Terminal",""},{GLOBAL_HELP,launching,"SrvrOS Help","F1"},
        {GLOBAL_NOTIFICATIONS,launching,"Notifications","Cmd-Shift-N"},
        {GLOBAL_SOUND,launching,"Sound controls…",""},
        {GLOBAL_CAPTURE,launching | (s->capture.busy || s->capture_pending?DESK_MENU_DISABLED:0),"Save screenshot","Cmd-Shift-3"},
        {0,DESK_MENU_SEPARATOR,"",""},
        {GLOBAL_SLEEP,launching,"Sleep",""},
        {GLOBAL_RESTART,launching,"Restart…",""},
        {GLOBAL_LOCK_SCREEN,launching,"Lock Screen","Ctrl-Cmd-Q"},
        {GLOBAL_SWITCH_USER,launching,"Switch User…","Cmd-Shift-L"},
        {GLOBAL_SHUTDOWN,!session_can_poweroff(s) || s->exiting?DESK_MENU_DISABLED:0,"Shut Down",""},
        {GLOBAL_SWITCH_PROFILE,!s->session_child || s->exiting?DESK_MENU_DISABLED:0,"Switch Profile…",""},
        {GLOBAL_RETRY_SETTINGS,0,"Retry saving settings",""},
        {GLOBAL_DISCARD_SETTINGS,0,"Exit without saving settings",""},
        {GLOBAL_CANCEL_END,(!s->session_child && !s->usb_home) || !s->exiting?DESK_MENU_DISABLED:0,"Cancel ending session",""},
        {GLOBAL_EXIT,s->session_child && s->exiting?DESK_MENU_DISABLED:0,"Return to console",""}
    };
    struct desk_menu_item inline_items[DESK_MENU_ITEMS]={0};
    struct desk_menu_item *items=s->menu_build?s->menu_build:inline_items;
    memset(items,0,(s->menu_build?session_capacity(s)+DESK_MENU_ITEMS:DESK_MENU_ITEMS)*sizeof(*items));
    unsigned count=0;
    for(unsigned n=0;n<sizeof(system_items)/sizeof(*system_items);n++) {
        unsigned id=system_items[n].id;
        if(id==GLOBAL_DIAGNOSTICS && !s->usb_home)continue;
        if(id==GLOBAL_SLEEP && !s->sleep_available)continue;
        if(s->usb_home && (id==GLOBAL_SWITCH_PROFILE || id==GLOBAL_SHUTDOWN || id==GLOBAL_PROFILES))continue;
        if((id==GLOBAL_RETRY_SETTINGS || id==GLOBAL_DISCARD_SETTINGS) &&
           (!s->usb_home || !s->save_failed || s->exiting))continue;
        if(id==GLOBAL_RESTART && !s->account_session)continue;
        if(id==GLOBAL_SOUND && !s->scene.sound_visible)continue;
        if(s->account_session && id==GLOBAL_SWITCH_PROFILE)continue;
        if(!s->account_session && (id==GLOBAL_SWITCH_USER || id==GLOBAL_LOCK_SCREEN))continue;
        items[count]=system_items[n];
        if(s->light_keys && id==GLOBAL_HELP)items[count].shortcut[0]=0;
        if(s->light_trial && id==GLOBAL_EXIT) {
            strcpy(items[count].label,"Finish trial and save");
            strcpy(items[count].shortcut,s->audio_trial?"F9":"F12");
        }
        if(s->account_session && (id==GLOBAL_RESTART || id==GLOBAL_SHUTDOWN) &&
            srv_session_scope(SRV_SCOPE_DESKTOP_OTHERS,0,NULL)>0) {
            items[count].flags|=DESK_MENU_DISABLED;
            strcpy(items[count].label,id==GLOBAL_RESTART?"Restart (another user is signed in)":"Shut Down (another user is signed in)");
        }
        if(s->account_session && id==GLOBAL_EXIT)strcpy(items[count].label,"Sign Out");
        count++;
    }
    if(s->scene.focus>=0) {
        struct desk_menu_store *m=&session_client(s,s->scene.focus)->menus;
        memcpy(items+count,m->items,m->count*sizeof(items[0]));count+=m->count;
    }
    unsigned disabled=s->scene.focus<0?DESK_MENU_DISABLED:0;
    struct desk_rect unused,original={0};if(s->scene.focus>=0) original=desktop_window_at(&s->scene,s->scene.focus)->frame;
    unsigned tile_disabled=disabled|(!desktop_place_in(window_viewport(s,original),original,DESKTOP_TILE_LEFT,&unused)?DESK_MENU_DISABLED:0);
    items[count++]=(struct desk_menu_item){0,DESK_MENU_HEADING,"Arrange",""};
    items[count++]=(struct desk_menu_item){GLOBAL_TILE_LEFT,tile_disabled,"Tile left","Cmd-Alt-Left"};
    items[count++]=(struct desk_menu_item){GLOBAL_TILE_RIGHT,tile_disabled,"Tile right","Cmd-Alt-Right"};
    items[count++]=(struct desk_menu_item){GLOBAL_CENTER,disabled,"Center","Cmd-Alt-Up"};
    items[count++]=(struct desk_menu_item){0,DESK_MENU_HEADING,"Window",""};
    items[count++]=(struct desk_menu_item){GLOBAL_CLOSE,disabled,"Close window","Cmd-W"};
    items[count++]=(struct desk_menu_item){GLOBAL_MINIMIZE,disabled,"Minimize","Cmd-M"};
    items[count]=(struct desk_menu_item){GLOBAL_ZOOM,disabled,"Maximize","Cmd-Alt-Down"};
    if(s->scene.focus>=0 && desktop_window_at(&s->scene,s->scene.focus)->maximized) strcpy(items[count].label,"Restore size");
    count++;
    items[count++]=(struct desk_menu_item){GLOBAL_NEXT,0,"Next window","Alt-Tab"};
    items[count++]=(struct desk_menu_item){GLOBAL_PREVIOUS,0,"Previous window","Alt-Shift-Tab"};
    items[count++]=(struct desk_menu_item){GLOBAL_SAME_APP,disabled,"Next app window","Cmd-`"};
    int have=0;
    for(int i=0;i<session_capacity(s);i++) if(focus_candidate(s,i,1)) {
        if(!have++) items[count++]=(struct desk_menu_item){0,DESK_MENU_SEPARATOR,"",""};
        struct desk_menu_item *item=&items[count++];item->id=GLOBAL_WINDOW+session_client(s,i)->identity;
        item->flags=window_root(s,s->scene.focus)==i?DESK_MENU_CHECKED:0;
        window_label(s,i,item->label,sizeof(item->label));
    }
    uint64_t owner=s->scene.focus>=0?session_client(s,s->scene.focus)->pid:0;
    uint64_t window=s->scene.focus>=0?session_client(s,s->scene.focus)->window:0;
    struct desk_rect bar={10,0,menu_bar_width(s),44};
    struct desk_rect bounds={0,0,s->damage.width,s->damage.height};
    struct desk_menu *menu=&s->scene.menu;
    if(menu->font && owner==s->menu_owner && window==s->menu_window &&
       menu->bar.x==bar.x && menu->bar.y==bar.y && menu->bar.w==bar.w && menu->bar.h==bar.h &&
       menu->bounds.x==bounds.x && menu->bounds.y==bounds.y && menu->bounds.w==bounds.w && menu->bounds.h==bounds.h)
        desk_menu_replace(menu,items,count);
    else desk_menu_configure(menu,items,count,bar,bounds,&desk_font_16);
    s->menu_owner=owner;s->menu_window=window;
    global_menu_damage(s);
    if(s->scene.launcher_open) launcher_catalog(s);
}
static void session_end_cancel(struct session *s,const char *reason,uint64_t pid) {
    s->exiting=0;s->end_action=0;s->discard_settings=false;s->exit_wait=0;
    /* Requests waiting for queue space can be withdrawn. Already queued or
     * delivered closes may still finish and cannot be rolled back here. */
    for(int i=0;i<session_capacity(s);i++)session_client(s,i)->close_request_pending=0;
    desktop_preferences_finish_cancel(&s->preferences);
    strcpy(s->scene.notice,"Session kept. Pending app closes may still finish; closed apps stay closed.");
    desk_log("session-ui: phase=canceled reason=%s pid=%llu status=%u\n",reason,(unsigned long long)pid,s->preferences.status);
    global_menu_rebuild(s);
    desk_damage_add(&s->damage,(struct desk_rect){0,0,s->damage.width,s->damage.height});
}
static int sound_query(struct srv_audio_status *audio) {
    return !gui_audio(SRV_AUDIO_QUERY,0,audio) && audio->version==SRV_AUDIO_VERSION &&
        (audio->state==SRV_AUDIO_READY || audio->state==SRV_AUDIO_PLAYING) && audio->volume<=100;
}
static int sound_headphones_available(const struct srv_audio_status *audio) {
    return (audio->capabilities&SRV_AUDIO_CAP_HEADPHONES) &&
        (!(audio->capabilities&SRV_AUDIO_CAP_JACK_SENSE) || audio->headphone_present);
}
static void sound_action(struct session *s,uint32_t id) {
    struct srv_audio_status audio={0};
    if(s->exiting || !sound_query(&audio) || audio.pending || (audio.capabilities&SRV_AUDIO_CAP_PCM_BUSY))return;
    if(id==GLOBAL_SOUND_SPEAKERS || id==GLOBAL_SOUND_HEADPHONES) {
        unsigned output=id==GLOBAL_SOUND_HEADPHONES?SRV_AUDIO_HEADPHONES:SRV_AUDIO_SPEAKERS;
        if(output==SRV_AUDIO_HEADPHONES && !sound_headphones_available(&audio))return;
        if(output!=audio.output) {
            int result=gui_audio(SRV_AUDIO_OUTPUT,output,&audio);
            desk_log("deskd: bar output=%u result=%d\n",output,result);
        }
        return;
    }
    unsigned volume=audio.volume;
    if(volume)s->sound_last_volume=volume;
    if(id==GLOBAL_SOUND_DOWN)volume=volume>=10?volume-10:0;
    else if(id==GLOBAL_SOUND_UP)volume=volume<=90?volume+10:100;
    else volume=volume?0:(s->sound_last_volume?s->sound_last_volume:25);
    if((s->audio_trial || s->speaker_keys) && volume>25) volume=25;
    if(volume!=audio.volume) {
        int result=gui_audio(SRV_AUDIO_VOLUME,volume,&audio);
        desk_log("deskd: bar volume=%u result=%d\n",volume,result);
    }
}
static void global_menu_action(struct session *s,uint32_t id) {
    if(!id) return;
    if(id==GLOBAL_SLEEP) {
        if(!s->sleep_available || s->exiting)return;
        if(!s->save_failed && !s->preferences.job.busy && !s->capture.busy && !s->capture_pending &&
           srv_poweroff(SRV_SLEEP_REQUEST)==0) {
            s->sleep_available=false;
            global_menu_rebuild(s);
        } else {
            strcpy(s->scene.notice,"Sleep unavailable. Check AC and lid, then wait for audio and files to finish.");
            desk_damage_add(&s->damage,(struct desk_rect){0,0,s->damage.width,s->damage.height});
        }
        return;
    }
    if(id<65536) {
        int i=s->scene.focus;if(i<0 || session_client(s,i)->closing) return;
        struct desk_packet p=desk_packet_new(DESK_MENU_ACTION);p.value=id;p.serial=session_client(s,i)->menus.revision;
        queue_input(s,i,p);return;
    }
    if(s->usb_home && !s->exiting && s->save_failed) {
        if(id==GLOBAL_RETRY_SETTINGS) {
            if(desktop_preferences_retry(&s->preferences)) {
                s->save_failed=false;
                strcpy(s->scene.notice,"Retrying the save with the original file version.");
                global_menu_rebuild(s);
            } else strcpy(s->scene.notice,"Cannot retry safely. Preserve the USB file or exit without saving settings.");
            desk_damage_add(&s->damage,(struct desk_rect){0,0,s->damage.width,s->damage.height});
            return;
        }
        if(id==GLOBAL_DISCARD_SETTINGS && !s->preferences.job.busy && !s->preferences.finish_retiring) {
            s->discard_settings=true;
            id=GLOBAL_EXIT;
        }
    }
    if(id==GLOBAL_LAUNCHER) launcher_open(s);
    else if(id==GLOBAL_CALENDAR) calendar_open(s);
    else if(id==GLOBAL_NOTIFICATIONS) notifications_open(s);
    else if(id==GLOBAL_SOUND) sound_open(s,1);
    else if(id==GLOBAL_SOUND_DOWN || id==GLOBAL_SOUND_UP || id==GLOBAL_SOUND_MUTE ||
            id==GLOBAL_SOUND_SPEAKERS || id==GLOBAL_SOUND_HEADPHONES) sound_action(s,id);
    else if(id==GLOBAL_CAPTURE) capture_request(s);
    else if(id==GLOBAL_FIND) spawn_app(s,DESK_APP_FIND,"");
    else if(id==GLOBAL_PROFILES) spawn_app(s,DESK_APP_PROFILES,"");
    else if(id==GLOBAL_FILES) spawn_app(s,DESK_APP_FILES,"");
    else if(id==GLOBAL_DIAGNOSTICS && s->usb_home) spawn_app(s,DESK_APP_SYSTEM,"--air62-checks");
    else if(id==GLOBAL_SYSTEM) spawn_app(s,DESK_APP_SYSTEM,"");
    else if(id==GLOBAL_ABOUT) spawn_app(s,DESK_APP_HELP,"about");
    else if(id==GLOBAL_HELP) {
        const struct desk_application_info *info=s->scene.focus>=0?desk_application_info(desktop_window_at(&s->scene,s->scene.focus)->application):NULL;
        spawn_app(s,DESK_APP_HELP,info?info->role:"welcome");
    }
    else if(id==GLOBAL_SETTINGS) spawn_app(s,DESK_APP_SETTINGS,"");
    else if(id==GLOBAL_TEXT) spawn_app(s,DESK_APP_TEXT,"");
    else if(id==GLOBAL_TERMINAL) spawn_app(s,DESK_APP_TERMINAL,"");
    else if((id==GLOBAL_MANAGE_USERS || id==GLOBAL_CHANGE_PASSWORD) && s->account_session && !s->exiting && !s->parked && !s->park_requested)
        s->park_requested=id==GLOBAL_MANAGE_USERS?SRV_SCOPE_DESKTOP_MANAGE:SRV_SCOPE_DESKTOP_PASSWORD;
    else if((id==GLOBAL_SWITCH_USER || id==GLOBAL_LOCK_SCREEN) && s->account_session && !s->exiting && !s->parked) {
        if(id==GLOBAL_SWITCH_USER && s->display.trial) {
            strcpy(s->scene.notice,"Finish the display preview before switching users.");
            desk_damage_add(&s->damage,(struct desk_rect){0,0,s->damage.width,s->damage.height});
        } else s->park_requested=id==GLOBAL_LOCK_SCREEN?SRV_SCOPE_DESKTOP_LOCK:SRV_SCOPE_DESKTOP_PARK;
    }
    else if(id==GLOBAL_CANCEL_END && (s->session_child || s->usb_home) && s->exiting) {
        session_end_cancel(s,"user",0);
    }
    else if((id==GLOBAL_EXIT && (!s->session_child || !s->exiting)) ||
            (s->session_child && !s->exiting &&
             ((id==GLOBAL_SWITCH_PROFILE && !s->account_session) ||

              (id==GLOBAL_RESTART && s->account_session && srv_session_scope(SRV_SCOPE_DESKTOP_OTHERS,0,NULL)==0) ||
              (id==GLOBAL_SHUTDOWN && session_can_poweroff(s))))) {
        if(s->session_child && s->worker)for(unsigned n=0;n<LIFE_TERMINATE_SLOTS;n++)
            if(life_state(&s->worker->terminate[n].state)!=LIFE_IDLE) {
                strcpy(s->scene.notice,"An earlier app recovery is finishing. Try ending the session after it completes.");
                desk_damage_add(&s->damage,(struct desk_rect){0,0,s->damage.width,s->damage.height});
                desk_log("session-ui: phase=refused reason=earlier-termination\n");return;
            }
        /* Owned dialogs resolve their document's close request. Closing them as
         * independent roots cancels or recreates the very decision we await. */
        if(!s->exiting)s->exit_started_us=(uint64_t)srv_monotonic_us();
        s->exiting=1;s->exit_wait=0;
        s->end_action=id==GLOBAL_SWITCH_PROFILE?DESKTOP_SESSION_SWITCH:
            id==GLOBAL_SHUTDOWN?DESKTOP_SESSION_SHUTDOWN:
            id==GLOBAL_RESTART?DESKTOP_SESSION_RESTART:DESKTOP_SESSION_CONSOLE;
        if(s->session_child || s->usb_home) {
            for(int i=0;i<children_capacity(s);i++)*session_child_cooperative(s,i)=1;
            for(int i=0;i<session_capacity(s);i++)if(session_client(s,i)->pid)session_client(s,i)->cooperative_close=1;
            strcpy(s->scene.notice,id==GLOBAL_SHUTDOWN?"Shutting down. Save or discard open work, or cancel to stay.":
                "Ending session. Save or discard open work, or cancel to stay.");
            desk_log("session-ui: phase=closing action=%s\n",session_action_name(s->end_action));
            desk_damage_add(&s->damage,(struct desk_rect){0,0,s->damage.width,s->damage.height});
            global_menu_rebuild(s);
        }
        for(int i=0;i<session_capacity(s);i++)
            if(session_client(s,i)->pid && !session_client(s,i)->parent_window)request_close(s,i);
    } else if(id==GLOBAL_CLOSE && s->scene.focus>=0)request_close(s,s->scene.focus);
    else if(id==GLOBAL_MINIMIZE && s->scene.focus>=0) minimize(s,s->scene.focus);
    else if(id==GLOBAL_ZOOM && s->scene.focus>=0) maximize(s,s->scene.focus);
    else if(s->scene.focus>=0 && (id==GLOBAL_TILE_LEFT || id==GLOBAL_TILE_RIGHT || id==GLOBAL_CENTER))
        arrange_window(s,s->scene.focus,id==GLOBAL_TILE_LEFT?DESKTOP_TILE_LEFT:id==GLOBAL_TILE_RIGHT?DESKTOP_TILE_RIGHT:DESKTOP_CENTER);
    else if(id==GLOBAL_NEXT) cycle_focus(s,0);
    else if(id==GLOBAL_PREVIOUS) cycle_focus(s,1);
    else if(id==GLOBAL_SAME_APP && s->scene.focus>=0)cycle_windows(s,0,desktop_window_at(&s->scene,s->scene.focus)->application);
    else if(id>=GLOBAL_WINDOW)for(int i=0;i<session_capacity(s);i++)
        if(session_client(s,i)->pid && !session_client(s,i)->closing && session_client(s,i)->identity==id-GLOBAL_WINDOW) { focus(s,i);break; }
}
/* Attended Air image only. Exercise the normal menu action, then
 * require a fresh connected generation before requesting normal exit. */
struct sleep_check {
    uint64_t start, next, since, owner, previous;
    unsigned requested;
    bool done;
};

static void sleep_check_tick(struct session *s,struct sleep_check *check,uint64_t now) {
    if(check->done || s->exiting || now<check->next)return;
    check->next=now+250000;
    if(now-check->start>=90000000) {
        check->done=true;
        desk_log("air72-check: timeout requested=%u\n",(unsigned)check->requested);
        global_menu_action(s,GLOBAL_EXIT);
        return;
    }
    struct srv_wifi_snapshot view;
    if(srv_wifi_snapshot(0,&view)!=SRV_WIFI_OK || !(view.flags&SRV_WIFI_CONNECTED) ||
       !view.owner || view.generation!=check->requested+1 ||
       strcmp(view.adapter,"Broadcom BCM4360") || view.owner<=check->previous ||
       (check->requested<2 && !s->sleep_available)) {
        check->since=0;
        return;
    }
    /* Rescanning replaces the provider. Require a fresh owner after
     * each sleep and a stable owner throughout the connected interval. */
    if(!check->since || check->owner!=view.owner) {
        check->since=now;
        check->owner=view.owner;
        strcpy(s->scene.notice,check->requested==2?"Both wakes complete. Returning to Ubuntu.":
            check->requested?"Sleep 2 of 2. After 15s dark, tap power once unless keys flash.":
            "Sleep 1 of 2. After 15s dark, tap power once unless keys flash.");
        desk_damage_add(&s->damage,(struct desk_rect){0,0,s->damage.width,s->damage.height});
        return;
    }
    if(now-check->since<5000000)return;
    if(check->requested<2) {
        global_menu_action(s,GLOBAL_SLEEP);
        check->since=0;
        if(!s->sleep_available) {
            check->previous=check->owner;
            check->requested++;
            desk_log("air72-check: sleep requested cycle=%u\n",check->requested);
        }
        return;
    }
    check->done=true;
    desk_log("air72-check: reconnected generation=3\n");
    global_menu_action(s,GLOBAL_EXIT);
}

static void global_menu_result(struct session *s,struct desk_menu_result result) {
    if(result.redraw) global_menu_damage(s);
    global_menu_action(s,result.action);
}
static void launcher_damage(struct session *s) {
    struct desk_rect r=s->scene.launcher.frame;r.w+=5;r.h+=6;desk_damage_add(&s->damage,r);
}
#define BUNDLE_LAUNCHER_BASE (UINT64_C(1)<<63)
static uint64_t bundle_launcher_id(const char *key) {
    uint64_t hash=UINT64_C(14695981039346656037);
    for(;*key;key++) hash=(hash^(unsigned char)*key)*UINT64_C(1099511628211);
    return hash|BUNDLE_LAUNCHER_BASE;
}
static void launcher_catalog(struct session *s) {
    if(s->switching || *s->document_path)return;
    struct desk_palette_item inline_items[DESKD_WINDOWS+LAUNCHER_APP_SLOTS]={0};
    struct desk_palette_item *items=s->palette_build?s->palette_build:inline_items;unsigned count=0;
    memset(items,0,(session_capacity(s)+LAUNCHER_APP_SLOTS)*sizeof(*items));
    int inline_order[DESKD_WINDOWS];int *order=s->scene.order?s->scene.order:inline_order;desktop_stack(&s->scene,order);
    for(int n=session_capacity(s)-1;n>=0;n--) {
        int i=order[n];uint64_t pid=session_client(s,i)->pid;
        if(!pid || !session_client(s,i)->identity || !focus_candidate(s,i,1)) continue;
        if(s->launcher_application && (desktop_window_at(&s->scene,i)->application!=(int)s->launcher_application || session_client(s,i)->parent_window))continue;
        struct desk_palette_item *item=&items[count++];item->id=session_client(s,i)->identity+DESK_APP_COUNT;
        window_label(s,i,item->label,sizeof(item->label));
        strcpy(item->detail,modal_child(s,i)>=0?"Window with dialog":desktop_window_at(&s->scene,i)->minimized?"Minimized window":"Open window");
    }
    for(unsigned app=1;app<=DESK_APP_COUNT;app++) {
        if(s->launcher_application && app!=s->launcher_application)continue;
        struct desk_palette_item *item=&items[count++];item->id=app;strcpy(item->label,desk_application_info(app)->title);strcpy(item->detail,"New app");
    }
    if(!s->launcher_application)for(unsigned i=0;i<TOOLKIT_COUNT;i++) {
        if(!(s->toolkit_mask & (1u<<i)))continue;
        struct desk_palette_item *item=&items[count++];
        item->id=bundle_launcher_id(toolkit_apps[i].id);
        strcpy(item->label,toolkit_apps[i].name);
        strcpy(item->detail,"New app");
    }
    if(!s->launcher_application)for(unsigned i=0;i<s->bundle_catalog.count;i++) {
        uint64_t id=bundle_launcher_id(s->bundle_catalog.items[i].id);
        unsigned found=0;
        for(;found<count;found++)if(items[found].id==id)break;
        if(found!=count)continue;
        struct desk_palette_item *item=&items[count++];
        item->id=id;
        snprintf(item->label,sizeof(item->label),"%s",s->bundle_catalog.items[i].name);
        snprintf(item->detail,sizeof(item->detail),"%s",s->bundle_catalog.items[i].id);
    }
    struct desk_palette *p=&s->scene.launcher;
    if(p->count!=count || memcmp(p->items,items,count*sizeof(*items))) {
        desk_palette_items(p,items,count);if(s->scene.launcher_open) launcher_damage(s);
    }
}
static void launcher_begin(struct session *s) {
    context_close(s);
    if(s->scene.notifications.opened) notifications_close(s);
    if(s->scene.calendar_open) calendar_close(s);
    s->overlay_return=s->scene.focus;s->overlay_identity=s->scene.focus>=0?session_client(s,s->scene.focus)->identity:0;s->overlay_down=0;
    desk_menu_cancel(&s->scene.menu);global_menu_damage(s);focus(s,-1);
}
static void launcher_configure(struct session *s) {
    desk_palette_configure(&s->scene.launcher,(struct desk_rect){0,44,s->damage.width,s->damage.height-120});
    s->scene.launcher_open=1;launcher_damage(s);
}
static void launcher_open_for(struct session *s,int windows_only) {
    if((s->exiting && !windows_only) || s->scene.launcher_open) return;
    s->launcher_application=0;
    if(!windows_only && s->worker && life_state(&s->worker->catalog.state)==LIFE_IDLE) {
        s->worker->catalog.profile=s->profile;
        life_queue(s->worker,&s->worker->catalog.state,LIFE_QUEUED);
    }
    launcher_begin(s);
    launcher_catalog(s);struct desk_palette *p=&s->scene.launcher;
    desk_palette_open(p,"Open application or window",p->items,p->count);
    launcher_configure(s);
    if(s->trace) {
        unsigned windows=0;
        for(unsigned i=0;i<p->count;i++)
            if(p->items[i].id>DESK_APP_COUNT && p->items[i].id<BUNDLE_LAUNCHER_BASE)windows++;
        desk_log("deskd: launcher opened windows=%u items=%u\n",windows,p->count);
    }
}
static void launcher_open(struct session *s) {launcher_open_for(s,0);}
static void dock_windows(struct session *s,unsigned app) {
    if(*s->document_path)return;
    launcher_open(s);if(!s->scene.launcher_open)return;
    s->launcher_application=app;launcher_catalog(s);
    char title[96];snprintf(title,sizeof(title),"%s windows",desk_application_info(app)->title);
    struct desk_palette *p=&s->scene.launcher;desk_palette_open(p,title,p->items,p->count);
    desk_palette_configure(p,(struct desk_rect){0,44,s->damage.width,s->damage.height-120});launcher_damage(s);
    if(s->trace)desk_log("deskd: dock windows application=%u items=%u\n",app,p->count);
}
static void launcher_close(struct session *s) {
    if(!s->scene.launcher_open) return;
    launcher_damage(s);desk_palette_focus(&s->scene.launcher,0);s->scene.launcher_open=0;s->switching=0;s->document_path[0]=0;
    if(s->overlay_down) s->pointer_blocked=1;
    int i=s->overlay_return;if(!window_lifetime_valid(s,i,s->overlay_identity))i=-1;
    if(i>=0)focus(s,i);else focus_best(s);if(s->trace) ui_puts("deskd: launcher closed\n");
}
static void document_notice(struct session *s,const char *text) {
    snprintf(s->scene.notice,sizeof(s->scene.notice),"%s",text);
    desk_damage_add(&s->damage,(struct desk_rect){0,s->damage.height-96,s->damage.width,96});
}
static void document_show_options(struct session *s,const struct life_document *job) {
    if(s->scene.launcher_open || s->scene.focus<0 || !job->options.count ||
       session_client(s,s->scene.focus)->identity!=job->origin || session_client(s,s->scene.focus)->close_requested)return;
    struct desk_palette_item rows[2*DOCUMENT_HANDLERS+1]={0};
    const struct document_choices *options=&job->options;
    char extension[SRV_BUNDLE_EXTENSION];
    int writable=srv_profile_has_store(&s->profile) && srv_bundle_document_extension(job->path,extension);
    unsigned count=options->count;
    for(unsigned i=0;i<options->count;i++) {
        const struct document_handler *handler=&options->items[i];
        int duplicate=0;
        for(unsigned j=0;j<options->count;j++)
            if(j!=i && !strcasecmp(handler->name,options->items[j].name)) {duplicate=1;break;}
        rows[i].id=i+1;
        if(duplicate)snprintf(rows[i].label,sizeof(rows[i].label),"%.48s · %.40s",handler->name,handler->id);
        else strcpy(rows[i].label,handler->name);
        int preferred=(int)i==options->preferred || (!i && options->preferred<0);
        strcpy(rows[i].detail,preferred?"Default":"Open once");
        if(writable) {
            rows[count].id=count+1;
            if(duplicate)snprintf(rows[count].label,sizeof(rows[count].label),"Always use %.40s · %.40s",handler->name,handler->id);
            else snprintf(rows[count].label,sizeof(rows[count].label),"Always use %s",handler->name);
            snprintf(rows[count].detail,sizeof(rows[count].detail),".%s",extension);count++;
        }
    }
    if(writable && options->saved) {
        rows[count].id=count+1;strcpy(rows[count].label,"Use System Default");count++;
    }
    char title[96];snprintf(title,sizeof(title),"Open With · %.80s",strrchr(job->path,'/')+1);
    launcher_begin(s);
    if(desk_palette_choose(&s->scene.launcher,title,rows,count) &&
       desk_palette_choose(&s->scene.launcher,"Open With",rows,count)) {focus_best(s);return;}
    s->document_identity=job->identity;s->document_options=*options;strcpy(s->document_path,job->path);
    launcher_configure(s);
    if(options->preferred>=0)desk_list_select(&s->scene.launcher.list,options->preferred);
    desk_log("deskd: document-choices path=%s candidates=%u default=%s\n",job->path,options->count,
        options->items[options->preferred<0?0:options->preferred].id);
}
static void document_poll(struct session *s) {
    for(unsigned i=0;i<LIFE_DOCUMENT_SLOTS;i++) {
        struct life_document *job=&s->worker->document[i];
        if(life_state(&job->state)!=LIFE_DONE)continue;
        if(!s->exiting) {
            if(job->action==DOCUMENT_CHOOSE)document_show_options(s,job);
            else if(job->action==DOCUMENT_SAVE) {
                if(job->result) {
                    desk_log("deskd: document-default id=%s path=%s\n",*job->id?job->id:"system",job->path);
                    open_with_handler(s,&job->preferred,job->path,desk_application_for_path(job->path),job->identity);
                } else document_notice(s,"The default app could not be saved. Try again.");
            } else open_with_handler(s,&job->preferred,job->path,desk_application_for_path(job->path),job->identity);
        }
        life_publish(&job->state,LIFE_IDLE);
    }
}
static void document_choice(struct session *s,uint64_t id) {
    char path[SRV_BUNDLE_PATH];strcpy(path,s->document_path);
    unsigned count=s->document_options.count;
    launcher_close(s);
    if(id<=count) {
        open_with_handler(s,&s->document_options.items[id-1],path,0,s->document_identity);return;
    }
    if(id>2*count+1)return;
    const char *key=id==2*count+1?"":s->document_options.items[id-count-1].id;
    if(!life_document_submit(s->worker,DOCUMENT_SAVE,0,&s->profile,path,key,s->document_identity))
        document_notice(s,"The desktop is busy. Try setting the default again.");
}
static void launcher_result(struct session *s,struct desk_palette_result result) {
    struct desk_palette *p=&s->scene.launcher;
    unsigned operation=result.flags&(DESK_EDIT_COPY|DESK_EDIT_CUT|DESK_EDIT_PASTE);
    if(operation) {
        struct desk_text_buffer *text=&p->text;int changed=0;
        size_t lo=text->caret<text->anchor?text->caret:text->anchor,hi=text->caret>text->anchor?text->caret:text->anchor;
        if(operation==DESK_EDIT_PASTE) {
            if(clipboard.length) {
                if(memchr(clipboard.data,'\n',clipboard.length) || memchr(clipboard.data,'\r',clipboard.length) ||
                    desk_text_buffer_insert(text,(const char *)clipboard.data,clipboard.length)<0)
                    desk_palette_message(p,"Clipboard text must fit on one search line.");
                else changed=1;
            }
        } else if(hi>lo && !desk_clipboard_write_local(&clipboard,text->data+lo,hi-lo)) {
            if(operation==DESK_EDIT_CUT) { desk_text_buffer_insert(text,"",0);changed=1; }
        }
        if(changed) { desk_edit_reveal(&p->query);desk_palette_filter(p); }
        launcher_damage(s);
    }
    if(result.flags&DESK_WIDGET_REDRAW) launcher_damage(s);
    if(result.cancel) { launcher_close(s);return; }
    if(!result.id) return;
    if(*s->document_path) {document_choice(s,result.id);return;}
    launcher_close(s);
    if(result.id>=BUNDLE_LAUNCHER_BASE) {
        for(unsigned i=0;i<TOOLKIT_COUNT;i++)
            if((s->toolkit_mask & (1u<<i)) && bundle_launcher_id(toolkit_apps[i].id)==result.id) {
                spawn_app_request(s,0,"",toolkit_apps[i].root);
                return;
            }
        for(unsigned i=0;i<s->bundle_catalog.count;i++)if(bundle_launcher_id(s->bundle_catalog.items[i].id)==result.id) {
            spawn_app_request(s,0,"",s->bundle_catalog.items[i].id);break;
        }
    } else if(result.id<=DESK_APP_COUNT) {
        if(s->trace) desk_log("deskd: launcher application=%u\n",(unsigned)result.id);
        spawn_app(s,result.id,"");
    } else {
        uint64_t identity=result.id-DESK_APP_COUNT;
        for(int i=0;i<session_capacity(s);i++) if(session_client(s,i)->pid && session_client(s,i)->identity==identity && !session_client(s,i)->closing) {
            focus(s,i);if(s->trace) desk_log("deskd: launcher window=%llu id=%llu\n",(unsigned long long)session_client(s,i)->pid,(unsigned long long)session_client(s,i)->window);break;
        }
    }
}
static int switcher_target(const struct session *s,uint64_t identity) {
    for(int i=0;i<session_capacity(s);i++)if(focus_candidate(s,i,1) && session_client(s,i)->identity+DESK_APP_COUNT==identity)return i;
    return -1;
}
static void switcher_step(struct session *s,int reverse) {
    struct desk_palette *p=&s->scene.launcher;
    if(!s->switching) {
        if(s->scene.launcher_open)launcher_close(s);
        launcher_open_for(s,1);if(!s->scene.launcher_open)return;
        struct desk_palette_item inline_items[DESKD_WINDOWS+DESK_APP_COUNT]={0};
        struct desk_palette_item *items=s->palette_build?s->palette_build:inline_items;unsigned count=0;
        int inline_order[DESKD_WINDOWS];int *order=s->scene.order?s->scene.order:inline_order;desktop_stack(&s->scene,order);
        int origin=window_root(s,s->overlay_return),selected=-1;
        for(int n=session_capacity(s)-1;n>=0;n--) {
            int i=order[n];if(!focus_candidate(s,i,1))continue;
            if(i==origin)selected=count;
            struct desk_palette_item *item=&items[count++];item->id=session_client(s,i)->identity+DESK_APP_COUNT;
            snprintf(item->label,sizeof(item->label),"%s",desktop_window_at(&s->scene,i)->title[0]?desktop_window_at(&s->scene,i)->title:"Window");
            snprintf(item->detail,sizeof(item->detail),"%s%s",desk_application_info(desktop_window_at(&s->scene,i)->application)?desk_application_info(desktop_window_at(&s->scene,i)->application)->title:"Application",desktop_window_at(&s->scene,i)->minimized?" · Minimized":"");
        }
        desk_palette_choose(p,"Switch window",items,count);desk_palette_configure(p,(struct desk_rect){0,44,s->damage.width,s->damage.height-120});
        desk_palette_message(p,"Alt-Tab: next · Shift: reverse · release Alt: switch · Esc: cancel");
        desk_list_select(&p->list,selected);desk_ui_focus(&p->ui,2);s->switching=1;
    }
    int selected=p->list.selected;
    for(int n=0;n<p->list.count;n++) {
        selected=selected<0?(reverse?p->list.count-1:0):(selected+(reverse?p->list.count-1:1))%p->list.count;
        if(switcher_target(s,p->visible[selected].id)>=0) {desk_list_select(&p->list,selected);break;}
    }
    launcher_damage(s);
    if(s->trace)desk_log("deskd: switcher selected=%llu count=%d\n",(unsigned long long)(p->list.selected>=0?p->visible[p->list.selected].id:0),p->list.count);
}
static int switcher_key(struct session *s,const struct srv_key_event *key) {
    if(!s->switching)return 0;
    if((key->flags&SRV_KEY_CANCEL) || ((key->flags&SRV_KEY_DOWN_EVENT) && key->usage==SRV_KEY_ESCAPE)) {
        launcher_close(s);return 1;
    }
    if(!(key->modifiers&SRV_KEY_ALT) || ((key->flags&SRV_KEY_DOWN_EVENT) && key->usage==SRV_KEY_ENTER)) {
        struct desk_palette *p=&s->scene.launcher;
        uint64_t identity=p->list.selected>=0?p->visible[p->list.selected].id:0;
        int target=switcher_target(s,identity);launcher_close(s);
        if(target>=0) {focus(s,target);if(s->trace)desk_log("deskd: switcher activated identity=%llu pid=%llu window=%llu\n",(unsigned long long)session_client(s,target)->identity,(unsigned long long)session_client(s,target)->pid,(unsigned long long)session_client(s,target)->window);}
        return 1;
    }
    if((key->flags&SRV_KEY_DOWN_EVENT) && (key->usage==SRV_KEY_TAB || key->usage==SRV_KEY_DOWN || key->usage==SRV_KEY_UP))
        switcher_step(s,key->usage==SRV_KEY_UP || (key->modifiers&SRV_KEY_SHIFT));
    return 1; /* No held-key text/Tab leaks into the outgoing or incoming app. */
}
static int navigation_key(struct session *s,const struct srv_key_event *key) {
    if(switcher_key(s,key))return 1;
    if(!(key->flags&SRV_KEY_DOWN_EVENT) || (key->flags&SRV_KEY_CANCEL))return 0;
    unsigned modifiers=key->modifiers;
    if(key->usage==SRV_KEY_TAB && (modifiers&SRV_KEY_ALT) && !(modifiers&(SRV_KEY_CTRL|SRV_KEY_META))) {
        pointer_cancel(s);context_close(s);switcher_step(s,(modifiers&SRV_KEY_SHIFT)!=0);return 1;
    }
    if(s->scene.launcher_open || s->scene.calendar_open || s->scene.notifications.opened || desk_popup_active(&s->scene.context) || s->scene.menu.open>=0)return 0;
    if(key->usage==SRV_KEY_F2 && (modifiers&SRV_KEY_CTRL) && !(modifiers&(SRV_KEY_META|SRV_KEY_ALT|SRV_KEY_SHIFT))) { /* Ctrl-F2 */
        struct srv_key_event menu=*key;menu.usage=SRV_KEY_F10;menu.modifiers=0;
        pointer_cancel(s);global_menu_result(s,desk_menu_key(&s->scene.menu,&menu));return 1;
    }
    if((modifiers&SRV_KEY_META) && !(modifiers&(SRV_KEY_CTRL|SRV_KEY_ALT))) {
        if(key->usage==0x35) { /* HID grave; Shift reverses same-app cycling. */
            if(s->scene.focus>=0)cycle_windows(s,(modifiers&SRV_KEY_SHIFT)!=0,desktop_window_at(&s->scene,s->scene.focus)->application);
            return 1;
        }
        if(key->usage==0x1a && !(modifiers&SRV_KEY_SHIFT)) { /* HID W; Ctrl-W remains application-owned. */
            if(!(key->flags&SRV_KEY_REPEAT) && s->scene.focus>=0)request_close(s,s->scene.focus);
            return 1;
        }
        if(key->usage==0x10 && !(modifiers&SRV_KEY_SHIFT)) { /* HID M */
            if(!(key->flags&SRV_KEY_REPEAT) && s->scene.focus>=0)minimize(s,s->scene.focus);
            return 1;
        }
    }
    return 0;
}
enum { CALENDAR_GRID=1,CALENDAR_TODAY,CALENDAR_CLOSE };
static void calendar_damage(struct session *s) {
    struct desk_rect r=s->scene.calendar_frame;r.w+=5;r.h+=6;desk_damage_add(&s->damage,r);
    desk_damage_add(&s->damage,desktop_clock_rect(s->damage.width,s->scene.clock));
}
static void calendar_caption(struct session *s) {
    static const char *week[]={"Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"};
    struct desk_date d=s->scene.calendar.selected;
    unsigned day=srv_civil_weekday(srv_civil_days(d.year,d.month,d.day));
    snprintf(s->scene.calendar_date,sizeof(s->scene.calendar_date),"%s · %04d-%02u-%02u",week[day],d.year,d.month,d.day);
    if(s->trace) desk_log("deskd: calendar selected=%04d-%02u-%02u\n",d.year,d.month,d.day);
}
static void calendar_today_update(struct session *s,long utc) {
    int offset=s->preferences.value.utc_offset_minutes,magnitude=offset<0?-offset:offset;
    char zone[32];if(offset) snprintf(zone,sizeof(zone),"UTC%c%02d:%02d",offset<0?'-':'+',magnitude/60,magnitude%60);else strcpy(zone,"UTC");
    struct desk_date date={0};time_t seconds=utc+(long)offset*60;struct tm local;
    if(utc>=0 && seconds>=-62135596800LL && seconds<=253402300799LL && gmtime_r(&seconds,&local))
        date=(struct desk_date){local.tm_year+1900,(unsigned)local.tm_mon+1,(unsigned)local.tm_mday};
    else strcpy(zone,"Clock unavailable");
    int changed=desk_calendar_today(&s->scene.calendar,date);
    if(strcmp(zone,s->scene.calendar_zone)) { strcpy(s->scene.calendar_zone,zone);changed=1; }
    if(s->scene.calendar_open && changed) {
        desk_button_configure(&s->scene.calendar_today,s->scene.calendar_today.frame,desk_date_valid(date));calendar_damage(s);
    }
}
static void calendar_open(struct session *s) {
    context_close(s);
    if(s->scene.notifications.opened) notifications_close(s);
    if(s->exiting || s->scene.calendar_open) return;
    if(s->scene.launcher_open) launcher_close(s);
    s->overlay_return=s->scene.focus;s->overlay_identity=s->scene.focus>=0?session_client(s,s->scene.focus)->identity:0;s->overlay_down=0;pointer_cancel(s);
    desk_menu_cancel(&s->scene.menu);global_menu_damage(s);focus(s,-1);clock_update(s,1);
    if(desk_date_valid(s->scene.calendar.today)) desk_calendar_select(&s->scene.calendar,s->scene.calendar.today);
    struct desk_rect r={s->damage.width-372,52,360,s->damage.height<496?s->damage.height-64:432};s->scene.calendar_frame=r;
    desk_calendar_configure(&s->scene.calendar,(struct desk_rect){r.x+16,r.y+48,r.w-32,r.h-144},1,0);
    desk_button_configure(&s->scene.calendar_today,(struct desk_rect){r.x+16,r.y+r.h-44,92,28},desk_date_valid(s->scene.calendar.today));
    desk_button_configure(&s->scene.calendar_close,(struct desk_rect){r.x+r.w-100,r.y+r.h-44,84,28},1);
    desk_ui_layout_changed(&s->scene.calendar_ui);desk_ui_window_focus(&s->scene.calendar_ui,1);desk_ui_focus(&s->scene.calendar_ui,CALENDAR_GRID);
    s->scene.calendar_open=1;calendar_caption(s);calendar_damage(s);
    if(s->trace) ui_puts("deskd: calendar opened\n");
}
static void calendar_close(struct session *s) {
    if(!s->scene.calendar_open) return;
    calendar_damage(s);desk_ui_window_focus(&s->scene.calendar_ui,0);s->scene.calendar_open=0;
    if(s->overlay_down) s->pointer_blocked=1;
    int i=s->overlay_return;if(!window_lifetime_valid(s,i,s->overlay_identity))i=-1;
    if(i>=0)focus(s,i);else focus_best(s);if(s->trace) ui_puts("deskd: calendar closed\n");
}
static void calendar_action(struct session *s,struct desk_action a) {
    if(a.id==CALENDAR_TODAY && (a.flags&DESK_WIDGET_ACTIVATED)) {
        if(desk_calendar_select(&s->scene.calendar,s->scene.calendar.today)>0) a.flags|=DESK_WIDGET_CHANGED;
        desk_ui_focus(&s->scene.calendar_ui,CALENDAR_GRID);a.flags|=DESK_WIDGET_REDRAW;
    }
    if(a.flags&DESK_WIDGET_CHANGED) calendar_caption(s);
    if(a.flags&DESK_WIDGET_REDRAW) calendar_damage(s);
    if(a.id==CALENDAR_CLOSE && (a.flags&DESK_WIDGET_ACTIVATED)) calendar_close(s);
}

static int notifications_shortcut(const struct srv_key_event *key) {
    return (key->flags&SRV_KEY_DOWN_EVENT) && !(key->flags&SRV_KEY_REPEAT) &&
        (key->modifiers&SRV_KEY_META) && (key->modifiers&SRV_KEY_SHIFT) &&
        !(key->modifiers&(SRV_KEY_CTRL|SRV_KEY_ALT)) && key->usage==17;
}
static void notifications_damage(struct session *s) {
    struct desktop_notice_view *v=&s->scene.notifications;
    desk_damage_add(&s->damage,(struct desk_rect){0,0,s->damage.width,44});
    struct desk_rect r=v->toast_frame;r.w+=5;r.h+=6;desk_damage_add(&s->damage,r);
    if(v->opened) { r=v->frame;r.w+=5;r.h+=6;desk_damage_add(&s->damage,r); }
}
static void notifications_open(struct session *s) {
    context_close(s);
    if(s->exiting || s->scene.notifications.opened) return;
    if(s->scene.launcher_open) launcher_close(s);
    if(s->scene.calendar_open) calendar_close(s);
    s->overlay_return=s->scene.focus;s->overlay_identity=s->scene.focus>=0?session_client(s,s->scene.focus)->identity:0;s->overlay_down=0;pointer_cancel(s);
    desk_menu_cancel(&s->scene.menu);global_menu_damage(s);focus(s,-1);
    desktop_notice_view_configure(&s->scene.notifications,s->damage.width,s->damage.height);
    desktop_notice_view_open(&s->scene.notifications);notifications_damage(s);
    if(s->trace) desk_log("deskd: notifications opened count=%u\n",s->scene.notifications.store.count);
}
static void notifications_close(struct session *s) {
    if(!s->scene.notifications.opened) return;
    notifications_damage(s);desktop_notice_view_close(&s->scene.notifications);
    if(s->overlay_down) s->pointer_blocked=1;
    int i=s->overlay_return;if(!window_lifetime_valid(s,i,s->overlay_identity))i=-1;
    if(i>=0)focus(s,i);else focus_best(s);if(s->trace) ui_puts("deskd: notifications closed\n");
}
static void notifications_apply(struct session *s,struct desktop_notice_action result) {
    if(result.close) notifications_close(s);
    if(result.application) {
        int owner=-1;for(int i=0;i<session_capacity(s);i++) if(session_client(s,i)->pid==result.owner && (!result.window || session_client(s,i)->window==result.window) && !session_client(s,i)->closing) owner=i;
        if(owner>=0 && !result.target[0]) focus(s,owner);else spawn_app(s,result.application,result.target);
        if(s->trace) desk_log("deskd: notification opened owner=%llu application=%u\n",(unsigned long long)result.owner,result.application);
    }
    notifications_damage(s);
}
static void notifications_action(struct session *s,struct desk_action action) {
    if(!action.flags) return;
    notifications_apply(s,desktop_notice_view_action(&s->scene.notifications,action));
    if(s->trace && (action.flags&DESK_WIDGET_ACTIVATED)) desk_log("deskd: notification action=%u count=%u\n",action.id,s->scene.notifications.store.count);
}
static int notifications_toast_visible(const struct session *s) {
    return s->scene.notifications.toast_id && !s->scene.notifications.opened && !s->scene.launcher_open && !s->scene.calendar_open && s->scene.menu.open<0 && !desk_popup_active(&s->scene.context);
}
static void notifications_tick(struct session *s) {
    long us=srv_monotonic_us();int changed=desktop_notice_view_tick(&s->scene.notifications,us<0?0:(uint64_t)us);
    int visible=notifications_toast_visible(s);
    if(changed || visible!=s->notice_visible) notifications_damage(s);
    s->notice_visible=visible;desk_ui_window_focus(&s->scene.notifications.toast_ui,visible);
}
static int capture_shortcut(const struct srv_key_event *key) {
    return (key->flags&SRV_KEY_DOWN_EVENT) && !(key->flags&SRV_KEY_REPEAT) &&
        (key->modifiers&SRV_KEY_META) && (key->modifiers&SRV_KEY_SHIFT) &&
        !(key->modifiers&(SRV_KEY_CTRL|SRV_KEY_ALT)) && key->usage==32;
}
static void capture_notice(struct session *s,int success,const char *message) {
    struct desk_notification text={0};strcpy(text.title,success?"Screenshot saved":"Screenshot not saved");
    snprintf(text.message,sizeof(text.message),"%s",message);
    uint64_t id;long us=srv_monotonic_us();
    if(desktop_notification_add(&s->scene.notifications.store,UINT64_MAX,DESK_APP_FILES,++s->capture_serial,
        us<0?0:(uint64_t)us,success?DESK_NOTICE_SUCCESS:DESK_NOTICE_WARNING,&text,&id)>0) {
        if(success) { char folder[160];snprintf(folder,sizeof(folder),"%s/Screenshots",s->home?s->home:DESK_RAM_HOME);
            desktop_notification_target(&s->scene.notifications.store,id,folder); }
        desktop_notice_view_arrived(&s->scene.notifications,id,us<0?0:(uint64_t)us);notifications_damage(s);
    }
}
static void capture_request(struct session *s) {
    if(s->exiting || s->capture.busy || s->capture_pending) return;
    if(!desk_capture_bytes(s->damage.width,s->damage.height)) {
        capture_notice(s,0,"This display exceeds the 8 MiB capture limit.");return;
    }
    s->capture_pending=1;
}
static struct capture_trace capture_snapshot(const struct session *s,uint64_t now) {
    const struct desk_capture_job *j=&s->capture;
    struct capture_trace c={.pid=j->pid,.retiring=j->retiring_pid,.sent=j->sent,
        .total=sizeof(j->request)+desk_capture_bytes(j->request.width,j->request.height),.received=j->received,
        .age_us=j->started_us?((j->finished_us?j->finished_us:now)-j->started_us):0,
        .progress_age_us=j->last_progress_us && !j->finished_us?now-j->last_progress_us:0,.bytes=j->progress_bytes,
        .started_us=j->started_us,.finished_us=j->finished_us,
        .cleanup_us=j->cleanup_us,.close_us=j->close_us,.unmap_us=j->unmap_us,.reap_us=j->reap_us,
        .transfer=j->transfer,
        .cleanup_pending=s->capture_owner?capture_owner_state(s->capture_owner)==CAPTURE_OWNER_RETIRING:
            s->worker && life_state(&s->worker->capture.state)!=LIFE_IDLE,
        .id=j->request.id,.busy=j->busy,.pending=s->capture_pending || (s->capture_owner?
            (capture_owner_state(s->capture_owner)==CAPTURE_OWNER_PREPARING || capture_owner_state(s->capture_owner)==CAPTURE_OWNER_PREPARED):
            (s->worker && life_state(&s->worker->prepare.state)!=LIFE_IDLE)),.phase=j->phase,.frames=j->progress_frames,
        .finished=s->capture_finished,.status=j->response.status};
    memcpy(c.phases,j->phase_us,sizeof(c.phases));return c;
}
static struct operation_trace operation_snapshot(const struct session *s,uint64_t now) {
    struct operation_trace t={.message=s->message,.ready_worst=s->ready_worst,.close_worst=s->close_worst,.at_us=now,.requests=s->launch_requests,.started=s->launch_started,.refused=s->launch_refused,
        .cache_bytes=s->cache_bytes,.cache_reuses=s->cache_reuses,
        .last_pid=s->last_launch_pid,.last_exec_us=s->last_exec_us,.pending_opens=s->pending_opens,.exiting=s->exiting,
        .exit_age_us=s->exiting && s->exit_started_us?now-s->exit_started_us:0,
        .preferences=s->preferences.job.busy || s->preferences.dirty,.capture=capture_snapshot(s,now),.slowest=s->slowest_capture,
        .capture_history=s->capture_history};
    /* Preserve observed Close progress even if a deadline aborts this lifetime.
     * Zero remains unobserved; never manufacture a completed Close record. */
    if(t.ready_worst.pid && t.ready_worst.pid==s->current_lifetime.pid &&
       t.ready_worst.begin_us==s->current_lifetime.begin_us)t.ready_worst=s->current_lifetime;
    for(unsigned n=0;n<2;n++)if(s->retained_cache[n].job) {
        t.cache_retained++;t.cache_retained_bytes+=(uint64_t)s->retained_cache[n].width*s->retained_cache[n].height*4;
    }
    if(s->worker) {
        for(unsigned n=0;n<LIFE_LAUNCH_SLOTS;n++) {
            const struct life_launch *j=&s->worker->launch[n];unsigned state=life_state(&j->state);
            t.queued+=state==LIFE_QUEUED;t.done+=state==LIFE_DONE;
            if(state && now>=j->queued_us && now-j->queued_us>=t.launch_age_us) {
                t.launch_age_us=now-j->queued_us;t.oldest_app=j->application;t.oldest_state=state;
            }
        }
        for(unsigned n=0;n<LIFE_MEMORY_SLOTS;n++)t.memory+=life_state(&s->worker->memory[n].state)!=LIFE_IDLE;
        for(unsigned n=0;n<LIFE_REAP_SLOTS;n++) {
            const struct life_reap *r=&s->worker->reap[n];unsigned state=life_state(&r->state);
            t.reap_queued+=state==LIFE_QUEUED;t.reap_running+=state==LIFE_RUNNING;t.reap_done+=state==LIFE_DONE;
            if(state==LIFE_IDLE || now<r->queued_us || (t.reap_pid && now-r->queued_us<t.reap_queue_age_us))continue;
            t.reap_pid=r->pid;t.reap_state=state;t.reap_queue_age_us=now-r->queued_us;
            t.reap_run_age_us=0;t.reap_completed_us=0;
            if((state==LIFE_RUNNING || state==LIFE_DONE) && now>=r->begin_us)t.reap_run_age_us=now-r->begin_us;
            if(state==LIFE_DONE && r->end_us>=r->begin_us)t.reap_completed_us=r->end_us-r->begin_us;
        }
    }
    for(int i=0;i<session_capacity(s);i++) {
        const struct client *c=session_client(s,i);if(!c->pid)continue;
        t.live++;t.awaiting+=!!(c->awaiting || c->configure);t.closing+=!!c->closing;t.close_requested+=!!c->close_requested;
        if(c->close_requested && now>=c->close_request_us && now-c->close_request_us>=t.close_age_us) {t.close_pid=c->pid;t.close_window=c->window;t.close_age_us=now-c->close_request_us;}
    }
    return t;
}
static void capture_tick(struct session *s,const uint32_t *pixels) {
    int result=0;
    if(s->capture.pid)s->capture_worker_pid=s->capture.pid;
    if(s->capture_owner) {
        result=capture_owner_poll(s->capture_owner,&s->capture,&s->capture_worker_pid);
        if(s->capture.pid)s->capture_worker_pid=s->capture.pid;
        if(!result && capture_owner_state(s->capture_owner)==CAPTURE_OWNER_PREPARED) {
            if(capture_owner_snapshot(s->capture_owner,&s->capture,pixels,s->damage.width,s->damage.height)>0)
                desk_log("deskd: screenshot captured path=%s width=%d height=%d\n",s->capture.request.path,s->damage.width,s->damage.height);
        }
    } else {
    if(s->worker && life_state(&s->worker->prepare.state)!=LIFE_IDLE) {
        int prepared;
        if(!life_prepare_take(s->worker,&s->capture,&prepared))return;
        s->capture_worker_pid=s->capture.pid;
        if(prepared)result=-1;
        else if(desk_capture_job_snapshot(&s->capture,pixels,s->damage.width,s->damage.height)) {
            /* A changed/vanished canvas cannot be copied with stale bounds.
             * Close and retire through the existing owner; no bytes were sent. */
            (void)life_capture_submit(s->worker,&s->capture,-1);
        } else desk_log("deskd: screenshot captured path=%s width=%d height=%d\n",s->capture.request.path,s->damage.width,s->damage.height);
    }
    if(!result && s->worker) {
        result=life_capture_take(s->worker,&s->capture);
        if(!result && life_state(&s->worker->capture.state)==LIFE_IDLE) {
            int completed=desk_capture_job_poll_transfer(&s->capture);
            if(completed)(void)life_capture_submit(s->worker,&s->capture,completed);
        }
    } else if(!result)result=desk_capture_job_poll(&s->capture);
    }
    if(result) {
        int success=result>0 && !s->capture.response.status;
        s->capture_success=success;s->capture_finished++;
        uint64_t retired=(uint64_t)srv_monotonic_us();
        struct capture_trace captured=capture_snapshot(s,retired);
        capture_history_record(&s->capture_history,&captured,s->capture_worker_pid,retired,result);
        if(captured.age_us>=s->slowest_capture.age_us)s->slowest_capture=captured;
        const char *name=strrchr(s->capture.request.path,'/');
        capture_notice(s,success,success?(name?name+1:s->capture.request.path):"Save or verification failed. Check Files.");
        desk_log("deskd: screenshot %s status=%u path=%s\n",success?"saved":"failed",s->capture.response.status,s->capture.request.path);
        global_menu_rebuild(s);
    }
    if(!s->capture_pending) return;
    char path[DESK_CAPTURE_PATH],date[32]="undated";long us=srv_realtime_us();
    time_t seconds=us<0?0:us/1000000;struct tm utc;
    if(us>=0 && gmtime_r(&seconds,&utc)) strftime(date,sizeof(date),"%Y%m%d-%H%M%S",&utc);
    int path_length=snprintf(path,sizeof(path),"%s/Screenshots/Screen-%s-%llu-%u.bmp",s->home?s->home:DESK_RAM_HOME,date,(unsigned long long)srv_getpid(),s->capture.next_id+1);
    if(path_length<0 || (size_t)path_length>=sizeof(path)) {
        s->capture_pending=0;capture_notice(s,0,"The profile path is too long for this screenshot name.");return;
    }
    if(s->capture_owner) {
        if(capture_owner_submit(s->capture_owner,&s->capture,s->damage.width,s->damage.height,path)) {
            s->capture_pending=0;global_menu_rebuild(s);
        }
        return;
    }
    if(s->worker) {
        if(life_prepare_submit(s->worker,&s->capture,s->damage.width,s->damage.height,path)) {
            s->capture_pending=0;global_menu_rebuild(s);
        }
        return;
    }
    s->capture_pending=0;
    if(desk_capture_job_start(&s->capture,pixels,s->damage.width,s->damage.height,path)) {
        s->capture_success=0;s->capture_finished++;capture_notice(s,0,"The capture worker could not start.");
    }
    else desk_log("deskd: screenshot captured path=%s width=%d height=%d\n",path,s->damage.width,s->damage.height);
    global_menu_rebuild(s);
}
#include "display_settings.h"

static void notification_received(struct session *s,int i,const struct desk_packet *p) {
    struct client *c=session_client(s,i);
    if(!s->scene.apps || c->closing || s->exiting || !p->serial) return;
    c->notice_ack_serial=p->serial;c->notice_ack_pending=1;
    if(p->serial<=c->notice_last) { c->notice_ack_result=p->serial==c->notice_last?c->notice_last_result:1;return; }
    c->notice_last=p->serial;c->notice_last_result=c->notice_ack_result=1;
    uint64_t now=srv_ticks();struct desk_notification text;memcpy(&text,p->text,sizeof(text));
    if(p->generation || p->surface || p->width || p->height || p->x || p->y || p->input_serial ||
        !desktop_notification_valid(&text,p->value) || (c->notice_has_time && (now<c->notice_at || now-c->notice_at<100))) return;
    long us=srv_monotonic_us();uint64_t id;
    int added=desktop_notification_add_window(&s->scene.notifications.store,c->pid,c->window,desktop_window_at(&s->scene,i)->application,p->serial,us<0?0:(uint64_t)us,p->value,&text,&id);
    if(added<0) return;
    c->notice_ack_result=c->notice_last_result=0;c->notice_at=now;c->notice_has_time=1;
    if(added) { desktop_notice_view_arrived(&s->scene.notifications,id,us<0?0:(uint64_t)us);notifications_damage(s); }
    if(s->trace) desk_log("deskd: notification accepted owner=%llu id=%llu count=%u\n",(unsigned long long)c->pid,(unsigned long long)id,s->scene.notifications.store.count);
}
static void close_client(struct session *s,int i) {
    if(cooperative_process(s,session_client(s,i)->pid) && !session_client(s,i)->retiring) {
        request_close(s,i);return;
    }
    if (pointer_owned(s,i)) {
        s->pointer_pid=0; s->pointer_blocked=1;
    }
    if (!session_client(s,i)->closing) {
        session_client(s,i)->closing=1;
        session_client(s,i)->close_sent=0;
        session_client(s,i)->progress=srv_ticks();
    }
}
static int launch_segment(struct client *client,uint64_t sender,const struct desk_packet *p) {
    if(!p->serial) {
        client->launch_identity=desk_handoff_get(p);
        client->launch_length=0;client->launch_application=p->value;client->launch_intent=(unsigned)p->surface;client->launch_source=sender;
    }
    if(client->launch_source!=sender)return -1;
    if(!desk_identity_valid(client->launch_identity) ||
       !desk_identity_equal(client->launch_identity,desk_handoff_get(p)) ||
       p->serial!=client->launch_length || !p->height || p->height>sizeof(p->text) ||
       p->height>sizeof(client->launch_path)-client->launch_length ||
       p->value!=client->launch_application || p->surface!=client->launch_intent || p->width>1) {
        client->launch_length=0;return -1;
    }
    memcpy(client->launch_path+client->launch_length,p->text,p->height);
    client->launch_length+=p->height;
    if(!p->width)return 0;
    unsigned length=client->launch_length;
    client->launch_length=0;
    if(client->launch_identity.device && (client->launch_path[0]!='/' ||
       (!client->launch_intent && !client->launch_application) || client->launch_intent==DESK_LAUNCH_TERMINAL))return -1;
    return client->launch_path[length-1]==0 && strlen(client->launch_path)==length-1?1:-1;
}
static struct client *terminal_launch_client(struct session *s,uint64_t pid) {
    for(unsigned depth=0;pid && depth<8;depth++) {
        int child=child_index(s,pid);
        if(child>=0) {
            if(*session_child_apps(s,child)!=DESK_APP_TERMINAL)return NULL;
            for(int i=0;i<session_capacity(s);i++) {
                struct client *client=session_client(s,i);
                if(client->pid==pid && !client->closing && !client->close_requested)return client;
            }
            return NULL;
        }
        struct srv_process_info info;
        if(srv_proc_list(SRV_PROC_LIST_BY_PID|pid,&info)<=0 || info.pid!=pid || !strcmp(info.state,"exited"))
            return NULL;
        pid=info.parent_pid;
    }
    return NULL;
}
static void terminal_launch(struct session *s,uint64_t pid,const struct desk_packet *p) {
    struct client *client=s->scene.apps && !s->exiting && !p->value?terminal_launch_client(s,pid):NULL;
    int state=client?launch_segment(client,pid,p):-1;
    if(!state)return;
    struct desk_packet reply=desk_packet_new(DESK_OPEN_REPLY);
    reply.surface=DESK_LAUNCH_TERMINAL;reply.value=DESK_OPEN_INVALID;
    if(state>0 && client->launch_path[0]=='/' && srv_bundle_named(client->launch_path) &&
       !spawn_app_request(s,0,"",client->launch_path))reply.value=DESK_OPEN_OK;
    (void)desk_send(pid,&reply);
}
static void incoming(struct session *s,uint64_t pid,struct desk_packet *p) {
    if(p->type==DESK_LAUNCH && p->surface==DESK_LAUNCH_TERMINAL) {terminal_launch(s,pid,p);return;}
    int child=child_index(s,pid);if(!p->window)return;
    if(s->startup_trace && p->type==DESK_OPEN)desk_log("desktop-open: pid=%llu child=%d window=%llu flags=%u generation=%llu mode=%u at_us=%llu\n",
        (unsigned long long)pid,child,(unsigned long long)p->window,p->value,(unsigned long long)p->generation,
        child<0?0:*session_child_mode(s,child),(unsigned long long)srv_monotonic_us());
    if(child<0 && p->type==DESK_OPEN && s->worker) {
        int launching=0;
        for(unsigned n=0;n<LIFE_LAUNCH_SLOTS;n++)launching|=life_state(&s->worker->launch[n].state)!=LIFE_IDLE;
        if(launching && s->pending_opens<LIFE_LAUNCH_SLOTS) {
            s->pending_open[s->pending_opens].pid=pid;s->pending_open[s->pending_opens++].packet=*p;
        }
        return;
    }
    int i;
    for(i=0;i<session_capacity(s);i++)if(session_client(s,i)->pid==pid && session_client(s,i)->window==p->window)break;
    if(p->type==DESK_OPEN) {
        if(child<0)return;
        if(session_child_reply(s,child)->type)return; /* One creation credit per connection. */
        int managed=(p->value&DESK_OPEN_CONNECTION)!=0;
        if(!(*session_child_mode(s,child)))(*session_child_mode(s,child))=managed?2:1;
        if(managed) {
            (*session_child_reply(s,child))=desk_packet_new(DESK_OPEN_REPLY);
            session_child_reply(s,child)->window=p->window;session_child_reply(s,child)->value=DESK_OPEN_INVALID;
            (*session_child_reply_blocked(s,child))=0;
        }
        if((p->value&~(DESK_OPEN_CONNECTION|DESK_OPEN_MODAL|DESK_OPEN_OUTPUT_VIEW|DESK_OPEN_WINDOW_STATE)) ||
           ((p->value&(DESK_OPEN_MODAL|DESK_OPEN_OUTPUT_VIEW|DESK_OPEN_WINDOW_STATE)) && !managed) || (*session_child_mode(s,child))!=(unsigned)(managed?2:1) ||
           (!managed && p->window!=DESK_DEFAULT_WINDOW) || i<session_capacity(s))return;
        if(managed && p->window<=(*session_child_last_window(s,child)))return;
        (*session_child_last_window(s,child))=p->window;
        int parent=-1;
        if(p->value&DESK_OPEN_MODAL) {
            for(int j=0;j<session_capacity(s);j++) {
                const struct client *candidate=session_client(s,j);
                if(candidate->pid!=pid || candidate->window!=p->generation || candidate->closing)continue;
                if(candidate->parent_window) {
                    int root=modal_parent(s,j);
                    if(!(p->value&DESK_OPEN_WINDOW_STATE) || !candidate->report_state || root<0 ||
                       session_client(s,root)->parent_window || session_client(s,root)->closing ||
                       !session_client(s,root)->report_state)continue;
                }
                parent=j;
            }
            if(parent<0 || modal_child(s,parent)>=0)return;
            if(s->refuse_dialogs) {
                session_child_reply(s,child)->value=DESK_OPEN_MEMORY;
                desk_log("deskd: dialog admission refused parent=%llu\n",(unsigned long long)p->generation);return;
            }
        } else if(p->generation)return;
        for(i=0;i<session_capacity(s);i++)if(!session_client(s,i)->pid)break;
        if((i==session_capacity(s) && !windows_grow(s)) || s->window_serial>=UINT32_MAX-GLOBAL_WINDOW) {
            if(managed)session_child_reply(s,child)->value=DESK_OPEN_CAPACITY;
            resource_trace(s,"window-capacity");return;
        }
        struct desktop_window *w=desktop_window_at(&s->scene,i);
        session_client(s,i)->pid=pid;session_client(s,i)->window=p->window;session_client(s,i)->identity=++s->window_serial;session_client(s,i)->managed=managed;session_client(s,i)->clipboard.pid=pid;session_client(s,i)->clipboard.window=p->window;session_client(s,i)->preferences_dirty=s->scene.apps;
        session_client(s,i)->report_view=(p->value&DESK_OPEN_OUTPUT_VIEW)!=0;
        session_client(s,i)->report_state=(p->value&DESK_OPEN_WINDOW_STATE)!=0;
        session_client(s,i)->cooperative_close=cooperative_process(s,pid);
        w->visible=1;w->dialog=parent>=0;session_client(s,i)->parent_window=parent<0?0:p->generation;
        for(int n=0;n<children_capacity(s);n++) if((*session_children(s,n))==pid) w->application=(*session_child_apps(s,n));
        struct desk_rect view=parent>=0?window_viewport(s,desktop_window_at(&s->scene,parent)->frame):
            viewport_at(s,s->scene.cursor_x,s->scene.cursor_y);
        w->frame.x=view.x+32+24*(i%4); w->frame.y=view.y+64+24*(i%4);
        if(!s->scene.apps) { w->frame.x=view.x+32+40*i;w->frame.y=view.y+64+36*i; }
        memcpy(w->title,p->text,sizeof(p->text)); w->title[sizeof(p->text)]=0;
        int max_width=clamp(view.x+view.w-w->frame.x-8,280,DESK_MAX_WIDTH);
        int max_height=clamp(view.y+view.h-w->frame.y-(s->scene.apps?125:85),240,DESK_MAX_HEIGHT);
        if(!configure(s,i,clamp(p->width,280,max_width),clamp(p->height,240,max_height))) {
            if(managed) { session_child_reply(s,child)->value=DESK_OPEN_MEMORY;forget(s,i); }
            else close_client(s,i);
            return;
        }
        if(parent>=0) {
            struct desk_rect origin=desktop_window_at(&s->scene,parent)->frame;
            w->frame.x=origin.x+(origin.w-w->frame.w)/2;
            w->frame.y=origin.y+44;
        }
        if(parent>=0 || s->layout.views[0].w) {
            int right=view.x+view.w-w->frame.w,bottom=view.y+view.h-100-w->frame.h;
            w->frame.x=right<view.x?view.x:clamp(w->frame.x,view.x,right);
            w->frame.y=bottom<view.y+44?view.y+44:clamp(w->frame.y,view.y+44,bottom);
        }
        if(managed)session_child_reply(s,child)->value=DESK_OPEN_OK;
        focus(s,i);
        if(parent<0 && session_client(s,i)->report_state)
            window_modes(s,i,DESK_WINDOW_MODES,p->surface&DESK_WINDOW_MODES);
        /* Save/Discard/Cancel and its picker must remain interactive while
         * exiting. A late root joins cooperative shutdown, never forced close. */
        if(s->exiting && parent<0)request_close(s,i);
        desk_log("deskd: opened pid=%llu window=%d id=%llu parent=%llu\n",(unsigned long long)pid,i,(unsigned long long)p->window,(unsigned long long)session_client(s,i)->parent_window);
        if(s->trace)desk_log("deskd: geometry pid=%llu window=%llu frame=%d,%d,%d,%d\n",(unsigned long long)pid,(unsigned long long)p->window,w->frame.x,w->frame.y,w->frame.w,w->frame.h);
        resource_trace(s,"opened");
        return;
    }
    if(i==session_capacity(s))return;
    struct client *c=session_client(s,i); struct desktop_window *w=desktop_window_at(&s->scene,i);
    if(p->type==DESK_WINDOW_REQUEST) {window_request(s,i,p);return;}
    if(p->type==DESK_TEXT_DROP) {receive_text_drop(s,i,p);return;}
    if(p->type==DESK_DISPLAY) {display_received(s,i,p);return;}
    if(p->type==DESK_RESIZE_REFUSED) {
        if(s->display.trial && c->awaiting && p->generation==c->generation)s->display.abort=1;
        if(!c->awaiting || p->generation!=c->generation || !w->pixels)return;
        /* A stale commit may have been released after the client replaced
         * its canvas. Its retained size can then differ from our front.
         * Reissue the published geometry once, never client-supplied bounds.
         * If that recovery itself fails, do not generate a configure loop. */
        int same_front=p->width==(unsigned)w->width && p->height==(unsigned)w->height;
        int overlapping=c->sent_generation==p->generation && !c->configure &&
            !s->display.trial && p->value==session_scale(s) &&
            p->width>=280 && p->width<=DESK_MAX_WIDTH && p->height>=240 && p->height<=DESK_MAX_HEIGHT &&
            (w->frame.w!=w->width+2 || w->frame.h!=w->height+45);
        if(same_front || overlapping) {
            struct desk_rect origin=c->resize_origin,restore=c->resize_restore;int maximized=c->resize_maximized;
            damage_window(s,i);
            if(configure(s,i,w->width,w->height)) {
                w->frame=origin;w->restore=restore;w->maximized=maximized;damage_window(s,i);global_menu_rebuild(s);memory_notice(s);
                desk_log("deskd: resize restored pid=%llu generation=%llu\n",(unsigned long long)pid,(unsigned long long)c->generation);
            }
        }
        return;
    }
    if (p->type==DESK_CLOSE) {
        if(c->managed) { c->retiring=1;close_client(s,i); }else forget(s,i);
        return;
    }
    if(p->type==DESK_APP_SERVICE) {
        if(!c->parent_window && desk_application_services_valid(w->application,p->value))c->service_bits=p->value;
        return;
    }
    if(p->type==DESK_OPEN_DOCUMENT_REPLY) {
        if(!c->open_request || p->serial!=c->open_request || p->value>1)return;
        char path[160];strcpy(path,c->open_path);c->open_request=0;
        desk_log("deskd: document-route reply pid=%llu accepted=%u\n",(unsigned long long)pid,p->value==0);
        if(p->value && !s->exiting && !c->closing) {
            if(w->application)spawn_app_request_with_fallback(s,w->application,path,"",0,c->open_identity);
            else document_notice(s,"The editor could not accept the file.");
        }
        return;
    }
    if(p->type==DESK_NOTIFY) { notification_received(s,i,p);return; }
    if(p->type==DESK_MENU_SET) {
        if(s->scene.apps && desk_menu_receive(&c->menus,p) && s->scene.focus==i) global_menu_rebuild(s);
        return;
    }
    if(p->type==DESK_CLIPBOARD_SET || p->type==DESK_CLIPBOARD_GET) {
        if(s->scene.apps || s->ram_text) desk_clipboard_request(&clipboard,&c->clipboard,s->scene.focus==i,p,srv_ticks());
        return;
    }
    if(p->type==DESK_AUDIO) {
        int result=-1;struct srv_audio_status audio={0};
        (void)gui_audio(SRV_AUDIO_QUERY,0,&audio);
        if(p->serial && s->scene.apps &&
           (p->value==SRV_AUDIO_QUERY || (w->application==DESK_APP_SETTINGS && s->scene.focus==i)))
            result=gui_audio(p->value,p->width,&audio);
        c->audio_reply=desk_packet_new(DESK_AUDIO);c->audio_reply.serial=p->serial;
        c->audio_reply.value=result?1:0;memcpy(c->audio_reply.text,&audio,sizeof(audio));
        if(p->value) desk_log("deskd: audio operation=%u value=%u result=%d state=%u\n",p->value,p->width,result,audio.state);
        return;
    }
    if(p->type==DESK_BRIGHTNESS) {
        int result=-1;
        c->brightness_reply=desk_packet_new(DESK_BRIGHTNESS);
        if(p->serial && s->scene.apps && w->application==DESK_APP_SETTINGS) {
            bool focus=s->scene.focus==i;
            if(!p->value || (!p->width && focus && p->value>=5 && p->value<=100))
                result=gui_brightness(p->value);
            /* Width encodes the keyboard command plus one. Zero queries.
             * Height advertises available, awaiting baseline or unavailable. */
            if(s->keyboard_range) {
                if(p->width && p->width<=256 && focus && !p->value) {
                    int requested=gui_brightness(SRV_LIGHT_KBD_SET+p->width-1);
                    if(s->air71_range)
                        desk_log("air71-slider: requested=%u result=%d\n",p->width-1,requested);
                }
                int level=gui_brightness(SRV_LIGHT_KBD_QUERY);
                c->brightness_reply.height=level==-1?3:level==-2 && (s->range_trial || s->air61_light || s->air71_range)?2:1;
                c->brightness_reply.width=level>=0?(unsigned)level+1:0;
            }
        }
        c->brightness_reply.serial=p->serial;c->brightness_reply.value=(uint32_t)result;
        if(p->value) desk_log("deskd: brightness requested=%u result=%d\n",p->value,result);
        return;
    }
    if(p->type==DESK_WALLPAPER_REMOVE) {
        wallpaper_removal_start(s,i,p,srv_ticks());return;
    }
    if(p->type==DESK_PREFERENCES_SET) {
        /* Always answer with authoritative state, including rejected requests. */
        c->preferences_dirty=1;
        unsigned blocked=DESK_PREF_DISPLAY;
        if(s->wallpaper_removal.phase) blocked|=DESK_PREF_WALLPAPER|DESK_PREF_IMAGE_WALLPAPER|DESK_PREF_WALLPAPER_CYCLE;
        if(s->scene.apps && w->application==DESK_APP_SETTINGS && s->scene.focus==i && !(p->value&blocked)) {
            struct desk_preferences value;memcpy(&value,p->text,sizeof(value));
            int changed=desktop_preferences_set(&s->preferences,&value,p->value,srv_ticks());
            if(changed>0) preferences_changed(s);else if(!changed) c->preferences_dirty=1;
        }
        return;
    }
    if(p->type==DESK_CANCEL_CLOSE) {
        c->close_requested=0;
        if((s->session_child || s->usb_home) && s->exiting) {
            session_end_cancel(s,"app",pid);
        }
        s->exiting=0;global_menu_rebuild(s);return;
    }
    if(p->type==DESK_TITLE) {
        memcpy(w->title,p->text,sizeof(p->text));w->title[sizeof(p->text)]=0;
        damage_window(s,i);
        global_menu_rebuild(s);
        if(s->scene.focus==i) desk_damage_add(&s->damage,(struct desk_rect){0,0,s->damage.width,44});
        return;
    }
    if(p->type==DESK_LAUNCH && s->scene.apps && !s->exiting) {
        if((!p->surface || p->surface==DESK_LAUNCH_DOCUMENT_OPEN || p->surface==DESK_LAUNCH_DOCUMENT_CHOOSE || p->surface==DESK_LAUNCH_DOCUMENT_DROP) &&
           launch_segment(c,pid,p)>0) {
            if(p->surface) {
                unsigned app=desktop_window_at(&s->scene,i)->application;
                if(app!=DESK_APP_FILES || c->parent_window || c->close_requested || c->launch_path[0]!='/')return;
                if(p->surface==DESK_LAUNCH_DOCUMENT_DROP) {
                    receive_file_drop(s,i,p->value,c->launch_path,c->launch_identity);
                    return;
                }
                if(p->value)return;
                unsigned action=p->surface==DESK_LAUNCH_DOCUMENT_CHOOSE?DOCUMENT_CHOOSE:DOCUMENT_OPEN;
                if(!life_document_submit(s->worker,action,c->identity,&s->profile,c->launch_path,"",c->launch_identity))
                    document_notice(s,"The desktop is busy. Try opening the file again.");
            } else if(!c->launch_application) {
                if(c->launch_path[0]=='/' && srv_bundle_named(c->launch_path))
                    spawn_app_request(s,0,"",c->launch_path);
            } else if(c->launch_application==DESK_APP_SETTINGS && !strcmp(c->launch_path,"--reload-idle-lock")) {
                if(s->account_session && w->application==DESK_APP_SETTINGS)s->idle_lock_minutes=srv_account_lock_minutes(s->home);
            } else if(c->launch_application==DESK_APP_SETTINGS && (!strcmp(c->launch_path,"--manage-users") || !strcmp(c->launch_path,"--change-password"))) {
                if(s->account_session && w->application==DESK_APP_SETTINGS && s->scene.focus==i &&
                    !c->parent_window && !c->close_requested)global_menu_action(s,!strcmp(c->launch_path,"--manage-users")?GLOBAL_MANAGE_USERS:GLOBAL_CHANGE_PASSWORD);
            } else open_builtin_document(s,c->launch_application,c->launch_path,c->launch_identity);
        }
        return;
    }
    if (p->type!=DESK_COMMIT) return;
    /* A conforming client has at most one unreleased commit. */
    if (c->release.type) { desk_log("deskd: closing pid=%llu reason=unreleased-buffer\n",(unsigned long long)pid);close_client(s,i); return; }
    c->release=*p; c->release.type=DESK_RELEASE;c->release.value=0; c->progress=srv_ticks();
    if (p->generation!=c->generation || p->width!=(uint32_t)(w->frame.w-2) ||
        p->height!=(uint32_t)(w->frame.h-45) || (p->value?p->value:1)!=session_scale(s) || c->closing) {
        desk_log("deskd: stale commit released pid=%llu\n",(unsigned long long)pid); return;
    }
    /* A damage hint never authorizes a larger read. Ignore it when the
     * current front cannot supply the rest of this generation's pixels. */
    unsigned scale=session_scale(s);
    struct desk_commit_rect rect;
    memcpy(&rect,p->text,sizeof(rect));
    uint32_t *front=NULL;
    if(rect.tag==DESK_COMMIT_RECT_V1 && !c->awaiting && w->pixels &&
       w->width==(int)p->width && w->height==(int)p->height && w->scale==scale &&
       rect.width && rect.height && rect.x<p->width && rect.y<p->height &&
       rect.width<=p->width-rect.x && rect.height<=p->height-rect.y) {
        for(int j=0;j<2;j++)
            if(session_cache(s,i)[j].pixels==w->pixels)front=session_cache(s,i)[j].pixels;
    }
    if(!front)rect=(struct desk_commit_rect){0,0,0,p->width,p->height};
    /* Stage even a small rectangle in the spare. The kernel can fail
     * halfway through a copy, in which case the front must stay intact. */
    uint32_t *next=cache_prepare(s,i,rect.width,rect.height);
    if (!next) {
        c->release.value=DESK_RELEASE_RETRY;
        if(!s->cache_pending) {memory_notice(s);
            desk_log("deskd: deferred frame pid=%llu reason=cache-memory\n",(unsigned long long)pid);}
        return;
    }
    if (p->width>DESK_MAX_WIDTH || p->height>DESK_MAX_HEIGHT ||
        gui_surface_copy(p->surface,rect.x*scale,rect.y*scale,rect.width*scale,rect.height*scale,next,rect.width*scale)!=0) {
        desk_log("deskd: closing pid=%llu reason=surface-copy\n",(unsigned long long)pid);
        close_client(s,i); return;
    }
    c->present_input=p->input_serial;
    int first_frame=w->pixels==NULL || c->awaiting;
    if(front) {
        unsigned stride=p->width*scale,span=rect.width*scale;
        front+=rect.y*scale*stride+rect.x*scale;
        for(unsigned row=0;row<rect.height*scale;row++)
            memcpy(front+row*stride,next+row*span,span*sizeof(*front));
        struct desk_rect body=desktop_body(w->frame);
        desk_damage_add(&s->damage,(struct desk_rect){body.x+(int)rect.x,body.y+(int)rect.y,
                                                   (int)rect.width,(int)rect.height});
    } else {
        w->pixels=next;w->width=p->width;w->height=p->height;w->scale=scale;
        c->awaiting=0;cache_trim(s,i,(uint64_t)p->width*p->height*4*scale*scale);
        damage_window(s,i);
    }
    if (s->trace && (!s->scene.apps || first_frame)) desk_log("deskd: commit pid=%llu generation=%llu size=%ux%u\n",
        (unsigned long long)pid,(unsigned long long)p->generation,p->width,p->height);
}
static void lifecycle_deliver(struct session *s) {
    int launching=0;
    if(s->worker)for(unsigned n=0;n<LIFE_LAUNCH_SLOTS;n++)launching|=life_state(&s->worker->launch[n].state)!=LIFE_IDLE;
    for(unsigned n=0;n<s->pending_opens;) {
        uint64_t pid=s->pending_open[n].pid;
        if(child_index(s,pid)<0 && launching){n++;continue;}
        struct desk_packet p=s->pending_open[n].packet;
        s->pending_open[n]=s->pending_open[--s->pending_opens];
        if(child_index(s,pid)>=0)incoming(s,pid,&p);
    }
}
/* Queue age also includes time the compositor could not run. RELEASE and
 * CONFIGURE must get a delivery attempt before timeout attribution, just like
 * input. Start the response deadline only once the client can see the request. */
static void terminate_client(struct session *s,uint64_t pid) {
    if(cooperative_process(s,pid))return;
    if(s->worker) { (void)life_terminate_submit(s->worker,pid);return; }
    srv_kill((int64_t)pid);
    for(int i=0;i<session_capacity(s);i++)if(session_client(s,i)->pid==pid)forget(s,i);
}
static int control_send(struct session *s,int i,const struct desk_packet *p) {
    struct client *c=session_client(s,i);
    c->input_blocked=0; /* Control traffic interrupted input delivery attempts. */
    if(!client_send(c,p)) {
        c->control_blocked=0;c->progress=srv_ticks();return 1;
    }
    uint64_t tick=srv_ticks();
    if(!c->control_blocked) { c->control_blocked=1;c->control_since=tick; }
    else if(tick-c->control_since>500 && !cooperative_process(s,c->pid)) {
        desk_log("deskd: killing pid=%llu reason=control-timeout type=%u blocked_ticks=%llu\n",
            (unsigned long long)c->pid,p->type,(unsigned long long)(tick-c->control_since));
        terminate_client(s,c->pid);
    }
    return 0;
}
static void service(struct session *s) {
    if(s->worker)for(unsigned n=0;n<LIFE_TERMINATE_SLOTS;n++) {
        struct life_terminate *t=&s->worker->terminate[n];
        if(life_state(&t->state)!=LIFE_DONE)continue;
        uint64_t pid=t->pid;
        /* Completion is a signal attempt, not proof of exit. Forget UI
         * clients as before, but leave child ownership for verified wait. */
        for(int i=0;i<session_capacity(s);i++)if(session_client(s,i)->pid==pid)forget(s,i);
        int child=child_index(s,pid);
        if(child>=0)session_child_reply(s,child)->type=0;
        life_publish(&t->state,LIFE_IDLE);
    }
    for(int n=0;n<children_capacity(s);n++)if((*session_children(s,n)) && session_child_reply(s,n)->type) {
        if(s->worker && life_terminate_pending(s->worker,*session_children(s,n)))continue;
        if(!desk_send(*session_children(s,n),session_child_reply(s,n))) { session_child_reply(s,n)->type=0;*session_child_reply_blocked(s,n)=0; }
        else if(!(*session_child_reply_blocked(s,n))) { (*session_child_reply_blocked(s,n))=1;(*session_child_reply_since(s,n))=srv_ticks(); }
        else if((uint64_t)srv_ticks()-(*session_child_reply_since(s,n))>500)terminate_client(s,*session_children(s,n));
    }

    for (int i=0;i<session_capacity(s);i++) {
        struct client *c=session_client(s,i);
        if (!c->pid) continue;
        if(c->close_request_pending)request_close(s,i);
        if(s->worker && life_terminate_pending(s->worker,c->pid))continue;
        if(c->open_request && (uint64_t)srv_ticks()-c->open_since>1000) {
            desk_log("deskd: document-route unconfirmed pid=%llu request=%llu\n",(unsigned long long)c->pid,(unsigned long long)c->open_request);
            c->open_request=0;c->service_bits=0;
            strcpy(s->scene.notice,"Open was not confirmed. Check app windows before retrying.");
            desk_damage_add(&s->damage,(struct desk_rect){0,s->damage.height-112,s->damage.width,112});
        }
        if (!desk_process_alive(c->pid)) { forget(s,i); continue; }
        int child=child_index(s,c->pid);
        if(child>=0 && session_child_reply(s,child)->type)continue;
        if (c->release.type) {
            if (!control_send(s,i,&c->release)) continue;
            c->release.type=0;
        }
        if(c->retiring) {
            struct desk_packet p=desk_packet_new(DESK_CLOSE_ACK);
            if(control_send(s,i,&p))forget(s,i);
            continue;
        }
        if (c->closing) {
            if(!c->close_sent) {
                struct desk_packet p=desk_packet_new(DESK_CLOSE);
                if(!control_send(s,i,&p)) continue;
                c->close_sent=1;
            }
        } else if (c->configure) {
            if(s->worker && !cache_prepare(s,i,desktop_window_at(&s->scene,i)->frame.w-2,desktop_window_at(&s->scene,i)->frame.h-45)) {
                if(!s->cache_pending) {
                    memory_notice(s);if(s->display.trial)s->display.abort=1;
                    if(!c->sent_generation)close_client(s,i);
                    else {
                        /* Nothing for this resize was delivered. Restore the
                         * last delivered geometry without invalidating its
                         * still-live surfaces or the published front. */
                        struct desktop_window *w=desktop_window_at(&s->scene,i);
                        damage_window(s,i);w->frame=c->sent_frame;w->restore=c->sent_restore;w->maximized=c->sent_maximized;
                        c->generation=c->sent_generation;c->configure=0;
                        c->awaiting=!w->pixels || w->width!=w->frame.w-2 || w->height!=w->frame.h-45 || (w->scale?w->scale:1)!=session_scale(s);
                        damage_window(s,i);global_menu_rebuild(s);
                    }
                }continue;
            }
            struct desk_packet p=desk_packet_new(DESK_CONFIGURE);
            p.generation=c->generation;p.value=session_scale(s);
            if(c->report_state)p.serial=window_state(s,i);
            if(desktop_window_at(&s->scene,i)->application==DESK_APP_FILES && !c->parent_window) {
                int slot=child_index(s,c->pid);
                if(slot>=0)strcpy(p.text,session_child_extensions(s,slot));
            }
            p.width=desktop_window_at(&s->scene,i)->frame.w-2; p.height=desktop_window_at(&s->scene,i)->frame.h-45;
            if(!control_send(s,i,&p)) continue;
            c->configure=0;c->state_dirty=0;c->sent_generation=c->generation;
            c->sent_frame=desktop_window_at(&s->scene,i)->frame;c->sent_restore=desktop_window_at(&s->scene,i)->restore;c->sent_maximized=desktop_window_at(&s->scene,i)->maximized;
        }
        if(c->report_state && c->state_dirty && !c->closing) {
            struct desk_packet state=desk_packet_new(DESK_WINDOW_STATE);
            state.value=window_state(s,i);state.generation=c->generation;
            if(!control_send(s,i,&state))continue;
            c->state_dirty=0;
        }
        if(c->pointer_cancel_pending && !c->closing) {
            struct desk_packet p=desk_packet_new(DESK_POINTER);
            p.value=DESK_POINTER_CANCEL;p.generation=c->generation;
            if(!control_send(s,i,&p)) continue;
            c->pointer_cancel_pending=0;
        }
        if ((c->awaiting || c->closing) && (uint64_t)srv_ticks()-c->progress>500 && !cooperative_process(s,c->pid)) {
            desk_log("deskd: killing pid=%llu reason=client-timeout closing=%d awaiting=%d configure=%d release=%u tick=%llu\n",
                (unsigned long long)c->pid,c->closing,c->awaiting,c->configure,c->release.type,(unsigned long long)srv_ticks());
            terminate_client(s,c->pid); continue;
        }
        if(c->notice_ack_pending && !c->closing) {
            struct desk_packet p=desk_packet_new(DESK_NOTIFY_ACK);p.serial=c->notice_ack_serial;p.value=c->notice_ack_result;
            if(!client_send(c,&p)) c->notice_ack_pending=0;
        }
        /* A drag can change output membership without a configure. Retry only
         * the latest bounds on backpressure, independently of surface credits. */
        if(c->report_view && !c->closing && !c->configure) {
            struct desk_rect r=desktop_window_at(&s->scene,i)->frame;
            struct desk_output_view view={r.x+1,r.y+44,r.w-2,r.h-45,s->damage.width,s->damage.height};
            if(memcmp(&view,&c->sent_view,sizeof(view))) {
                struct desk_packet p=desk_packet_new(DESK_OUTPUT_VIEW);
                memcpy(p.text,&view,sizeof(view));
                if(!client_send(c,&p))c->sent_view=view;
            }
        }
        if(c->display_reply.type && !c->closing && control_send(s,i,&c->display_reply))c->display_reply=(struct desk_packet){0};
        if(c->audio_reply.type && !c->configure && !c->closing &&
           !client_send(c,&c->audio_reply)) c->audio_reply.type=0;
        if(c->brightness_reply.type && !c->configure && !c->closing &&
           !client_send(c,&c->brightness_reply)) c->brightness_reply.type=0;
        if(c->preferences_dirty && !c->configure && !c->closing) {
            struct desk_packet p=desk_packet_new(DESK_PREFERENCES);p.value=s->preferences.status;p.serial=s->preferences.revision;
            memcpy(p.text,&s->preferences.value,sizeof(s->preferences.value));
            if(!client_send(c,&p)) c->preferences_dirty=0;
        }
        if((c->wallpaper_reply_serial || c->wallpaper_invalidated) && !c->configure && !c->closing) {
            struct desk_packet p=desk_packet_new(DESK_WALLPAPER_RESULT);
            p.serial=c->wallpaper_reply_serial;p.width=c->wallpaper_invalidated;
            p.value=p.serial?c->wallpaper_reply_status:DESK_WALLPAPER_REMOVED;
            if(!client_send(c,&p)) c->wallpaper_reply_serial=c->wallpaper_invalidated=0;
        }
        /* Input throughput must not be limited to the render-loop rate. Keep
         * a per-client budget so one busy window cannot monopolize service. */
        for(unsigned delivered=0;delivered<DESK_INPUT_BATCH && c->input_count && !c->configure && !c->closing;delivered++) {
            if(client_send(c,&c->input[c->input_head])!=0) {
                /* Queued age includes time the compositor was not scheduled or
                 * was copying/drawing. Try delivery before blaming the client.
                 * Only a sustained series of blocked sends starts this timer. */
                uint64_t tick=srv_ticks();
                if(!c->input_blocked) { c->input_blocked=1;c->input_since=tick; }
                else if(tick-c->input_since>500) {
                    desk_log("deskd: closing pid=%llu reason=input-timeout queue=%u blocked_ticks=%llu type=%u awaiting=%d progress_age=%llu\n",
                        (unsigned long long)c->pid,c->input_count,(unsigned long long)(tick-c->input_since),
                        c->input[c->input_head].type,c->awaiting,(unsigned long long)(tick-c->progress));
                    close_client(s,i);
                }
                break;
            }
            wifi_input_delivered(s,i,&c->input[c->input_head]);
            c->input_head=(c->input_head+1)%DESK_INPUT_QUEUE; c->input_count--;
            c->input_since=srv_ticks();c->input_blocked=0;
        }
        if(!c->input_count || c->configure || c->closing) c->input_blocked=0;
        if((s->scene.apps || s->ram_text) && !c->closing) desk_clipboard_service(&clipboard,&c->clipboard,srv_ticks());
    }
    /* A terminal snapshot admits a worker wait; only the wait result permits
     * dropping the child record. NOHANG on the UI can repeatedly miss every
     * quiescent storage gap even after an app has finished. */
    if(s->worker && !life_state(&s->worker->stop)) {
        uint64_t index=0;
        int limit=s->account_session?children_capacity(s):512;
        for(int inspected=0;inspected<limit;inspected++) {
            struct srv_process_info info;
            if(s->account_session) {
                /* Signed-in sessions can inspect their own recorded children. */
                uint64_t pid=*session_children(s,inspected);
                if(!pid || life_reap_pending(s->worker,pid) ||
                   srv_proc_list(SRV_PROC_LIST_BY_PID|pid,&info)<=0 || info.pid!=pid)continue;
            } else {
                long next=srv_proc_list(index,&info);
                if(next<=0 || (uint64_t)next<=index)break;
                index=(uint64_t)next;
                if(child_index(s,info.pid)<0)continue;
            }
            if(strcmp(info.state,"exited"))continue;
            if(s->current_lifetime.pid==info.pid && !s->current_lifetime.exit_seen_us)
                s->current_lifetime.exit_seen_us=(uint64_t)srv_monotonic_us();
            (void)life_reap_submit(s->worker,info.pid);
        }
    }
    for (int i=0;i<children_capacity(s);i++) if ((*session_children(s,i))) {
        uint64_t status=0;
        uint64_t began=(uint64_t)srv_monotonic_us();
        long waited=0;
        int owned=s->worker && life_reap_pending(s->worker,*session_children(s,i));
        if(owned) {
            for(unsigned n=0;n<LIFE_REAP_SLOTS;n++) {
                const struct life_reap *r=&s->worker->reap[n];
                if(life_state(&r->state)==LIFE_DONE && r->pid==s->current_lifetime.pid && r->pid==*session_children(s,i)) {
                    s->current_lifetime.reap_queued_us=r->queued_us;s->current_lifetime.reap_begin_us=r->begin_us;s->current_lifetime.reap_end_us=r->end_us;break;
                }
            }
            (void)life_reap_take(s->worker,*session_children(s,i),&waited,&status);
        } else if(s->worker && s->worker->owner.pid && desk_launch_index(s->worker->owner.children,*session_children(s,i))>=0) {
            /* Only the launch owner can reap this child. Keep IPC off the UI
             * while the worker runs; after join shutdown owns the channel. */
            if(life_state(&s->worker->stop))waited=desk_launch_owner_wait(&s->worker->owner,*session_children(s,i),&status,SRV_WAIT_NOHANG);
        } else waited=srv_wait((*session_children(s,i)),&status,SRV_WAIT_NOHANG);
        uint64_t elapsed=(uint64_t)srv_monotonic_us()-began;
        if(elapsed>50000)desk_log("desktop-reap: elapsed_us=%llu\n",(unsigned long long)elapsed);
        /* An interrupted wait is not proof of death. Init only adopts a
         * child after its parent exits; live clients retain their own results. */
        if (waited==(long)(*session_children(s,i))) {
            s->child_reaped++;
            unsigned toolkit=*session_child_editor(s,i);
            if(status==WAYLAND_STARTUP_NOMEM && toolkit && toolkit<=TOOLKIT_COUNT &&
               !*session_child_last_window(s,i) && !s->exiting) {
                const char *title=toolkit_apps[toolkit-1].name;
                desk_log("deskd: toolkit-memory-refusal app=%s\n",title);
                launch_failed_named(s,0,SRV_ERR_NOMEM,title);
            } else if(status)s->child_errors++;
            /* An owned GUI app failing during this close wave differs from
             * a shell command/descendant's legitimate nonzero exit. Keep the
             * current profile for review; a later explicit switch can retry. */
            if((s->session_child || s->usb_home) && s->exiting && status &&
               *session_child_apps(s,i)>=DESK_APP_FILES && *session_child_apps(s,i)<=DESK_APP_COUNT) {
                uint64_t pid=*session_children(s,i);
                session_end_cancel(s,"app-exit",pid);
                strcpy(s->scene.notice,"Session kept: an app failed. Review saved work before switching again.");
                desk_log("session-ui: phase=app-error pid=%llu status=%llu\n",(unsigned long long)pid,(unsigned long long)status);
            }
        }
        else if(waited<0 && waited!=SRV_ERR_INTR && !desk_process_alive((*session_children(s,i))) && !cooperative_process(s,*session_children(s,i))) s->child_errors++;
        if (waited==(long)(*session_children(s,i)))
            desk_log("deskd: child-exit pid=%llu status=%llu tick=%llu\n",(unsigned long long)(*session_children(s,i)),(unsigned long long)status,(unsigned long long)srv_ticks());
        if (waited==(long)(*session_children(s,i)) || (waited<0 && waited!=SRV_ERR_INTR && !desk_process_alive((*session_children(s,i))) && !cooperative_process(s,*session_children(s,i))))
            { session_child_extensions(s,i)[0]=0;(*session_children(s,i))=0;(*session_child_mode(s,i))=0;(*session_child_last_window(s,i))=0;(*session_child_reply(s,i))=(struct desk_packet){0}; }
    }
}
/* Only idle maintenance may move to the 100 ms cadence. Publication, retries,
 * transfers and input capture retain the old tick. Incoming work is separately
 * checked atomically by the kernel immediately before blocking. */
static int session_quiescent(const struct session *s) {
    if(s->exiting || s->damage.count || s->capture.busy || s->capture_pending ||
       s->preferences.loading || s->preferences.dirty || s->preferences.job.busy || s->wallpaper_removal.phase ||
       s->pointer_pid || s->pointer_blocked || clipboard.writer) return 0;
    for(int i=0;i<children_capacity(s);i++)if(*session_children(s,i)) {
        if(session_child_reply(s,i)->type)return 0;
        int owner=0;for(int j=0;j<session_capacity(s);j++)owner|=session_client(s,j)->pid==*session_children(s,i);
        if(!owner)return 0;
    }
    for(int i=0;i<session_capacity(s);i++) {
        const struct client *c=session_client(s,i);
        if(!c->pid) continue;
        if(c->clipboard.reading || c->clipboard.reply.type ||
           c->configure || c->awaiting || c->state_dirty || c->closing || c->close_requested ||
           c->preferences_dirty || c->release.type || c->brightness_reply.type ||
           c->audio_reply.type || c->display_reply.type || c->wallpaper_reply_serial || c->wallpaper_invalidated ||
           c->input_count || c->input_blocked ||
           c->control_blocked || c->pointer_cancel_pending || c->notice_ack_pending) return 0;
    }
    return 1;
}
static int hit(struct session *s,int x,int y) {
    int inline_order[DESKD_WINDOWS];int *order=s->scene.order?s->scene.order:inline_order;desktop_stack(&s->scene,order);
    for(int n=session_capacity(s)-1;n>=0;n--) {
        int i=order[n];struct desktop_window *w=desktop_window_at(&s->scene,i);
        if(!w->visible || w->minimized) continue;
        struct desk_rect r=(w->maximized&DESK_WINDOW_FULLSCREEN)?desktop_body(w->frame):w->frame;
        if(x>=r.x && y>=r.y && x<r.x+r.w && y<r.y+r.h) return i;
    }
    return -1;
}
/* Walk top to bottom: a window's body occludes every lower resize halo. */
static int resize_hit(struct session *s,int x,int y,unsigned *edges) {
    int inline_order[DESKD_WINDOWS];int *order=s->scene.order?s->scene.order:inline_order;
    desktop_stack(&s->scene,order);*edges=0;
    for(int n=session_capacity(s)-1;n>=0;n--) {
        int i=order[n];struct desktop_window *w=desktop_window_at(&s->scene,i);
        if(!w->visible || w->minimized)continue;
        struct desk_rect r=(w->maximized&DESK_WINDOW_FULLSCREEN)?desktop_body(w->frame):w->frame;
        if(x>=r.x && y>=r.y && x<(int64_t)r.x+r.w && y<(int64_t)r.y+r.h)return -1;
        unsigned e=desktop_resize_hit(r,x,y);
        if(e) { if(!w->maximized && !session_client(s,i)->closing && modal_child(s,i)<0) {*edges=e;return i;} return -1; }
    }
    return -1;
}
/* A capture can become invalid while IPC is serviced between pointer batches. */
static int resize_capture_valid(const struct session *s,int i,uint64_t identity,struct desk_rect expected) {
    if(!window_lifetime_valid(s,i,identity))return 0;
    const struct desktop_window *w=desktop_window_at(&s->scene,i);
    return !session_client(s,i)->closing && s->scene.focus==i && w->visible && !w->minimized && !w->maximized &&
        modal_child(s,i)<0 && !s->scene.launcher_open && !s->scene.calendar_open && !s->scene.notifications.opened &&
        !desk_popup_active(&s->scene.context) && s->scene.menu.open<0 &&
        w->frame.x==expected.x && w->frame.y==expected.y && w->frame.w==expected.w && w->frame.h==expected.h;
}
static int drag_capture_valid(const struct session *s,int i,uint64_t identity,struct desk_rect expected) {
    if(!window_lifetime_valid(s,i,identity))return 0;
    const struct desktop_window *w=desktop_window_at(&s->scene,i);
    return !session_client(s,i)->closing && s->scene.focus==i && w->visible && !w->minimized &&
        modal_child(s,i)<0 && !s->scene.launcher_open && !s->scene.calendar_open && !s->scene.notifications.opened &&
        !desk_popup_active(&s->scene.context) && s->scene.menu.open<0 &&
        !memcmp(&w->frame,&expected,sizeof(expected));
}
static void snap_preview(struct session *s,unsigned mode,struct desk_rect frame) {
    if(s->scene.snap_preview==mode && (!mode || !memcmp(&s->scene.snap_frame,&frame,sizeof(frame))))return;
    if(s->scene.snap_preview)desktop_snap_damage(&s->damage,s->scene.snap_frame);
    s->scene.snap_preview=mode;s->scene.snap_frame=mode?frame:(struct desk_rect){0};
    if(mode)desktop_snap_damage(&s->damage,frame);
    if(s->trace)desk_log("deskd: snap-preview mode=%u frame=%d,%d,%d,%d\n",mode,s->scene.snap_frame.x,s->scene.snap_frame.y,s->scene.snap_frame.w,s->scene.snap_frame.h);
}
static int snap_apply(struct session *s,int i,unsigned mode,struct desk_rect target,struct desk_rect restore) {
    struct desktop_window *w=desktop_window_at(&s->scene,i);
    if(!resize_apply(s,i,target))return 0;
    w->restore=restore;w->maximized=1;global_menu_rebuild(s);
    if(s->trace)desk_log("deskd: snapped identity=%llu mode=%u frame=%d,%d,%d,%d\n",(unsigned long long)session_client(s,i)->identity,mode,target.x,target.y,target.w,target.h);
    return 1;
}
static void cursor_shape(struct session *s,unsigned shape) {
    if(s->scene.cursor_shape==(int)shape)return;
    cursor_damage(s);
    s->scene.cursor_shape=(int)shape;
    cursor_damage(s);
    if(s->trace)desk_log("deskd: cursor shape=%u\n",shape);
}
static int dock_activate(struct session *s,unsigned app) {
    int active=s->scene.focus>=0 && desktop_window_at(&s->scene,s->scene.focus)->application==(int)app;
    int found=-1,present=0;
    for(int i=0;i<session_capacity(s);i++) {
        const struct client *c=session_client(s,i);const struct desktop_window *w=desktop_window_at(&s->scene,i);
        if(!c->pid || !w->visible || w->application!=(int)app || c->parent_window)continue;
        present=1;if(c->closing)continue;
        if(found<0 || (active?w->z<desktop_window_at(&s->scene,found)->z:w->z>desktop_window_at(&s->scene,found)->z))found=i;
    }
    if(found>=0) {
        damage_window(s,found);desktop_window_at(&s->scene,found)->minimized=0;focus(s,found);
        if(s->trace)desk_log("deskd: dock activate application=%u identity=%llu cycle=%d\n",app,(unsigned long long)session_client(s,found)->identity,active);
    } else if(!present)spawn_app(s,app,"");
    return found;
}
static int global_click(struct session *s,int x,int y) {
    if(!s->scene.apps || desktop_fullscreen_at(&s->scene,x,y)) return 0;
    if(s->scene.wifi[0] && desk_widget_contains(desktop_wifi_rect(s->damage.width,s->scene.clock),x,y)) {
        if(s->pro112_home) {
            if(!s->wifi_requested)desk_log("pro112-wifi-menu: requested flags=%u\n",s->wifi_flags);
            s->wifi_requested=true;
            strcpy(s->scene.wifi,"Opening…");
            desk_damage_add(&s->damage,(struct desk_rect){0,0,s->damage.width,44});
        } else spawn_app(s,DESK_APP_SETTINGS,"--wifi");
        return 1;
    }
    if(s->scene.sound_visible && desk_widget_contains(desktop_sound_rect(s->damage.width,s->scene.clock),x,y)) {
        sound_open(s,0);return 1;
    }
    if(s->scene.battery[0] && desk_widget_contains(desktop_battery_rect(s->damage.width,s->scene.clock),x,y)) {
        for(int i=0;i<session_capacity(s);i++) if(session_client(s,i)->pid && !session_client(s,i)->closing && desktop_window_at(&s->scene,i)->application==DESK_APP_SYSTEM) {
            focus(s,i);return 1;
        }
        spawn_app(s,DESK_APP_SYSTEM,"");return 1;
    }
    if(desk_widget_contains(desktop_alert_rect(s->damage.width,s->scene.clock),x,y)) { notifications_open(s);return 1; }
    if(desk_widget_contains(desktop_clock_rect(s->damage.width,s->scene.clock),x,y)) { calendar_open(s);return 1; }
    unsigned app=desktop_dock_hit(&s->scene,s->damage.width,s->damage.height,x,y);
    if(app) {dock_activate(s,app);return 1;}
    return desk_widget_contains(desktop_dock_frame(&s->scene,s->damage.width,s->damage.height),x,y);
}
static bool scroll_at(struct session *s,int x,int y,int wx,int wy) {
    if(s->scene.apps && !desktop_fullscreen_at(&s->scene,x,y) && desk_widget_contains(desktop_dock_frame(&s->scene,s->damage.width,s->damage.height),x,y))return false;
    int i=hit(s,x,y);
    if (i<0 || session_client(s,i)->closing || modal_child(s,i)>=0) return false;
    struct desktop_window *w=desktop_window_at(&s->scene,i);
    if (y<w->frame.y+44 || x<=w->frame.x || x>=w->frame.x+w->frame.w-1 || y>=w->frame.y+w->frame.h-1) return false;
    struct desk_packet p=desk_packet_new(DESK_SCROLL);
    p.generation=session_client(s,i)->generation;
    p.x=clamp(wx,-16384,16384); p.y=clamp(wy,-16384,16384);
    p.width=(uint32_t)(x-w->frame.x-1);p.height=(uint32_t)(y-w->frame.y-44);
    queue_input(s,i,p);
    return w->application==DESK_APP_TEXT;
}
static void context_damage(struct session *s) {
    struct desk_rect r=s->scene.context.frame;if(r.w>0) { r.w+=4;r.h+=5;desk_damage_add(&s->damage,r); }
}
static void context_close(struct session *s) {
    if(!desk_popup_active(&s->scene.context)) return;
    context_damage(s);desk_popup_cancel(&s->scene.context);
}
static void desktop_context_result(struct session *s,struct desk_menu_result result) {
    if(result.redraw) context_damage(s);
    if(result.action) { if(s->trace) desk_log("deskd: desktop context action=%u\n",result.action);global_menu_action(s,result.action); }
}
static void sound_open(struct session *s,int keyboard) {
    if(s->exiting || !s->scene.sound_visible)return;
    struct srv_audio_status audio={0};
    int available=sound_query(&audio);
    unsigned locked=!available || audio.pending || (audio.capabilities&SRV_AUDIO_CAP_PCM_BUSY)?DESK_MENU_DISABLED:0;
    struct desk_menu_item items[]={
        {GLOBAL_SOUND_LEVEL,DESK_MENU_DISABLED,"Sound unavailable",""},
        {GLOBAL_SOUND_DOWN,locked | (audio.volume==0?DESK_MENU_DISABLED:0),"Volume down",""},
        {GLOBAL_SOUND_UP,locked | (audio.volume>=((s->audio_trial || s->speaker_keys)?25u:100u)?DESK_MENU_DISABLED:0),"Volume up",""},
        {GLOBAL_SOUND_MUTE,locked,"Mute",""},
        {0,DESK_MENU_SEPARATOR,"",""},
        {GLOBAL_SOUND_SPEAKERS,locked | (audio.output==SRV_AUDIO_SPEAKERS?DESK_MENU_CHECKED:0),"Speakers",""},
        {GLOBAL_SOUND_HEADPHONES,locked | (audio.output==SRV_AUDIO_HEADPHONES?DESK_MENU_CHECKED:0) |
            (sound_headphones_available(&audio)?0:DESK_MENU_DISABLED),"Headphones",""}
    };
    if(available)snprintf(items[0].label,sizeof(items[0].label),"Volume %u%%%s",audio.volume,
        audio.capabilities&SRV_AUDIO_CAP_PCM_BUSY?" (playback active)":"");
    if(s->speaker_keys && !available && audio.headphone_present)strcpy(items[0].label,"Unplug headphones");
    if(available && !audio.volume)strcpy(items[3].label,"Unmute");
    unsigned count=sizeof(items)/sizeof(*items);
    if(!(audio.capabilities&SRV_AUDIO_CAP_HEADPHONES))count--;
    struct desk_rect anchor=desktop_sound_rect(s->damage.width,s->scene.clock);
    context_close(s);pointer_cancel(s);desk_menu_cancel(&s->scene.menu);global_menu_damage(s);
    if(!desk_popup_open(&s->scene.context,items,count,anchor.x,44,
        (struct desk_rect){0,44,s->damage.width,s->damage.height-124},&desk_font_16,keyboard))context_damage(s);
}
static void desktop_context_open(struct session *s,int x,int y,int keyboard) {
    if(s->exiting) return;
    const struct desk_menu_item items[]={
        {GLOBAL_FILES,0,"Open Files",""},{GLOBAL_TEXT,0,"New Text document",""},{GLOBAL_TERMINAL,0,"New Terminal",""},
        {0,DESK_MENU_SEPARATOR,"",""},{GLOBAL_SETTINGS,0,"Settings",""},{GLOBAL_SYSTEM,0,"System information",""},{GLOBAL_HELP,0,"SrvrOS Help","F1"}
    };
    context_close(s);pointer_cancel(s);desk_menu_cancel(&s->scene.menu);global_menu_damage(s);
    if(!desk_popup_open(&s->scene.context,items,sizeof(items)/sizeof(*items),x,y,(struct desk_rect){0,44,s->damage.width,s->damage.height-124},&desk_font_16,keyboard)) {
        context_damage(s);if(s->trace) ui_puts("deskd: desktop context opened\n");
    }
}
static int context_key(const struct srv_key_event *key) {
    return (key->flags&SRV_KEY_DOWN_EVENT) && !(key->flags&SRV_KEY_REPEAT) &&
        !(key->modifiers&(SRV_KEY_CTRL|SRV_KEY_ALT|SRV_KEY_META)) &&
        ((key->usage==SRV_KEY_F10 && (key->modifiers&SRV_KEY_SHIFT)) || key->usage==0x65);
}
static void context_at(struct session *s,int x,int y,int keyboard) {
    if(!keyboard && s->scene.apps && !desktop_fullscreen_at(&s->scene,x,y)) {
        unsigned app=desktop_dock_hit(&s->scene,s->damage.width,s->damage.height,x,y);
        if(app) {dock_windows(s,app);return;}
        if(desk_widget_contains(desktop_dock_frame(&s->scene,s->damage.width,s->damage.height),x,y))return;
    }
    int i=keyboard?s->scene.focus:hit(s,x,y);
    if(i>=0 && modal_child(s,i)>=0) {focus(s,i);return;}
    if(i<0) {
        if(keyboard || (y>=44 && y<s->damage.height-80)) desktop_context_open(s,keyboard?24:x,keyboard?64:y,keyboard);
        return;
    }
    if(session_client(s,i)->closing || session_client(s,i)->awaiting) return;
    struct desk_rect w=desktop_window_at(&s->scene,i)->frame;
    if(!keyboard && (x<=w.x || x>=w.x+w.w-1 || y<w.y+44 || y>=w.y+w.h-1)) return;
    pointer_cancel(s);focus(s,i);
    struct desk_packet p=desk_packet_new(DESK_CONTEXT);p.value=keyboard!=0;p.generation=session_client(s,i)->generation;
    if(!keyboard) { p.x=x-w.x-1;p.y=y-w.y-44; }
    queue_input(s,i,p);
    if(s->trace) desk_log("deskd: context pid=%llu keyboard=%d\n",(unsigned long long)session_client(s,i)->pid,keyboard);
}
/* Bind a release to the exact visible editor window. Neither the Files
 * client nor a delayed reply gets to pick a destination by PID or title. */
static int drop_target(struct session *s,int x,int y) {
    if(s->scene.launcher_open || s->scene.calendar_open || s->scene.notifications.opened)return -1;
    if(!desktop_fullscreen_at(&s->scene,x,y) && (y<44 ||
       desk_widget_contains(desktop_dock_frame(&s->scene,s->damage.width,s->damage.height),x,y)))return -1;
    int i=hit(s,x,y);
    if(i<0 || modal_child(s,i)>=0)return -1;
    struct client *c=session_client(s,i);
    struct desktop_window *w=desktop_window_at(&s->scene,i);
    if(!c->pid || c->closing || c->close_requested || c->awaiting || c->open_request ||
       c->parent_window || w->application || x<=w->frame.x || x>=w->frame.x+w->frame.w-1 ||
       y<w->frame.y+44 || y>=w->frame.y+w->frame.h-1)return -1;
    int slot=child_index(s,c->pid);
    return slot>=0 && *session_child_extensions(s,slot)?i:-1;
}
static int text_drop_window(struct session *s,int i) {
    if(i<0 || desktop_window_at(&s->scene,i)->application)return 0;
    int slot=child_index(s,session_client(s,i)->pid);
    unsigned app=slot>=0?*session_child_editor(s,slot):0;
    return app && app<=TOOLKIT_COUNT && toolkit_apps[app-1].text_drop;
}

/* The release chooses both endpoints. Only the original target can confirm
 * insertion. A lost acknowledgement must leave the original selection intact. */
static void receive_text_drop(struct session *s,int sender,const struct desk_packet *p) {
    int source=s->scene.focus;
    if(!s->drop.action || !s->drop.source || p->serial!=s->drop.serial ||
       !window_lifetime_valid(s,source,s->drop.source) ||
       (uint64_t)srv_ticks()-s->drop.since>500)return;
    int target=drop_target(s,s->drop.x,s->drop.y);
    if(!window_lifetime_valid(s,target,s->drop.target))return;
    if(s->drop.delivered) {
        if(sender!=target || p->width || p->height)return;
        struct desk_packet result=desk_packet_new(DESK_TEXT_DROP);
        result.serial=s->drop.serial;
        result.value=p->value==s->drop.action?p->value:0;
        s->drop.source=0;
        if(s->trace)desk_log("deskd: text-drop completed serial=%u action=%u\n",s->drop.serial,result.value);
        if(session_client(s,source)->input_count<DESK_INPUT_QUEUE)queue_input(s,source,result);
        if(result.value)focus(s,target);
        return;
    }
    if(source!=sender)return;
    s->drop.source=0;
    if(!p->width || p->width>sizeof(s->drop.text) || p->height>=p->width ||
       p->height!=s->drop.received || (p->height && p->width!=s->drop.total) ||
       p->value!=s->drop.action)return;
    unsigned length=p->width-p->height;
    if(length>sizeof(p->text))length=sizeof(p->text);
    s->drop.total=p->width;
    memcpy(s->drop.text+p->height,p->text,length);
    s->drop.received+=length;
    s->drop.source=session_client(s,source)->identity;
    if(s->drop.received<s->drop.total)return;
    unsigned packets=(p->width+sizeof(p->text)-1)/sizeof(p->text);
    struct client *dest=session_client(s,target);
    if(!desk_text_utf8_valid(s->drop.text,p->width) || dest->input_count+packets>DESK_INPUT_QUEUE) {
        s->drop.source=0;return;
    }
    struct desk_rect frame=desktop_window_at(&s->scene,target)->frame;
    for(unsigned n=0;n<p->width;n+=sizeof(p->text)) {
        struct desk_packet out=desk_packet_new(DESK_TEXT_DROP);
        out.x=s->drop.x-frame.x-1;out.y=s->drop.y-frame.y-44;
        out.generation=dest->generation;out.serial=s->drop.serial;
        out.width=p->width;out.height=n;out.value=s->drop.action;
        length=p->width-n;
        memcpy(out.text,s->drop.text+n,length<sizeof(out.text)?length:sizeof(out.text));
        queue_input(s,target,out);
    }
    s->drop.delivered=1;
    if(s->trace)desk_log("deskd: text-drop offered serial=%u action=%u\n",s->drop.serial,s->drop.action);
    memset(s->drop.text,0,sizeof(s->drop.text));
}
static void receive_file_drop(struct session *s,int source,unsigned serial,const char *path,struct desk_file_identity identity) {
    unsigned remaining=serial>>DESK_DROP_SHIFT;
    if(s->drop.action || !s->drop.source || s->drop.serial!=(serial&DESK_DROP_SERIAL) ||
       s->drop.source!=session_client(s,source)->identity)return;
    s->drop.source=0;
    if((s->drop.count && s->drop.remaining!=remaining+1) ||
       s->drop.count+remaining>=DESK_DROP_MAX)return;
    for(unsigned n=0;n<s->drop.count;n++)if(!strcmp(path,s->drop.paths[n]))return;
    if((uint64_t)srv_ticks()-s->drop.since>100 || s->scene.focus!=source)return;
    int i=drop_target(s,s->drop.x,s->drop.y);
    if(i<0 || session_client(s,i)->identity!=s->drop.target)return;
    int slot=child_index(s,session_client(s,i)->pid);
    char ext[SRV_BUNDLE_EXTENSION],word[SRV_BUNDLE_EXTENSION+2];
    if(srv_bundle_document_extension(path,ext)) {
        snprintf(word,sizeof(word)," %s ",ext);
        if(strstr(session_child_extensions(s,slot),word)) {
            s->drop.identities[s->drop.count]=identity;
            strcpy(s->drop.paths[s->drop.count++],path);
            if(remaining) {
                s->drop.remaining=remaining;
                s->drop.source=session_client(s,source)->identity;
                return;
            }
            unsigned editor=*session_child_editor(s,slot);
            if(s->drop.count>1 && (!editor || editor>TOOLKIT_COUNT))return;
            if(!deliver_document(s,i,s->drop.paths[0],s->drop.identities[0])) {
                document_notice(s,"The editor is busy. Try again.");return;
            }
            for(unsigned n=1;n<s->drop.count;n++)
                if(spawn_app_request_with_fallback(s,0,s->drop.paths[n],toolkit_apps[editor-1].root,0,s->drop.identities[n])) {
                    document_notice(s,"Could not launch all the selected files.");break;
                }
            return;
        }
    }
    document_notice(s,"This file type is not supported by the editor.");
}
static void pointer_at(struct session *s,int x,int y,unsigned buttons,int pressed) {
    if (s->pointer_blocked) {
        if (!(buttons&MOUSE_LEFT)) s->pointer_blocked=0;
        return;
    }
    if(!s->pointer_pid && s->scene.apps && !desktop_fullscreen_at(&s->scene,x,y) && desk_widget_contains(desktop_dock_frame(&s->scene,s->damage.width,s->damage.height),x,y))return;
    if (pressed && !s->pointer_pid) {
        s->drop.source=0;s->drop.start_x=x;s->drop.start_y=y;
        int i=hit(s,x,y);
        if(i>=0 && modal_child(s,i)>=0) {focus(s,i);return;}
        if (i<0 || session_client(s,i)->closing || session_client(s,i)->awaiting) return;
        struct desk_rect w=desktop_window_at(&s->scene,i)->frame;
        if (x<=w.x || x>=w.x+w.w-1 || y<w.y+44 || y>=w.y+w.h-1) return;
        s->pointer_pid=session_client(s,i)->pid;s->pointer_window=session_client(s,i)->window;
    }
    if (!s->pointer_pid) {
        if(!s->scene.apps || buttons) return;
        int i=hit(s,x,y);if(i<0 || modal_child(s,i)>=0 || session_client(s,i)->closing || session_client(s,i)->awaiting) return;
        struct desk_rect w=desktop_window_at(&s->scene,i)->frame;
        if(x<=w.x || x>=w.x+w.w-1 || y<w.y+44 || y>=w.y+w.h-1) return;
        struct desk_packet p=desk_packet_new(DESK_POINTER);p.value=DESK_POINTER_HOVER;p.generation=session_client(s,i)->generation;p.x=x-w.x-1;p.y=y-w.y-44;
        queue_input(s,i,p);return;
    }
    for (int i=0;i<session_capacity(s);i++) if (pointer_owned(s,i)) {
        struct desk_packet p=desk_packet_new(DESK_POINTER);
        p.x=x-desktop_window_at(&s->scene,i)->frame.x-1; p.y=y-desktop_window_at(&s->scene,i)->frame.y-44;
        p.generation=session_client(s,i)->generation;
        if(pressed && session_client(s,i)->report_state) {
            if(!++s->press_serial)++s->press_serial;
            p.serial=session_client(s,i)->press_serial=s->press_serial;
        }
        p.value=(buttons&MOUSE_LEFT?DESK_POINTER_LEFT:0)|(pressed?DESK_POINTER_PRESS:0);
        if(!buttons && s->scene.apps && s->scene.focus==i && !session_client(s,i)->parent_window &&
           (abs(x-s->drop.start_x)>=6 || abs(y-s->drop.start_y)>=6)) {
            int target=drop_target(s,x,y);
            int text=text_drop_window(s,i) && text_drop_window(s,target) && target!=i;
            if(target>=0 && (text || desktop_window_at(&s->scene,i)->application==DESK_APP_FILES)) {
                s->drop.action=text?((s->modifiers&SRV_KEY_SHIFT)?DESK_DROP_MOVE:DESK_DROP_COPY):0;
                s->drop.received=s->drop.total=s->drop.delivered=0;
                p.surface=s->drop.action;
                if(++s->drop.serial>DESK_DROP_SERIAL)s->drop.serial=1;
                s->drop.count=s->drop.remaining=0;
                s->drop.source=session_client(s,i)->identity;s->drop.target=session_client(s,target)->identity;
                s->drop.x=x;s->drop.y=y;s->drop.since=srv_ticks();p.serial=s->drop.serial;
            }
        }
        queue_input(s,i,p); break;
    }
    if (!(buttons&MOUSE_LEFT)) s->pointer_pid=0;
}
static void timing_print(const char *name,const struct perf_sample *p) {
    desk_log("cursor-timing: %s count=%llu mean_us=%llu max_us=%llu p95_bound_us=%llu p99_bound_us=%llu\n",
        name,(unsigned long long)p->count,(unsigned long long)(p->count?p->total/p->count:0),
        (unsigned long long)p->max,(unsigned long long)perf_percentile(p,95),(unsigned long long)perf_percentile(p,99));
}
struct ssd_trial {
    uint64_t started, visible, pid;
    unsigned step;
    int closing, done, general, files, places, write;
    char folder[80],payload[64],script[64];
    uint64_t device,original,executable,duplicate,text_pid;
    unsigned uid,gid,text_pass;
};

/* This rehearsal only supplies input to the normal Files client. Wait for
 * its menus and the worker's actual output before advancing each step. */
static int ssd_trial_read(const char *path,char *buf,size_t capacity) {
    FILE *file=fopen(path,"r");
    if(!file)return -1;
    size_t n=fread(buf,1,capacity,file);
    int bad=ferror(file);
    fclose(file);
    if(bad || n>=capacity)return -1;
    buf[n]=0;
    return (int)n;
}

static int ssd_trial_matches(struct ssd_trial *trial,const char *name) {
    char path[128],data[64];
    snprintf(path,sizeof(path),"%s/%s",trial->folder,name);
    return ssd_trial_read(path,data,sizeof(data))==(int)strlen(trial->payload) && !strcmp(data,trial->payload);
}

/* A second token-bound fixture opts into metadata checks. The ordinary
 * one-file desktop rehearsal never runs the command-line tests. */
static int ssd_trial_file(struct ssd_trial *trial,const char *name,const char *expected,
                          unsigned uid,unsigned gid,unsigned mode,uint64_t *inode) {
    char path[128],data[64];
    struct stat st;
    snprintf(path,sizeof(path),"%s/%s",trial->folder,name);
    if(lstat(path,&st) || !S_ISREG(st.st_mode) || st.st_nlink!=1 || !st.st_ino || !st.st_dev ||
       (trial->device && trial->device!=st.st_dev) ||
       st.st_uid!=uid || st.st_gid!=gid || (st.st_mode&07777)!=mode ||
       ssd_trial_read(path,data,sizeof(data))!=(int)strlen(expected) || strcmp(data,expected) ||
       (*inode && *inode!=st.st_ino)) {
        desk_log("desktop-ssd: metadata mismatch file=%s\n",name);
        return -1;
    }
    trial->device=st.st_dev;*inode=st.st_ino;
    desk_log("desktop-ssd: checked %s uid=%u gid=%u mode=%04o inode=%llu bytes=%u\n",
             name,uid,gid,mode,(unsigned long long)*inode,(unsigned)strlen(expected));
    return 0;
}

static int ssd_trial_copies(struct ssd_trial *trial) {
    /* The clients have exited. Only replace the file created by the
     * preceding successful cp -p. Stop at the first discrepancy. */
    unsigned uid=trial->uid,gid=trial->gid;
    uint64_t masked=0,preserved=0,replaced=0;
    const char *folder=trial->folder;
    char args[256];
    desk_log("desktop-ssd: testing cp with umask 0077\n");
    snprintf(args,sizeof(args),"%s/z-mode.txt %s/masked.txt",folder,folder);
    if(srv_spawn_args("/fat/bin/cp",args) ||
       ssd_trial_file(trial,"masked.txt",trial->script,0,0,0700,&masked))return -1;
    snprintf(args,sizeof(args),"-p %s/z-mode.txt %s/preserved.txt",folder,folder);
    if(srv_spawn_args("/fat/bin/cp",args) ||
       ssd_trial_file(trial,"preserved.txt",trial->script,uid,gid,0751,&preserved))return -1;
    snprintf(args,sizeof(args),"-p %s/source.txt %s/replaced.txt",folder,folder);
    if(srv_spawn_args("/fat/bin/cp",args) ||
       ssd_trial_file(trial,"replaced.txt",trial->payload,uid,gid,0600,&replaced))return -1;
    snprintf(args,sizeof(args),"%s/z-mode.txt %s/replaced.txt",folder,folder);
    if(srv_spawn_args("/fat/bin/cp",args) ||
       ssd_trial_file(trial,"replaced.txt",trial->script,uid,gid,0600,&replaced) ||
       ssd_trial_file(trial,"source.txt",trial->payload,uid,gid,0600,&trial->original) ||
       ssd_trial_file(trial,"z-mode.txt",trial->script,uid,gid,0751,&trial->executable) ||
       ssd_trial_file(trial,"verified.txt",trial->payload,0,0,0600,&trial->duplicate))return -1;
    const uint64_t ids[]={trial->original,trial->executable,trial->duplicate,masked,preserved,replaced};
    for(unsigned i=0;i<6;i++)for(unsigned j=0;j<i;j++)if(ids[i]==ids[j])return -1;
    return 0;
}

static int ssd_trial_prepare(struct ssd_trial *trial) {
    char token[17];
    if(ssd_trial_read("/Home-ssd-files",token,sizeof(token))!=16)return -1;
    for(int i=0;i<16;i++)if(!token[i] || !strchr("0123456789abcdef",token[i]))return -1;
    snprintf(trial->folder,sizeof(trial->folder),"/internal/home/paul/srvros-files-%s",token);
    snprintf(trial->payload,sizeof(trial->payload),"SrvrOS Files trial %s\n",token);
    DIR *dir=opendir(trial->folder);
    if(!dir)return -1;
    struct dirent *entry;
    int found=0;
    errno=0;
    while((entry=readdir(dir))) {
        if(!strcmp(entry->d_name,".") || !strcmp(entry->d_name,".."))continue;
        int flag=!strcmp(entry->d_name,"source.txt")?1:!strcmp(entry->d_name,"z-mode.txt")?2:
                 !strcmp(entry->d_name,"text.txt")?4:0;
        if(!flag || (found&flag)) {found=0;break;}
        found|=flag;
    }
    int bad=errno;
    if(closedir(dir) || bad)return -1;
    if(found==4) {
        struct stat st;
        if(lstat(trial->folder,&st) || !S_ISDIR(st.st_mode) || (st.st_mode&07777)!=0700 ||
           !st.st_uid || !st.st_gid || geteuid() || getegid())return -1;
        trial->uid=st.st_uid;
        trial->gid=st.st_gid;
        trial->text_pass=1;
        snprintf(trial->payload,sizeof(trial->payload),"SrvrOS Text trial %s\n",token);
        return ssd_trial_file(trial,"text.txt",trial->payload,trial->uid,trial->gid,0600,&trial->original);
    }
    if(found!=1 && found!=3)return -1;
    if(found==1)return ssd_trial_matches(trial,"source.txt")?0:-1;
    char source[128];
    struct stat st;
    snprintf(source,sizeof(source),"%s/source.txt",trial->folder);
    if(lstat(source,&st) || !st.st_uid || !st.st_gid || geteuid() || getegid())return -1;
    trial->uid=st.st_uid;
    trial->gid=st.st_gid;
    snprintf(trial->script,sizeof(trial->script),"#!/bin/false\n# %s\n",token);
    return ssd_trial_file(trial,"source.txt",trial->payload,trial->uid,trial->gid,0600,&trial->original) ||
           ssd_trial_file(trial,"z-mode.txt",trial->script,trial->uid,trial->gid,0751,&trial->executable)?-1:0;
}

static void ssd_trial_key(struct session *s,unsigned usage,unsigned modifiers,unsigned codepoint) {
    struct srv_key_event key={.abi_version=SRV_KEY_EVENT_VERSION,.struct_size=sizeof(key),
        .usage=usage,.modifiers=modifiers,.codepoint=codepoint,.flags=SRV_KEY_DOWN_EVENT};
    struct desk_packet p=desk_packet_new(DESK_KEY);
    memcpy(p.text,&key,sizeof(key));
    queue_input(s,s->scene.focus,p);
}

static int ssd_trial_input(struct session *s,struct ssd_trial *trial) {
    int i=s->scene.focus;
    if(i<0 || desktop_window_at(&s->scene,i)->application!=DESK_APP_FILES)return 0;
    struct client *c=session_client(s,i);
    if(!desktop_window_at(&s->scene,i)->pixels || c->awaiting || c->closing)return 0;
    char folder_title[80];
    snprintf(folder_title,sizeof(folder_title),"Files — %s",strrchr(trial->folder,'/')+1);
    int root=window_root(s,i);
    if(strcmp(desktop_window_at(&s->scene,root)->title,folder_title))return 0;
    const struct desk_menu_store *menus=&session_client(s,root)->menus;
    if(!trial->pid)trial->pid=c->pid;
    if(trial->pid!=c->pid)return -1;
    if(trial->step==3 || trial->step==5) {
        if(!c->parent_window)return 0;
        const char *title=trial->step==3?"Duplicate file":"Rename item";
        if(strcmp(desktop_window_at(&s->scene,i)->title,title))return -1;
        /* The dialog can appear before the parent's menu packets finish.
         * Wait for the next action to be disabled before pressing Enter.
         * Only a newer menu after the worker and relist can enable it. */
        const char *next=trial->step==3?"Rename…":"Open selected item";
        unsigned j=0;
        while(j<menus->count && strcmp(menus->items[j].label,next))j++;
        if(j==menus->count || !(menus->items[j].flags&DESK_MENU_DISABLED))return 0;
        desk_log("desktop-ssd: Files input step=%u prompt=%s menu=%llu\n",trial->step,title,
            (unsigned long long)menus->revision);
        if(trial->step==5) {
            ssd_trial_key(s,4,SRV_KEY_CTRL,0);
            for(const char *p="verified.txt";*p;p++)
                ssd_trial_key(s,*p=='.'?55:4+*p-'a',0,*p);
        }
        ssd_trial_key(s,SRV_KEY_ENTER,0,0);
        trial->step++;
        return 0;
    }
    if(c->parent_window)return 0;
    const char *label=trial->step==1?"New folder…":trial->step==2 && !trial->text_pass?"Duplicate…":
                      trial->step==4?"Rename…":"Open selected item";
    for(unsigned j=0;j<menus->count;j++) {
        const struct desk_menu_item *item=&menus->items[j];
        if(strcmp(item->label,label) || (item->flags&DESK_MENU_DISABLED))continue;
        if(trial->step==4 && !ssd_trial_matches(trial,"source copy.txt"))return -1;
        if(trial->step==6 && (!ssd_trial_matches(trial,"verified.txt") ||
           !ssd_trial_matches(trial,"source.txt")))return -1;
        if(trial->executable && (trial->step==4 || trial->step==6) &&
           ssd_trial_file(trial,trial->step==4?"source copy.txt":"verified.txt",
                          trial->payload,0,0,0600,&trial->duplicate))return -1;
        desk_log("desktop-ssd: Files input step=%u action=%s menu=%llu\n",trial->step,trial->step==1?"Home":label,
            (unsigned long long)menus->revision);
        if(trial->step==1)ssd_trial_key(s,SRV_KEY_HOME,0,0);
        else global_menu_action(s,item->id);
        trial->step++;
        return 0;
    }
    return 0;
}

/* Feed the ordinary Text client only when Files opened the expected document.
 * The clean/dirty title transitions acknowledge load, editing and completion
 * of Save. Never dismiss an unexpected dialog or write the file here. */
static int ssd_trial_text(struct session *s,struct ssd_trial *trial,uint64_t now) {
    if(trial->closing) {
        if(child_index(s,trial->text_pid)>=0)return 0;
        if(s->child_reaped!=1)return -1;
        trial->closing=0;
        trial->step=1;
        trial->text_pass=2;
        return 0;
    }
    if(trial->step<=2)return ssd_trial_input(s,trial);
    if(trial->step==6) {
        /* Leave the result visible and allow the saved Wi-Fi join to finish. */
        if(now-trial->visible>=15000000u) {
            trial->done=1;
            global_menu_action(s,GLOBAL_EXIT);
        }
        return 0;
    }
    int i=s->scene.focus;
    if(i<0)return 0;
    const struct desktop_window *w=desktop_window_at(&s->scene,i);
    struct client *c=session_client(s,i);
    if(w->application!=DESK_APP_TEXT || !w->pixels || c->awaiting || c->input_count)return 0;
    if(c->parent_window || c->closing || c->close_requested)return -1;
    const struct desk_menu_item *save=NULL;
    for(unsigned j=0;j<c->menus.count;j++)
        if(!strcmp(c->menus.items[j].label,"Save"))save=&c->menus.items[j];
    if(!save || (save->flags&DESK_MENU_DISABLED))return 0;
    if(trial->step==3) {
        if(strcmp(w->title,"Text — text.txt"))return 0;
        char path[128];
        snprintf(path,sizeof(path),"%s/text.txt",trial->folder);
        int opened=0;
        for(int j=0;j<session_capacity(s);j++) {
            struct client *source=session_client(s,j);
            if(source->pid==trial->pid && !source->parent_window && !strcmp(source->launch_path,path))opened=1;
        }
        if(!opened || !c->pid || c->pid==trial->text_pid ||
           ssd_trial_file(trial,"text.txt",trial->payload,trial->uid,trial->gid,0600,&trial->original))return -1;
        trial->text_pid=c->pid;
        desk_log("desktop-ssd: Text edit=%u pid=%llu path=%s\n",trial->text_pass,(unsigned long long)c->pid,path);
        const char *word=trial->text_pass==1?"edited":"again";
        ssd_trial_key(s,SRV_KEY_END,SRV_KEY_CTRL,0);
        for(const char *p=word;*p;p++)ssd_trial_key(s,4+*p-'a',0,*p);
        ssd_trial_key(s,SRV_KEY_ENTER,0,0);
        strcat(trial->payload,word);
        strcat(trial->payload,"\n");
        trial->step++;
    } else if(c->pid!=trial->text_pid)return -1;
    else if(trial->step==4) {
        if(strcmp(w->title,"Text — text.txt *"))return 0;
        desk_log("desktop-ssd: Text Save=%u\n",trial->text_pass);
        /* Editing can republish the menu after the dirty title. Ctrl-S
         * follows the edits in the input queue without a stale menu ID. */
        ssd_trial_key(s,0x16,SRV_KEY_CTRL,0);
        trial->step++;
    } else {
        if(strcmp(w->title,"Text — text.txt"))return 0;
        if(ssd_trial_file(trial,"text.txt",trial->payload,trial->uid,trial->gid,0600,&trial->original))return -1;
        desk_log("desktop-ssd: Text verified=%u\n",trial->text_pass);
        if(trial->text_pass==1) {
            request_close(s,i);
            trial->closing=1;
            strcpy(s->scene.notice,"SSD trial   First save verified. Reopening in Text for the second edit.");
        } else {
            trial->visible=now;
            trial->step++;
            strcpy(s->scene.notice,"SSD trial   Both Text saves verified. Returning to Ubuntu automatically.");
        }
        desk_damage_add(&s->damage,(struct desk_rect){0,s->damage.height-96,s->damage.width,96});
    }
    return 0;
}

static int ssd_trial_tick(struct session *s,struct ssd_trial *trial,uint64_t now) {
    static const char *const general[]={
        "/ssd/usr/share/common-licenses",
        "/ssd/usr/share/distro-info",
        "/ssd/usr/share/common-licenses/Artistic"
    };
    static const char *const selected[]={
        "/ssd/usr/share/common-licenses",
        "/ssd/var/tmp/srvros-air62-ranges",
        "/ssd/usr/share/common-licenses/BSD"
    };
    const char *const *paths=trial->general?general:selected;
    if(!trial->started)trial->started=now;
    if(!now || now-trial->started>100000000 || s->child_errors)return -1;
    if(trial->done)return 0;
    if(s->exiting)return -1;
    if(trial->files && !trial->step) {
        if(trial->write) {
            if(ssd_trial_prepare(trial)) {
                desk_log("desktop-ssd: Files fixture refused\n");
                return -1;
            }
            if(spawn_app_request(s,DESK_APP_FILES,trial->folder,""))return -1;
            strcpy(s->scene.notice,trial->text_pass?"SSD trial   Text will edit, save and reopen a test file. Leave USB connected.":
                   "SSD trial   Files will duplicate, rename and open a document. Leave USB connected.");
            trial->step=1;
            return 0;
        }
        if(spawn_app_request(s,DESK_APP_FILES,trial->places?"--ssd-places":"--ssd-navigation",""))return -1;
        strcpy(s->scene.notice,"SSD trial   Files will change pages and open LGPL. Leave USB connected.");
        trial->step=1;
        return 0;
    }
    if(trial->files) {
        if(trial->text_pass)return ssd_trial_text(s,trial,now);
        if(trial->write && trial->step<=6)return ssd_trial_input(s,trial);
        /* Only Files may launch Text. Begin the idle period after the
         * document window publishes its first surface. */
        for(int i=0;i<session_capacity(s);i++) {
            if(!session_client(s,i)->pid || desktop_window_at(&s->scene,i)->application!=DESK_APP_TEXT ||
               !desktop_window_at(&s->scene,i)->pixels || session_client(s,i)->awaiting)continue;
            if(!trial->visible) {
                if(trial->write) {
                    char expected[128];
                    snprintf(expected,sizeof(expected),"%s/verified.txt",trial->folder);
                    int found=0;
                    for(int j=0;j<session_capacity(s);j++) {
                        struct client *source=session_client(s,j);
                        if(source->pid==trial->pid && !source->parent_window &&
                           !strcmp(source->launch_path,expected))found=1;
                    }
                    if(!found)return -1;
                    desk_log("desktop-ssd: Files opened %s\n",expected);
                }
                trial->visible=now;
                trial->pid=session_client(s,i)->pid;
                strcpy(s->scene.notice,trial->write?"SSD trial   Returning to Ubuntu automatically.":"SSD trial   Returning to Ubuntu after 60 seconds.");
                desk_damage_add(&s->damage,(struct desk_rect){0,s->damage.height-96,s->damage.width,96});
            }
            if(trial->pid!=session_client(s,i)->pid)return -1;
            if(now-trial->visible>=(trial->write?6000000u:60000000u)) {
                trial->done=1;
                global_menu_action(s,GLOBAL_EXIT);
            }
            return 0;
        }
        return trial->visible?-1:0;
    }
    if(trial->closing) {
        if(child_index(s,trial->pid)>=0)return 0;
        trial->step++;
        trial->closing=0;
        trial->pid=trial->visible=0;
    }
    if(!trial->pid) {
        if(spawn_app_request(s,trial->step==2?DESK_APP_TEXT:DESK_APP_FILES,paths[trial->step],""))return -1;
        trial->pid=UINT64_MAX; /* Waiting for admission by the launch worker. */
    }
    if(trial->pid==UINT64_MAX) {
        if(!s->last_launch_pid)return 0;
        trial->pid=s->last_launch_pid;
    }
    for(int i=0;i<session_capacity(s);i++) {
        if(session_client(s,i)->pid!=trial->pid || !desktop_window_at(&s->scene,i)->pixels ||
           session_client(s,i)->awaiting)continue;
        if(!trial->visible) {
            trial->visible=now;
            desk_log("desktop-ssd: ready path=%s\n",paths[trial->step]);
            strcpy(s->scene.notice,trial->step==2?"SSD trial 3/3   Leave USB connected. Returning after 60 seconds.":
                trial->step?(trial->general?"SSD trial 2/3   Distribution data":"SSD trial 2/3   Large, fragmented and sparse files"):"SSD trial 1/3   Licenses");
            desk_damage_add(&s->damage,(struct desk_rect){0,s->damage.height-96,s->damage.width,96});
        }
        if(now-trial->visible<(trial->step==2?60000000u:2500000u))return 0;
        if(trial->step==2) {
            trial->done=1;
            global_menu_action(s,GLOBAL_EXIT);
        } else {
            trial->closing=1;
            request_close(s,i);
        }
        return 0;
    }
    return trial->visible?-1:0;
}

/* The unattended desktop owns its test process separately from GUI
 * windows. Client completion triggers Disconnect. */
static long home_http_start(char *directory,unsigned cycle) {
    char *args[]={"/init","--air-home-http",cycle==1?"1":"2",directory,NULL};
    struct srv_exec_request request={.path=args[0],.argv=args,.flags=SRV_EXEC_BACKGROUND,
        .stdin_fd=0,.stdout_fd=1,.stderr_fd=2};
    return srv_exec(&request);
}

static void home_http_record(unsigned cycle,uint64_t status,uint64_t elapsed) {
    desk_log("air-home-wifi: http_client=1 exited=1 status=%llu\n",(unsigned long long)status);
    desk_log("air-home-wifi: file_cycle=%u verified=%u span_us=%llu\n",cycle,
        status?0u:cycle==1?7u:1u,(unsigned long long)elapsed);
}
#include "wifi_check.h"
#include "connected_check.h"

static bool usb_documents_ready(void) {
    const char *path=DESK_WORKSPACE_HOME "/Documents";
    struct stat info;
    return (mkdir(path,0755)==0 || errno==EEXIST) && !stat(path,&info) && S_ISDIR(info.st_mode);
}

/* The worker polls the read end during scheduled waits. Closing the only
 * writer wakes it even if deskd exits before normal session teardown. */
static int start_catalog_refresh(const struct srv_profile_session *profile, long *child) {
    if (!srv_profile_has_store(profile)) return -1;
    int dir = srv_package_repository_directory(profile->home, 0);
    if (dir < 0) return -1;
    struct stat st;
    int enabled = !fstatat(dir, "auto-refresh", &st, AT_SYMLINK_NOFOLLOW) && S_ISREG(st.st_mode);
    if (!enabled) {
        DIR *sources = fdopendir(dir);
        if (!sources) { close(dir); return -1; }
        struct dirent *entry;
        while ((entry = readdir(sources))) {
            if (strncmp(entry->d_name, "auto-refresh-", 13)) continue;
            if (!fstatat(dir, entry->d_name, &st, AT_SYMLINK_NOFOLLOW) && S_ISREG(st.st_mode)) {
                enabled = 1;
                break;
            }
        }
        closedir(sources);
    } else close(dir);
    if (!enabled) return -1;
    struct srv_profile_environment env;
    int stop[2];
    if (!srv_profile_environment_init(&env, profile, "/fat/bin:/bin") || pipe(stop)) return -1;
    char *args[] = {"/fat/bin/srvpkg", "--catalog-worker", NULL};
    struct srv_exec_request request = {.path=args[0], .argv=args, .envp=env.envp,
        .flags=SRV_EXEC_BACKGROUND, .stdin_fd=stop[0], .stdout_fd=1, .stderr_fd=2};
    long pid = srv_exec(&request);
    close(stop[0]);
    desk_log("deskd: catalog worker result=%ld\n", pid);
    if (pid > 0) {
        *child = pid;
        return stop[1];
    }
    close(stop[1]);
    return -1;
}

int main(int argc,char **argv) {
    const char *account_home=NULL;
    if(argc==7 && !strcmp(argv[1],DESKTOP_SESSION_CHILD_ARG) && !strcmp(argv[2],"--apps-trace") &&
       !strcmp(argv[3],"--local-account")) {
        char *uid_end,*gid_end;
        unsigned long uid=strtoul(argv[4],&uid_end,10),gid=strtoul(argv[5],&gid_end,10);
        if(!uid || !gid || *uid_end || *gid_end || uid>=UINT32_MAX || gid>=UINT32_MAX ||
           !srv_profile_account_home_valid(argv[6]) ||
           srv_syscall4(SYS_PROCESS_CREDENTIALS,SRV_PROCESS_CREDENTIALS_DROP_LOCAL,uid,gid,
               (long)(argv[6]+sizeof(SRV_LOCAL_ACCOUNT_HOME_PREFIX)-1)) ||
           chdir(argv[6])) return 1;
        account_home=argv[6];
        /* The account owns this work. Existing homes acquire these directories
         * on their next graphical login after an upgrade. */
        static const char *const directories[]={"Documents",".cache",".config",".local",".local/share","tmp"};
        for(unsigned i=0;i<sizeof(directories)/sizeof(directories[0]);i++) {
            if(mkdir(directories[i],0700)<0 && errno!=EEXIST)return 1;
        }
        argc=3;argv[3]=NULL;
    }
    int session_child=0,supervised_desktop=1;
    int air_home=argc==3 && !strcmp(argv[1],"--home-apps") && !strcmp(argv[2],"--air61-limit");
    if(air_home){argc=2;argv[2]=NULL;}
    for(int i=1;i<argc;i++)if(!strcmp(argv[i],DESKTOP_SESSION_CHILD_ARG)) {
        if(session_child){srv_puts("deskd: duplicate session child marker\n");return 1;}
        session_child=1;
        for(int j=i;j<argc;j++)argv[j]=argv[j+1];
        argc--;i--;
    }
    bool home_checklist=argc==2 && !strcmp(argv[1],"--air62-home-trial");
    bool air62_reopen=argc==2 && !strcmp(argv[1],"--air62-reopen");
    bool air62_ram=argc==2 && !strcmp(argv[1],"--air62-reopen-ram");
    bool air62_present=air62_reopen || air62_ram || (argc==2 && !strcmp(argv[1],"--air62-present"));
    /* The kernel owns the entire bounded process tree for this session. */
    if(air62_present)supervised_desktop=0;
    bool air62_input=argc==2 && !strcmp(argv[1],"--air62-input");
    bool usb_home=air62_input || (air62_present && !air62_ram) || home_checklist || (argc==2 && !strcmp(argv[1],"--air62-home"));
    bool temporary_home=air62_ram || (argc==2 && !strcmp(argv[1],"--air62-ram"));
    if(usb_home && (access(DESK_WORKSPACE_HOME "/.workspace",R_OK) || access(DESK_WORKSPACE_HOME,W_OK))) {
        srv_puts("deskd: prepared USB Home unavailable\n");return 1;
    }
    int ssd_places=argc==2 && !strcmp(argv[1],"--ssd-places");
    int ssd_files=ssd_places || (argc==2 && !strcmp(argv[1],"--ssd-files"));
    for(int i=1;i<argc;i++)if(!usb_home && !ssd_files && strcmp(argv[i],"--apps") && strcmp(argv[i],"--apps-trace") &&
        strcmp(argv[i],"--trace") && strcmp(argv[i],"--choose-profile") &&
        strncmp(argv[i],"--profile=",10) && strncmp(argv[i],"--scale=",8) &&
        strncmp(argv[i],"--profile-transfer-stop=",24))supervised_desktop=0;
    if(session_child && !supervised_desktop) {srv_puts("deskd: session child requires an ordinary desktop\n");return 1;}
    if(supervised_desktop && !session_child) {
        int result=desktop_session_supervise(argc,argv);
        if(result!=DESKTOP_SESSION_NOTSUP)return result;
        srv_puts("deskd: scoped switching unavailable in this diagnostic lifetime\n");
    }
    if(usb_home && !usb_documents_ready()) {
        srv_puts("deskd: USB Documents unavailable. Check Home or use desktop ram.\n");
        return 1;
    }
    if(usb_home || temporary_home || ssd_files)argv[1]="--apps";
    struct srv_profile_session selected_profile={0};char portable_path[160];const char *profile_home=NULL;
    const char *profile_transfer_stop=NULL;
    for(int i=1;i<argc;i++)if(!strncmp(argv[i],"--profile-transfer-stop=",24)) {
        if(profile_transfer_stop || !profile_transfer_stop_valid(argv[i]+24)) {
            ui_puts("deskd: invalid or duplicate profile-transfer test checkpoint\n");return 1;
        }
        profile_transfer_stop=argv[i]+24;
        for(int j=i;j<argc;j++)argv[j]=argv[j+1];
        argc--;i--;
    }
    int choose_profile=0,profile_server_registered=0;
    for(int i=1;i<argc;i++)if(!strcmp(argv[i],"--choose-profile")) {
        choose_profile=1;
        for(int j=i;j<argc;j++)argv[j]=argv[j+1];
        argc--;i--;
    }
    for(int i=1;i<argc;i++) if(!strncmp(argv[i],"--profile=",10)) {
        if(profile_home){ui_puts("deskd: select exactly one profile\n");return 1;}
        profile_home=argv[i]+10;
        for(int j=i;j<argc;j++)argv[j]=argv[j+1];
        argc--;i--;
    }
    if(profile_home && choose_profile) {
        ui_puts("deskd: --choose-profile cannot be combined with --profile\n");return 1;
    }
    if(profile_home && desktop_profile_load(&selected_profile,portable_path,sizeof(portable_path),profile_home)) {
        ui_puts("deskd: profile unavailable or invalid; restore it or start without --profile.\n");return 1;
    }
    unsigned scale=1;int explicit_scale=0;
    for (int i=1;i<argc;i++) if (!strncmp(argv[i],"--scale=",8)) {
        explicit_scale=1;
        if (!strcmp(argv[i],"--scale=1")) scale=1;
        else if (!strcmp(argv[i],"--scale=2")) scale=2;
        else { ui_puts("deskd: scale must be 1 or 2\n"); return 1; }
        for (int j=i;j<argc;j++) argv[j]=argv[j+1];
        argc--; i--;
    }
    int pointer_trace=0, apps_trace=0;
    int ordinary_desktop=1;
    for(int i=1;i<argc;i++)if(strcmp(argv[i],"--apps") && strcmp(argv[i],"--apps-trace") && strcmp(argv[i],"--trace"))ordinary_desktop=0;
    if(choose_profile && !ordinary_desktop) {
        ui_puts("deskd: --choose-profile requires an ordinary desktop session\n");return 1;
    }
    if(profile_home) for(int i=1;i<argc;i++) {
        if(strcmp(argv[i],"--apps") && strcmp(argv[i],"--apps-trace") && strcmp(argv[i],"--trace")) {
            ui_puts("deskd: profile selection requires an ordinary desktop session\n");return 1;
        }
    }
    for (int i=1;i<argc;i++) {
        if (!strcmp(argv[i],"--trace")) pointer_trace=1;
        if (!strcmp(argv[i],"--apps-trace")) apps_trace=1;
    }
    if(profile_transfer_stop && (!ordinary_desktop || !apps_trace)) {
        ui_puts("deskd: profile-transfer test checkpoint requires an ordinary --apps-trace session\n");return 1;
    }
    if (argc==2 && strcmp(argv[1],"--license")==0) { ui_puts(desk_font_license); return 0; }
    struct gfx_info info={0};
    if (gfx_info(&info)!=0 || info.width<640 || info.height<480 || info.width>3840 || info.height>2160) return 1;
    if(air62_present && (!(info.flags&GFX_FLAG_FENCED_PRESENT) || info.width!=1440 || info.height!=900))return 1;
    if (!explicit_scale && info.scale_num==2 && info.scale_den==1 && info.width>=1280 && info.height>=960) scale=2;
    /* A single-use, pinned broker is already supervising this RAM desktop.
     * A profile picker would consume the only presentation lease. */
    int interactive=(info.flags&GFX_FLAG_PRO112_DESKTOP)!=0;
    int retina_home=interactive && argc==2 && !strcmp(argv[1],"--home-apps");
    if(interactive) {
        if((!retina_home && (!ordinary_desktop || argc!=2 || strcmp(argv[1],"--apps"))) || session_child ||
           account_home || profile_home || choose_profile || !(info.flags&GFX_FLAG_FENCED_PRESENT) ||
           info.width!=2880 || info.height!=1800 || scale!=2) return 1;
        if(retina_home) {
            if(access(DESK_WORKSPACE_HOME,W_OK))return 1;
            desk_log("pro112-home-apps: v=1 scale=2 workspace=1\n");
        } else desk_log("pro112-ordinary: v=1 apps=1 scale=2 ram=1\n");
    }
    if(ordinary_desktop && !interactive && !profile_home && !account_home) {
        struct desktop_profile_request request={.root="/fat/home",.remember_path="/fat/home/.desktop-profile",.scale=scale,.force=choose_profile,.create_stop=profile_transfer_stop};
        struct desktop_profile_result choice;
        int result=desktop_profile_choose(&request,&choice);
        if(result==DESKTOP_PROFILE_ERROR) {desk_log("deskd: %s\n",choice.error);return 1;}
        if(result==DESKTOP_PROFILE_CONSOLE)return session_child?DESKTOP_SESSION_CONSOLE:0;
        profile_server_registered=choice.server_registered;
        if(result==DESKTOP_PROFILE_SELECTED) {
            selected_profile=choice.profile;strcpy(portable_path,choice.portable_path);profile_home=selected_profile.home;
        }
    }
    int control_monitor=argc==2 && !strcmp(argv[1],"--battery-monitor");
    int control_manual=control_monitor || (argc==2 && !strcmp(argv[1],"--battery-controls-manual"));
    int control_capture=control_manual || (argc==2 && !strcmp(argv[1],"--battery-controls"));
    int control_files_cancel=argc==2 && !strcmp(argv[1],"--battery-control-files-cancel");
    int control_files=control_files_cancel || (argc==2 && !strcmp(argv[1],"--battery-control-files"));
    int coexist_workspace=control_files || (argc==2 && !strcmp(argv[1],"--coexist-workspace"));
    int coexist_files=coexist_workspace || (argc==2 && !strcmp(argv[1],"--coexist-files"));
    int coexist_text=coexist_files || (argc==2 && !strcmp(argv[1],"--coexist-text"));
    int coexist=coexist_text || (argc==2 && !strcmp(argv[1],"--coexist-capture"));
    int power_trial=argc==2 && !strcmp(argv[1],"--power-phases");
    int battery_work=argc==2 && !strcmp(argv[1],"--battery-work-capture");
    int battery_guided=argc==2 && !strcmp(argv[1],"--battery-transition-capture");
    int battery_idle=argc==2 && !strcmp(argv[1],"--battery-idle-capture");
    int idle_capture=battery_idle || (argc==2 && !strcmp(argv[1],"--idle-capture"));
    int wifi_trial=argc==2 && !strcmp(argv[1],"--wifi-trial");
    int wifi_reconnect_trial=argc==2 && !strcmp(argv[1],"--wifi-reconnect-trial");
    int wifi_realtek_trial=argc==2 && !strcmp(argv[1],"--wifi-realtek-trial");
    int wifi_netgear_trial=argc==2 && !strcmp(argv[1],"--wifi-netgear-trial");
    int wifi_netgear_replug_trial=argc==2 && !strcmp(argv[1],"--wifi-netgear-replug-trial");
    int wifi_netgear_replug_check=argc==2 && !strcmp(argv[1],"--wifi-netgear-replug-check");
    int wifi_reattach_trial=argc==2 && !strcmp(argv[1],"--wifi-reattach-trial");
    int wifi_replug_trial=argc==2 && !strcmp(argv[1],"--wifi-replug-trial");
    int wifi_active_remove_trial=argc==2 && !strcmp(argv[1],"--wifi-active-remove-trial");
    int wifi_managed_trial=wifi_netgear_replug_check || wifi_netgear_replug_trial || wifi_netgear_trial || wifi_realtek_trial || wifi_active_remove_trial || wifi_replug_trial || wifi_reattach_trial || wifi_reconnect_trial || (argc==2 && !strcmp(argv[1],"--wifi-managed-trial"));
    int network_trial=argc==2 && !strcmp(argv[1],"--network-trial");
    /* The emulated RAM path runs without the native wake lease. */
    int air_long=argc==2 && (!strcmp(argv[1],"--air61-sustained") || !strcmp(argv[1],"--air61-sustained-ram"));
    unsigned air_limit=air_long?900:180;
    int pro_apps=argc==2 && !strcmp(argv[1],"--pro112-apps");

    int retina_broker=pro_apps || interactive;
    int bounded_apps=air_home || pro_apps;
    int pro_live=argc==2 && (!strcmp(argv[1],"--pro112-live") || !strcmp(argv[1],"--pro112-live-ram"));
    int air_drag=pro_live || air_long || (argc==2 && (!strcmp(argv[1],"--air61-drag") || !strcmp(argv[1],"--air61-drag-ram")));
    int pro_ram=argc==2 && !strcmp(argv[1],"--pro112-broker-ram");
    int air_ram=pro_ram || (pro_live && !strcmp(argv[1],"--pro112-live-ram")) || (argc==2 && (!strcmp(argv[1],"--air61-sustained-ram") || !strcmp(argv[1],"--air61-window-ram") || !strcmp(argv[1],"--air61-drag-ram")));
    int air_window=air_drag || air_ram || (argc==2 && !strcmp(argv[1],"--air61-window"));
    int pro_forced=argc==2 && !strcmp(argv[1],"--pro112-forced");
    int air_sweep=pro_forced || air_window || (argc==2 && !strcmp(argv[1],"--air61-sweep"));
    uint64_t air_start=air_window?(uint64_t)srv_monotonic_us():0;
    unsigned air_moves=0,air_releases=0,air_prompt_frame=0,air_release_frame=0;
    uint64_t air_visible=0,air_first=0,air_last=0,air_gap=0,air_gap_end=0;
    unsigned air_auto=0,air_slow=0;
    int air_step=6;
    if((air_sweep || bounded_apps || interactive) && (!(info.flags&GFX_FLAG_FENCED_PRESENT) ||
       ((pro_ram || pro_live || pro_forced || retina_broker) ? (info.width!=2880 || info.height!=1800 || scale!=2) :
                  (info.width!=1366 || info.height!=768 || scale!=1))))
        return 1;
    int presentation_trial=argc==2 && !strcmp(argv[1],"--presentation-trial");
    int retina_screenshot=argc==2 && !strcmp(argv[1],"--retina-screenshot");
    int sound_trial=argc==2 && !strcmp(argv[1],"--sound-trial");
    int retina_trial=retina_screenshot || (argc==2 && !strcmp(argv[1],"--retina-trial"));
    int ehci_file_trial=argc==3 && !strcmp(argv[1],"--ehci-file-trial");
    bool wifi_lid_settings=argc==3 && !strcmp(argv[1],"--apps") && !strcmp(argv[2],"--pro81-lid-wifi-settings");
    bool wifi_lid_trial=wifi_lid_settings || (argc==3 && !strcmp(argv[1],"--apps") && !strcmp(argv[2],"--pro81-lid-wifi-checklist"));
    bool regular_lid_trial=wifi_lid_trial || (argc==3 && !strcmp(argv[1],"--apps") && !strcmp(argv[2],"--pro81-lid-checklist"));
    bool ehci_lid_trial=regular_lid_trial || (argc==2 && !strcmp(argv[1],"--ehci-desktop-lid-trial"));
    bool ordinary_lid_poll=ordinary_desktop;
    bool pro81_reopen=argc==2 && !strcmp(argv[1],"--pro81-reopen");
    bool pro81_present=pro81_reopen || (argc==2 && !strcmp(argv[1],"--pro81-present"));
    bool ehci_gesture_trial=pro81_present || (argc==2 && !strcmp(argv[1],"--ehci-gesture-trial"));
    int ehci_battery_trial=argc==2 && !strcmp(argv[1],"--ehci-battery-trial");
    bool wired_connected=argc==2 && !strcmp(argv[1],"--ehci-ethernet-connected");
    bool wired_disconnected=argc==2 && !strcmp(argv[1],"--ehci-ethernet-disconnected");
    bool wired_trial=wired_connected || wired_disconnected;
    int ehci_ethernet_trial=wired_trial || (argc==2 && !strcmp(argv[1],"--ehci-ethernet-trial"));
    int ehci_telemetry_trial=argc==2 && !strcmp(argv[1],"--ehci-telemetry-trial");
    int ehci_settings_trial=argc==2 && (!strcmp(argv[1],"--ehci-brightness-trial") || !strcmp(argv[1],"--ehci-audio-trial"));
    int ehci_wifi_gap=argc==2 && !strcmp(argv[1],"--ehci-wifi-gap-trial");
    int ehci_wifi_range=argc==2 && !strcmp(argv[1],"--ehci-wifi-range-trial");
    int ehci_wifi_startup=argc==2 && !strcmp(argv[1],"--ehci-wifi-startup-trial");
    int ehci_wifi_trial=ehci_wifi_startup || ehci_wifi_range || ehci_wifi_gap ||
        (argc==2 && !strcmp(argv[1],"--ehci-wifi-trial"));
    bool ehci_cursor_trial=argc==2 && !strcmp(argv[1],"--ehci-cursor-trial");
    bool ehci_sdxc_trial=argc==2 && !strcmp(argv[1],"--ehci-sdxc-trial");
    int ehci_topcase_trial=ehci_lid_trial || ehci_gesture_trial || ehci_wifi_trial || ehci_file_trial || ehci_settings_trial || ehci_telemetry_trial || ehci_battery_trial || ehci_ethernet_trial || ehci_sdxc_trial || ehci_cursor_trial ||
        (argc==2 && !strcmp(argv[1],"--ehci-topcase-trial"));
    int ehci_trial=ehci_topcase_trial || (argc==2 && !strcmp(argv[1],"--ehci-trackpad-trial"));
    bool event_trial=argc==2 && !strcmp(argv[1],"--pro121-events");
#ifdef SRVROS_PRO121_AUTO
    bool gpu_cycle=argc==2 && !strcmp(argv[1],"--pro121-cycle");
#else
    const bool gpu_cycle=false;
#endif
    int hardware_trial=gpu_cycle || event_trial || presentation_trial || retina_trial || sound_trial || wifi_trial || wifi_managed_trial || network_trial || (argc==2 && !strcmp(argv[1],"--hardware-trial"));
    int capacity_capture=argc==2 && !strcmp(argv[1],"--capacity-capture");
    int navigation_trial=argc==2 && !strcmp(argv[1],"--navigation-trial");
    int lifecycle_trial=argc==2 && !strcmp(argv[1],"--lifecycle-trial");
    int audio_io_attended=argc==2 && (!strcmp(argv[1],"--audio-io-attended") || !strcmp(argv[1],"--audio-io-attended-smoke"));
    int audio_io_smoke=argc==2 && (!strcmp(argv[1],"--audio-io-smoke") || !strcmp(argv[1],"--audio-io-attended-smoke"));
    int audio_io=audio_io_attended || audio_io_smoke || (argc==2 && !strcmp(argv[1],"--audio-io-stress"));
    bool home_fb_check=argc==3 && !strcmp(argv[1],"--home-wifi-fb-check") && argv[2][0];
    bool home_check=home_fb_check || (argc==3 && !strcmp(argv[1],"--home-wifi-check") && argv[2][0]);
    bool internal_home=argc==3 && !strcmp(argv[1],"--home-wifi") && !strcmp(argv[2],"--internal");
    int home_wifi=internal_home || home_check || (argc==2 && !strcmp(argv[1],"--home-wifi"));
    int wifi_radio_failed=argc==2 && !strcmp(argv[1],"--home-wifi-radio");
    int wifi_discovery_failed=argc==2 && !strcmp(argv[1],"--home-wifi-discovery");
    bool discharge=argc==3 && !strcmp(argv[1],"--home-apps") && !strcmp(argv[2],"--wifi-discharge");
    bool connected_power=discharge || (argc==3 && !strcmp(argv[1],"--home-apps") && !strcmp(argv[2],"--wifi-power"));
    unsigned power_countdown=0;
    bool sleep_guide=false;
    uint64_t power_start=connected_power?(uint64_t)srv_monotonic_us():0;
    uint64_t power_exit=power_start+180000000;
    bool saved_check=argc==3 && !strcmp(argv[1],"--home-apps") && !strcmp(argv[2],"--wifi-saved-check");
    bool daily_home=saved_check || (argc==3 && !strcmp(argv[1],"--home-apps") && !strcmp(argv[2],"--wifi-daily"));
    bool connected_trial=argc==3 && !strcmp(argv[1],"--home-apps") && !strcmp(argv[2],"--wifi-connected");
    bool reconnect=argc==3 && !strcmp(argv[1],"--home-apps") && !strcmp(argv[2],"--wifi-reconnect");
    bool sleep_trial=argc==3 && !strcmp(argv[1],"--home-apps") && !strcmp(argv[2],"--air72-sleep-check");
    bool ready_home=sleep_trial || (argc==3 && !strcmp(argv[1],"--home-apps") && !strcmp(argv[2],"--wifi-ready"));
    bool wifi_ready=daily_home || connected_trial || reconnect || ready_home;
    bool home_notify=connected_power || wifi_ready;
    int ordinary_home=home_notify || home_wifi || wifi_radio_failed || wifi_discovery_failed ||
        (argc==2 && !strcmp(argv[1],"--home-apps"));
    int home_apps=usb_home || power_trial || navigation_trial || lifecycle_trial || audio_io || capacity_capture || battery_work || ordinary_home;
    int pool_wait=argc==2 && !strcmp(argv[1],"--file-pool-wait-smoke");
    int growth=argc==2 && !strcmp(argv[1],"--window-growth-smoke");
    int multiwindow=growth || (argc==2 && !strcmp(argv[1],"--multiwindow-smoke"));
    int dialog_refusal=argc==2 && !strcmp(argv[1],"--dialog-refusal-test");
    /* Only the staged Home rehearsal has this RAM archive entry. Keep
     * Home preferences, workspace and the normal Wi-Fi readiness signal. */
    if (ordinary_home && !strcmp(argv[1],"--home-apps") &&
        (argc==2 || (argc==3 && !strcmp(argv[2],"--wifi-ready"))) &&
        !access("/Home-ssd-check",R_OK)) ssd_places=ssd_files=1;
    struct ssd_trial ssd={.files=ssd_files,.places=ssd_places,.general=argc==2 && !strcmp(argv[1],"--ssd-explore")};
    if(ordinary_home && !strcmp(argv[1],"--home-apps") && !ssd.files &&
       !access("/Home-ssd-rw",R_OK) && !access("/Home-ssd-files",R_OK))ssd.files=ssd.write=1;
    int ssd_auto=ssd.files || ssd.general || (argc==2 && !strcmp(argv[1],"--ssd-auto"));
    /* An explicit startup bundle uses the same validation, launch owner and
     * window admission as an application selected from the desktop. */
    const char *startup_bundle=argc==3 && !strcmp(argv[1],"--bundle") && argv[2][0]=='/' ? argv[2] : NULL;
    int apps=startup_bundle || ssd_auto || retina_broker || session_child || profile_home || choose_profile || apps_trace || dialog_refusal || pool_wait || multiwindow || battery_guided || home_apps || idle_capture || hardware_trial || ehci_trial || argc==1 || (argc==2 && (!strcmp(argv[1],"--apps") || !strcmp(argv[1],"--registry-pressure-test")));
    int scroll_smoke=argc==2 && strcmp(argv[1],"--scroll-smoke")==0,scroll_phase=0;
    int smoke=scroll_smoke || (argc==2 && strcmp(argv[1],"--smoke")==0);
    int lifecycle=argc==2 && strcmp(argv[1],"--lifecycle-smoke")==0,phase=0;
    struct desktop_scroll_trial scroll_trial={0};
    int air62_taps=argc==2 && strcmp(argv[1],"--air62-tap-test")==0;
    int tap_typing=argc==2 && strcmp(argv[1],"--tap-typing-test")==0;
    int io_mode=argc==3 && strcmp(argv[1],"--io-test")==0 && desk_trial_run_valid(argv[2]);
    if((wifi_trial || wifi_managed_trial || battery_work || battery_guided || idle_capture || coexist || control_capture) && !explicit_scale && scale==1) {
        scale=desk_capture_scale(info.width,info.height);
        if(!scale) { ui_puts("deskd: framebuffer exceeds idle capture limits\n");return 1; }
    }
    if(pro81_present && !(info.flags&GFX_FLAG_FENCED_PRESENT)) {
        ui_puts("deskd: Pro trial requires hardware presentation\n");return 1;
    }
    uint32_t width=(info.width+scale-1)/scale,height=(info.height+scale-1)/scale;
    if (width<640 || height<480) { ui_puts("deskd: scaled desktop requires at least 640x480 logical pixels\n"); return 1; }
    const unsigned startup_scale=scale;
    desk_log("deskd: display physical=%llux%llu logical=%ux%u scale=%u screenshots=logical\n",
        (unsigned long long)info.width,(unsigned long long)info.height,width,height,scale);
    uint32_t *pixels=desk_pixels_alloc(width*scale,height*scale);
    struct desk_canvas canvas;
    if (!pixels || desk_canvas_init_scaled(&canvas,pixels,width,height,width*scale,scale)!=0) return 1;
    if (!profile_server_registered && gui_register_server()!=0) { ui_puts("deskd: another display server is active\n"); return 1; }
    int stress_volume=audio_io?stress_volume_request():0;
    if(stress_volume<0){ui_puts("audio-io: result=FAIL reason=volume-override\n");return 1;}
    if (gfx_console_mute(1)!=0) return 1;
    struct session s={.side_by_side=!!(info.flags&GFX_FLAG_SIDE_BY_SIDE),
        .reconnect.saved_only=saved_check,.reconnect.phase=(saved_check || connected_trial)?REJOIN_SECOND:reconnect?REJOIN_FIRST:REJOIN_OFF,.usb_home=usb_home,.session_child=session_child,.dynamic=1,.refuse_dialogs=dialog_refusal,.registry_budget=argc==2 && !strcmp(argv[1],"--registry-pressure-test")?1:DESK_REGISTRY_BYTES,.ram_text=coexist_text || control_capture,.home=(battery_guided || hardware_trial || idle_capture || home_apps)?DESK_WORKSPACE_HOME:DESK_RAM_HOME,.scene={.focus=-1,.cursor_x=24,.cursor_y=56,.automatic_test=capacity_capture},
        .trace=ehci_trial || retina_trial || wifi_trial || pointer_trace || apps_trace || audio_io_attended || dialog_refusal || capacity_capture || pool_wait || multiwindow || battery_guided || coexist || idle_capture || lifecycle || (argc==2 && !strcmp(argv[1],"--registry-pressure-test"))};
    if(account_home) {
        s.home=account_home;s.account_session=1;
        desk_log("deskd: account uid=%u gid=%u home=%s\n",(unsigned)getuid(),(unsigned)getgid(),account_home);
    }
    if(profile_home) {
        s.profile=selected_profile;s.home=s.profile.home;
        desk_log("deskd: profile id=%s home=%s credentials=unchanged\n",s.profile.id,s.home);
    } else if(!srv_profile_session_init(&s.profile,s.home,NULL))return 1;
    long catalog_pid = 0;
    int catalog_stop = session_child && (profile_home || account_home) ?
        start_catalog_refresh(&s.profile, &catalog_pid) : -1;
    s.profile_transfer_stop=profile_transfer_stop;
    s.scale=scale;s.display.canvas=&canvas;s.display.info=&info;s.display.explicit_scale=explicit_scale;
    /* A temporary capture scale does not apply or update the user's saved scale. */
    s.display.restore_done=retina_screenshot;
    if(s.registry_budget==1)ui_puts("deskd: diagnostic registry growth budget=1 byte\n");
    desk_capture_job_init(&s.capture);
    if(audio_io && desk_capture_job_trace(&s.capture,1))return 1;
    desktop_notice_view_init(&s.scene.notifications);desktop_notice_view_configure(&s.scene.notifications,width,height);
    s.scene.apps=apps;desk_popup_init(&s.scene.context);desk_menu_init(&s.scene.menu);desk_palette_init(&s.scene.launcher);
    struct srv_audio_status bar_audio={0};
    s.scene.sound_visible=apps && sound_query(&bar_audio);
    desk_calendar_init(&s.scene.calendar);desk_ui_init(&s.scene.calendar_ui);
    desk_ui_add(&s.scene.calendar_ui,CALENDAR_GRID,DESK_CONTROL_CALENDAR,&s.scene.calendar,NULL);
    desk_ui_add(&s.scene.calendar_ui,CALENDAR_TODAY,DESK_CONTROL_BUTTON,&s.scene.calendar_today,"Today");
    desk_ui_add(&s.scene.calendar_ui,CALENDAR_CLOSE,DESK_CONTROL_BUTTON,&s.scene.calendar_close,"Close");
    desk_ui_window_focus(&s.scene.calendar_ui,0);
    long light_mode=apps?gui_brightness(SRV_LIGHT_ACTIVE):0;
    bool pro121_keys=light_mode==SRV_LIGHT_PRO121_KEYS;
    bool pro_home_keys=ordinary_home && pro121_keys;
    bool pro_audio=pro121_audio_keys(pro_home_keys,s.scene.sound_visible,
        bar_audio.codec_vendor,bar_audio.codec_subsystem);
    bool pro112_keys=retina_home && light_mode==SRV_LIGHT_PRO112_KEYS;
    s.pro112_home=pro112_keys;
    if(pro112_keys && !access("/Home-radio-check",R_OK))s.radio.phase=RADIO_WAIT;
    if(pro112_keys)ordinary_lid_poll=true;
    bool air61_keys=light_mode==SRV_LIGHT_AIR61_KEYS;
    s.air71_range=light_mode==SRV_LIGHT_AIR71_RANGE;
    bool air71_keylight=s.air71_range || light_mode==SRV_LIGHT_AIR71_KEYLIGHT;
    bool air71_keys=air71_keylight || light_mode==SRV_LIGHT_AIR71_KEYS;
    bool air72_keys=wifi_ready && light_mode==SRV_LIGHT_DESKTOP;
    /* Air7,1 shares --wifi-ready but has its own Home services. */
    s.sleep_profile=ready_home && air72_keys;
    if(s.sleep_profile)ordinary_lid_poll=true;
    uint64_t trial_sleeps=0,quiet_sleeps=0;
    struct trial_wait_stats waits={0};
    s.audio_trial=ordinary_desktop && light_mode==SRV_LIGHT_AUDIO_TRIAL;
    s.speaker_keys=bar_audio.codec_vendor==0x10134208 && !(bar_audio.capabilities&SRV_AUDIO_CAP_HEADPHONES) &&
        ((ordinary_desktop && light_mode==SRV_LIGHT_DESKTOP && bar_audio.codec_subsystem==0x106b7200) ||
         (pro112_keys && bar_audio.codec_subsystem==0x106b5e00));
    if(s.speaker_keys) s.scene.sound_visible=true;
    s.range_trial=s.audio_trial || (ordinary_desktop && light_mode==SRV_LIGHT_RANGE_TRIAL);
    s.air61_light=air61_keys;
    /* The Air6,1 supervisor still launches --home-apps. Share USB save
     * and cooperative exit semantics without changing the supervisor ABI. */
    if(air61_keys && ordinary_home && !profile_home && !account_home) {
        if(access(DESK_WORKSPACE_HOME "/.workspace",R_OK) || access(DESK_WORKSPACE_HOME,W_OK) ||
           !usb_documents_ready()) {
            gfx_console_mute(0);
            srv_puts("deskd: prepared Air6,1 USB Home unavailable\n");
            return 1;
        }
        s.usb_home=true;
    }
    s.keyboard_range=pro112_keys || air61_keys || s.air71_range || s.range_trial || light_mode==SRV_LIGHT_DESKTOP;
    s.keyboard_light_trial=s.range_trial || (ordinary_desktop && light_mode==SRV_LIGHT_KEYBOARD_TRIAL);
    s.sensor_trial=s.keyboard_light_trial || (ordinary_desktop && light_mode==SRV_LIGHT_SENSOR_TRIAL);
    s.power_trial=s.sensor_trial || (ordinary_desktop && light_mode==SRV_LIGHT_POWER_TRIAL);
    s.light_trial=s.power_trial || (ordinary_desktop && light_mode==SRV_LIGHT_TRIAL);
    s.light_keys=pro_home_keys || pro112_keys || air61_keys || air71_keys || s.light_trial || light_mode==SRV_LIGHT_DESKTOP;
    if(air72_keys)desk_log("air72-hotkeys: panel=%u keyboard=%u volume=%u\n",
        (unsigned)s.light_keys,(unsigned)s.keyboard_range,(unsigned)air72_keys);
    if((apps || coexist_text) && gui_keyboard_mode(1)!=0) { gfx_console_mute(0);return 1; }
    if(cache_init(&s)!=0) { gfx_console_mute(0); desk_pixels_free(pixels,width*scale,height*scale); return 1; }
    s.scene.trackpad_trial=air62_taps?6:argc==2 && strcmp(argv[1],"--scroll-test")==0?5:tap_typing?4:io_mode?3:argc==2 && strcmp(argv[1],"--gesture-test")==0?2:
        (argc==2 && strcmp(argv[1],"--trackpad-test")==0);
    if(tap_typing || air62_taps) {
        unsigned options=SRV_POINTER_TAPS|SRV_POINTER_DISABLE_WHILE_TYPING;
        if(air62_taps) {
            options|=SRV_POINTER_ACCELERATION;
            desktop_scroll_feedback(&s.scene,&scroll_trial,0,0);
        }
        if(gui_pointer_config(air62_taps?4:3,options)!=0) {
            gfx_console_mute(0);desk_pixels_free(pixels,width*scale,height*scale);return 1;
        }
        desk_log("deskd: tap/typing options=%u\n",options);
    }
    desk_damage_init(&s.damage,width,height);
    char account_preferences[160];
    if(apps) {
        desk_image_job_init(&s.wallpaper_job);
        desk_image_job_init(&s.wallpaper_removal.job);
        const char *machine_path=ehci_cursor_trial?"/work/srvros-work/cursor-trial.conf":
            (battery_guided || hardware_trial || idle_capture || home_apps)?DESKTOP_WORKSPACE_PREFERENCES_PATH:DESKTOP_PREFERENCES_PATH;
        if(account_home) {
            snprintf(account_preferences,sizeof(account_preferences),"%s/desktop.conf",account_home);
            machine_path=account_preferences;
        }
        if(profile_home)desktop_preferences_init_profile(&s.preferences,machine_path,portable_path);
        else if(account_home && desktop_account_portable_path(portable_path,sizeof(portable_path),account_home))
            desktop_preferences_init_account_profile(&s.preferences,machine_path,portable_path);
        else desktop_preferences_init_path(&s.preferences,machine_path);
        desktop_preferences_pointer_defaults(&s.preferences,gui_pointer_config(0,0));
        if (interactive) {
            /* Preferred Pro11,2 RAM profile. Settings remains live. */
            s.preferences.value.pointer_speed=3;
            s.preferences.value.pointer_acceleration=1;
        }
        preferences_changed(&s);
    }
    battery_update(&s,1);
    s.poweroff_available=session_child && srv_poweroff(SRV_POWEROFF_QUERY)==0;
    global_menu_rebuild(&s);
    desk_damage_add(&s.damage,(struct desk_rect){0,0,width,height});
    static struct lifecycle_worker worker;
    cache_seed(&s,&worker);
    if(life_start(&worker,1)){gfx_console_mute(0);return 1;}s.worker=&worker;s.startup_trace=audio_io;ui_logger=&worker;
    static struct capture_worker capture_worker;
    if(capture_owner_start(&capture_worker)) {
        ui_logger=NULL;(void)life_stop(&worker);(void)desk_launch_owner_finish(&worker.owner);gfx_console_mute(0);return 1;
    }
    s.capture_owner=&capture_worker;
    if(usb_home || temporary_home) {
        strcpy(s.scene.notice,temporary_home?"Temporary desktop. Settings will not survive reboot.":
            !access("/ssd",R_OK)?"Home on USB. Internal SSD is read-only in Files.":"Home on USB. Keep the drive connected.");
        desk_log("air62-home: location=%s preferences=%s supervised=%u\n",s.home,s.preferences.path,session_child);
        if(air62_present) {
            /* Keep the ordinary Home notice, including read-only SSD status. */
            spawn_app(&s,DESK_APP_FILES,"");
        }
        if(home_checklist)spawn_app(&s,DESK_APP_TEXT,"/fat/share/help/home62.txt");
    }
    else if(pro112_keys && !access("/Home-check.txt",R_OK))
        spawn_app(&s,DESK_APP_TEXT,"/Home-check.txt");
    else if(wifi_radio_failed)
        strcpy(s.scene.notice,"Offline. Edimax startup failed. Shut down and disconnect the adapter for 10 seconds.");
    else if(wifi_discovery_failed)
        strcpy(s.scene.notice,"Offline. Edimax started but the network could not be opened. Check the 5 GHz network.");
    else if(sleep_trial) {
        s.scene.automatic_test=1;
        strcpy(s.scene.notice,"Automatic sleep check. Keep the lid open. Waiting for saved Wi-Fi.");
    }
    else if(connected_trial) {
        spawn_app(&s,DESK_APP_SETTINGS,"--wifi");
        connected_notice(&s,"Connect to Wi-Fi on channel 161. Keep AC and USB attached. Automatic exit.");
    }
    else if(home_wifi) {
        s.wifi_input_budget=32;
        if(home_check)s.scene.automatic_test=1;
        if(internal_home) {
            struct srv_wifi_snapshot radio;
            s.retina_wifi=srv_wifi_snapshot(0,&radio)==SRV_WIFI_OK &&
                !strcmp(radio.adapter,"Broadcom BCM4360");
            strcpy(s.scene.notice,"Choose Connect in Settings. Exit Home to return to Ubuntu.");
        }
        spawn_app(&s,DESK_APP_SETTINGS,"--wifi");
    }
    else if(s.account_session && !strcmp(s.home,"/fat/home/local-owner") && !access("/fat/account-trial/Checklist.txt",R_OK))
        spawn_app(&s,DESK_APP_TEXT,"/fat/account-trial/Checklist.txt");
    else if(control_capture)spawn_app(&s,DESK_APP_SYSTEM,control_manual?"--battery-controls":"--battery-control-capture");
    else if(coexist_text) spawn_capture_text(&s,control_files_cancel?4:control_files?3:coexist_workspace?2:coexist_files);
    else if(wifi_managed_trial) spawn_app(&s,DESK_APP_HELP,wifi_netgear_replug_check?"wifi-netgear-replug-check":wifi_netgear_replug_trial?"wifi-netgear-replug-trial":wifi_netgear_trial?"wifi-netgear-trial":wifi_realtek_trial?"wifi-realtek-trial":wifi_active_remove_trial?"wifi-active-remove-trial":wifi_replug_trial?"wifi-replug-trial":wifi_reattach_trial?"wifi-reattach-trial":wifi_reconnect_trial?"wifi-reconnect-trial":"wifi-managed-trial");
    else if(wifi_trial) spawn_app(&s,DESK_APP_HELP,"wifi-trial");
    else if(retina_screenshot) strcpy(s.scene.notice,"Automatic 1.75x screenshot. Leave the workspace connected. Returning to Ubuntu after save.");
    else if(retina_trial) spawn_app(&s,DESK_APP_HELP,"retina-trial");
    else if(sound_trial) spawn_app(&s,DESK_APP_HELP,"sound-trial");
    else if(network_trial) spawn_app(&s,DESK_APP_TERMINAL,"network-trial");
    else if((ordinary_desktop || ordinary_home) && !ssd_auto && !apps_trace && !access("/internal",R_OK))
        spawn_app(&s,DESK_APP_FILES,"/internal");
    else if(ordinary_desktop && !ssd_auto && !apps_trace && !access("/ssd",R_OK))
        spawn_app(&s,DESK_APP_FILES,"/ssd");
    else if(pool_wait) spawn_app(&s,DESK_APP_TEXT,"--file-pool-wait-capture");
    else if(multiwindow) spawn_app(&s,DESK_APP_TEXT,growth?"--window-growth-capture":"--multi-window-capture");
    else if(audio_io_attended) spawn_app(&s,DESK_APP_HELP,"audio-io-attended");
    else if(ssd_auto || audio_io || capacity_capture) { /* Launch serially after each rendered admission below. */ }
    else if(navigation_trial) spawn_app(&s,DESK_APP_HELP,"window-navigation-trial");
    else if(lifecycle_trial) spawn_app(&s,DESK_APP_HELP,"lifecycle-trial");
    else if(pro_apps) spawn_app(&s,DESK_APP_HELP,"text");
    else if(air_sweep) {
        s.scene.automatic_test=1;
        if(air_window) {
            strcpy(s.scene.notice,air_drag?
                "Drag until the title says Release now, then lift your finger. Automatic return.":
                "Watch the moving window for tears or trails. No input needed.");
            spawn_client(&s);
        } else strcpy(s.scene.notice,"Automatic display check. Watch the pointer sweep across the desktop. No input needed.");
    }
    else if(presentation_trial) spawn_app(&s,DESK_APP_HELP,"presentation-trial");
    else if(ehci_telemetry_trial || ehci_battery_trial) spawn_app(&s,DESK_APP_SYSTEM,"--sensors");
    else if(ehci_wifi_trial) spawn_app(&s,DESK_APP_TEXT,"/fat/share/Wi-Fi trial.txt");
    else if(ehci_ethernet_trial) spawn_app(&s,DESK_APP_TEXT,"/fat/share/Ethernet trial.txt");
    else if(ehci_trial) spawn_app(&s,DESK_APP_TEXT,ehci_file_trial?argv[2]:"/fat/share/Trackpad trial.txt");
    else if(s.light_trial) {
        s.scene.automatic_test=1;
        strcpy(s.scene.notice,s.audio_trial?"F8 Test    F10 Mute    F11/F12 Volume    F9 Finish":s.keyboard_light_trial?"Keyboard light    F5 off first    F6 up    F5 down    F12 finish":
            "F1 dim    F2 brighten    F12 finish trial and save report");
        spawn_app(&s,DESK_APP_TEXT,s.audio_trial?"/fat/share/help/audio62.txt":s.range_trial?"/fat/share/help/range62.txt":s.keyboard_light_trial?"/fat/share/help/keys62.txt":s.sensor_trial?"/fat/share/help/sense62.txt":s.power_trial?"/fat/share/help/power62.txt":"/fat/share/help/light62.txt");
    }
    else if((wifi_ready || (apps_trace && ordinary_desktop && !account_home && !profile_home)) &&
            (sleep_guide=!access("/Sleep-check.txt",R_OK))) {
        desk_log("deskd: opening Home sleep checklist\n");
        spawn_app(&s,DESK_APP_TEXT,"/Sleep-check.txt");
    }
    else if(!daily_home && (air61_keys || wifi_ready || (apps_trace && ordinary_desktop && !account_home && !profile_home)) &&
            !access("/Home-check.txt",R_OK)) {
        desk_log("deskd: opening Home hardware checklist\n");
        spawn_app(&s,DESK_APP_TEXT,"/Home-check.txt");
    }
    else if(apps_trace && ordinary_desktop && !account_home && !profile_home &&
            !access("/fat/share/help/air62.txt",R_OK))
        spawn_app(&s,DESK_APP_TEXT,"/fat/share/help/air62.txt");
    else if(startup_bundle) spawn_app_request(&s,0,"",startup_bundle);
    else if(apps) spawn_app(&s,hardware_trial?DESK_APP_HELP:DESK_APP_TEXT,hardware_trial?"laptop-trial":"");else spawn_client(&s);
    if (io_mode) spawn_client(&s); /* Load both studies before storage starts. */
    if(air71_keys && !daily_home && !s.scene.notice[0])
        strcpy(s.scene.notice,air71_keylight?
            "F1/F2 Display    F5/F6 Keyboard (start dark, F5 first)    F10-F12 Sound":
            "F1/F2 Brightness    F10 Mute    F11/F12 Volume    Shift+F1 Help");
    if(battery_work)strcpy(s.scene.notice,"5-minute test: type, save NEW file, reopen, use Files. Keep AC/USB connected.");
    if(battery_guided)strcpy(s.scene.notice,"1/3 Keep AC and USB connected. Waiting for three fresh battery readings.");
    if(pro81_present)strcpy(s.scene.notice,pro81_reopen ?
        "Pass 2 of 2. If Text slips, press Space. Drag again, then Return to console." :
        "Pass 1 of 2. If Text slips, press Space. Follow the Text checklist.");
    if(ehci_battery_trial)strcpy(s.scene.notice,"1/3 Keep the charger and USB connected. Battery percentage is from the SMC.");
    if(ehci_wifi_range)strcpy(s.scene.notice,"Connecting to Demers2.4. Wait for the move prompt.");
    if(wifi_lid_trial)strcpy(s.scene.notice,wifi_lid_settings?
        "Connect to Demers2.4 in Settings. Leave the lid open until Wi-Fi is ready.":
        "Waiting for Demers2.4 before the first lid close.");
    else if(regular_lid_trial)strcpy(s.scene.notice,"Sleep 1 of 2. Close the lid for 25 seconds, then reopen it.");
    else if(ehci_lid_trial)strcpy(s.scene.notice,"Close the lid when this checklist is visible. Reopen after 25 seconds.");
    if(connected_power || ehci_ethernet_trial || ehci_wifi_range || ehci_wifi_startup || regular_lid_trial || pro81_present)
        s.scene.automatic_test=1;
    if(gpu_cycle) {
        s.scene.automatic_test=1;
        strcpy(s.scene.notice,"GPU diagnostics. Help will close automatically after 15 seconds. No input needed.");
    }
    if(idle_capture) strcpy(s.scene.notice,"Automatic idle check: leave input alone. Logs and a screenshot will be saved before return.");
    /* Diagnostic: no app menus, preferences, Home or screenshot jobs.
     * The study client exercises independent IPC/surface publication. Generated
     * font-toggle events are not physical keyboard input. */
    if(control_capture)strcpy(s.scene.notice,control_manual?"Battery controls: use Start/Stop in Sensors. Close System to finish.":"Battery controls: two automatic start/stop cycles. No input needed.");
    if(coexist) strcpy(s.scene.notice,coexist_workspace?"VM study: Text saves to mounted workspace. No input needed.":coexist_files?"Battery overlap: Text save/rename/reopen in test image. No input needed.":"Battery overlap: RAM only. No input needed; returns automatically.");
    uint64_t coexist_begin=0,coexist_last=0,coexist_gap=0,coexist_loops=0;
    uint64_t coexist_next=0,coexist_sent=0,coexist_ack=0,coexist_frames=0;
    /* The control/file fixture acknowledges every twelfth generated edit only
     * after save/stat/rename/reopen and a concurrent service transition. These
     * are workload checkpoints, not ordinary key-delivery acknowledgements.
     * Keep the client/control/transport deadlines unchanged. */
    uint64_t coexist_limit=control_files?90000000:60000000;
    int coexist_complete=0,coexist_script_done=0;
    uint64_t coexist_keys=0,coexist_key_ack=0;
    struct desk_battery_trial battery_trial={.began=(uint64_t)srv_monotonic_us()};
    unsigned ethernet_phase=0;
    unsigned ethernet_goal=wired_disconnected?8:wired_connected?1:3;
    uint64_t ethernet_start=(uint64_t)srv_monotonic_us(), ethernet_next=0, ethernet_return=0;
    uint64_t ethernet_stable_since=0;
    static const char *const ethernet_prompts[]={
        "Keep Ethernet and USB connected. Checking DHCP and the gateway.",
        "Connected. Unplug only Ethernet. Leave the USB flash drive connected.",
        "Link down. Reconnect the Ethernet cable now.",
        "Ethernet reconnected. Saving reports and returning to Ubuntu."
    };
    static const char *const wired_cycle_prompts[]={
        "Keep Ethernet unplugged. Checking desktop startup without a cable.",
        "Connect Ethernet now. Leave it connected until the next prompt.",
        "1 of 3. Unplug only Ethernet. Leave the flash drive connected.",
        "Reconnect Ethernet now. Leave it connected until the next prompt.",
        "2 of 3. Unplug only Ethernet. Leave the flash drive connected.",
        "Reconnect Ethernet now. Leave it connected until the next prompt.",
        "3 of 3. Unplug only Ethernet. Leave the flash drive connected.",
        "Reconnect Ethernet now. Leave it connected for the return to Ubuntu.",
        "Cable cycles complete. Saving both reports and returning to Ubuntu.",
    };
    int battery_saving=0;unsigned battery_shot_serial=0;uint64_t battery_shot_due=0;
    uint64_t work_begin=(uint64_t)srv_monotonic_us(),work_keys=0,work_motion=0,work_due=0;
    unsigned work_shot=0;int work_phase=0;
    if(battery_work)desk_log("desktop-work: begin minimum_us=300000000 deadline_us=480000000\n");
    unsigned capacity_launched=0,capacity_phase=0,capacity_shot=0,capacity_sent=0;
    uint64_t capacity_pid=0;
    int capacity_child_slot=-1;
    uint64_t capacity_begin=(uint64_t)srv_monotonic_us(),capacity_due=0;
    if(capacity_capture) {
        strcpy(s.scene.notice,"Automatic capacity test: opening 24 apps, saving a screenshot, then returning. No input needed.");
        desk_log("desktop-capacity: begin target=24 deadline_us=180000000 input=none documents=5\n");
    }
    struct desk_power_trial power_phase={.origin=(uint64_t)srv_monotonic_us()};
    uint64_t power_notice=0,power_loop_last=0,power_loop_max=0;
    if(power_trial)strcpy(s.scene.notice,"Power test: waiting for desktop and battery. No input needed.");
    uint64_t audio_io_pid=0,audio_io_begin=(uint64_t)srv_monotonic_us(),audio_io_notice=0;
    unsigned audio_io_seconds=audio_io_smoke?60:1800;
    int audio_io_complete=0,audio_io_finished=0;
    unsigned stress_shots=0,stress_saved=0,stress_shot_seen=0;
    uint64_t stress_shot_due=0,followup_begin=0,followup_pid=0,followup_due=0,followup_elapsed=0;unsigned followup_phase=0;
    uint64_t life_pid=0,life_due=0,life_begin=0,life_close=0,life_ready_elapsed=0,loop_last=0,loop_max=0,life_ready_max=0,life_close_max=0,life_first=0,life_last=0;
    unsigned life_cycles=0,life_phase=0;
    struct loop_trace loop_trace={0};uint64_t loop_report_at=0;
    struct operation_trace failure_operations={0};
    int idle_phase=0;
    unsigned idle_capture_serial=0;
    int retina_capture_requested=0;
    uint64_t idle_deadline=0,idle_frames=0,idle_bytes=0;
    struct srv_scheduler_status idle_before={0};
    int io_started=0,io_ready=0,stop_warning=0;
    uint64_t start=srv_ticks(),frames=0,bytes=0;
    uint64_t ehci_deadline=ehci_trial?(uint64_t)srv_monotonic_us()+
        (pro81_present?150000000u:ehci_wifi_startup?55000000u:ehci_wifi_range || ehci_sdxc_trial || ehci_cursor_trial?300000000u:wired_disconnected?240000000u:
         ehci_wifi_gap?90000000u:ehci_wifi_trial?180000000u:wifi_lid_trial?240000000u:
         ehci_telemetry_trial?25000000u:regular_lid_trial || ehci_settings_trial?150000000u:90000000u):0;
    unsigned remaining_seconds=0;
    unsigned wifi_range_phase=0;
    uint64_t wifi_range_next=0,wifi_range_since=0;
    bool wifi_range_complete=false,wifi_startup_complete=false;
    unsigned ehci_axes=0,ehci_zoom_clicks=0,ehci_pointer_exit=0,ehci_timeout=0;
    unsigned ehci_scroll_directions=0,ehci_drags=0;
    bool ehci_drag_displaced=false;
    const char ehci_expected[]="Ehci-42";
    char ehci_query_storage[2][DESK_SEARCH_QUERY];
    struct desk_text_buffer ehci_query;
    struct desk_edit ehci_query_edit;
    if(ehci_trial && !ehci_file_trial) {
        desk_text_buffer_init(&ehci_query,ehci_query_storage[0],ehci_query_storage[1],DESK_SEARCH_QUERY);
        desk_edit_init(&ehci_query_edit,&ehci_query,0);
        ehci_query_edit.enabled=ehci_query_edit.focused=1;
    }
    bool ehci_find_open=false,ehci_keyboard=false;
    bool ehci_lid_resumed=false;
    unsigned lid_cycles=0;
    unsigned lid_keyboard_wakes=0;
    uint64_t ehci_lid_next=0;
    struct connect_progress {
        uint64_t previous,peak,start,presented,peak_gap,peak_at;
        unsigned samples,late,updates,slow;
    } progress[3]={0};
    struct home_wifi_check wifi_check={.directory=home_check?argv[2]:NULL};
    static struct connected_check combined;
    if(connected_trial)combined.deadline=(uint64_t)srv_monotonic_us()+240000000;
    uint64_t home_next=0,home_deadline=home_check?(uint64_t)srv_monotonic_us()+180000000:0;
    bool settings_ready=false;
    bool wifi_lid_link_ready=false;
    bool ehci_wifi_exit=false;
    uint64_t drag_identity=0,resize_identity=0;
    unsigned capture_starts=0,capture_releases=0,capture_edges=0,capture_cancels=0,drag_marks=0;
    int quit=0,failed=0,drag=-1,resize=-1,grabx=0,graby=0,pending_key=0,io_leaving=0;
    unsigned resize_edges=0;struct desk_rect resize_start={0},resize_last={0},drag_last={0},drag_restore={0};int resize_x=0,resize_y=0,drag_x=0,drag_y=0,drag_placed=0,drag_moved=0;
    uint64_t cursor_frames=0,drag_frames=0;
    uint64_t air62_start=air62_present?(uint64_t)srv_monotonic_us():0;
    uint64_t air62_last_frame=air62_start;
    bool air62_sustained=false;
    bool scan_home=pro121_scanline_desktop(ordinary_home,&info);
    if(scan_home)desk_log("deskd: Pro Home scanline hints v2, shared wait 10000 us\n");
    int fenced_present=0,present_lease=0;
    if(presentation_trial && !(info.flags&GFX_FLAG_FENCED_PRESENT)) {
        ui_puts("deskd: hardware presentation unavailable\n");quit=failed=1;
    }
    if(info.flags&GFX_FLAG_FENCED_PRESENT) {
        if(gfx_present_begin()!=0) { ui_puts("deskd: gfx-present begin failed\n");quit=failed=1; }
        else { fenced_present=present_lease=1;desk_log("deskd: gfx-present begin\n"); }
    }
    int paced=retina_broker || air_sweep || pro81_present || presentation_trial || (fenced_present && (air62_present || ordinary_desktop || regular_lid_trial || ordinary_home));
    int timed=hardware_trial || paced || home_check || air62_input;
    struct desktop_input_timing timing={0};
    static struct drag_trace drags;
    static struct drag_wait drag_waits[AIR61_STALLS];
    static struct drag_poll_gap drag_polls[AIR61_STALLS];
    struct drag_poll_gap poll_gap={0};
    drags.extended=air61_keys && paced && ordinary_home;
    unsigned stall_limit=drags.extended?AIR61_STALLS:DRAG_STALLS;
    uint64_t key_pid=0,key_since=0,key_serial=0;
    s.idle_lock_minutes=s.account_session?srv_account_lock_minutes(s.home):5;
    struct desk_dim_timer dim_timer={0};
    struct desk_panel_trial panel_trial={0};
    uint64_t next_display_poll=0;
    uint64_t last_activity=(uint64_t)srv_monotonic_us();
    uint8_t buttons=0;
    bool resume_frame=false;
    if(!failed) ui_puts("deskd: ready; independent clients, sealed surfaces\n");
    struct sleep_check sleep_check={0};
    if(sleep_trial)sleep_check.start=(uint64_t)srv_monotonic_us();
    uint64_t home_begin=(bounded_apps || interactive)?(uint64_t)srv_monotonic_us():0;
    unsigned home_moves=0,home_drops=0;
    bool home_ready=false,pair_ready=false;
    uint64_t heartbeat=home_begin,pair_since=0;
    static struct retina_drag_sample retina_drag[RETINA_LIMIT];
    struct retina_gap gap={0};
    struct srv_sched_trace between={0};
    bool measuring=false;
    unsigned retina_moves=0,retina_reused=0;
    int pair_focus=-1;
    unsigned switches=0;
    uint64_t cycle_start=gpu_cycle?(uint64_t)srv_monotonic_us():0,cycle_ready=0;
    bool cycle_done=false;
#ifdef SRVROS_PRO121_AUTO
    static struct timer_trial measurement;
#endif
    while (!quit) {
        if(gpu_cycle) {
            uint64_t t=(uint64_t)srv_monotonic_us();
            if(t<cycle_start || t-cycle_start>=60000000u) {
                desk_log("pro121-cycle: desktop timeout\n");
                failed=1;break;
            }
            if(!s.exiting && ((cycle_ready && t-cycle_ready>=15000000u) ||
                             (!cycle_ready && t-cycle_start>=30000000u))) {
                cycle_done=cycle_ready!=0;
#ifdef SRVROS_PRO121_AUTO
                desk_log("pro121-ready: %llu\n",(unsigned long long)cycle_start);
#endif
                desk_log("pro121-cycle: requesting normal exit ready=%u dwell_us=%llu\n",
                    (unsigned)cycle_done,(unsigned long long)(cycle_ready?t-cycle_ready:0));
                global_menu_action(&s,GLOBAL_EXIT);
            }
        }

        /* On idle Pro11,2 Home a real repaint also renews the 68 s
         * presentation watchdog. Avoid waking the GT for a stationary
         * pointer every half second. Never delay application damage. */
        if(retina_broker && (uint64_t)srv_monotonic_us()-heartbeat>=
           (pro112_keys && (dim_timer.early || dim_timer.dimmed) ? 10000000u : 500000u)) {
            cursor_damage(&s);
            heartbeat=(uint64_t)srv_monotonic_us();
        }
        if(bounded_apps) {
            uint64_t age=(uint64_t)srv_monotonic_us()-home_begin;
            if(frames>=(pro_apps?RETINA_LIMIT:900) || age>=(pro_apps?63000000u:17500000u)){failed=1;break;}
            if(!s.exiting && (frames>=(pro_apps?RETINA_LIMIT-20:880) || age>=(pro_apps?60000000u:14500000u)))
                global_menu_action(&s,GLOBAL_EXIT);
        }
        if(s.parked) {
            long foreground=srv_session_scope(SRV_SCOPE_DESKTOP_FOREGROUND,0,NULL);
            if(foreground<0) {failed=1;break;}
            if(foreground) {
                if(gfx_console_mute(1)!=0 || ((info.flags&GFX_FLAG_FENCED_PRESENT) && gfx_present_begin()!=0)) {
                    failed=1;break;
                }
                present_lease=fenced_present=(info.flags&GFX_FLAG_FENCED_PRESENT)!=0;
                s.parked=0;pointer_preferences(&s);global_menu_rebuild(&s);
                last_activity=(uint64_t)srv_monotonic_us();
                desk_damage_add(&s.damage,(struct desk_rect){0,0,canvas.width,canvas.height});
                resume_frame=true;
            }
        }
        uint64_t loop_now=(uint64_t)srv_monotonic_us();
        if(fenced_present && (info.flags&GFX_FLAG_LIVE_OUTPUTS) && !s.parked && !s.exiting &&
           loop_now>=next_display_poll) {
            /* No forced damage. An unchanged scanout skips copy and transfer. */
            if((next_display_poll && !s.damage.count && gfx_present()) || !display_refresh(&s)) {
                ui_puts("deskd: connector refresh failed\n");failed=1;break;
            }
            next_display_poll=loop_now+250000;
        }
        /* An idle desktop still needs a real, checked presentation. */
        if(air62_present && !s.exiting && loop_now-air62_last_frame>=5000000)
            desk_damage_add(&s.damage,(struct desk_rect){0,0,1,1});
        if(sleep_trial)sleep_check_tick(&s,&sleep_check,loop_now);
        if(ssd_auto && ssd_trial_tick(&s,&ssd,loop_now)) {failed=1;break;}
        if(s.account_session && ordinary_lid_poll && !s.parked && !s.exiting && loop_now>=ehci_lid_next) {
            ehci_lid_next=loop_now+250000;
            long lid=srv_syscall0(SYS_PRO81_LID_STATE);
            if(lid<0)ordinary_lid_poll=false;
            else if(lid==1 && s.park_requested!=SRV_SCOPE_DESKTOP_LOCK) {
                desk_log("desktop-lock: lid closed\n");
                s.park_requested=SRV_SCOPE_DESKTOP_LOCK;
            }
        }
        /* Measure the actual event loop independently of the 50 ms
         * Settings check. Include the first gap after submitting Connect. */
        if(home_check && wifi_check.phase==1 && wifi_check.cycles<3) {
            struct connect_progress *c=&progress[wifi_check.cycles];
            uint64_t gap=loop_now-c->previous;
            if(gap>c->peak)c->peak=gap;
            if(gap>50000)++c->late;
            ++c->samples;
            c->previous=loop_now;
        }
        /* Ordinary Home can start discovery after its first completed
         * presentation. Settings may open or close independently. */
        if(connected_power && loop_now<power_exit && !s.exiting) {
            unsigned remaining=(unsigned)((power_exit-loop_now+4999999)/5000000)*5;
            if(remaining!=power_countdown) {
                power_countdown=remaining;
                snprintf(s.scene.notice,sizeof s.scene.notice,
                    discharge ? (remaining>160 ?
                        "Unplug the charger now. Keep USB connected. Ubuntu in %u seconds" :
                        "Stay on battery. Screen dims then restores. Keep USB attached. Ubuntu in %u seconds") :
                    "Power test    Leave Home idle    Returning to Ubuntu in about %u seconds",remaining);
                desk_damage_add(&s.damage,(struct desk_rect){0,canvas.height-112,canvas.width,36});
            }
        }
        if(connected_power && loop_now>=power_exit && !s.exiting) {
            connected_power=false;
            desk_log("air72-power-ui: timed_exit=1\n");
            global_menu_action(&s,GLOBAL_EXIT);
        }
        if(home_notify && frames && !s.exiting && srv_syscall0(SYS_PROC_READY)==0)home_notify=false;
        bool wifi_due=(home_check || (internal_home && !settings_ready)) && !s.exiting && loop_now>=home_next;
        bool visible=false;
        if(wifi_due) {
            home_next=loop_now+50000;
            for(int i=0;i<session_capacity(&s);i++) {
                const struct client *client=session_client(&s,i);
                const struct desktop_window *window=desktop_window_at(&s.scene,i);
                if(client->pid && !client->closing && window->application==DESK_APP_SETTINGS &&
                   window->visible && !window->minimized && window->pixels &&
                   (settings_ready || (!client->configure && !client->awaiting)))visible=true;
            }
            if(!settings_ready && visible && frames && srv_syscall0(SYS_PROC_READY)==0)
                settings_ready=true;
        }
        if(home_check && wifi_due) {
            int result=loop_now>=home_deadline || s.child_errors || (settings_ready && !visible)?
                -1:settings_ready?home_wifi_check_step(&wifi_check,loop_now):0;
            if(!result && wifi_check.phase==1 && wifi_check.cycles<3) {
                struct connect_progress *c=&progress[wifi_check.cycles];
                if(!c->start) {
                    c->start=c->previous=c->presented=loop_now;
                    snprintf(s.scene.notice,sizeof s.scene.notice,"Connecting to Wi-Fi    %u of 3",wifi_check.cycles+1);
                    desk_damage_add(&s.damage,(struct desk_rect){0,canvas.height-112,canvas.width,36});
                }
            } else if(!result && !wifi_check.phase && wifi_check.owner) {
                const char *notice="Wi-Fi ready. Connecting in a moment.";
                if(strcmp(s.scene.notice,notice)) {
                    strcpy(s.scene.notice,notice);
                    desk_damage_add(&s.damage,(struct desk_rect){0,0,s.damage.width,s.damage.height});
                }
            } else if(!result && wifi_check.phase==2 && !wifi_check.cycles) {
                unsigned seconds=(unsigned)((loop_now-wifi_check.connected_at)/1000000);
                static unsigned shown;
                if(shown!=seconds+1) {
                    shown=seconds+1;
                    snprintf(s.scene.notice,sizeof s.scene.notice,
                             seconds<26?"Checking Wi-Fi and files   %u seconds":"Checking sustained Wi-Fi   %u seconds",
                             seconds);
                    desk_damage_add(&s.damage,(struct desk_rect){0,0,s.damage.width,s.damage.height});
                }
            } else if(wifi_check.cycles && !result) {
                const char *notice=wifi_check.cycles==1?"Checking idle Wi-Fi connection":"Checking Wi-Fi after reconnect";
                if(strcmp(s.scene.notice,notice)) {
                    strcpy(s.scene.notice,notice);
                    desk_damage_add(&s.damage,(struct desk_rect){0,0,s.damage.width,s.damage.height});
                }
            }
            if(result) {
                if(result<0)failed=1;
                global_menu_action(&s,GLOBAL_EXIT);
            }
        }
        if((ehci_wifi_range || ehci_wifi_startup) && !s.exiting && loop_now>=wifi_range_next) {
            wifi_range_next=loop_now+250000u;
            struct srv_net_status_info network;
            bool known=srv_net_status_info(&network)==0 && network.worker_started &&
                network.dhcp_configured && (network.link_flags&SRV_NET_LINK_KNOWN);
            bool up=known && (network.link_flags&SRV_NET_LINK_UP);
            const char *notice=NULL;
            if(!wifi_range_phase && up) {
                struct srv_wifi_snapshot wifi;
                if(srv_wifi_snapshot(0,&wifi)==SRV_WIFI_OK && (wifi.flags&SRV_WIFI_CONNECTED)) {
                    if(ehci_wifi_startup) {
                        wifi_startup_complete=true;
                        global_menu_action(&s,GLOBAL_EXIT);
                    } else {
                        wifi_range_phase=1;
                        notice="Move out of range now. Keep the MacBook open and USB attached.";
                    }
                }
            } else if(wifi_range_phase==1 && known && !up) {
                wifi_range_phase=2;wifi_range_since=loop_now;
                notice="Signal lost. Stay here until the return prompt.";
            } else if(wifi_range_phase==2 && up) {
                wifi_range_phase=1;
                notice="Signal returned early. Move farther out of range.";
            } else if(wifi_range_phase==2 && known && loop_now-wifi_range_since>=15000000u) {
                wifi_range_phase=3;
                notice="Bring the MacBook back to the starting spot.";
            } else if(wifi_range_phase==3 && up) {
                wifi_range_phase=4;wifi_range_since=loop_now;
                notice="Signal back. Stay here and reconnect Ethernet. Testing gateway traffic.";
            }
            if(notice) {
                strcpy(s.scene.notice,notice);
                desk_damage_add(&s.damage,(struct desk_rect){0,0,s.damage.width,s.damage.height});
                desk_log("ehci-desktop-wifi-range-ui: phase=%u\n",wifi_range_phase);
            }
            if(wifi_range_phase==4 && loop_now-wifi_range_since>=20000000u) {
                wifi_range_complete=true;
                global_menu_action(&s,GLOBAL_EXIT);
            }
        }
        if((ehci_telemetry_trial || ehci_wifi_gap || ehci_wifi_startup) && !s.exiting && loop_now<ehci_deadline) {
            unsigned remaining=(unsigned)((ehci_deadline-loop_now+999999)/1000000);
            if(remaining!=remaining_seconds) {
                remaining_seconds=remaining;
                snprintf(s.scene.notice,sizeof(s.scene.notice),(ehci_wifi_gap || ehci_wifi_startup)?
                    "Testing Wi-Fi for %u more seconds. Leave USB connected.":
                    "Sampling CPU and fan for %u more seconds. Leave USB connected.",remaining);
                desk_damage_add(&s.damage,(struct desk_rect){0,0,s.damage.width,s.damage.height});
            }
        }
        if(ehci_trial && !ehci_battery_trial && (!s.exiting ||
            (ehci_topcase_trial && !ehci_telemetry_trial && !ehci_wifi_gap && !ehci_wifi_range && !ehci_wifi_startup)) &&
            loop_now>=ehci_deadline) {
            ehci_timeout=1;
            /* Only this RAM trial may force cleanup of an unresponsive checklist. */
            if(ehci_topcase_trial && !ehci_telemetry_trial && !ehci_wifi_gap && !ehci_wifi_range && !ehci_wifi_startup) {
                quit=1;break;
            }
            global_menu_action(&s,GLOBAL_EXIT);
        }
        if((ehci_wifi_gap || ehci_wifi_range || ehci_wifi_startup) && s.exiting && loop_now>=ehci_deadline+5000000u) {
            failed=1;break;
        }
        if(audio_io && (audio_io_pid || audio_io_finished)) {
            uint64_t gap=loop_sample(&loop_last,&loop_max,loop_now);
            loop_trace_end(&loop_trace,loop_now,life_cycles,life_pid,life_phase);
            loop_trace_begin(&loop_trace,loop_now,life_cycles,life_pid,life_phase);
            struct loop_control_record *c=&loop_trace.current.control;
            control_record_begin(c,loop_now);control_region_begin(&loop_trace,CONTROL_REPORT);
            c->due=loop_now-loop_report_at>=10000000;
            if(c->due) {c->state_checked=1;c->report_state=life_state(&worker.report_state);}
            if(c->due && c->report_state==LIFE_IDLE) {
                c->snapshot_called=1;c->snapshot_begin=(uint64_t)srv_monotonic_us();
                struct operation_trace operations=operation_snapshot(&s,loop_now);
                c->snapshot_end=(uint64_t)srv_monotonic_us();
                c->submit_called=1;c->submit_begin=(uint64_t)srv_monotonic_us();
                int accepted=life_report_submit(&worker,&loop_trace,&operations);
                c->submit_end=(uint64_t)srv_monotonic_us();c->accepted=!!accepted;
                if(accepted)loop_report_at=loop_now;
            }
            if(gap>500000)desk_log("desktop-loop: gap_us=%llu phase=%u\n",(unsigned long long)gap,life_phase);
        }
        if(loop_trace.active) {
            control_region_end(&loop_trace,CONTROL_REPORT);control_region_begin(&loop_trace,CONTROL_AUDIO);
            struct loop_control_record *c=&loop_trace.current.control;
            c->audio_enabled=!!audio_io;c->finished_before=!!audio_io_finished;c->child_before=audio_io_pid;
        }
        if(audio_io && !audio_io_finished) {
            uint64_t now=(uint64_t)srv_monotonic_us();
            if(!audio_io_pid) {
                struct srv_battery_status state={0};struct srv_audio_status audio={0};
                int volume_ready=!stress_volume || (gui_audio(SRV_AUDIO_QUERY,0,&audio)==0 && !audio.pending && audio.volume==(unsigned)stress_volume);
                if(volume_ready && srv_battery_status(&state)==0 && state.state==SRV_BATTERY_ACTIVE && (state.flags&SRV_BATTERY_FRESH)) {
                    if(stress_volume)desk_log("audio-io: volume_override=%u active=yes\n",(unsigned)stress_volume);
                    char duration[24];snprintf(duration,sizeof(duration),"%u",audio_io_seconds);
                    char *args[]={"/fat/bin/playwav","--io-stress",duration,NULL};
                    struct srv_exec_request request={.path=args[0],.argv=args,.flags=SRV_EXEC_BACKGROUND,.stdin_fd=0,.stdout_fd=1,.stderr_fd=2};
                    long child=srv_exec(&request);
                    if(child<=0){failed=1;break;}
                    audio_io_pid=(uint64_t)child;audio_io_begin=now;
                    desk_log("desktop-audio-io: started pid=%llu seconds=%u input=%s\n",(unsigned long long)audio_io_pid,audio_io_seconds,audio_io_attended?"attended":"none");
                    /* Lifecycle fixture launches actual apps after playback starts. */
                } else if(now-audio_io_begin>15000000) {failed=1;break;}
            } else {
                struct loop_control_record *c=&loop_trace.current.control;
                if(loop_trace.active) {c->wait_called=1;c->wait_pid=audio_io_pid;c->wait_flags=SRV_WAIT_NOHANG;c->wait_begin=(uint64_t)srv_monotonic_us();}
                uint64_t status=1;long done=srv_wait(audio_io_pid,&status,SRV_WAIT_NOHANG);
                if(loop_trace.active) {c->wait_end=(uint64_t)srv_monotonic_us();c->wait_result=done;}
                if(done==(long)audio_io_pid) {
                    audio_io_complete=status==0;audio_io_finished=1;audio_io_pid=0;failed=!audio_io_complete;

                    if(audio_io_attended)desk_log("desktop-attended-load: finished complete=%s; awaiting normal user exit\n",audio_io_complete?"yes":"NO");
                    if(audio_io_attended)strcpy(s.scene.notice,audio_io_complete?"Load complete. Save notes/screenshots, then SrvrOS > Return to console.":"Load FAILED. Save notes/screenshots, then Return to console; report the failure.");
                    else strcpy(s.scene.notice,audio_io_complete?"Playback complete. Finishing screenshot and automatic exit checks; no input needed.":"Load failed. Collecting diagnostics and returning automatically.");
                    desk_damage_add(&s.damage,(struct desk_rect){0,0,s.damage.width,s.damage.height});
                }
                if(now-audio_io_begin>((uint64_t)audio_io_seconds+90)*1000000){failed=1;break;}
            }
            if(!audio_io_finished && now-audio_io_notice>=1000000) {
                if(loop_trace.active) {loop_trace.current.control.notice_called=1;loop_trace.current.control.notice_begin=(uint64_t)srv_monotonic_us();}
                audio_io_notice=now;
                snprintf(s.scene.notice,sizeof(s.scene.notice),audio_io_attended?"Audio + USB: %llu / %u sec. Follow Help checklist; save before leaving.":"Audio + USB + apps: %llu / %u sec. Listen only; automatic return.",(unsigned long long)((now-audio_io_begin)/1000000),audio_io_seconds);
                desk_damage_add(&s.damage,(struct desk_rect){0,0,s.damage.width,s.damage.height});
                if(loop_trace.active)loop_trace.current.control.notice_end=(uint64_t)srv_monotonic_us();
            }
        }
        if(loop_trace.active) {
            struct loop_control_record *c=&loop_trace.current.control;
            c->finished_after=!!audio_io_finished;c->child_after=audio_io_pid;
            control_region_end(&loop_trace,CONTROL_AUDIO);control_region_begin(&loop_trace,CONTROL_IO);
            c->io_enabled=!!s.io.enabled;
        }
        io_trial_loop_begin(&s.io);
        control_messages_begin(&loop_trace);
        uint64_t message_begin=(uint64_t)srv_monotonic_us();
        for (int n=0;n<32;n++) {
            struct desk_packet p; uint64_t pid=0;
            struct message_trace m={0};int tracing=audio_io && !srv_sched_trace(SRV_SCHED_TRACE_BEGIN,&m.scheduler);
            if(tracing)m.begin=(uint64_t)srv_monotonic_us();
            int r=desk_receive(&pid,&p);
            if(tracing)m.received=(uint64_t)srv_monotonic_us();
            if (r==1) incoming(&s,pid,&p);
            if(tracing) {
                m.end=(uint64_t)srv_monotonic_us();m.pid=pid;m.type=r==1?p.type:0;m.result=r;
                if(!srv_sched_trace(SRV_SCHED_TRACE_END,&m.scheduler) &&
                   m.end-m.begin>s.message.end-s.message.begin)s.message=m;
            }
            if (r<=0) break;
            /* A frame copy may yield to I/O or another runnable client. Do not
             * accumulate a whole packet-count batch before input/render work.
             * The next packet stays queued; no in-flight handler is abandoned. */
            if((uint64_t)srv_monotonic_us()-message_begin>=2000)break;
        }
        loop_trace_stamp(&loop_trace,LOOP_LIFECYCLE);
        struct srv_sched_trace lifecycle_trace={0};
        int lifecycle_traced=audio_io && !srv_sched_trace(SRV_SCHED_TRACE_BEGIN,&lifecycle_trace);
        lifecycle_poll(&s);
        cache_pressure_poll(&s,loop_now);
        lifecycle_deliver(&s);
        if(lifecycle_traced && !srv_sched_trace(SRV_SCHED_TRACE_END,&lifecycle_trace) &&
           lifecycle_trace.end_us-lifecycle_trace.start_us>100000) {
            char trace[768];
            int n=snprintf(trace,sizeof(trace),"desktop-lifecycle-sched: start_us=%llu end_us=%llu blocked_us=%llu ready_us=%llu blocks=%llu dispatches=%llu exclusions=%llu invalid=%llu max_ready_us=%llu reason=%llu\n",
                (unsigned long long)lifecycle_trace.start_us,(unsigned long long)lifecycle_trace.end_us,
                (unsigned long long)lifecycle_trace.blocked_us,(unsigned long long)lifecycle_trace.ready_us,
                (unsigned long long)lifecycle_trace.blocks,(unsigned long long)lifecycle_trace.dispatches,
                (unsigned long long)lifecycle_trace.exclusions,(unsigned long long)lifecycle_trace.invalid,
                (unsigned long long)lifecycle_trace.max_ready_us,(unsigned long long)lifecycle_trace.reason);
            if(n>0 && (unsigned)n<sizeof(trace))ui_puts(trace);
        }
        loop_trace_stamp(&loop_trace,LOOP_SERVICE);
        service(&s);
        if(measuring) {
            gap.service+=(uint64_t)srv_monotonic_us()-message_begin;
            gap.loops++;
        }
        loop_trace_stamp(&loop_trace,LOOP_TRIAL);
        if(audio_io && !audio_io_attended) {
            if(s.capture_finished>stress_shot_seen) {
                stress_shot_seen=s.capture_finished;stress_saved+=!!s.capture_success;
                if(!s.capture_success)failed=1;
            }
            uint64_t now=(uint64_t)srv_monotonic_us();
            if(audio_io_pid && !stress_shot_due)stress_shot_due=audio_io_begin+8000000;
            unsigned target=audio_io_smoke?1:3;
            if(audio_io_pid && stress_shots<target && now>=stress_shot_due && !s.capture.busy && !s.capture_pending) {
                capture_request(&s);stress_shots++;stress_shot_due=audio_io_begin+(uint64_t)stress_shots*600000000;
                desk_log("desktop-stress-capture: requested=%u target=%u at_us=%llu\n",stress_shots,target,(unsigned long long)now);
            }
        }
        if(power_trial && !s.exiting) {
            uint64_t now=(uint64_t)srv_monotonic_us();
            struct srv_battery_status battery={0};
            int fresh=srv_battery_status(&battery)==0 && battery.state==SRV_BATTERY_ACTIVE && (battery.flags&SRV_BATTERY_FRESH);
            int ready=0;
            for(int i=0;i<session_capacity(&s);i++)if(desktop_window_at(&s.scene,i)->pixels && !session_client(&s,i)->awaiting)ready=1;
            if(power_phase.stage>=2 && power_phase.stage<5) {
                if(loop_sample(&power_loop_last,&power_loop_max,now)>500000){failed=1;break;}
            }
            int moved=desk_power_step(&power_phase,now,ready,fresh,battery.generation,!life_phase && !s.pending_opens,life_cycles);
            if(moved<0) {desk_log("desktop-power: phase failure stage=%u fresh=%u cycles=%u\n",power_phase.stage,fresh,life_cycles);failed=1;break;}
            if(moved && power_phase.stage==3)life_due=now;
            if(moved && power_phase.stage==5)global_menu_action(&s,GLOBAL_EXIT);
            if(now-power_notice>=1000000 || moved) {
                static const char *names[]={"Waiting for battery","Settling","Idle","App workload","Recovery","Complete; closing"};
                snprintf(s.scene.notice,sizeof(s.scene.notice),"Power test: %s %llu sec; %u app cycles. No input needed.",names[power_phase.stage],(unsigned long long)((now-power_phase.began)/1000000),life_cycles);
                desk_damage_add(&s.damage,(struct desk_rect){0,canvas.height-112,canvas.width,36});power_notice=now;
                struct srv_thermal_status thermal={0};
                if(srv_thermal_status(&thermal)==0 && thermal.state==SRV_THERMAL_ACTIVE &&
                    ((thermal.flags&(SRV_THERMAL_THROTTLING|SRV_THERMAL_CRITICAL)) || thermal.core_mc>=90000 || thermal.package_mc>=90000)) {failed=1;break;}
            }
        }
        if((audio_io && !audio_io_attended && audio_io_pid) || (power_trial && power_phase.stage==3)) {
            uint64_t now=(uint64_t)srv_monotonic_us();
            if(!life_due)life_due=now+5000000;
            if(life_phase==3 && !s.current_lifetime.visual_us) {
                int live=0;for(int i=0;i<session_capacity(&s);i++)live|=session_client(&s,i)->pid==life_pid;
                if(!live)s.current_lifetime.visual_us=now;
            }
            if(!life_phase && now>=life_due && (power_trial?now-power_phase.began<48000000:now-audio_io_begin<((uint64_t)audio_io_seconds-12)*1000000)) {
                static const int roles[]={DESK_APP_TEXT,DESK_APP_FILES,DESK_APP_SYSTEM};
                life_begin=now;life_ready_elapsed=0;s.current_lifetime=(struct lifetime_trace){.begin_us=now,.cycle=life_cycles};if(!life_first)life_first=now;spawn_app(&s,roles[life_cycles%3],"");life_pid=0;life_phase=1;
            } else if(life_phase==1) {
                if(!life_pid)life_pid=s.last_launch_pid;
                for(int i=0;i<session_capacity(&s);i++)if(session_client(&s,i)->pid==life_pid && desktop_window_at(&s.scene,i)->pixels && !session_client(&s,i)->awaiting) {
                    life_ready_elapsed=now-life_begin;
                    desk_log("desktop-life: ready cycle=%u pid=%llu elapsed_us=%llu\n",life_cycles,(unsigned long long)life_pid,(unsigned long long)life_ready_elapsed);
                    s.current_lifetime.pid=life_pid;s.current_lifetime.ready_us=now;
                    if(now-life_begin>life_ready_max) {life_ready_max=now-life_begin;s.ready_worst=s.current_lifetime;}
                    life_phase=2;life_due=now+500000;break;
                }
            } else if(life_phase==2 && now>=life_due) {
                for(int i=0;i<session_capacity(&s);i++)if(session_client(&s,i)->pid==life_pid)request_close(&s,i);
                life_close=now;s.current_lifetime.close_request_us=now;life_phase=3;
            } else if(life_phase==3 && child_index(&s,life_pid)<0) {
                desk_log("desktop-life: closed cycle=%u pid=%llu elapsed_us=%llu errors=%u\n",life_cycles,(unsigned long long)life_pid,(unsigned long long)(now-life_close),s.child_errors);
                life_cycle_log(life_cycles,life_pid,life_ready_elapsed,now-life_close,s.child_errors);
                s.current_lifetime.closed_us=now;
                if(now-life_close>life_close_max) {life_close_max=now-life_close;s.close_worst=s.current_lifetime;}
                if(s.ready_worst.pid==life_pid)s.ready_worst=s.current_lifetime;
                life_last=now;life_cycles++;life_phase=0;life_pid=0;life_due=now+(power_trial?3000000:500000);
            }
            if((life_phase && now-life_begin>10000000) || s.child_errors){
                failure_operations=operation_snapshot(&s,now);
                desk_log("desktop-life: deadline phase=%u pid=%llu child=%d elapsed_us=%llu pending_opens=%u errors=%u\n",life_phase,
                    (unsigned long long)life_pid,child_index(&s,life_pid),(unsigned long long)(now-life_begin),s.pending_opens,s.child_errors);
                /* Read-only metadata distinguishes a still-active process
                 * from an inactive record with retirement/reaping pending. Never retry a blocking
                 * wait or change the failed trial's deadline to obtain proof. */
                uint64_t index=0;unsigned found=0;
                for(unsigned inspected=0;inspected<512;inspected++) {
                    struct srv_process_info info;
                    long next=srv_proc_list(index,&info);
                    if(next<=0 || (uint64_t)next<=index)break;
                    index=(uint64_t)next;
                    if(info.pid!=life_pid)continue;
                    desk_log("desktop-life-process: pid=%llu parent=%llu state=%.*s mapped_bytes=%llu\n",
                        (unsigned long long)info.pid,(unsigned long long)info.parent_pid,
                        (int)sizeof(info.state),info.state,(unsigned long long)info.user_mapped_bytes);
                    found=1;break;
                }
                if(!found)desk_log("desktop-life-process: pid=%llu snapshot=unavailable\n",(unsigned long long)life_pid);
                for(int i=0;i<session_capacity(&s);i++)if(life_pid && session_client(&s,i)->pid==life_pid) {
                    const struct client *c=session_client(&s,i);
                    desk_log("desktop-life: window=%llu configure=%d awaiting=%d closing=%d generation=%llu progress=%llu pixels=%u\n",
                        (unsigned long long)c->window,c->configure,c->awaiting,c->closing,(unsigned long long)c->generation,
                        (unsigned long long)c->progress,desktop_window_at(&s.scene,i)->pixels!=NULL);
                }
                failed=1;break;
            }
        }
        if(audio_io && !audio_io_attended && audio_io_finished && !s.exiting) {
            uint64_t now=(uint64_t)srv_monotonic_us();
            if(!followup_phase && !s.capture.busy && !s.capture_pending) {
                followup_begin=now;spawn_app(&s,DESK_APP_FILES,"");followup_phase=1;
            } else if(followup_phase==1) {
                if(!followup_pid)followup_pid=s.last_launch_pid;
                for(int i=0;i<session_capacity(&s);i++)if(session_client(&s,i)->pid==followup_pid && desktop_window_at(&s.scene,i)->pixels && !session_client(&s,i)->awaiting) {
                    followup_phase=2;followup_due=now+500000;break;
                }
            } else if(followup_phase==2 && now>=followup_due) {
                for(int i=0;i<session_capacity(&s);i++)if(session_client(&s,i)->pid==followup_pid)request_close(&s,i);
                followup_phase=3;
            } else if(followup_phase==3 && child_index(&s,followup_pid)<0) {
                followup_elapsed=now-followup_begin;
                followup_phase=4;global_menu_action(&s,GLOBAL_EXIT);
                /* Retain the receipt, but UART backpressure must not block
                 * the final live UI turn. Emit after its timing is captured. */
            }
            if(followup_phase && followup_phase!=4 && now-followup_begin>10000000) {
                desk_log("desktop-stress-exit: followup=FAIL phase=%u pid=%llu elapsed_us=%llu\n",followup_phase,(unsigned long long)followup_pid,(unsigned long long)(now-followup_begin));failed=1;break;
            }
        }
        if(control_capture) {
            if(s.child_reaped) { if(s.child_reaped!=1 || s.child_errors)failed=1;break; }
            if(!control_monitor && (uint64_t)srv_ticks()-start>10000){failed=1;break;}
        }
        if(coexist) {
            uint64_t now=(uint64_t)srv_monotonic_us();
            if(coexist_last && now-coexist_last>coexist_gap) coexist_gap=now-coexist_last;
            coexist_last=now;coexist_loops++;
            if(!coexist_begin) {
                if(desktop_window_at(&s.scene,0)->pixels && session_client(&s,0)->generation) {
                    coexist_begin=now;coexist_next=now;coexist_frames=frames;
                    desk_log("desktop-coexist: ready start_us=%llu storage=%s generated=%s\n",(unsigned long long)now,coexist_workspace?"workspace":coexist_files?"image":"ram",coexist_text?"text-edit":"font-toggle");
                } else if((uint64_t)srv_ticks()-start>=500) { failed=1;break; }
            } else if(!session_client(&s,0)->pid || !desktop_window_at(&s.scene,0)->pixels) { failed=1;break; }
            if(coexist_begin && now>=coexist_next && coexist_sent==coexist_ack && now-coexist_begin<coexist_limit && (!coexist_text || coexist_sent<60)) {
                struct desk_packet p=desk_packet_new(coexist_text?DESK_KEY:DESK_TEXT);p.value=12;p.input_serial=coexist_sent+1;
                if(coexist_text) { struct srv_key_event key=capture_key(coexist_sent);memcpy(p.text,&key,sizeof(key));
                    queue_input(&s,0,p);coexist_sent++;coexist_next=now+700000;
                } else if(desk_send(session_client(&s,0)->pid,&p)==0) { coexist_sent++;coexist_next=now+1000000; }
            }
            uint64_t checkpoint_budget=control_files && coexist_sent && !(coexist_sent%12)?15000000:4000000;
            if(coexist_begin && coexist_sent!=coexist_ack && now>coexist_next+checkpoint_budget) {
                desk_log("desktop-coexist: progress-timeout serial=%llu presented=%llu elapsed_us=%llu budget_us=%llu\n",
                    (unsigned long long)coexist_sent,(unsigned long long)coexist_ack,
                    (unsigned long long)(now-coexist_next),(unsigned long long)checkpoint_budget);
                failed=1;break;
            }
        }
        if(apps || coexist || control_capture)battery_update(&s,0);
        if(connected_trial)connected_tick(&combined,&s,loop_now,frames,buttons || drag>=0);
        if(apps) {
            uint64_t now=srv_ticks();
            bool loading=s.preferences.loading;
            if(desktop_preferences_poll(&s.preferences,now)) {
                preferences_changed(&s);
                if(s.usb_home && loading && !s.preferences.loading && s.preferences.existing &&
                   s.preferences.status==DESK_PREF_SAVED) {
                    s.home_loaded=1;
                    s.home_accent=s.preferences.value.theme_accent;
                    s.home_wallpaper=s.scene.wallpaper;
                    desk_log("usb-home-loaded: accent=%u wallpaper=%u\n",s.home_accent,s.home_wallpaper);
                }
            }
            wallpaper_removal_tick(&s,now);clock_update(&s,0);wallpaper_tick(&s,now);notifications_tick(&s);
        }
        if(apps && !s.parked) {
            display_tick(&s);
            if(retina_screenshot && session_output_scale(&s)!=DESK_SCALE_175) {
                if(info.width!=2880 || info.height!=1800 ||
                   display_change(&s,2880,1800,DESK_SCALE_175,0)!=DESK_DISPLAY_OK) {
                    desk_log("retina-screenshot: display unavailable\n");failed=1;break;
                }
                display_cleanup(&s);
            }
            if(s.display.changed) {
                s.display.changed=0;drag=resize=-1;pixels=canvas.pixels;width=canvas.width;height=canvas.height;scale=session_scale(&s);
                fenced_present=(info.flags&GFX_FLAG_PRESENT_ACTIVE)!=0;
            }
            if(s.display.fatal) {ui_puts("deskd: display unavailable after failed recovery\n");failed=1;break;}
        }
        if (io_mode && !io_ready && desktop_window_at(&s.scene,0)->pixels && desktop_window_at(&s.scene,1)->pixels) {
            io_ready=1; ui_puts("deskd: trial ready; Space starts USB work\n");
        }
        if (io_mode && !io_ready && (uint64_t)srv_ticks()-start>500) { failed=1; break; }
        io_trial_poll(&s.io);
        if (io_leaving && s.io.finished) { quit=1; break; }
        if (scroll_smoke && desktop_window_at(&s.scene,0)->pixels) {
            struct desk_rect r=desktop_window_at(&s.scene,0)->frame;
            if (!scroll_phase) { scroll_at(&s,r.x+50,r.y+150,0,120); scroll_phase=1; }
            else if (scroll_phase==1 && (uint64_t)srv_ticks()-start>75) {
                scroll_at(&s,r.x+50,r.y+150,0,-24); scroll_phase=2;
            }
        }
        if (lifecycle) {
            if (phase==0 && desktop_window_at(&s.scene,0)->pixels && (uint64_t)srv_ticks()-start>=100) {
                ui_puts("deskd: lifecycle killing client\n");
                srv_kill(session_client(&s,0)->pid); phase=1;
            } else if (phase==1 && !(*session_children(&s,0)) && !session_client(&s,0)->pid) {
                ui_puts("deskd: lifecycle replacing client\n"); spawn_client(&s); phase=2;
            } else if (phase==2 && desktop_window_at(&s.scene,0)->pixels && (uint64_t)srv_ticks()-start>=200) {
                /* This opt-in crash fixture cannot queue its final evidence to
                 * the worker that srv_exit is about to destroy. */
                srv_puts("deskd: lifecycle abrupt server exit\n");
                srv_exit(0); /* Deliberately exercise kernel cleanup, not the normal exit path. */
            }
            if ((uint64_t)srv_ticks()-start>600) { failed=1; break; }
        }
        loop_trace_stamp(&loop_trace,LOOP_INPUT);
        for (int n=0;!apps && !coexist_text && n<32;n++) {
            int key=pending_key?pending_key:kbhit();
            if (key<=0) break;
            if (!pending_key) {
                if (io_mode && io_ready && !io_started && key==' ') {
                    io_trial_start(&s.io,argv[2]); io_started=1; continue;
                }
                if (key!=27) io_trial_input(&s.io,0);
                if (key==27) {
                    if (io_mode && io_started) {
                        if (!stop_warning && !s.io.finished && !s.io.stopping &&
                            s.io.progress.state!=DESK_IO_FAILED && io_trial_next_check(&s.io)) {
                            stop_warning=1;
                            ui_puts("deskd: coverage incomplete; Escape again saves an incomplete run\n");
                            continue;
                        }
                        io_trial_stop(&s.io); io_leaving=1; continue;
                    }
                    quit=1; break;
                }
                stop_warning=0;
                if (key==14) { if(!coexist) spawn_client(&s); continue; }
                if (key==9) {
                    int other=1-s.scene.focus;
                    if (other>=0 && other<session_capacity(&s) && session_client(&s,other)->pid) {
                        if (io_trial_active(&s.io)) s.io.focus_changes++;
                        focus(&s,other);
                    }
                    continue;
                }
                key_pid=s.scene.focus>=0?session_client(&s,s.scene.focus)->pid:0;
                key_since=srv_ticks();
                key_serial=key_pid?io_trial_text_begin(&s.io,key_pid):0;
            }
            if (!key_pid || !desk_process_alive(key_pid)) { pending_key=0; continue; }
            struct desk_packet p=desk_packet_new(DESK_TEXT); p.value=key; p.input_serial=key_serial;
            if (desk_send(key_pid,&p)!=0) {
                pending_key=key;
                if ((uint64_t)srv_ticks()-key_since>500) { srv_kill(key_pid); pending_key=0; }
                break;
            }
            pending_key=0;
            if (io_trial_active(&s.io)) s.io.keys++;
        }
        for(int n=0;(apps || coexist_text) && !s.parked && !s.park_requested && n<32;n++) {
            struct srv_key_event key;int read=gui_keyboard_read(&key);
            if(read<=0) break;
            if(key.flags&SRV_KEY_DOWN_EVENT)last_activity=loop_now;
            if((battery_work || (audio_io_attended && audio_io_pid)) && (key.flags&SRV_KEY_DOWN_EVENT) && !(key.flags&SRV_KEY_REPEAT))work_keys++;
            s.modifiers=key.flags&SRV_KEY_CANCEL?0:key.modifiers;
            if(((s.audio_trial && key.usage>=SRV_KEY_F8) || ((air61_keys || air71_keys || air72_keys || pro_audio || s.speaker_keys) && key.usage>=SRV_KEY_F10)) &&
               key.usage<=SRV_KEY_F12 &&
               !(key.modifiers&(SRV_KEY_CTRL|SRV_KEY_ALT|SRV_KEY_META|SRV_KEY_SHIFT))) {
                if(!(key.flags&SRV_KEY_DOWN_EVENT) || (key.flags&(SRV_KEY_CANCEL|SRV_KEY_REPEAT)) || s.exiting) continue;
                if(key.usage==SRV_KEY_F9) {
                    desk_log("air62-light: finish requested\n");
                    global_menu_action(&s,GLOBAL_EXIT);break;
                }
                struct srv_audio_status audio={0};
                unsigned fn=key.usage-SRV_KEY_F8+8;
                if(air71_keys) desk_log("air71-keys: F%u pressed\n",fn);
                if(!sound_query(&audio)) strcpy(s.scene.notice,s.audio_trial?"Audio unavailable    F9 finish":
                    audio.headphone_present?"Unplug headphones to use speakers":"Speakers unavailable");
                else if(audio.pending || (audio.capabilities&SRV_AUDIO_CAP_PCM_BUSY))
                    strcpy(s.scene.notice,"Audio busy    Try again");
                else {
                    unsigned limit=air61_keys || air72_keys || pro_audio?100:25;
                    unsigned level=air71_keys?air71_volume_key(fn,audio.volume,&s.sound_last_volume):
                        desk_volume_key(fn,audio.volume,limit,&s.sound_last_volume);
                    int result=gui_audio(fn==8?SRV_AUDIO_TEST:SRV_AUDIO_VOLUME,fn==8?0:level,&audio);
                    desk_log("%s: F%u volume=%u result=%d\n",pro_audio?"pro121-audio":air61_keys?"air61-audio":air71_keys?"air71-audio":air72_keys?"air72-audio":pro112_keys?"pro112-audio":"air62-audio",fn,level,result);
                    if(result) strcpy(s.scene.notice,"Audio request failed");
                    else snprintf(s.scene.notice,sizeof(s.scene.notice),"%s    %s %u%%%s",
                        audio.output?"Headphones":"Speakers",fn==8?"Test":"Volume",level,s.audio_trial?"    F9 finish":"");
                }
                desk_damage_add(&s.damage,(struct desk_rect){0,height-120,width,64});
                continue;
            }
            if((s.light_keys || (pro121_keys && (key.usage==SRV_KEY_F5 || key.usage==SRV_KEY_F6))) &&
               !(key.flags&SRV_KEY_CANCEL) &&
               !(key.modifiers&(SRV_KEY_CTRL|SRV_KEY_ALT|SRV_KEY_META|SRV_KEY_SHIFT)) &&
               (key.usage==SRV_KEY_F1 || key.usage==SRV_KEY_F2 || (s.light_trial && !s.audio_trial && key.usage==SRV_KEY_F12) ||
                ((air61_keys || air71_keylight || pro121_keys || s.sensor_trial || s.keyboard_range) && (key.usage==SRV_KEY_F5 || key.usage==SRV_KEY_F6)))) {
                bool repeating_light=(s.keyboard_range || pro121_keys) && (key.usage==SRV_KEY_F5 || key.usage==SRV_KEY_F6);
                if(!(key.flags&SRV_KEY_DOWN_EVENT) || ((key.flags&SRV_KEY_REPEAT) && !repeating_light) || s.exiting) continue;
                if(key.usage==SRV_KEY_F12) {
                    desk_log("air62-light: finish requested\n");
                    global_menu_action(&s,GLOBAL_EXIT);break;
                }
                if(key.usage==SRV_KEY_F5 || key.usage==SRV_KEY_F6) {
                    bool down=key.usage==SRV_KEY_F5;
                    int level=gui_brightness(down?SRV_LIGHT_KBD_DIM:SRV_LIGHT_KBD_RAISE);
                    if(air61_keys || air71_keylight || pro121_keys || s.keyboard_light_trial || s.keyboard_range) {
                        if(s.air71_range && (key.flags&SRV_KEY_REPEAT) && level==-4) continue;
                        const char *key_name=down?"F5":"F6";
                        if(s.air71_range && (key.flags&SRV_KEY_REPEAT))
                            desk_log("air71-repeat: %s result=%d\n",key_name,level);
                        else desk_log("%s: received %s result=%d\n",air71_keylight?"air71-keylight-input":air61_keys?"air61-keys":air72_keys?"air72-keys":pro121_keys?"pro121-keys":pro112_keys?"pro112-keys":"air62-keys",key_name,level);
                        if((pro121_keys || s.keyboard_range) && level>=0) snprintf(s.scene.notice,sizeof(s.scene.notice),
                            "%s    Keyboard brightness %d%%",key_name,(level*100+127)/255);
                        else if(level>=0) snprintf(s.scene.notice,sizeof(s.scene.notice),
                            "%s    Keyboard light requested %d / 255    Check keys",key_name,level);
                        else snprintf(s.scene.notice,sizeof(s.scene.notice),"%s    %s",key_name,
                            level==-3?"Press F5 first with the keyboard dark":
                            level==-2?"Busy, try again in two seconds":
                            level==-4?"Keyboard light limit reached":"Keyboard light unavailable");
                        desk_damage_add(&s.damage,(struct desk_rect){0,height-120,width,64});
                    } else if(level==0) {
                        desk_log("air62-sensors: received %s\n",down?"F5":"F6");
                        snprintf(s.scene.notice,sizeof(s.scene.notice),
                            "%s received    Keyboard light unchanged    F12 finish and save",down?"F5":"F6");
                        desk_damage_add(&s.damage,(struct desk_rect){0,height-120,width,64});
                    }
                    continue;
                }
                bool dim=key.usage==SRV_KEY_F1;
                int percent=pro_home_keys?pro121_panel_step(gui_brightness,dim):gui_brightness(dim?SRV_LIGHT_DIM:SRV_LIGHT_RAISE);
                desk_log("%s: key=%s percent=%d\n",pro_home_keys?"pro121-light":air61_keys?"air61-light":air71_keys?"air71-light":air72_keys?"air72-light":"air62-light",dim?"F1":"F2",percent);
                if(percent<0) snprintf(s.scene.notice,sizeof(s.scene.notice),
                    "%s received    Brightness unavailable%s",dim?"F1":"F2",s.audio_trial?"    F9 finish and save":s.light_trial?"    F12 finish and save":"");
                else snprintf(s.scene.notice,sizeof(s.scene.notice),
                    "%s    Brightness %d%%%s",dim?"F1":"F2",percent,s.audio_trial?"    F9 finish and save":s.light_trial?"    F12 finish and save":"");
                desk_damage_add(&s.damage,(struct desk_rect){0,height-120,width,64});
                continue;
            }
            /* The attended Pro trial can mark a perceived drop before
             * re-grabbing. Leave the current capture and Text untouched. */
            if(pro81_present && key.usage==SRV_KEY_SPACE && !(key.flags&SRV_KEY_CANCEL) &&
                !(key.modifiers&(SRV_KEY_CTRL|SRV_KEY_ALT|SRV_KEY_META|SRV_KEY_SHIFT))) {
                if((key.flags&SRV_KEY_DOWN_EVENT) && !(key.flags&SRV_KEY_REPEAT) && drag_marks<8) {
                    drag_marks++;
                    desk_log("pro81-mark: pass=%u drag=%u active=%u left=%u us=%llu\n",
                        pro81_reopen?2u:1u,capture_starts,(unsigned)(drag>=0),(unsigned)((buttons&MOUSE_LEFT)!=0),
                        (unsigned long long)srv_monotonic_us());
                }
                continue;
            }
            if(s.account_session && (key.flags&SRV_KEY_DOWN_EVENT) && !(key.flags&SRV_KEY_REPEAT) &&
                (key.modifiers&SRV_KEY_CTRL) && (key.modifiers&SRV_KEY_META) &&
                !(key.modifiers&(SRV_KEY_SHIFT|SRV_KEY_ALT)) && key.usage==0x14) { /* HID Q */
                global_menu_action(&s,GLOBAL_LOCK_SCREEN);continue;
            }
            if(s.account_session && (key.flags&SRV_KEY_DOWN_EVENT) && !(key.flags&SRV_KEY_REPEAT) &&
                (key.modifiers&SRV_KEY_META) && (key.modifiers&SRV_KEY_SHIFT) &&
                !(key.modifiers&(SRV_KEY_CTRL|SRV_KEY_ALT)) && key.usage==0x0f) { /* HID L */
                global_menu_action(&s,GLOBAL_SWITCH_USER);continue;
            }
            if(drags.extended && (key.flags&SRV_KEY_DOWN_EVENT) && !(key.flags&SRV_KEY_REPEAT) &&
               (key.modifiers&SRV_KEY_CTRL) && (key.modifiers&SRV_KEY_ALT) &&
               !(key.modifiers&(SRV_KEY_SHIFT|SRV_KEY_META)) && key.usage==0x0a) { /* HID G */
                gateway_start(&s,false);
                continue;
            }
            if((key.flags&SRV_KEY_DOWN_EVENT) && (key.modifiers&SRV_KEY_CTRL) &&
                (key.modifiers&SRV_KEY_ALT) && key.usage==SRV_KEY_ESCAPE) {
                if(ehci_topcase_trial) desk_log("ehci-desktop-ui: keyboard-exit=1\n");
                ehci_wifi_exit=ehci_wifi_trial;
                if(interactive || s.session_child || (ordinary_home && fenced_present) || ehci_wifi_trial || ehci_sdxc_trial || ehci_cursor_trial)global_menu_action(&s,GLOBAL_EXIT);else quit=1;
                break;
            }
            if(coexist_text) {
                if(coexist_script_done && s.scene.focus>=0) {
                    struct desk_packet p=desk_packet_new(DESK_KEY);memcpy(p.text,&key,sizeof(key));
                    p.input_serial=1000+(++coexist_keys);queue_input(&s,s.scene.focus,p);
                }
                continue;
            }
            if(s.pointer_pid && s.scene.focus>=0 && pointer_owned(&s,s.scene.focus) &&
               desktop_window_at(&s.scene,s.scene.focus)->application==DESK_APP_FILES &&
               ((key.flags&SRV_KEY_CANCEL) || ((key.flags&SRV_KEY_DOWN_EVENT) && key.usage==SRV_KEY_ESCAPE))) {
                pointer_cancel(&s);continue;
            }
            if((resize>=0 || drag>=0) && ((key.flags&SRV_KEY_CANCEL) ||
                ((key.flags&SRV_KEY_DOWN_EVENT) && key.usage==SRV_KEY_ESCAPE))) {
                drag=resize=-1;snap_preview(&s,0,(struct desk_rect){0});s.pointer_blocked=(buttons&MOUSE_LEFT)!=0;continue;
            }
            if(navigation_key(&s,&key)) {drag=resize=-1;continue;}
            if((key.flags&SRV_KEY_DOWN_EVENT) && !(key.flags&SRV_KEY_REPEAT) &&
                (key.modifiers&SRV_KEY_META) && (key.modifiers&SRV_KEY_SHIFT) && !(key.modifiers&(SRV_KEY_CTRL|SRV_KEY_ALT)) && key.usage==9) {
                drag=resize=-1;pointer_cancel(&s);
                if(s.scene.launcher_open) launcher_close(&s);
                if(s.scene.calendar_open) calendar_close(&s);
                if(s.scene.notifications.opened) notifications_close(&s);
                context_close(&s);desk_menu_cancel(&s.scene.menu);global_menu_damage(&s);global_menu_action(&s,GLOBAL_FIND);continue;
            }
            unsigned placement=arrange_shortcut(&key);
            if(placement) {
                drag=resize=-1;pointer_cancel(&s);
                if(s.scene.launcher_open) launcher_close(&s);
                if(s.scene.calendar_open) calendar_close(&s);
                if(s.scene.notifications.opened) notifications_close(&s);
                context_close(&s);desk_menu_cancel(&s.scene.menu);global_menu_damage(&s);global_menu_action(&s,placement);continue;
            }
            if(capture_shortcut(&key)) { capture_request(&s);continue; }
            if(notifications_shortcut(&key)) {
                drag=resize=-1;pointer_cancel(&s);if(s.scene.notifications.opened) notifications_close(&s);else notifications_open(&s);continue;
            }
            if((key.flags&SRV_KEY_DOWN_EVENT) && !(key.flags&SRV_KEY_REPEAT) && (key.modifiers&SRV_KEY_META) && key.usage==SRV_KEY_SPACE) {
                drag=resize=-1;pointer_cancel(&s);if(s.scene.launcher_open) launcher_close(&s);else launcher_open(&s);continue;
            }
            if((key.flags&SRV_KEY_DOWN_EVENT) && !(key.flags&SRV_KEY_REPEAT) &&
                !(key.modifiers&(SRV_KEY_CTRL|SRV_KEY_ALT|SRV_KEY_META)) &&
                (!(key.modifiers&SRV_KEY_SHIFT) || air71_keys) && key.usage==SRV_KEY_F1) {
                drag=resize=-1;pointer_cancel(&s);
                if(s.scene.launcher_open) launcher_close(&s);
                if(s.scene.calendar_open) calendar_close(&s);
                if(s.scene.notifications.opened) notifications_close(&s);
                context_close(&s);desk_menu_cancel(&s.scene.menu);global_menu_damage(&s);global_menu_action(&s,GLOBAL_HELP);continue;
            }
            if(desk_popup_active(&s.scene.context)) {
                if((key.flags&SRV_KEY_DOWN_EVENT) && (key.modifiers&SRV_KEY_ALT) && key.usage==SRV_KEY_TAB) context_close(&s);
                else { desktop_context_result(&s,desk_popup_key(&s.scene.context,&key));continue; }
            }
            if(s.scene.notifications.opened && !((key.flags&SRV_KEY_DOWN_EVENT) && (key.modifiers&SRV_KEY_ALT) && key.usage==SRV_KEY_TAB)) {
                if((key.flags&SRV_KEY_DOWN_EVENT) && key.usage==SRV_KEY_ESCAPE) notifications_close(&s);
                else {
                    struct desk_action action=desk_ui_key(&s.scene.notifications.ui,&key);
                    if((key.flags&SRV_KEY_DOWN_EVENT) && key.usage==SRV_KEY_DELETE && !(key.modifiers&(SRV_KEY_CTRL|SRV_KEY_ALT|SRV_KEY_META))) action=(struct desk_action){NOTICE_REMOVE,DESK_WIDGET_ACTIVATED};
                    if(action.flags) notifications_action(&s,action);
                }
                continue;
            }
            if(s.scene.calendar_open && !((key.flags&SRV_KEY_DOWN_EVENT) && (key.modifiers&SRV_KEY_ALT) && key.usage==SRV_KEY_TAB)) {
                if((key.flags&SRV_KEY_DOWN_EVENT) && key.usage==SRV_KEY_ESCAPE) calendar_close(&s);
                else calendar_action(&s,desk_ui_key(&s.scene.calendar_ui,&key));
                continue;
            }
            if(s.scene.launcher_open && !((key.flags&SRV_KEY_DOWN_EVENT) && (key.modifiers&SRV_KEY_ALT) && key.usage==SRV_KEY_TAB)) {
                launcher_result(&s,desk_palette_key(&s.scene.launcher,&key));continue;
            }
            if(s.scene.menu.open<0 && context_key(&key)) { drag=resize=-1;context_at(&s,0,0,1);continue; }
            struct desk_menu_result menu_result=desk_menu_key(&s.scene.menu,&key);
            if(menu_result.consumed) { drag=resize=-1;pointer_cancel(&s);global_menu_result(&s,menu_result);if(!(key.flags&SRV_KEY_CANCEL)) continue; }
            if(s.scene.focus>=0) {
                struct desk_packet p=desk_packet_new(DESK_KEY);memcpy(p.text,&key,sizeof(key));
                queue_input(&s,s.scene.focus,p);
                if(ehci_trial && !ehci_file_trial && !ehci_keyboard && desktop_window_at(&s.scene,s.scene.focus)->application==DESK_APP_TEXT &&
                    (key.flags&SRV_KEY_DOWN_EVENT)) {
                    if(key.usage==0x09 && (key.modifiers&(SRV_KEY_CTRL|SRV_KEY_META))) {
                        ehci_find_open=true;
                        desk_text_buffer_select(&ehci_query,0,ehci_query.length);
                    } else if(key.usage==SRV_KEY_ESCAPE) {
                        ehci_find_open=false;
                    } else if(ehci_find_open && (desk_edit_key(&ehci_query_edit,&key)&DESK_WIDGET_CHANGED) &&
                              strcmp(ehci_query.data,wifi_lid_trial && lid_cycles==1?"Ehci-41":ehci_expected)==0) {
                        ehci_keyboard=true;
                        desk_log("ehci-desktop-ui: keyboard-checklist=matched\n");
                        if(wifi_lid_trial && lid_cycles>=1 && lid_cycles<=2) {
                            lid_keyboard_wakes|=1u<<(lid_cycles-1);
                            desk_log("bcm4331-lid-ui: keyboard_wake=%u matched=1\n",lid_cycles);
                        }
                    }
                }
            }
        }
        if(apps && s.exiting) {
            int live=0;for(unsigned n=0;n<LIFE_LAUNCH_SLOTS;n++)live|=life_state(&worker.launch[n].state)!=LIFE_IDLE;
            for(int i=0;i<session_capacity(&s);i++) live|=session_client(&s,i)->pid!=0;
            if(!live && !s.wallpaper_removal.phase) {
                if(s.session_child || s.usb_home) {
                    if(!s.exit_wait)s.exit_wait=srv_ticks();
                    int saved=s.discard_settings?1:desktop_preferences_finish(&s.preferences,srv_ticks());
                    if(saved<0 || (!saved && s.usb_home && srv_ticks()-s.exit_wait>1500)) {
                        s.save_failed=s.usb_home;
                        session_end_cancel(&s,"preferences",0);
                        strcpy(s.scene.notice,s.usb_home?"Settings not saved. Stay here or use the SrvrOS menu to retry or discard.":
                            "Session kept: preferences could not be saved. Check Settings before trying again.");
                        desk_damage_add(&s.damage,(struct desk_rect){0,0,s.damage.width,s.damage.height});
                    } else {
                        int children=0;
                        for(int i=0;i<children_capacity(&s);i++)children|=*session_children(&s,i)!=0;
                        if(saved==1 && !children && !s.capture.busy && !s.capture_pending &&
                           !s.pending_opens && capture_owner_state(&capture_worker)==CAPTURE_OWNER_IDLE &&
                           life_state(&worker.prepare.state)==LIFE_IDLE && life_state(&worker.capture.state)==LIFE_IDLE) {
                            s.end_committed=1;
                            desk_log("session-ui: phase=committed action=%s\n",session_action_name(s.end_action));
                            quit=1;break;
                        }
                        const char *notice=children?"Waiting for apps to finish. You can cancel ending the session.":
                            s.capture.busy || s.capture_pending?"Finishing screenshot save…":"Finishing saved preferences…";
                        if(strcmp(s.scene.notice,notice)) {
                            strcpy(s.scene.notice,notice);desk_damage_add(&s.damage,(struct desk_rect){0,0,s.damage.width,s.damage.height});
                        }
                    }
                } else {
                if(!s.exit_wait) s.exit_wait=srv_ticks();
                int saving=s.preferences.job.busy || (s.preferences.writable && s.preferences.dirty);
                if(!s.capture.busy && !s.capture_pending && (!saving || (uint64_t)srv_ticks()-s.exit_wait>1000)) { quit=1;break; }
                if(!s.scene.notice[0]) { strcpy(s.scene.notice,s.capture.busy?"Finishing screenshot save…":"Finishing saved preferences…");desk_damage_add(&s.damage,(struct desk_rect){0,0,s.damage.width,s.damage.height}); }
                }
            }
        }
        unsigned snap_from=s.scene.snap_preview;
        if(s.requested_edges) {
            int i=s.scene.focus;
            if(i>=0 && pointer_owned(&s,i) && (buttons&MOUSE_LEFT) && drag<0 && resize<0) {
                resize=i;resize_identity=session_client(&s,i)->identity;
                resize_edges=s.requested_edges;resize_start=resize_last=desktop_window_at(&s.scene,i)->frame;
                resize_x=s.drop.start_x;resize_y=s.drop.start_y;
                pointer_cancel(&s);
            }
            s.requested_edges=0;
        }
        int cursor_changed=0,window_moved=0;
        long poll_clock=timed?srv_monotonic_us():0;
        uint64_t poll_time=poll_clock>0?(uint64_t)poll_clock:0;
        if(timed) desktop_timing_poll(&timing,poll_time);
        struct mouse_event e;
        for (int n=0;n<32 && !s.parked && !s.park_requested && mouse_scan(&e)>0;n++) {
            if(drag<0 && s.scene.snap_preview)snap_preview(&s,0,(struct desk_rect){0});
            int previous_x=s.scene.cursor_x, previous_y=s.scene.cursor_y;
            int x=(int)mouse_position_axis(previous_x+s.gap_x,e.dx,e.flags,canvas.width);
            int y=(int)mouse_position_axis(previous_y+s.gap_y,e.dy,e.flags,canvas.height);
            /* Keep relative travel across a gap while drawing the pointer on
             * the nearest screen. Absolute reports replace the virtual point. */
            if(s.layout.views[0].w) {
                int raw_x=x,raw_y=y;
                desktop_project_point(&s.layout,&x,&y);
                s.gap_x=raw_x-x;s.gap_y=raw_y-y;
            }
            /* ABS carries a position, including zero. A stationary absolute
             * wheel report must not count as motion or insert client HOVER. */
            int motion=!(e.flags&MOUSE_CANCEL) && ((e.flags&MOUSE_ABSOLUTE)?
                (x!=previous_x || y!=previous_y):(e.dx || e.dy));
            if(ehci_trial && motion) ehci_axes|=(x!=previous_x?1u:0u)|(y!=previous_y?2u:0u);
            if(paced && motion && (x!=previous_x || y!=previous_y))cursor_changed=1;
            if(timed) {
                long now=srv_monotonic_us();
                desktop_timing_input(&timing,poll_time,now>0?(uint64_t)now:0,motion);
            }
            if (motion || e.wheel_x || e.wheel_y || e.buttons!=buttons) {
                if(!(e.flags&MOUSE_CANCEL))last_activity=loop_now;
                if(battery_work || (audio_io_attended && audio_io_pid))work_motion++;
                stop_warning=0; io_trial_input(&s.io,1);
            }
            if (io_trial_active(&s.io)) {
                if (motion) s.io.motions++;
                if (e.wheel_x || e.wheel_y) s.io.wheels++;
            }
            if(x!=previous_x || y!=previous_y) {
                cursor_damage(&s);
                s.scene.cursor_x=x;
                s.scene.cursor_y=y;
                cursor_damage(&s);
            }
            if (s.trace && !apps) desk_log("deskd: pointer x=%d y=%d buttons=%u\n",x,y,(unsigned)e.buttons);
            bool secondary=air62_taps && (e.buttons&MOUSE_RIGHT) && !(buttons&MOUSE_RIGHT) && !(e.flags&MOUSE_CANCEL);
            if(air62_taps && (e.wheel_y || secondary)) {
                desktop_scroll_feedback(&s.scene,&scroll_trial,e.wheel_y,secondary);
                desk_damage_add(&s.damage,(struct desk_rect){0,height-40,width,40});
                if(secondary) {
                    desk_log("deskd: secondary click %u\n",scroll_trial.secondary);
                    s.context_down=1;
                }
            }
            if(s.context_down) {
                if(!e.buttons || (e.flags&MOUSE_CANCEL)) { s.context_down=0;s.pointer_blocked=0; }
                buttons=s.pointer_buttons=e.buttons;continue;
            }
            if(apps && desk_popup_active(&s.scene.context)) {
                drag=resize=-1;
                if(e.wheel_y && !e.buttons) desktop_context_result(&s,desk_popup_scroll(&s.scene.context,e.wheel_y));
                else desktop_context_result(&s,desk_popup_pointer(&s.scene.context,(struct desk_widget_event){.type=e.flags&MOUSE_CANCEL?DESK_WIDGET_CANCEL:DESK_WIDGET_POINTER,.x=x,.y=y,.down=(e.buttons&MOUSE_LEFT)!=0,.pressed=(e.buttons&MOUSE_LEFT) && !(buttons&MOUSE_LEFT)}));
                buttons=s.pointer_buttons=e.buttons;continue;
            }
            if(apps && s.scene.notifications.opened) {
                drag=resize=-1;s.overlay_down=(e.buttons&MOUSE_LEFT)!=0;
                struct desk_widget_event event={.type=e.flags&MOUSE_CANCEL?DESK_WIDGET_CANCEL:DESK_WIDGET_POINTER,.x=x,.y=y,.down=s.overlay_down,.pressed=s.overlay_down && !(buttons&MOUSE_LEFT)};
                if(event.type==DESK_WIDGET_POINTER && event.pressed && !desk_widget_contains(s.scene.notifications.frame,x,y)) notifications_close(&s);
                else {
                    if(e.wheel_y && !e.buttons) notifications_action(&s,desk_ui_scroll(&s.scene.notifications.ui,x,y,0,e.wheel_y));
                    notifications_action(&s,desk_ui_pointer(&s.scene.notifications.ui,event,srv_monotonic_us()));
                }
                buttons=s.pointer_buttons=e.buttons;continue;
            }
            if(apps && notifications_toast_visible(&s) && drag<0 && resize<0 && !s.pointer_pid && !s.pointer_blocked &&
                (s.scene.notifications.toast_ui.capture>=0 || desk_widget_contains(s.scene.notifications.toast_frame,x,y))) {
                struct desk_widget_event event={.type=e.flags&MOUSE_CANCEL?DESK_WIDGET_CANCEL:DESK_WIDGET_POINTER,.x=x,.y=y,.down=(e.buttons&MOUSE_LEFT)!=0,.pressed=(e.buttons&MOUSE_LEFT) && !(buttons&MOUSE_LEFT)};
                struct desk_action action=desk_ui_pointer(&s.scene.notifications.toast_ui,event,srv_monotonic_us());
                if(action.flags) notifications_apply(&s,desktop_notice_toast_action(&s.scene.notifications,action));
                buttons=s.pointer_buttons=e.buttons;continue;
            }
            if(apps && s.scene.calendar_open) {
                drag=resize=-1;s.overlay_down=(e.buttons&MOUSE_LEFT)!=0;
                struct desk_widget_event event={.type=e.flags&MOUSE_CANCEL?DESK_WIDGET_CANCEL:DESK_WIDGET_POINTER,
                    .x=x,.y=y,.down=s.overlay_down,.pressed=s.overlay_down && !(buttons&MOUSE_LEFT)};
                if(event.type==DESK_WIDGET_POINTER && event.pressed && !desk_widget_contains(s.scene.calendar_frame,x,y)) calendar_close(&s);
                else calendar_action(&s,desk_ui_pointer(&s.scene.calendar_ui,event,srv_monotonic_us()));
                buttons=s.pointer_buttons=e.buttons;continue;
            }
            if(apps && s.scene.launcher_open) {
                drag=resize=-1;s.overlay_down=(e.buttons&MOUSE_LEFT)!=0;
                struct desk_widget_event event={.type=e.flags&MOUSE_CANCEL?DESK_WIDGET_CANCEL:DESK_WIDGET_POINTER,
                    .x=x,.y=y,.down=s.overlay_down,.pressed=s.overlay_down && !(buttons&MOUSE_LEFT)};
                if(e.wheel_y && !e.buttons) launcher_result(&s,desk_palette_scroll(&s.scene.launcher,x,y,e.wheel_y));
                launcher_result(&s,desk_palette_pointer(&s.scene.launcher,event,srv_monotonic_us()));
                /* The overlay owns this release. Do not leave the opener's
                 * right-click block latched onto the next application click. */
                if(!e.buttons) {s.pointer_blocked=0;s.context_down=0;}
                buttons=s.pointer_buttons=e.buttons;continue;
            }
            if (e.flags&MOUSE_CANCEL) {
                if(drag>=0)capture_cancels++;
                drag=resize=-1; buttons=s.pointer_buttons=e.buttons;
                cancel_input(&s,e.buttons);
                if(apps) global_menu_result(&s,desk_menu_pointer(&s.scene.menu,(struct desk_widget_event){.type=DESK_WIDGET_CANCEL}));
            }
            if(apps && drag<0 && resize<0 && !s.pointer_pid && !(e.flags&MOUSE_CANCEL) &&
               (s.scene.menu.open>=0 || !desktop_fullscreen_at(&s.scene,x,y))) {
                if(e.wheel_y)global_menu_result(&s,desk_menu_scroll(&s.scene.menu,e.wheel_y));
                struct desk_menu_result result=desk_menu_pointer(&s.scene.menu,(struct desk_widget_event){
                    .type=DESK_WIDGET_POINTER,.x=x,.y=y,.down=(e.buttons&MOUSE_LEFT)!=0,
                    .pressed=(e.buttons&MOUSE_LEFT) && !(buttons&MOUSE_LEFT)});
                if(ehci_trial && result.action==GLOBAL_EXIT) ehci_pointer_exit=1;
                global_menu_result(&s,result);
                if(result.consumed) {
                    s.pointer_blocked=(e.buttons&MOUSE_LEFT)!=0;buttons=s.pointer_buttons=e.buttons;
                    continue;
                }
            }
            if(apps && !buttons && !(e.flags&MOUSE_CANCEL) && drag<0 && resize<0 && !s.pointer_pid &&
                ((e.buttons&MOUSE_RIGHT) || ((e.buttons&MOUSE_LEFT) && (s.modifiers&SRV_KEY_CTRL)))) {
                context_at(&s,x,y,0);s.context_down=1;s.pointer_blocked=1;
                buttons=s.pointer_buttons=e.buttons;continue;
            }
            if ((e.wheel_x || e.wheel_y) && drag<0 && resize<0 && !e.buttons && !s.pointer_pid &&
                scroll_at(&s,x,y,e.wheel_x,e.wheel_y) && ehci_gesture_trial) {
                unsigned direction=e.wheel_y>0?1u:e.wheel_y<0?2u:0u;
                if(direction && !(ehci_scroll_directions&direction))
                    desk_log("ehci-gesture-ui: text-scroll direction=%s\n",direction==1?"down":"up");
                ehci_scroll_directions|=direction;
            }
            if ((e.buttons&MOUSE_LEFT) && !(buttons&MOUSE_LEFT)) {
                if(global_click(&s,x,y)) {
                    pointer_cancel(&s);s.pointer_blocked=1;buttons=s.pointer_buttons=e.buttons;
                    continue;
                }
                unsigned edge=0;int i=resize_hit(&s,x,y,&edge);
                if(i<0)i=hit(&s,x,y);
                if (i>=0) {
                    if (s.scene.focus!=i && io_trial_active(&s.io)) s.io.focus_changes++;
                    if(modal_child(&s,i)>=0) {focus(&s,i);buttons=s.pointer_buttons=e.buttons;continue;}
                    focus(&s,i); struct desk_rect w=desktop_window_at(&s.scene,i)->frame;
                    unsigned control=desktop_titlebar_hit(w,apps,x,y);
                    if (control==DESKTOP_CLOSE) request_close(&s,i);
                    else if (control==DESKTOP_MAXIMIZE) {
                        struct desktop_window *window=desktop_window_at(&s.scene,i);
                        int was_maximized=window->maximized;
                        maximize(&s,i);s.pointer_blocked=1;
                        if(ehci_trial && window->application==DESK_APP_TEXT && was_maximized!=window->maximized)
                            ehci_zoom_clicks++;
                    }
                    else if (control==DESKTOP_MINIMIZE) { minimize(&s,i);s.pointer_blocked=1; }
                    else if (edge) { resize=i;resize_identity=session_client(&s,i)->identity;
                        resize_edges=edge;resize_start=resize_last=w;resize_x=x;resize_y=y; }
                    else if (y<w.y+43 && !session_client(&s,i)->awaiting) { snap_preview(&s,0,(struct desk_rect){0});drag=i;drag_identity=session_client(&s,i)->identity; grabx=x-w.x; graby=y-w.y;
                        drag_x=x;drag_y=y;drag_last=w;drag_placed=desktop_window_at(&s.scene,i)->maximized;drag_moved=0;
                        capture_starts++;
                        ehci_drag_displaced=false;
                        drag_restore=drag_placed?desktop_window_at(&s.scene,i)->restore:w; }
                }
            }
            if(drag>=0 && !drag_capture_valid(&s,drag,drag_identity,drag_last)) { drag=-1;snap_preview(&s,0,(struct desk_rect){0});s.pointer_blocked=1; }
            if(resize>=0 && !resize_capture_valid(&s,resize,resize_identity,resize_last)) { resize=-1;s.pointer_blocked=1; }
            if (drag>=0 && session_client(&s,drag)->pid) {
                struct desktop_window *w=desktop_window_at(&s.scene,drag);
                if(!drag_moved && ((int64_t)x-drag_x>4 || (int64_t)drag_x-x>4 || (int64_t)y-drag_y>4 || (int64_t)drag_y-y>4))drag_moved=1;
                if(drag_placed && drag_moved) {
                    struct desk_rect target;
                    if(desktop_drag_restore(canvas.width,canvas.height,drag_last,drag_restore,&grabx,graby,x,y,&target) && resize_apply(&s,drag,target)) {
                        w->maximized=0;global_menu_rebuild(&s);drag_placed=0;drag_last=target;
                        if(s.trace)desk_log("deskd: drag-restored identity=%llu frame=%d,%d,%d,%d\n",(unsigned long long)drag_identity,target.x,target.y,target.w,target.h);
                    } else {drag=-1;s.pointer_blocked=1;}
                }
                if(drag>=0 && !drag_placed && drag_moved) {
                    damage_window(&s,drag);
                    if(s.scene.apps)desktop_window_drag(canvas.width,canvas.height,w->frame,(int64_t)x-grabx,(int64_t)y-graby,&w->frame);
                    else {w->frame.x=clamp(x-grabx,0,canvas.width-w->frame.w-6);w->frame.y=clamp(y-graby,44,canvas.height-w->frame.h-36);}
                    if(pro81_present && (e.buttons&MOUSE_LEFT) &&
                        (x<w->frame.x || x>=w->frame.x+w->frame.w || y<w->frame.y || y>=w->frame.y+43))
                        capture_edges++;
                    if(paced && (w->frame.x!=drag_last.x || w->frame.y!=drag_last.y))window_moved=1;
                    if(ehci_gesture_trial && (e.buttons&MOUSE_LEFT) && (w->frame.x!=drag_last.x || w->frame.y!=drag_last.y))
                        ehci_drag_displaced=true;
                    damage_window(&s,drag);drag_last=w->frame;
                }
                if(drag>=0 && s.scene.apps && drag_moved && !w->dialog) {
                    struct desk_rect view=viewport_at(&s,x,y);
                    unsigned mode=desktop_snap_trigger(view.w,view.h,x-view.x,y-view.y);struct desk_rect target={0};
                    if(mode && !desktop_place_in(view,drag_restore,mode,&target))mode=0;
                    snap_preview(&s,mode,target);
                }
            }
            if (resize>=0 && session_client(&s,resize)->pid) {
                struct desk_rect target;
                if(desktop_window_resize(canvas.width,canvas.height,resize_start,resize_edges,
                   (int64_t)x-resize_x,(int64_t)y-resize_y,&target)) {
                    if(resize_apply(&s,resize,target))resize_last=target;
                    else {resize=-1;s.pointer_blocked=1;}
                }
            }
            if (!(e.buttons&MOUSE_LEFT)) {
                if(drag>=0) {
                    capture_releases++;
                    if((bounded_apps || interactive) && drag_moved && !(e.flags&MOUSE_CANCEL))home_drops++;
                    if(air_drag && drag==0 && drag_moved && !(e.flags&MOUSE_CANCEL))air_releases++;
                    if(pro81_present) desk_log("pro81-release: drag=%u poll_us=%llu moved=%u snap=%u\n",
                        capture_starts,(unsigned long long)poll_time,(unsigned)drag_moved,s.scene.snap_preview);
                }
                if(ehci_gesture_trial && drag>=0 && ehci_drag_displaced &&
                    desktop_window_at(&s.scene,drag)->application==DESK_APP_TEXT) {
                    ehci_drags++;
                    desk_log("ehci-gesture-ui: text-drag completed=%u\n",ehci_drags);
                }
                if(drag>=0 && drag_moved && s.scene.snap_preview) snap_apply(&s,drag,s.scene.snap_preview,s.scene.snap_frame,drag_restore);
                snap_preview(&s,0,(struct desk_rect){0});
                if(drag>=0 && s.trace && window_lifetime_valid(&s,drag,drag_identity)) {
                    struct desk_rect r=desktop_window_at(&s.scene,drag)->frame;
                    desk_log("deskd: moved identity=%llu frame=%d,%d,%d,%d\n",(unsigned long long)drag_identity,r.x,r.y,r.w,r.h);
                }
                if(resize>=0 && s.trace && window_lifetime_valid(&s,resize,resize_identity)) {
                    struct desk_rect r=desktop_window_at(&s.scene,resize)->frame;
                    desk_log("deskd: resized identity=%llu edges=%u frame=%d,%d,%d,%d\n",(unsigned long long)resize_identity,resize_edges,r.x,r.y,r.w,r.h);
                }
                drag=resize=-1;
            }
            /* A stationary two-finger scroll must not insert HOVER between
             * every scroll packet: that defeats coalescing and floods clients. */
            if (drag<0 && resize<0 && !(e.flags&MOUSE_CANCEL) &&
                (motion || e.buttons!=buttons))
                pointer_at(&s,x,y,e.buttons,(e.buttons&MOUSE_LEFT) && !(buttons&MOUSE_LEFT));
            buttons=s.pointer_buttons=e.buttons;
        }
        {
            if(resize>=0 && !resize_capture_valid(&s,resize,resize_identity,resize_last)) {
                resize=-1;s.pointer_blocked=(buttons&MOUSE_LEFT)!=0;
            }
            if(drag>=0 && !drag_capture_valid(&s,drag,drag_identity,drag_last)) {drag=-1;s.pointer_blocked=(buttons&MOUSE_LEFT)!=0;}
            if(drag<0) snap_preview(&s,0,(struct desk_rect){0});
            unsigned shape=0;
            const struct desktop_bitmap *image=NULL;
            if(resize>=0 && window_lifetime_valid(&s,resize,resize_identity))shape=resize_edges;
            else if(drag<0 && !s.pointer_pid && !s.pointer_blocked && !s.context_down &&
                !desk_popup_active(&s.scene.context) && !s.scene.launcher_open && !s.scene.calendar_open &&
                !s.scene.notifications.opened && s.scene.menu.open<0 &&
                !(apps && notifications_toast_visible(&s) && desk_widget_contains(s.scene.notifications.toast_frame,s.scene.cursor_x,s.scene.cursor_y)) &&
                !(apps && desk_widget_contains(desktop_dock_frame(&s.scene,canvas.width,canvas.height),s.scene.cursor_x,s.scene.cursor_y)) &&
                s.scene.cursor_y>=44)
                (void)resize_hit(&s,s.scene.cursor_x,s.scene.cursor_y,&shape);
            uint64_t resizing=resize>=0?resize_identity:0;
            if(s.resizing_identity!=resizing) {
                for(int j=0;j<session_capacity(&s);j++) {
                    struct client *client=session_client(&s,j);
                    if(client->report_state && (client->identity==resizing || client->identity==s.resizing_identity))
                        client->state_dirty=1;
                }
                s.resizing_identity=resizing;
            }
            if(!shape && drag<0 && resize<0 && !s.pointer_blocked && !s.context_down &&
               !desk_popup_active(&s.scene.context) && !s.scene.launcher_open && !s.scene.calendar_open &&
               !s.scene.notifications.opened && s.scene.menu.open<0) {
                int cx=s.scene.cursor_x,cy=s.scene.cursor_y;
                int i=hit(&s,cx,cy);
                if(i>=0 && desk_widget_contains(desktop_body(desktop_window_at(&s.scene,i)->frame),cx,cy) &&
                   (desktop_fullscreen_at(&s.scene,cx,cy) ||
                    (cy>=44 && !desk_widget_contains(desktop_dock_frame(&s.scene,canvas.width,canvas.height),cx,cy)))) {
                    struct client *hover=session_client(&s,i);
                    shape=hover->pointer_shape;
                    if(shape==DESK_SHAPE_BITMAP) {
                        if(hover->bitmap_generation==hover->generation && hover->bitmap.pixels)
                            image=&hover->bitmap;
                        else shape=0;
                    }
                    if(shape==DESK_SHAPE_DRAG)shape=0;
                }
                int owner=s.scene.focus;
                if(owner>=0 && pointer_owned(&s,owner) && session_client(&s,owner)->pointer_shape==DESK_SHAPE_DRAG) {
                    struct client *source=session_client(&s,owner);
                    shape=(s.modifiers&SRV_KEY_SHIFT)?DESK_SHAPE_MOVE:DESK_SHAPE_COPY;
                    image=source->bitmap_generation==source->generation && source->bitmap.pixels?&source->bitmap:NULL;
                }
            }
            if(image!=s.scene.pointer_image) {
                cursor_damage(&s);
                s.scene.pointer_image=image;
                cursor_damage(&s);
            }
            cursor_shape(&s,shape);
        }
        if (io_mode) {
            const char *next=!io_started? (io_ready?"READY - press Space when you are ready to start the USB test.":"Loading both studies..."):stop_warning?
                "Checks incomplete. Continue below, or press Escape again to save an incomplete run.":
                io_trial_next_check(&s.io);
            if(!next) next="Coverage complete. Press Escape for save checks; Ubuntu will verify timing and data.";
            if(strcmp(next,s.scene.io_next)) {
                strcpy(s.scene.io_next,next);
                desk_damage_add(&s.damage,(struct desk_rect){24,canvas.height-269+12,canvas.width-48,24});
            }
            char status[160]; const char *states[]={"STARTING","RUNNING","COMPLETE","STOPPED","FAILED"};
            snprintf(status,sizeof(status),"USB %s%s | rounds %u/128 | keys %llu | moves %llu | scroll %llu | focus %llu | cancel %llu",
                (!io_started && io_ready)?"WAITING FOR SPACE":states[s.io.progress.state],s.io.stopping && !s.io.finished?" (stopping)":"",
                s.io.progress.rounds,(unsigned long long)s.io.keys,(unsigned long long)s.io.motions,
                (unsigned long long)s.io.wheels,(unsigned long long)s.io.focus_changes,(unsigned long long)s.io.cancels);
            char checks[160];
            snprintf(checks,sizeof(checks),"Scroll: %s | Tab focus twice: %s | Hold thumb + Tab: %s | active: %llu/100 | text: %llu/32",
                s.io.wheels?"OK":"WAIT",s.io.focus_changes>=2?"OK":"WAIT",s.io.cancels?"OK":"WAIT",
                (unsigned long long)s.io.active_gap.count,(unsigned long long)s.io.text_present.count);
            if(strcmp(checks,s.scene.io_check)) {
                strcpy(s.scene.io_check,checks);
                desk_damage_add(&s.damage,(struct desk_rect){24,canvas.height-269+12+24*7,canvas.width-48,24});
            }
            if (strcmp(status,s.scene.io_status)) {
                strcpy(s.scene.io_status,status);
                desk_damage_add(&s.damage,(struct desk_rect){0,canvas.height-36,canvas.width,36});
            }
        }
        if(air61_keys || wifi_ready || pro112_keys || (discharge && connected_power)) {
            /* An SMC refresh can finish between loop entry and battery_update. */
            uint64_t now=loop_now;
            if(s.battery_status.sampled_us>now) now=(uint64_t)srv_monotonic_us();
            bool stop=s.exiting || buttons || s.parked || s.park_requested;
            const struct srv_battery_status *battery=s.battery_result?NULL:&s.battery_status;
            if(discharge)
                desk_panel_tick(&panel_trial,battery,power_start,now,last_activity,
                                stop,home_idle_dim,home_panel_clock);
            else {
                bool was_dim=dim_timer.dimmed,was_early=dim_timer.early;
                desk_idle_tick(&dim_timer,battery,now,last_activity,stop,home_idle_dim,
                               pro112_keys && s.pro112_ready ? home_idle_begin : NULL,
                               pro112_keys && s.pro112_ready ? home_idle_minimum : NULL);
                if(was_early!=dim_timer.early) {
                    if(dim_timer.early)cursor_damage(&s);
                    desk_log("pro112-early: active=%u at_us=%llu input_us=%llu\n",
                        (unsigned)dim_timer.early,(unsigned long long)srv_monotonic_us(),
                        (unsigned long long)last_activity);
                }
                if(pro112_keys && was_dim!=dim_timer.dimmed) {
                    /* One completed flip lets the broker drop forcewake immediately. */
                    if(dim_timer.dimmed)cursor_damage(&s);
                    desk_log("pro112-idle: dim=%u at_us=%llu input_us=%llu\n",
                        (unsigned)dim_timer.dimmed,(unsigned long long)srv_monotonic_us(),
                        (unsigned long long)last_activity);
                }
            }
        }
        if(s.account_session && !s.exiting && !s.parked && !s.park_requested &&
           loop_now>=last_activity && loop_now-last_activity>=(uint64_t)s.idle_lock_minutes*60000000) {
            desk_log("desktop-lock: idle timeout\n");
            s.park_requested=SRV_SCOPE_DESKTOP_LOCK;
        }
        if(s.park_requested && s.display.trial) {
            s.display.abort=1;
            continue;
        }
        if(s.park_requested) {
            int operation=s.park_requested;
            s.park_requested=0;drag=resize=-1;buttons=s.pointer_buttons=0;s.modifiers=0;
            context_close(&s);desk_menu_cancel(&s.scene.menu);cancel_input(&s,0);
            if(s.scene.launcher_open)launcher_close(&s);
            if(s.scene.calendar_open)calendar_close(&s);
            if(s.scene.notifications.opened)notifications_close(&s);
            if(s.scene.focus>=0) {
                struct srv_key_event key={.abi_version=SRV_KEY_EVENT_VERSION,.struct_size=sizeof(key),.flags=SRV_KEY_CANCEL};
                struct desk_packet p=desk_packet_new(DESK_KEY);memcpy(p.text,&key,sizeof(key));queue_input(&s,s.scene.focus,p);
            }
            if(present_lease && gfx_present_end()!=0) {failed=1;break;}
            if(srv_session_scope(operation,0,NULL)==0) {
                s.parked=1;present_lease=fenced_present=0;
                desk_log("deskd: desktop parked pid=%ld\n",(long)getpid());
            } else {
                if(present_lease && gfx_present_begin()!=0) {failed=1;break;}
                last_activity=loop_now;
                strcpy(s.scene.notice,operation==SRV_SCOPE_DESKTOP_LOCK?"Could not lock the desktop.":"Could not switch users.");
                desk_damage_add(&s.damage,(struct desk_rect){0,0,canvas.width,canvas.height});
            }
        }
        /* Continuously present a small moving indicator during the
         * unattended check. Idle GUI waits would hide actual frame cadence. */
        bool connecting=home_check && wifi_check.phase==1 && wifi_check.cycles<3 && !s.exiting;
        if(connecting || s.scene.connection_frame) {
            s.scene.connection_frame=connecting?progress[wifi_check.cycles].updates+1:0;
            desk_damage_add(&s.damage,desktop_connection_track(canvas.width,canvas.height));
        }
        /* Clients and workers continue updating the private scene. The next
         * foreground turn paints it in full, without uploading while parked. */
        if(air_window) {
            /* Wait for the client's first published surface before counting
             * frames. Leave time for shutdown inside the hardware deadline. */
            struct desktop_window *w=desktop_window_at(&s.scene,0);
            uint64_t elapsed=(uint64_t)srv_monotonic_us()-air_start;
            if(failed || s.child_errors || elapsed>(air_ram?(air_long?90000000u:30000000u):air_long?20500000u:air_drag?6250000u:5500000u)) {failed=1;break;}
            if(!session_client(&s,0)->pid || !w->pixels) {
                if(frames || elapsed>1000000) {failed=1;break;}
                srv_sleep_ticks(1);
                continue;
            }
            if(w->minimized || w->frame.w>canvas.width-700 || w->frame.h>canvas.height-200) {
                failed=1;break;
            }
            if(air_drag) {
                /* Position once, then leave movement entirely to mouse_scan.
                 * Hold the first frame briefly while waiting for input. */
                if(!frames) {
                    damage_window(&s,0);
                    w->frame.x=380;
                    w->frame.y=144;
                    damage_window(&s,0);
                    s.scene.cursor_x=680;
                    s.scene.cursor_y=162;
                } else if(!s.damage.count && !air_moves && !buttons &&
                          (uint64_t)srv_monotonic_us()-air_visible<(air_ram?5000000u:2600000u)) {
                    desktop_timing_end(&timing,poll_time,0,0,0);
                    srv_sleep_ticks(1);
                    continue;
                }
                if(window_moved)air_moves++;
                /* Leave the release confirmation still for half a second.
                 * Exercise real window damage through periodic saves without
                 * manufacturing input events or counting them as drag moves. */
                if(air_long && air_release_frame && frames>=air_release_frame+30 &&
                   drag<0 && !buttons && !window_moved) {
                    damage_window(&s,0);
                    if(w->frame.x>=canvas.width-w->frame.w-12)air_step=-6;
                    if(w->frame.x<=12)air_step=6;
                    w->frame.x+=air_step;
                    damage_window(&s,0);
                    air_auto++;
                }
                /* Cue from actual displacement, independent of the initial wait.
                 * Only the normal mouse release path can confirm the drop. */
                if(air_releases && !air_release_frame) {
                    air_release_frame=frames+1;
                    strcpy(w->title,"Released - hands off");
                    damage_window(&s,0);
                } else if(!air_releases && air_moves>=8 && !air_prompt_frame) {
                    air_prompt_frame=frames+1;
                    strcpy(w->title,"Release now");
                    damage_window(&s,0);
                }
                cursor_damage(&s);
            } else {
                cursor_damage(&s);
                damage_window(&s,0);
                int x=48+7*(frames<=90?frames:180-frames);
                if(frames && x!=w->frame.x) {window_moved=1;air_moves++;}
                w->frame.x=x;
                w->frame.y=144;
                damage_window(&s,0);
                s.scene.cursor_x=x+128;
                s.scene.cursor_y=w->frame.y+18;
                cursor_damage(&s);
            }
        } else if(air_sweep) {
            cursor_damage(&s);
            s.scene.cursor_x=48+14*(frames<=90?frames:180-frames);
            s.scene.cursor_y=height/2;
            cursor_damage(&s);
        }
        if(s.parked)s.damage.count=0;
        loop_trace_stamp(&loop_trace,LOOP_RENDER);
        struct loop_render_record *render=loop_trace.active?&loop_trace.current.render:NULL;
        int render_scheduler=0;
        if(render) {
            render_record_begin(render,(uint64_t)srv_monotonic_us());
            render->damage=s.damage.count;render->scale=scale;
            render->capture_id=s.capture.next_id;render->capture_busy=s.capture.busy;
            render_scheduler=srv_sched_trace(SRV_SCHED_TRACE_BEGIN,&render->scheduler)==0;
            if(!render_scheduler)render->valid=0;
        }
        if(measuring && s.damage.count) {
            if(srv_sched_trace(SRV_SCHED_TRACE_END,&between) || between.invalid) {
                failed=1;
                break;
            }
            measuring=false;
            gap.span=between.end_us-between.start_us;
            gap.blocked=between.blocked_us;
            gap.ready=between.ready_us;
            gap.dispatches=between.dispatches;
        }
        long render_start=(io_mode || timed) && s.damage.count?srv_monotonic_us():0;
        /* No scene mutation/dispatch during this frame. Sort once, then borrow
         * the registry scratch order for all damage rectangles. */
        int inline_order[DESKD_WINDOWS];int *frame_order=s.scene.order?s.scene.order:inline_order;
        if(s.damage.count) desktop_stack(&s.scene,frame_order);
        unsigned output_scale=session_output_scale(&s);
        s.scene.wallpaper_output_scale=output_scale;
        uint64_t upload=0;
        struct present_frame frame={&canvas,&s.scene,frame_order,output_scale,info.width,info.height,render,s.display.fractional_band,paced && window_moved ? &upload : NULL,retina_broker && window_moved,0,{0}};
        const struct desktop_present_ops present_ops={compose_frame_rect,upload_frame_rect};
        if(scan_home && !fenced_present && !desk_scale_fractional(output_scale) && s.damage.count) {
            /* Freeze the same damage list through composition and all retries.
             * A refused declaration leaves the ordinary blit path intact. */
            unsigned count=0;
            for(unsigned i=0;i<s.damage.count;i++) {
                struct desk_rect p=desktop_output_rect(s.damage.rects[i],output_scale,info.width,info.height);
                if(p.w && p.h)count++;
            }
            if(launch_begin(&frame.wait,count))scan_home=false;
        }
        if(render)render_record_mark(render,1,(uint64_t)srv_monotonic_us());
        uint64_t before_bytes=bytes;
#ifdef SRVROS_PRO121_AUTO
        if(gpu_cycle && !pairs.initial && !fenced_present && s.damage.count) {
            pairs.initial=srv_monotonic_us();
            srv_yield();
            pairs.returned=srv_monotonic_us();
        }
#endif
        if(desktop_present(&s.damage,output_scale,info.width,info.height,&present_ops,&frame,&bytes)) failed=1;
        if(render)render_record_mark(render,2,(uint64_t)srv_monotonic_us());
        uint64_t submit=upload ? (uint64_t)srv_monotonic_us() : 0;
        struct srv_sched_trace submit_trace;
        int measuring=drags.extended && !render && submit && !failed && s.damage.count &&
            fenced_present && !srv_sched_trace(SRV_SCHED_TRACE_BEGIN,&submit_trace);
        if(!failed && s.damage.count && fenced_present && gfx_present()!=0) {
            ui_puts("deskd: gfx-present frame failed\n");failed=1;
        }
        if(measuring && srv_sched_trace(SRV_SCHED_TRACE_END,&submit_trace))measuring=0;
        if(paced && !failed && fenced_present && s.damage.count) {
            if(air62_present) {
                air62_last_frame=(uint64_t)srv_monotonic_us();
                if(!air62_sustained && air62_last_frame-air62_start>=60000000) {
                    air62_sustained=true;
                    desk_log("air62-home: sustained frame after 60s\n");
                }
            }
            cursor_frames+=cursor_changed;
            drag_frames+=window_moved;
        }
        if(render)render_record_mark(render,3,(uint64_t)srv_monotonic_us());
        if(timed) {
            long end=s.damage.count?srv_monotonic_us():0;
            if(connecting && !failed) {
                struct connect_progress *c=&progress[wifi_check.cycles];
                if(!desktop_motion_progress(home_fb_check,fenced_present,before_bytes,bytes,c->presented,end))failed=1;
                else {
                    uint64_t gap=(uint64_t)end-c->presented;
                    if(gap>c->peak_gap) {
                        c->peak_gap=gap;
                        c->peak_at=c->presented-c->start;
                    }
                    if(gap>50000)++c->slow;
                    ++c->updates;
                    c->presented=(uint64_t)end;
                }
            }
            if(paced) {
                uint64_t moved=!failed && window_moved && end>0 ? (uint64_t)end : 0;
                if(pro_apps && moved && s.damage.count && retina_moves<RETINA_LIMIT) {
                    retina_reused+=frame.reused;
                    retina_drag[retina_moves++]=(struct retina_drag_sample){
                        gap,frames+1,(uint64_t)render_start-poll_time,upload-(uint64_t)render_start,
                        submit-upload,moved-submit,(bytes-before_bytes+1023)/1024};
                }
                desktop_timing_drag(&timing,moved);
                uint64_t before=drags.stalls;
                /* Sample the status bar cache, without a new syscall per frame. */
                drags.wifi_flags=s.wifi_flags;
                desktop_trace_drag(&drags,!failed && s.damage.count && fenced_present,drag>=0,
                    poll_time,render_start>0?(uint64_t)render_start:0,upload,submit,moved,snap_from,s.scene.snap_preview);
                if(drags.extended && before<stall_limit && drags.stalls>before) {
                    drag_waits[before]=drag_wait_sample(measuring?&submit_trace:NULL,submit,moved);
                    drag_polls[before]=poll_gap;
                }
                if(drags.extended) {
                    if(moved || !drags.last_move)poll_gap=(struct drag_poll_gap){0};
                    else drag_poll_loop(&poll_gap,timing.events,!!end);
                }
            }
            desktop_timing_end(&timing,poll_time,render_start>0?(uint64_t)render_start:0,end>0?(uint64_t)end:0,!failed && s.damage.count);
        }
        if (!failed && s.damage.count) for (int i=0;i<session_capacity(&s);i++)
            io_trial_text_present(&s.io,session_client(&s,i)->pid,session_client(&s,i)->present_input);
        io_trial_loop_end(&s.io,render_start>0?(uint64_t)render_start:0);
        int painted=s.damage.count!=0;
        if (painted && !frames && (usb_home || temporary_home))
            desk_log("air62-home: first-frame boot_us=%llu\n",(unsigned long long)srv_monotonic_us());
        if (painted) frames++;
        if (painted && !failed && pro112_keys && (dim_timer.early || dim_timer.dimmed))
            heartbeat=(uint64_t)srv_monotonic_us();
        if(gpu_cycle && painted && !failed && !cycle_ready) {
            struct desktop_window *w=desktop_window_at(&s.scene,0);
            if(w && w->pixels && w->application==DESK_APP_HELP) {
                cycle_ready=(uint64_t)srv_monotonic_us();
                desk_log("pro121-cycle: Help rendered, waiting 15 seconds\n");
            }
        }
        if(pro_apps && painted && !failed && !quit) {
            gap=(struct retina_gap){0};
            measuring=srv_sched_trace(SRV_SCHED_TRACE_BEGIN,&between)==0;
            if(!measuring){failed=1;break;}
        }
        if(interactive && painted && !failed) {
            if(window_moved) {home_moves++;retina_reused+=frame.reused;}
            if(!home_ready) {
                struct desktop_window *w=desktop_window_at(&s.scene,0);
                if(w && w->pixels && w->application==DESK_APP_TEXT) {
                    home_ready=true;
                    /* Arm the one-time Wi-Fi prompt after Text owns its window. */
                    if(retina_home && !s.exiting) {
                        s.retina_wifi=s.retina_wifi_prompt=true;
                    }
                    desk_log("\npro112-desktop-ready: text=%llu x=%d y=%d\n",
                        (unsigned long long)session_client(&s,0)->pid,w->frame.x,w->frame.y);
                }
            }
            if(s.scene.focus>=0) {
                if(pair_focus>=0 && pair_focus!=s.scene.focus)switches++;
                pair_focus=s.scene.focus;
            }
        }
        if(bounded_apps && painted && !failed) {
            if(window_moved)home_moves++;
            struct desktop_window *w=desktop_window_at(&s.scene,0);
            if(!home_ready && w && w->pixels && w->application==(pro_apps?DESK_APP_HELP:DESK_APP_TEXT)) {
                home_ready=true;
                if(pro_apps) spawn_app(&s,DESK_APP_TEXT,"/fat/share/help/retina.txt");
                else desk_log("air61-home-ready: x=%d y=%d width=%d height=%d\n",w->frame.x,w->frame.y,w->frame.w,w->frame.h);
            }
            if(pro_apps && home_ready && w && w->pixels && w->application==DESK_APP_HELP) {
                struct desktop_window *h=desktop_window_at(&s.scene,1);
                if(h && h->pixels && h->application==DESK_APP_TEXT) {
                    /* Keep the readiness line out of Text's asynchronous file-open burst. */
                    uint64_t now=(uint64_t)srv_monotonic_us();
                    if(!pair_since)pair_since=now;
                    if(!pair_ready && now-pair_since>=500000) {
                        pair_ready=true;
                        desk_log("pro112-apps-ready: help=%llu text=%llu x=%d y=%d\n",
                            (unsigned long long)session_client(&s,0)->pid,(unsigned long long)session_client(&s,1)->pid,
                            h->frame.x,h->frame.y);
                    }
                    if(s.scene.focus==0 || s.scene.focus==1) {
                        if(pair_focus>=0 && pair_focus!=s.scene.focus)switches++;
                        pair_focus=s.scene.focus;
                    }
                }
            }
        }
        if(air_long && air_auto && painted && !failed) {
            uint64_t now=(uint64_t)srv_monotonic_us();
            if(!air_first)air_first=now;
            if(air_last && now-air_last>25000)air_slow++;
            if(air_last && now-air_last>air_gap){air_gap=now-air_last;air_gap_end=now;}
            air_last=now;
        }
        if(air_drag && frames==1 && painted && !failed) {
            air_visible=(uint64_t)srv_monotonic_us();
            srv_puts("air61-drag-ready: click, drag left and right, then release\n");
        }
        /* RAM publication has no hardware latch wait. Allow the VM's
         * separate button-up event to arrive before the frame limit. */
        if(air_drag && air_ram && painted && !failed && frames<air_limit)srv_sleep_ticks(1);
        if(air_sweep && (!painted || failed || frames==air_limit)) {
            if(!painted)failed=1;
            break;
        }
        if(painted && resume_frame && !failed) {
            desk_log("deskd: desktop resumed pid=%ld\n",(long)getpid());
            resume_frame=false;
        }
        bool lid_trial_due=ehci_lid_trial && (!ehci_lid_resumed || regular_lid_trial) && s.scene.focus>=0;
        if (((ordinary_lid_poll && !s.account_session && (!pro112_keys || s.pro112_ready)) || lid_trial_due) && !failed && !quit && !s.exiting &&
            frames && loop_now >= ehci_lid_next) {
            ehci_lid_next = loop_now + 250000;
            if(wifi_lid_trial && !wifi_lid_link_ready) {
                struct srv_wifi_snapshot wifi;
                if(srv_wifi_snapshot(0,&wifi)==SRV_WIFI_OK && (wifi.flags&SRV_WIFI_CONNECTED)) {
                    wifi_lid_link_ready=true;
                    desk_log("bcm4331-lid-ui: wifi_ready=1 lid_cycles=%u\n",lid_cycles);
                    strcpy(s.scene.notice,lid_cycles==0?"Wi-Fi ready. Close the lid for 25 seconds.":
                        lid_cycles==1?"Wi-Fi restored. Finish Ehci-41, then close the lid for 25 seconds.":
                        "Wi-Fi restored. Finish Ehci-42 and the pointer checks, then return to console.");
                    desk_damage_add(&s.damage,(struct desk_rect){0,0,canvas.width,canvas.height});
                    continue;
                }
            }
            long result = srv_syscall0(SYS_PRO81_LID_TRIAL);
            if(wifi_ready && result>0) {
                /* Releases during connected idle were discarded. Drop
                 * capture and old modifiers before accepting new input. */
                last_activity=(uint64_t)srv_monotonic_us();
                ehci_lid_next=last_activity+250000;
                drag=resize=-1;
                buttons=s.pointer_buttons=s.modifiers=s.overlay_down=s.context_down=0;
                cancel_input(&s,0);
                snap_preview(&s,0,(struct desk_rect){0});
                global_menu_result(&s,desk_menu_pointer(&s.scene.menu,(struct desk_widget_event){.type=DESK_WIDGET_CANCEL}));
            }
            if (result < 0) {
                if(ehci_lid_trial) {failed=1;quit=1;}
                if(pro112_keys) {
                    strcpy(s.scene.notice,"Lid sleep unavailable. Return to console to save the logs.");
                    desk_damage_add(&s.damage,(struct desk_rect){0,0,canvas.width,canvas.height});
                }
                ordinary_lid_poll=false;
                if(wifi_ready) {
                    strcpy(s.scene.notice,"Lid sensor unavailable. Home will stay awake when the lid closes.");
                    desk_damage_add(&s.damage,(struct desk_rect){0,0,canvas.width,canvas.height});
                }
            } else if (result == 2) {
                strcpy(s.scene.notice,wifi_ready?
                    "Sleep interrupted. Check the lights and leave the lid open before trying again.":
                    wifi_lid_trial && !wifi_lid_link_ready?
                    "Sleep deferred. Reopen the lid and wait for Wi-Fi before closing it again.":
                    "Sleep deferred. Close any workspace files, then reopen and close the lid.");
                desk_damage_add(&s.damage,(struct desk_rect){0,0,canvas.width,canvas.height});
                continue;
            } else if (result == 1) {
                lid_cycles++;
                if(wifi_ready) {
                    struct srv_wifi_snapshot wifi;
                    bool online=srv_wifi_snapshot(0,&wifi)==SRV_WIFI_OK && (wifi.flags&SRV_WIFI_CONNECTED);
                    desk_log("deskd: Home awake cycle=%u connected=%u\n",lid_cycles,(unsigned)online);
                    if(sleep_guide)strcpy(s.scene.notice,!online?"Awake. Check Wi-Fi in the top bar.":
                        lid_cycles==1?"Awake 1 of 2. Check both lights and the trackpad before closing again.":
                        "Awake. Check Wi-Fi and try Test sound before returning to console.");
                    resume_frame=true;
                }
                if(ordinary_lid_poll) {
                    if(pro112_keys) {
                        last_activity=heartbeat=(uint64_t)srv_monotonic_us();
                        /* The panel woke at its selected brightness. Do not
                         * carry the old idle or discharge window over sleep. */
                        dim_timer.early=dim_timer.early_refused=dim_timer.dimmed=false;
                        dim_timer.since=dim_timer.retry=0;
                        s.runtime=(struct desk_runtime){0};
                        ehci_lid_next=heartbeat+250000;
                        if(!s.gateway_pid) {
                            s.gateway_started=s.gateway_passed=false;
                            s.gateway_notice_until=0;
                        }
                        snprintf(s.scene.notice,sizeof(s.scene.notice),"Awake after lid sleep %u",lid_cycles);
                        desk_log("pro112-awake: cycle=%u pid=%ld frames=%llu\n",lid_cycles,(long)getpid(),
                            (unsigned long long)frames);
                    }
                    desk_damage_add(&s.damage,(struct desk_rect){0,0,canvas.width,canvas.height});
                    continue;
                }
                ehci_lid_resumed=true;
                ehci_deadline=(uint64_t)srv_monotonic_us()+90000000;
                ehci_axes=ehci_zoom_clicks=ehci_pointer_exit=0;
                desk_text_buffer_set(&ehci_query,"",0);
                ehci_find_open=ehci_keyboard=false;
                if(wifi_lid_trial) {
                    wifi_lid_link_ready=false;
                    strcpy(s.scene.notice,lid_cycles==1?"Awake. Test Find with Ehci-41 and let Wi-Fi reconnect.":
                        "Awake. Test Find with Ehci-42 and let Wi-Fi reconnect.");
                } else if(regular_lid_trial)
                    strcpy(s.scene.notice,lid_cycles==1?"Awake 1 of 2. Follow Text, then close the lid again for 25 seconds.":
                        "Awake 2 of 2. Press Ctrl+F, type Ehci-42, then press Escape.");
                else strcpy(s.scene.notice,"Awake. Follow the checklist. In Find, type EhciX, erase X, then type -42.");
                desk_damage_add(&s.damage,(struct desk_rect){0,0,canvas.width,canvas.height});
                desk_log("ehci-desktop-lid-ui: same_session=1\n");
                continue;
            }
        }
        if(coexist && !failed && s.damage.count && session_client(&s,0)->present_input==coexist_sent) {
            if(control_files && coexist_sent!=coexist_ack && !(coexist_sent%12))
                desk_log("desktop-coexist: file-checkpoint serial=%llu elapsed_us=%llu\n",
                    (unsigned long long)coexist_sent,(unsigned long long)((uint64_t)srv_monotonic_us()-(coexist_next-700000)));
            coexist_ack=coexist_sent;
        }
        if(coexist_text && !failed && s.damage.count && coexist_keys && session_client(&s,0)->present_input==1000+coexist_keys)
            coexist_key_ack=coexist_keys;
        if(coexist_text && !coexist_script_done && coexist_ack==60) {
            coexist_script_done=1;ui_puts("desktop-text: script presented; keyboard ready\n");
        }
        s.damage.count=0;
        if(render) {
            if(render_scheduler && srv_sched_trace(SRV_SCHED_TRACE_END,&render->scheduler))render->valid=0;
            render_record_mark(render,4,(uint64_t)srv_monotonic_us());
            if(!render_record_complete(render) || render->scheduler.invalid) {render->valid=0;loop_trace.invalid++;}
        }
        loop_trace_stamp(&loop_trace,LOOP_POST);
        struct loop_capture_record *capture=loop_trace.active?&loop_trace.current.capture:NULL;
        int capture_scheduler=0;
        if(capture) {
            capture->begin=(uint64_t)srv_monotonic_us();capture->valid=1;
            capture->id_before=s.capture.next_id;capture->busy_before=s.capture.busy;capture->pending_before=s.capture_pending;
            capture_scheduler=srv_sched_trace(SRV_SCHED_TRACE_BEGIN,&capture->scheduler)==0;
            if(!capture_scheduler)capture->valid=0;
        }
        if(apps && !failed) capture_tick_scaled(&s,&canvas);
        if(retina_screenshot && !failed) {
            if(s.capture_finished) { failed=!s.capture_success;quit=1; }
            else if((uint64_t)srv_ticks()-start>=9000) failed=1;
            else if(!retina_capture_requested && painted) {
                capture_request(&s);retina_capture_requested=1;
            }
        }
        if(capture) {
            if(capture_scheduler && srv_sched_trace(SRV_SCHED_TRACE_END,&capture->scheduler))capture->valid=0;
            capture->end=(uint64_t)srv_monotonic_us();
            capture->id_after=s.capture.next_id;capture->busy_after=s.capture.busy;capture->pending_after=s.capture_pending;
            if(!capture->valid || !capture->begin || capture->end<capture->begin || capture->end>=INT64_MAX || capture->scheduler.invalid) {capture->valid=0;loop_trace.invalid++;}
        }
        if(coexist && coexist_begin && !failed && (uint64_t)srv_monotonic_us()-coexist_begin>=60000000 && coexist_sent==coexist_ack &&
           (!control_files || coexist_ack==60 || (uint64_t)srv_monotonic_us()-coexist_begin>=coexist_limit)) {
            coexist_complete=coexist_ack>=55 && frames-coexist_frames>=55 &&
                (!coexist_text || (coexist_ack==60 && coexist_keys==coexist_key_ack));
            if(!coexist_complete) failed=1;
            quit=1;
        }
        if(capacity_capture && !failed) {
            uint64_t now=(uint64_t)srv_monotonic_us();
            unsigned live=0,ready=0;
            for(int i=0;i<session_capacity(&s);i++)if(session_client(&s,i)->pid) {
                live++;
                if(desktop_window_at(&s.scene,i)->pixels && !session_client(&s,i)->configure)ready++;
            }
            if(now-capacity_begin>=180000000 || s.child_errors || s.launch_notice_serial ||
               (capacity_phase!=3 && s.child_reaped)) {
                desk_log("desktop-capacity: failed phase=%u launched=%u live=%u ready=%u reaped=%u errors=%u\n",
                    capacity_phase,capacity_launched,live,ready,s.child_reaped,s.child_errors);
                failed=1;
            } else if(!capacity_phase && live==capacity_launched && ready==live) {
                if(capacity_launched<24) {
                    static const unsigned roles[]={DESK_APP_TEXT,DESK_APP_FILES,DESK_APP_CALCULATOR,
                        DESK_APP_CLOCK,DESK_APP_HELP,DESK_APP_PREVIEW,DESK_APP_SKETCH};
                    int slot=child_slot(&s);
                    spawn_app(&s,capacity_launched==23?DESK_APP_TEXT:roles[capacity_launched%7],capacity_launched==23?"--capacity-files":"");
                    if(capacity_launched==23)capacity_child_slot=slot;
                    capacity_launched++;
                } else {
                    /* spawn_app queues work; read the reserved slot only
                     * after every launched child has published a ready frame. */
                    if(capacity_child_slot<0 || !(capacity_pid=*session_children(&s,capacity_child_slot)))failed=1;
                    else {
                        capacity_phase=4;capacity_due=now;
                        desk_log("desktop-capacity: rendered=24 processes=24; editing documents\n");
                    }
                }
            } else if(capacity_phase==4) {
                int target=-1;
                if(capacity_pid)for(int i=0;i<session_capacity(&s);i++)if(session_client(&s,i)->pid==capacity_pid)target=i;
                if(target<0 || live!=24 || ready!=24)failed=1;
                else if(session_client(&s,target)->present_input==capacity_sent && now>=capacity_due) {
                    if(capacity_sent==60) {
                        capacity_phase=1;capacity_due=now+5000000;
                        desk_log("desktop-capacity: document-inputs=60 acknowledged=yes\n");
                    } else {
                        focus(&s,target);
                        struct desk_packet p=desk_packet_new(DESK_KEY);p.input_serial=capacity_sent+1;
                        struct srv_key_event key=capture_key(capacity_sent);memcpy(p.text,&key,sizeof(key));
                        queue_input(&s,target,p);capacity_sent++;capacity_due=now+50000;
                    }
                }
            } else if(capacity_phase==1 && now>=capacity_due) {
                if(live!=24 || ready!=24)failed=1;
                else {capacity_phase=2;capacity_shot=s.capture_finished;capture_request(&s);}
            } else if(capacity_phase==2 && s.capture_finished>capacity_shot) {
                if(!s.capture_success)failed=1;
                else {capacity_phase=3;global_menu_action(&s,GLOBAL_EXIT);}
            }
        }
        if(capacity_capture) {
            char progress[sizeof(s.scene.notice)];
            snprintf(progress,sizeof(progress),"Automatic test: %u/24 apps; edits %u/60. %s",capacity_launched,capacity_sent,
                capacity_phase==3?"Closing; returning to Ubuntu.":capacity_phase==1 || capacity_phase==2?"Saving evidence.":"No input needed.");
            if(strcmp(progress,s.scene.notice)) {
                strcpy(s.scene.notice,progress);
                desk_damage_add(&s.damage,(struct desk_rect){0,canvas.height-112,canvas.width,36});
            }
        }
        if(battery_work && !failed) {
            uint64_t now=(uint64_t)srv_monotonic_us();
            if(!work_phase && now-work_begin>=240000000) {
                work_phase=1;strcpy(s.scene.notice,"One minute left: SAVE your new file and reopen it. Wait here for the final prompt.");
                desk_damage_add(&s.damage,(struct desk_rect){0,0,width,height});
            }
            if(work_phase==1 && now-work_begin>=300000000 && !s.exiting) {
                strcpy(s.scene.notice,"Five minutes complete: saving screenshot. Please wait for the exit prompt.");
                desk_damage_add(&s.damage,(struct desk_rect){0,0,width,height});
                work_phase=2;work_shot=s.capture_finished;work_due=now+30000000;capture_request(&s);
            } else if(work_phase==2) {
                if(s.capture_finished>work_shot) {
                    if(!s.capture_success)failed=1;
                    else {
                        work_phase=3;desk_log("desktop-work: ready-to-exit screenshot=yes\n");
                        strcpy(s.scene.notice,"Complete: SAVE all work; SrvrOS > Return to console within two minutes.");
                        desk_damage_add(&s.damage,(struct desk_rect){0,0,width,height});
                    }
                } else if(now>=work_due)failed=1;
            }
        }
        if((battery_guided || (ehci_battery_trial && !s.exiting)) && !failed) {
            uint64_t now=(uint64_t)srv_monotonic_us();
            if(battery_saving) {
                if(s.capture_finished>battery_shot_serial) {
                    if(!s.capture_success)failed=1;
                    else {
                        desk_log("desktop-ac: screenshot phase=%u saved=yes\n",battery_trial.phase);
                        desk_battery_trial_advance(&battery_trial,now);battery_saving=0;
                        if(battery_trial.phase==3)quit=1;
                        else {
                            strcpy(s.scene.notice,battery_trial.phase==1?
                                "2/3 Unplug AC now. Wait for battery readings and a saved screenshot. Keep USB connected.":
                                "3/3 Reconnect AC now. Wait for AC readings; the test will save and return to Ubuntu.");
                            desk_log("desktop-ac: prompt phase=%u\n",battery_trial.phase);
                            desk_damage_add(&s.damage,(struct desk_rect){0,0,width,height});
                        }
                    }
                } else if(now>=battery_shot_due)failed=1;
            } else {
                int ready=desk_battery_trial_step(&battery_trial,s.battery_result?NULL:&s.battery_status,now);
                int unavailable=ehci_battery_trial && now-battery_trial.began>=5000000u &&
                    (s.battery_status.state==SRV_BATTERY_UNAVAILABLE || s.battery_status.state==SRV_BATTERY_FAULTED);
                if(ready<0 || unavailable) {
                    desk_log("desktop-ac: %s phase=%u\n",unavailable?"provider-unavailable":"timeout-or-invalid",battery_trial.phase);
                    failed=1;
                    if(ehci_battery_trial)global_menu_action(&s,GLOBAL_EXIT);
                }
                else if(ready) {
                    const struct srv_battery_status *v=&s.battery_status;
                    desk_log("desktop-ac: accepted=%u stable=3 epoch=%llu first_gen=%llu last_gen=%llu ac=%u soc=%u current_ua=%lld voltage_uv=%llu remaining=%llu full=%llu unit=%u ac_us=%llu sampled_us=%llu age_us=%llu label=%s\n",
                        battery_trial.phase,(unsigned long long)v->epoch,(unsigned long long)battery_trial.first_generation,
                        (unsigned long long)v->generation,!!(v->flags&SRV_BATTERY_AC_PRESENT),v->soc,
                        (long long)v->current_ua,(unsigned long long)v->voltage_uv,(unsigned long long)v->remaining_capacity,
                        (unsigned long long)v->full_capacity,v->capacity_unit,(unsigned long long)v->ac_sampled_us,
                        (unsigned long long)v->sampled_us,(unsigned long long)v->age_us,s.scene.battery);
                    if(ehci_battery_trial) {
                        desk_battery_trial_advance(&battery_trial,now);
                        if(battery_trial.phase==3)global_menu_action(&s,GLOBAL_EXIT);
                        else {
                            strcpy(s.scene.notice,battery_trial.phase==1?
                                "2/3 Unplug the charger now. Leave USB connected and wait for the reconnect prompt.":
                                "3/3 Reconnect the charger now. Wait for the reports and automatic reboot.");
                            desk_log("desktop-ac: prompt phase=%u\n",battery_trial.phase);
                        }
                    } else {
                        strcpy(s.scene.notice,battery_trial.phase==1?"Battery confirmed. Saving screenshot; keep AC unplugged until the next instruction.":
                            "AC confirmed. Saving screenshot; keep AC connected until the next instruction.");
                        battery_saving=1;battery_shot_serial=s.capture_finished;battery_shot_due=now+30000000;
                        capture_request(&s);
                    }
                    desk_damage_add(&s.damage,(struct desk_rect){0,0,width,height});
                }
            }
        }
        if(ehci_ethernet_trial && !s.exiting && loop_now>=ethernet_next) {
            struct srv_net_status_info network;
            ethernet_next=loop_now+150000u;
            if(srv_net_status_info(&network)==0 && network.abi_version==SRV_NET_ABI_VERSION &&
               network.struct_size>=sizeof(network)) {
                bool known=(network.link_flags&SRV_NET_LINK_KNOWN)!=0;
                bool up=(network.link_flags&SRV_NET_LINK_UP)!=0;
                bool ready=known && up && network.link_speed_mbps==1000 && network.worker_started &&
                    network.dhcp_configured && network.local_ip && network.router_ip;
                bool down=known && !up && (network.worker_started!=0)==wired_trial && !network.dhcp_configured &&
                    !network.local_ip && !network.router_ip;
                bool advance=false;
                if(wired_trial && ethernet_phase<ethernet_goal) {
                    bool expect_down=wired_disconnected && ethernet_phase%2==0;
                    bool matches=expect_down?down:ready;
                    if(!matches) ethernet_stable_since=0;
                    else if(!ethernet_stable_since) ethernet_stable_since=loop_now;
                    else advance=loop_now-ethernet_stable_since>=(expect_down?4000000u:20000000u);
                } else if(!wired_trial) {
                    advance=(ethernet_phase==0 && ready) || (ethernet_phase==1 && down) ||
                        (ethernet_phase==2 && ready);
                }
                if(advance) {
                    ethernet_phase++;
                    ethernet_stable_since=0;
                    desk_log("ehci-desktop-ethernet-ui: phase=%u link=%u dhcp=%u worker=%u\n",
                        ethernet_phase,(unsigned)up,(unsigned)network.dhcp_configured,(unsigned)network.worker_started);
                    if(ethernet_phase==ethernet_goal)ethernet_return=loop_now+2000000u;
                } else if(!network.adapter_count && loop_now-ethernet_start>=6000000u) {
                    desk_log("ehci-desktop-ethernet-ui: provider unavailable\n");
                    failed=1;
                    global_menu_action(&s,GLOBAL_EXIT);
                }
            }
            const char *prompt=wired_disconnected?wired_cycle_prompts[ethernet_phase]:
                wired_connected?(ethernet_phase?"Traffic check complete. Saving both reports and returning to Ubuntu.":
                    "Leave Ethernet and USB connected. Checking DHCP and sustained gateway traffic."):
                ethernet_prompts[ethernet_phase];
            if(wired_trial && ethernet_stable_since && (wired_connected || ethernet_phase%2!=0))
                prompt="Ethernet connected. Checking sustained traffic. Leave the cable connected.";
            if(!s.exiting && strcmp(s.scene.notice,prompt)) {
                strcpy(s.scene.notice,prompt);
                desk_damage_add(&s.damage,(struct desk_rect){0,0,width,height});
            }
            if(ethernet_return && loop_now>=ethernet_return)global_menu_action(&s,GLOBAL_EXIT);
        }
        if(idle_capture && !failed) {
            uint64_t now=srv_ticks();
            if(idle_phase && !session_client(&s,0)->generation) failed=1;
            if(!idle_phase && now-start>=500) {
                if(!session_client(&s,0)->generation) { if(now-start>=3000) failed=1; }
                else if(srv_scheduler_status(&idle_before) || idle_before.version!=SRV_SCHEDULER_VERSION) failed=1;
                else {
                    idle_phase=1;idle_deadline=now+(battery_idle?18000:6000);idle_frames=frames;idle_bytes=bytes;
                    desk_log("desktop-idle: measuring %u seconds with Text open; no user input required\n",battery_idle?180:60);
                }
            } else if(idle_phase==1 && now>=idle_deadline) {
                struct srv_scheduler_status after={0};
                if(srv_scheduler_status(&after) || after.version!=SRV_SCHEDULER_VERSION ||
                   after.monotonic_us<idle_before.monotonic_us+(battery_idle?179000000:59000000) ||
                   after.sampled_ticks<=idle_before.sampled_ticks || after.idle_ticks<idle_before.idle_ticks ||
                   after.idle_ticks-idle_before.idle_ticks>after.sampled_ticks-idle_before.sampled_ticks ||
                   after.switches<idle_before.switches || after.preemptions<idle_before.preemptions) failed=1;
                else {
                    desk_log("desktop-idle: elapsed_us=%llu sampled_ticks=%llu idle_ticks=%llu switches=%llu preemptions=%llu frames=%llu fb_bytes=%llu measured=yes\n",
                        (unsigned long long)(after.monotonic_us-idle_before.monotonic_us),
                        (unsigned long long)(after.sampled_ticks-idle_before.sampled_ticks),
                        (unsigned long long)(after.idle_ticks-idle_before.idle_ticks),
                        (unsigned long long)(after.switches-idle_before.switches),
                        (unsigned long long)(after.preemptions-idle_before.preemptions),
                        (unsigned long long)(frames-idle_frames),(unsigned long long)(bytes-idle_bytes));
                    desk_log("desktop-idle-window: start_us=%llu end_us=%llu\n",
                        (unsigned long long)idle_before.monotonic_us,(unsigned long long)after.monotonic_us);
                    idle_phase=2;idle_deadline=now+3000;idle_capture_serial=s.capture_finished;
                    capture_request(&s);
                }
            } else if(idle_phase==2) {
                if(s.capture_finished>idle_capture_serial) {
                    if(!s.capture_success) failed=1;
                    else { idle_phase=3;quit=1; }
                } else if(now>=idle_deadline) failed=1;
            }
        }
        if (failed || (smoke && (uint64_t)srv_ticks()-start>=200)) break;
        loop_trace_stamp(&loop_trace,LOOP_WAIT);
        struct loop_wait_record *wait=loop_trace.active?&loop_trace.current.wait:NULL;
        if(wait) {
            wait->begin=(uint64_t)srv_monotonic_us();
            if(srv_sched_trace(SRV_SCHED_TRACE_BEGIN,&wait->scheduler))loop_trace.invalid++;
            else wait->valid=1;
        }
        int track_gap=drags.extended && drags.last_move;
        int sleep=!apps || coexist || control_capture || battery_guided || hardware_trial || ehci_trial ||
            quit || painted || buttons || drag>=0 || resize>=0 || pending_key || !session_quiescent(&s);
        /* A successful synchronous present already waited for the panel.
         * Poll input immediately after it. Idle iterations still sleep. */
        bool quick_input=air62_input || (paced && fenced_present);
        if(quick_input && painted && !quit) sleep=0;
        else if(!sleep || (quick_input && !quit)) {
            /* While dragging, wake on fresh pointer, key or client input
             * instead of losing the next vblank to a full scheduler tick. */
            if(wait)wait->gui_begin=(uint64_t)srv_monotonic_us();
            /* Drain the worker's bounded pixel chunks promptly during a swap. */
            long gap_start=track_gap?srv_monotonic_us():0;
            uint64_t gui_start=measuring?(uint64_t)srv_monotonic_us():0;
            int result=gui_server_wait((sleep || s.wallpaper_job.busy)?1:10);
            if(measuring)gap.gui+=(uint64_t)srv_monotonic_us()-gui_start;
            if(track_gap)drag_poll_wait(&poll_gap,1,gap_start,srv_monotonic_us());
            if(wait) {wait->gui_end=(uint64_t)srv_monotonic_us();wait->gui_result=result;}
            sleep=result<0;
        }
        bool quiet=sleep && (event_trial || pro121_keys) &&
            trial_quiet(quit,painted,buttons,drag,resize,pending_key,s.wallpaper_job.busy,
                        session_quiescent(&s));
        if(event_trial && quiet) {
            /* Same atomic readiness check as the regular desktop. A
             * failed wait falls back to the original one-tick sleep. */
            uint64_t begin=(uint64_t)srv_ticks();
            long result=gui_server_wait(10);
            sleep=!trial_wait_complete(&waits,result,begin,(uint64_t)srv_ticks());
        }
        if(sleep) {
            if(wait)wait->sleep_begin=(uint64_t)srv_monotonic_us();
            if(pro121_keys || event_trial) {
                trial_sleeps++;
                if(quiet)quiet_sleeps++;
            }
            long gap_start=track_gap?srv_monotonic_us():0;
            long result=srv_sleep_ticks(1);
            if(track_gap)drag_poll_wait(&poll_gap,0,gap_start,srv_monotonic_us());
            if(wait) {wait->sleep_end=(uint64_t)srv_monotonic_us();wait->sleep_result=result;}
        }
        if(wait) {
            if(wait->valid && srv_sched_trace(SRV_SCHED_TRACE_END,&wait->scheduler)) {
                wait->valid=0;loop_trace.invalid++;
            }
            wait->end=(uint64_t)srv_monotonic_us();
            if(wait->scheduler.invalid)loop_trace.invalid++;
        }
#ifdef SRVROS_PRO121_AUTO
        if(gpu_cycle && cycle_ready && !s.exiting && !quit &&
           (wait || !timer_probe_pass(&measurement,&canvas,info.width,info.height,
                                      fenced_present,cycle_ready))) {
            desk_log("pro121-timer: failed\n");
            failed=1;break;
        }
#endif
    }
#ifdef SRVROS_PRO121_AUTO
    if(gpu_cycle && !pairs.retired) {
        if(pairs.opened)desk_file_job_close(&pairs.job);
        failed=1;
    }
    if(gpu_cycle && !measurement.joined) {
        life_publish(&measurement.stop,1);
        if(measurement.started)(void)pthread_join(measurement.thread,NULL);
        failed=1;
    }
#endif
    if (catalog_stop >= 0) {
        close(catalog_stop);
        /* A slow HTTPS request must not hold logout until its timeout. */
        uint64_t status;
        for (unsigned i = 0; ; i++) {
            long result = srv_wait(catalog_pid, &status, SRV_WAIT_NOHANG);
            if (result && result != SRV_ERR_INTR) break;
            if (i == 10) {
                srv_kill(catalog_pid);
                while (srv_wait(catalog_pid, &status, 0) == SRV_ERR_INTR) {}
                break;
            }
            srv_sleep_ticks(1);
        }
    }
    if(s.reconnect.pid) {
        uint64_t status;
        srv_kill(s.reconnect.pid);
        while(srv_wait(s.reconnect.pid,&status,0)==SRV_ERR_INTR) {}
        desk_log("air71-client: cancelled=1\n");
    }
    if(s.gateway_pid) {
        uint64_t status;
        srv_kill(s.gateway_pid);
        while(srv_wait(s.gateway_pid,&status,0)==SRV_ERR_INTR) {}
        desk_log("air61-gateway: cancelled=1\n");
    }
    if(event_trial) desk_log("pro121-events: ready=%llu timeouts=%llu errors=%llu ticks=%llu max_ticks=%llu\n",
        (unsigned long long)waits.ready,(unsigned long long)waits.timeouts,
        (unsigned long long)waits.errors,(unsigned long long)waits.elapsed_ticks,
        (unsigned long long)waits.max_ticks);
    if(pro121_keys || event_trial) desk_log("pro121-wait: sleeps=%llu quiet=%llu\n",
        (unsigned long long)trial_sleeps,(unsigned long long)quiet_sleeps);

    if(measuring && srv_sched_trace(SRV_SCHED_TRACE_END,&between))failed=1;
    if(gpu_cycle && (!cycle_done || !s.exiting || s.child_errors || !frames))failed=1;
    if(air_sweep && frames!=air_limit)failed=1;
    uint64_t apps_elapsed=retina_broker?(uint64_t)srv_monotonic_us()-home_begin:0;
    if(pro_apps && (!pair_ready || frames<12 || frames>RETINA_LIMIT || !s.exiting))failed=1;
    if(air_home) {
        if(!home_ready || !frames || frames>900 || !s.exiting)failed=1;
        desk_log("air61-home: frames=%llu moves=%u drops=%u buttons=%u elapsed_us=%llu\n",
            (unsigned long long)frames,home_moves,home_drops,(unsigned)buttons,
            (unsigned long long)((uint64_t)srv_monotonic_us()-home_begin));
    }
    control_trace_abort(&loop_trace);
    if(present_lease) {
        if(gfx_present_end()!=0) { ui_puts("deskd: gfx-present end failed\n");failed=1; }
        else desk_log("deskd: gfx-present end\n");
    }
    uint64_t coexist_end=(uint64_t)srv_monotonic_us();
    if(audio_io && loop_last) {
        uint64_t gap=loop_sample(&loop_last,&loop_max,coexist_end);
        loop_trace_end(&loop_trace,coexist_end,life_cycles,life_pid,life_phase);
        if(gap>500000)desk_log("desktop-loop: gap_us=%llu phase=%u final=1\n",(unsigned long long)gap,life_phase);
    }
    if(audio_io && followup_phase==4)
        desk_log("desktop-stress-exit: followup=PASS pid=%llu elapsed_us=%llu shots=%u saved=%u busy=%u\n",(unsigned long long)followup_pid,(unsigned long long)followup_elapsed,stress_shots,stress_saved,s.capture.busy);
    if(audio_io && failed) {
        if(!failure_operations.at_us)failure_operations=operation_snapshot(&s,coexist_end);
        operation_trace_report(&failure_operations,1);
    }
    if(battery_work) {
        uint64_t elapsed=coexist_end-work_begin;
        if(work_phase!=3 || elapsed<300000000 || !work_keys || !work_motion || !s.exiting || s.child_errors)failed=1;
        desk_log("desktop-work: completed=%s elapsed_us=%llu keys=%llu pointer_events=%llu screenshot=%s normal_exit=%u\n",
            failed?"NO":"yes",(unsigned long long)elapsed,(unsigned long long)work_keys,(unsigned long long)work_motion,
            work_phase==3?"yes":"NO",s.exiting?1u:0u);
    }
    if(battery_guided) {
        if(battery_trial.phase!=3)failed=1;
        desk_log("desktop-ac: completed=%s phases=%u screenshots=%u\n",failed?"NO":"yes",battery_trial.phase,battery_trial.phase);
    }
    if(idle_capture) {
        if(idle_phase!=3) failed=1;
        desk_log("desktop-idle: completed=%s screenshot=%s\n",failed?"NO":"yes",idle_phase==3?"yes":"NO");
    }
    if(timed) {
        desk_log("cursor-timing: software-only; excludes USB arrival and display scanout; percentile bounds are histogram buckets\n");
        desk_log("cursor-wait: policy=%s\n",air62_input?"direct-or-input":paced?"present-or-input":"fixed-one-tick");
        timing_print("poll-gap",&timing.poll_gap);timing_print("consecutive-motion-gap",&timing.active_gap);
        timing_print("consume-to-final-blit",&timing.consume_to_blit);timing_print("draw-blit",&timing.draw_blit);
    }
    if (io_trial_finish(&s.io)!=0) failed=1;
    if(audio_io) {
        if(audio_io_pid){srv_kill(audio_io_pid);uint64_t status;srv_wait(audio_io_pid,&status,0);}
        if(loop_trace.invalid || loop_trace.worst.gap!=loop_max)failed=1;
        if(audio_io_attended) {
            if(!audio_io_complete || s.child_errors || !loop_last || loop_max>500000 || !work_keys || !work_motion || !s.exiting)failed=1;
            desk_log("desktop-attended-load: result=%s complete=%s keys=%llu pointer_events=%llu normal_exit=%u errors=%u max_loop_us=%llu limit_us=500000 automatic_app_cycles=no\n",failed?"FAIL":"PASS",audio_io_complete?"yes":"NO",(unsigned long long)work_keys,(unsigned long long)work_motion,s.exiting?1u:0u,s.child_errors,(unsigned long long)loop_max);
        } else {
        if(followup_phase!=4 || stress_saved!=(audio_io_smoke?1u:3u) || stress_shots!=stress_saved || s.capture.busy || !s.exiting)failed=1;
        desk_log("desktop-stress-capture: result=%s requested=%u saved=%u busy=%u normal_exit=%u\n",failed?"FAIL":"PASS",stress_shots,stress_saved,s.capture.busy,s.exiting);
        if(!audio_io_complete || life_cycles<6 || life_phase || s.child_errors || !loop_last || loop_max>500000 || !life_first || life_last-life_first<((uint64_t)audio_io_seconds-20)*1000000)failed=1;
        desk_log("desktop-life: result=%s cycles=%u max_loop_us=%llu max_ready_us=%llu max_close_us=%llu errors=%u limit_us=500000 first_us=%llu last_us=%llu\n",failed?"FAIL":"PASS",life_cycles,(unsigned long long)loop_max,(unsigned long long)life_ready_max,(unsigned long long)life_close_max,s.child_errors,(unsigned long long)life_first,(unsigned long long)life_last);
        }
        desk_log("desktop-audio-io: completed=%s\n",audio_io_complete?"yes":"NO");
    }
    if(s.session_child && !s.end_committed) {
        failed=1;gfx_console_mute(0);
        ui_puts("deskd: session failed; draining accepted work. Profile switching stopped.\n");
    }
    /* The exclusive capture owner drains accepted persistence and joins before
     * its storage/session can disappear. The UI never closes its resources. */
    if(capture_owner_stop(&capture_worker)){srv_puts("deskd: capture worker join failed\n");return 1;}
    s.capture_pending=0;
    if(capture_owner_state(&capture_worker)==CAPTURE_OWNER_DONE)capture_tick(&s,NULL);
    /* Retain fallback lifecycle retirement for callers without a capture owner. */
    if(life_state(&worker.prepare.state)!=LIFE_IDLE) {
        while(life_state(&worker.prepare.state)!=LIFE_DONE)srv_sleep_ticks(1);
        int prepared;(void)life_prepare_take(&worker,&s.capture,&prepared);
    }
    if(!s.capture_owner && s.capture.busy && life_state(&worker.capture.state)==LIFE_IDLE)(void)life_capture_submit(&worker,&s.capture,-1);
    ui_logger=NULL;
    if(life_stop(&worker)){srv_puts("deskd: lifecycle worker join failed\n");return 1;}
    if(paced)desk_log("desktop-drag: intervals=%llu over_25ms=%llu max_us=%llu max_end_us=%llu\n",
        (unsigned long long)timing.drag_gaps,(unsigned long long)timing.drag_late,
        (unsigned long long)timing.drag_max,(unsigned long long)timing.drag_max_end);
    if(paced) {
        desk_log("desktop-drag-trace: requests=%llu ranges=%llu stalls=%llu dropped=%llu\n",
            (unsigned long long)drags.requests,(unsigned long long)drags.ranges,(unsigned long long)drags.stalls,
            (unsigned long long)((drags.ranges>DRAG_RANGES?drags.ranges-DRAG_RANGES:0)+
                                 (drags.stalls>stall_limit?drags.stalls-stall_limit:0)));
        for(unsigned i=0;i<drags.ranges && i<DRAG_RANGES;i++) {
            const struct drag_range *r=&drags.range[i];
            desk_log("desktop-drag-range: first=%llu last=%llu moves=%llu first_us=%llu last_us=%llu\n",
                (unsigned long long)r->first,(unsigned long long)r->last,(unsigned long long)r->moves,
                (unsigned long long)r->first_us,(unsigned long long)r->last_us);
            if(drags.extended)desk_log("air61-drag-cost: first=%llu wifi=%u changed=%u slow=%llu peak_us=%llu samples=%llu draw_us=%llu upload_us=%llu present_us=%llu\n",
                (unsigned long long)r->first,r->wifi_first,r->wifi_changed,
                (unsigned long long)r->slow,(unsigned long long)r->peak_us,(unsigned long long)r->samples,
                (unsigned long long)r->draw_us,(unsigned long long)r->upload_us,(unsigned long long)r->present_us);
        }
        if(drags.extended)desk_log("air61-poll-profile: threshold_us=10000\n");
        for(unsigned i=0;i<drags.stalls && i<stall_limit;i++) {
            const struct drag_stall *g=&drags.stall[i];
            /* Compact exit records keep two sustained drags in the rolling log.
             * Column order is checked by tools/air61_submit.py. */
            if(drags.extended) {
                if(g->poll>g->previous && g->poll-g->previous>10000) {
                    const struct drag_poll_gap *p=&drag_polls[i];
                    desk_log("air61-poll: v1 %llu %u %u %u %u %u %llu %llu\n",
                        (unsigned long long)g->seq,p->loops,p->events,p->paints,p->gui,p->sleeps,
                        (unsigned long long)p->gui_us,(unsigned long long)p->sleep_us);
                }
                const struct drag_wait *w=&drag_waits[i];
                desk_log("air61-submit: v1 %llu %llu %llu %llu %llu %llu %llu %u %u %llu %llu %llu %llu %llu %llu\n",
                    (unsigned long long)g->seq,(unsigned long long)g->previous,(unsigned long long)g->poll,
                    (unsigned long long)g->draw,(unsigned long long)g->upload,(unsigned long long)g->submit,
                    (unsigned long long)g->end,g->snap_from,g->snap_to,(unsigned long long)w->start,
                    (unsigned long long)w->end,(unsigned long long)w->ready,(unsigned long long)w->blocked,
                    (unsigned long long)w->dispatches,(unsigned long long)w->exclusions);
                continue;
            }
            desk_log("desktop-drag-stall: seq=%llu prev_us=%llu poll_us=%llu draw_us=%llu upload_us=%llu submit_us=%llu end_us=%llu snap_from=%u snap_to=%u\n",
                (unsigned long long)g->seq,(unsigned long long)g->previous,(unsigned long long)g->poll,
                (unsigned long long)g->draw,(unsigned long long)g->upload,(unsigned long long)g->submit,
                (unsigned long long)g->end,g->snap_from,g->snap_to);
        }
    }
    if(paced)desk_log("desktop-motion: cursor_frames=%llu drag_frames=%llu\n",
        (unsigned long long)cursor_frames,(unsigned long long)drag_frames);
    desk_log("desktop-ui-log: version=1 dropped=%llu pending=%u\n",(unsigned long long)worker.log_dropped,
        life_state(&worker.logs[worker.log_read].state)!=LIFE_IDLE);
    if(worker.log_dropped || life_state(&worker.logs[worker.log_read].state)!=LIFE_IDLE)failed=1;
    if(life_state(&worker.capture.state)==LIFE_DONE){s.capture_pending=0;capture_tick(&s,NULL);}
    if(audio_io) {loop_trace_report(&loop_trace,1);struct operation_trace operations=operation_snapshot(&s,(uint64_t)srv_monotonic_us());operation_trace_report(&operations,1);}
    lifecycle_poll(&s);
    /* Bound shutdown even when a client stopped reading. Only kill children
     * launched by this session; all queues/surfaces also have kernel cleanup. */
    if(!s.session_child) {
    for (int i=0;i<session_capacity(&s);i++) if (session_client(&s,i)->pid) close_client(&s,i);
    uint64_t until=(uint64_t)srv_ticks()+30;
    while ((uint64_t)srv_ticks()<until) { service(&s); srv_sleep_ticks(1); }
    for (int i=0;i<children_capacity(&s);i++) {
        if ((*session_children(&s,i))) {
            /* A storage wait can cross the grace deadline after the client
             * exits. Reap that completion before treating it as a forced kill. */
            uint64_t status=0,pid=(*session_children(&s,i));
            long waited=desk_launch_owner_wait(&worker.owner,pid,&status,SRV_WAIT_NOHANG);
            if(waited!=(long)pid) {
                srv_kill(pid);waited=desk_launch_owner_wait(&worker.owner,pid,&status,0);
                if(coexist || air_window) failed=1;
            }
            if(waited==(long)pid) {
                s.child_reaped++;if(status)s.child_errors++;
                desk_log("deskd: child-exit pid=%llu status=%llu tick=%llu\n",
                    (unsigned long long)pid,(unsigned long long)status,(unsigned long long)srv_ticks());
            } else s.child_errors++;
            (*session_children(&s,i))=0;
        }
    }
    }
    for(int i=0;i<session_capacity(&s);i++)if(session_client(&s,i)->pid)forget(&s,i);
    if(home_check) {
        if(wifi_check.http_pid) {
            uint64_t status;
            srv_kill(wifi_check.http_pid);
            while(srv_wait(wifi_check.http_pid,&status,0)==SRV_ERR_INTR) {}
            failed=1;
        }
        for(unsigned i=0;i<3;i++)
            desk_log("air-home-wifi: connecting=%u samples=%u peak_us=%llu over_50ms=%u\n",
                i+1,progress[i].samples,(unsigned long long)progress[i].peak,progress[i].late);
        for(unsigned i=0;i<3;i++) {
            const struct connect_progress *c=&progress[i];
            if(c->updates<2)failed=1;
            desk_log(home_fb_check?
                "air-home-wifi: motion=%u uploads=%u span_us=%llu peak_us=%llu at_us=%llu over_50ms=%u\n":
                "air-home-wifi: motion=%u flips=%u span_us=%llu peak_us=%llu at_us=%llu over_50ms=%u\n",
                i+1,c->updates,(unsigned long long)(c->presented-c->start),
                (unsigned long long)c->peak_gap,(unsigned long long)c->peak_at,c->slow);
        }
        desk_log("air-home-wifi: idle_lease_us=%llu\n",(unsigned long long)wifi_check.idle_us);
        desk_log("air-home-wifi: desktop_clients=%u\n",wifi_check.completed);
        if(wifi_check.completed!=2 || !settings_ready || wifi_check.phase!=5 || wifi_check.cycles!=3 || wifi_check.idle_us<2000000 || !s.exiting || !s.child_reaped || s.child_errors)failed=1;
        desk_log("air-home-wifi: cycles=%u\n",wifi_check.cycles);
        desk_log("air-home-wifi: scan_samples=%u\n",wifi_check.scan_samples);
        desk_log("air-home-wifi: settings=%u phase=%u reaped=%u errors=%u\n",
            settings_ready,wifi_check.phase,s.child_reaped,s.child_errors);
    }
    if(interactive) {
        if(!home_ready || !s.exiting || !present_lease || !s.child_reaped || s.child_errors)failed=1;
        desk_log("pro112-desktop: frames=%llu moves=%u reused=%u drops=%u switches=%u elapsed_us=%llu reaped=%u errors=%u exit=%u clean=%u\n",
            (unsigned long long)frames,home_moves,retina_reused,home_drops,switches,
            (unsigned long long)apps_elapsed,s.child_reaped,s.child_errors,(unsigned)s.exiting,(unsigned)!failed);
    }
    if(pro_apps) {
        if(s.child_reaped<2 || s.child_errors || !present_lease)failed=1;
        /* The plane has been handed back and child logging has stopped. */
        for(unsigned i=0;i<retina_moves;i+=10) {
            char data[10*6*3+1],*p=data;
            for(unsigned j=i;j<i+10 && j<retina_moves;j++) {
                const struct retina_drag_sample *r=&retina_drag[j];
                p=retina_field(p,r->seq);
                p=retina_field(p,r->input);
                p=retina_field(p,r->compose);
                p=retina_field(p,r->upload);
                p=retina_field(p,r->present);
                p=retina_field(p,r->kib);
            }
            *p=0;
            desk_log("pipe112-u: %u %s\n",i+1,data);
        }
        desk_log("gap112-profile: seconds=60 limit=3700 unit_us=8\n");
        for(unsigned i=0;i<retina_moves;i+=7) {
            char data[7*8*3+1],*p=data;
            for(unsigned j=i;j<i+7 && j<retina_moves;j++) {
                const struct retina_gap *g=&retina_drag[j].gap;
                p=retina_field(p,retina_drag[j].seq);
                p=retina_field(p,g->span/8);
                p=retina_field(p,g->blocked/8);
                p=retina_field(p,g->ready/8);
                p=retina_field(p,g->gui/8);
                p=retina_field(p,g->service/8);
                p=retina_field(p,g->loops);
                p=retina_field(p,g->dispatches);
            }
            *p=0;
            desk_log("gap112-u: %u %s\n",i+1,data);
        }
        desk_log("reuse112-user: moves=%u reused=%u\n",retina_moves,retina_reused);
        desk_log("pro112-apps: frames=%llu moves=%u drops=%u switches=%u buttons=%u elapsed_us=%llu reaped=%u errors=%u clean=%u\n",
            (unsigned long long)frames,home_moves,home_drops,switches,(unsigned)buttons,
            (unsigned long long)apps_elapsed,s.child_reaped,s.child_errors,(unsigned)!failed);
    }
    if(air_drag) {
        /* No input still permits a clean hardware return. Score the
         * operator exercise separately from the presentation lease. */
        if(s.child_reaped!=1 || s.child_errors)failed=1;
        if(air_long)desk_log("air61-auto: moves=%u first_us=%llu last_us=%llu slow=%u max_us=%llu gap_end_us=%llu\n",
            air_auto,(unsigned long long)air_first,(unsigned long long)air_last,air_slow,
            (unsigned long long)air_gap,(unsigned long long)air_gap_end);
        desk_log("air61-cue: prompt_frame=%u release_frame=%u buttons=%u\n",
            air_prompt_frame,air_release_frame,(unsigned)buttons);
        desk_log("%s: frames=%llu moves=%u releases=%u reaped=%u errors=%u\n",pro_live?"pro112-drag":"air61-drag",
            (unsigned long long)frames,air_moves,air_releases,s.child_reaped,s.child_errors);
    } else if(air_window) {
        if(air_moves!=179 || s.child_reaped!=1 || s.child_errors)failed=1;
        desk_log("%s: frames=%llu moves=%u reaped=%u errors=%u\n",pro_ram?"pro112-client":"air61-window",
            (unsigned long long)frames,air_moves,s.child_reaped,s.child_errors);
    }
    if(capacity_capture) {
        if(capacity_phase!=3 || capacity_sent!=60 || capacity_launched!=24 || s.child_reaped!=24 || s.child_errors || !s.exiting)failed=1;
        desk_log("desktop-capacity: result=%s launched=%u reaped=%u errors=%u screenshot=%s normal_exit=%u\n",
            failed?"FAIL":"PASS",capacity_launched,s.child_reaped,s.child_errors,
            capacity_phase==3?"yes":"NO",s.exiting?1u:0u);
    }
    if(power_trial) {
        if(power_phase.stage!=5 || !s.exiting || s.child_errors || life_phase || life_cycles<6)failed=1;
        static const char *names[]={"idle","apps","recovery"};
        for(unsigned i=0;i<3;i++)desk_log("desktop-power-phase: name=%s start_us=%llu end_us=%llu battery_first=%llu battery_last=%llu\n",names[i],
            (unsigned long long)power_phase.start[i],(unsigned long long)power_phase.end[i],(unsigned long long)power_phase.first[i],(unsigned long long)power_phase.generation[i]);
        desk_log("desktop-power-session: result=%s cycles=%u errors=%u normal_exit=%u max_loop_us=%llu max_ready_us=%llu max_close_us=%llu\n",failed?"FAIL":"PASS",life_cycles,s.child_errors,s.exiting?1u:0u,
            (unsigned long long)power_loop_max,(unsigned long long)life_ready_max,(unsigned long long)life_close_max);
    }
    if(control_capture)desk_log("desktop-controls: completed=%s reaped=%u errors=%u cached_reads=%llu\n",!failed && s.child_reaped==1 && !s.child_errors?"yes":"NO",s.child_reaped,s.child_errors,(unsigned long long)s.battery_reads);
    if(coexist && (s.child_reaped!=1 || s.child_errors)) failed=1;
    if(discharge)
        desk_log("desktop-panel-trial: start=%llu dim_begin=%llu dim_end=%llu restore_begin=%llu restore_end=%llu invalid=%u\n",
            (unsigned long long)power_start,(unsigned long long)panel_trial.before[0],
            (unsigned long long)panel_trial.after[0],(unsigned long long)panel_trial.before[1],
            (unsigned long long)panel_trial.after[1],(unsigned)(panel_trial.invalid || panel_trial.lowered));
    if(pro112_keys)
        desk_log("pro112-runtime: samples=%u last_minutes=%u last_mw=%u active=%u\n",
            s.estimate_samples,s.last_minutes,s.last_mw,(unsigned)(s.runtime.minutes!=0));
    if((air61_keys || wifi_ready || pro112_keys) && dim_timer.dims)
        desk_log("desktop-battery-dim: dims=%u shortest_us=%llu input_restores=%u\n",
            dim_timer.dims,(unsigned long long)dim_timer.shortest_us,dim_timer.input_restores);
    if(air61_keys || wifi_ready || pro112_keys)desk_log("desktop-battery-source: reads=%llu first_gen=%llu last_gen=%llu first_ac=%u last_ac=%u changes=%u\n",
        (unsigned long long)s.battery_reads,(unsigned long long)s.battery_first,(unsigned long long)s.battery_last,
        s.battery_initial_ac,s.battery_latest_ac,s.battery_changes);
    if(coexist)desk_log("desktop-battery: reads=%llu first_gen=%llu last_gen=%llu cached=yes\n",
        (unsigned long long)s.battery_reads,(unsigned long long)s.battery_first,(unsigned long long)s.battery_last);
    if(coexist_text) desk_log("desktop-text: generated=%llu presented=%llu keyboard_sent=%llu keyboard_presented=%llu storage=%s\n",
        (unsigned long long)coexist_sent,(unsigned long long)coexist_ack,
        (unsigned long long)coexist_keys,(unsigned long long)coexist_key_ack,coexist_workspace?"workspace":coexist_files?"image":"ram");
    if(coexist) {
        if(!coexist_complete) failed=1;
        desk_log("desktop-coexist: completed=%s start_us=%llu end_us=%llu loops=%llu max_gap_us=%llu generated=%llu presented=%llu frames=%llu storage=%s\n",
            failed?"NO":"yes",(unsigned long long)coexist_begin,(unsigned long long)coexist_end,
            (unsigned long long)coexist_loops,(unsigned long long)coexist_gap,
            (unsigned long long)coexist_sent,(unsigned long long)coexist_ack,(unsigned long long)(frames-coexist_frames),coexist_workspace?"workspace":coexist_files?"image":"ram");
    }
    if(s.air61_light && s.usb_home) {
        desk_log("air61-appearance: loaded=%u initial_accent=%u initial_wallpaper=%u accent=%u wallpaper=%u\n",
            s.home_loaded,s.home_accent,s.home_wallpaper,s.preferences.value.theme_accent,(unsigned)s.scene.wallpaper);
        desk_log("air61-home-save: committed=%u finished=%u discarded=%u dirty=%u gateway_started=%u gateway_passed=%u\n",
            (unsigned)s.end_committed,(unsigned)s.preferences.finish_complete,(unsigned)s.discard_settings,
            (unsigned)s.preferences.dirty,(unsigned)s.gateway_started,(unsigned)s.gateway_passed);
        desk_log("air61-runtime: samples=%u last_minutes=%u last_mw=%u active=%u\n",
            s.estimate_samples,s.last_minutes,s.last_mw,(unsigned)(s.runtime.minutes!=0));
    }
    if(usb_home)desk_log("air62-home: preferences=%s\n",s.discard_settings?"discarded":
        s.preferences.finish_complete?"saved":"incomplete");
    if(apps) {
        if(s.preferences.dirty) desk_log("deskd: preferences were not fully saved (status=%u)\n",s.preferences.status);
        uint64_t retire_start=srv_ticks();int preferences_retired=!s.preferences.initialized;
        while(!preferences_retired && (s.session_child || (uint64_t)srv_ticks()-retire_start<600)) {
            if(s.preferences.job.busy) {
                if(s.session_child)(void)desktop_preferences_poll(&s.preferences,srv_ticks());
                else (void)desk_file_job_poll(&s.preferences.job);
            }
            else preferences_retired=desk_file_job_retire(&s.preferences.job)==1;
            if(!preferences_retired)srv_sleep_ticks(1);
        }
        if(!preferences_retired)failed=1;
        desktop_preferences_close(&s.preferences);
        desk_capture_job_close(&s.capture);
        desk_image_job_close(&s.wallpaper_job);
        desk_image_job_close(&s.wallpaper_removal.job);
        wallpaper_clear(&s);
        retire_start=srv_ticks();
        while((s.wallpaper_job.retiring_pid || s.wallpaper_removal.job.retiring_pid) && (uint64_t)srv_ticks()-retire_start<300) {
            (void)desk_image_job_poll(&s.wallpaper_job,srv_ticks());
            (void)desk_image_job_poll(&s.wallpaper_removal.job,srv_ticks());
            if(s.wallpaper_job.retiring_pid || s.wallpaper_removal.job.retiring_pid) srv_sleep_ticks(1);
        }
        if(s.wallpaper_job.retiring_pid || s.wallpaper_removal.job.retiring_pid) failed=1;
    }
    cache_free(&s);life_work(&worker);lifecycle_poll(&s);s.worker=NULL;
    long owner_pid=worker.owner.pid;
    int owner_result=desk_launch_owner_finish(&worker.owner);
    desk_log("desktop-launch-owner: version=1 pid=%lld launches=%llu reaps=%llu retired=%u errors=%u\n",
        (long long)owner_pid,(unsigned long long)worker.owner.launches,(unsigned long long)worker.owner.reaps,
        !worker.owner.pid,owner_result!=0);
    if(owner_result)failed=1;
    unsigned retained=0;
    for(unsigned n=0;n<2;n++)retained+=s.retained_cache[n].job!=NULL;
    if(s.cache_bytes || retained)failed=1;
    if(audio_io)desk_log("desktop-cache-retired: version=1 bytes=%llu retained=%u reuses=%llu\n",
        (unsigned long long)s.cache_bytes,retained,(unsigned long long)s.cache_reuses);
    if(s.trace)desk_log("deskd: cache peak_bytes=%llu retired_bytes=%llu budget_bytes=%llu windows=%u\n",(unsigned long long)s.cache_peak,(unsigned long long)s.cache_bytes,(unsigned long long)DESKD_CACHE_BUDGET,session_capacity(&s));
    display_cleanup(&s);
    desk_pixels_free(s.display.fractional_band,DESKTOP_OUTPUT_WIDTH_MAX,DESKTOP_OUTPUT_BAND_ROWS);
    registry_destroy(&s);
    if(s.trace)desk_log("deskd: registry peak_bytes=%llu retired_bytes=%llu budget_bytes=%llu\n",(unsigned long long)s.registry_peak,(unsigned long long)s.registry_bytes,(unsigned long long)s.registry_budget);
    desk_pixels_free(pixels,width*scale,height*scale); gfx_console_mute(0);
    if(retina_trial) {
        desk_log("retina-desktop: startup_scale=%u final_scale=%u\n",startup_scale,session_output_scale(&s));
        desk_log("retina-scales: applied=%u kept=%u reverted=%u timed_out=%u\n",
            s.display.applied_scales,s.display.kept_scales,s.display.reverted_scales,s.display.timed_out_scales);
    }
    if(retina_screenshot)desk_log("retina-screenshot: result=%s scale=%u completed=%u\n",
        !failed && s.capture_success?"PASS":"FAIL",session_output_scale(&s),s.capture_finished);
    if(ehci_cursor_trial) {
        bool saved=s.preferences.status==DESK_PREF_SAVED && !s.preferences.dirty;
        if(ehci_timeout || s.child_errors || !s.exiting || !saved ||
           s.preferences.value.cursor_icon!=DESK_CURSOR_CROSSHAIR ||
           s.preferences.value.cursor_scale!=DESK_CURSOR_SCALE_MAX)failed=1;
        desk_log("ehci-desktop-cursor-ui: result=%s icon=%u scale=%u saved=%u timeout=%u\n",
            failed?"INCOMPLETE":"PASS",s.preferences.value.cursor_icon,s.preferences.value.cursor_scale,saved,ehci_timeout);
    } else if(ehci_sdxc_trial) {
        if(ehci_timeout || s.child_errors)failed=1;
        desk_log("ehci-desktop-sdxc-ui: result=%s timeout=%u\n",failed?"INCOMPLETE":"PASS",ehci_timeout);
    } else if(ehci_ethernet_trial) {
        if(ethernet_phase!=ethernet_goal || ehci_timeout || s.child_errors)failed=1;
        desk_log("ehci-desktop-ethernet-ui: result=%s phases=%u\n",failed?"INCOMPLETE":"PASS",ethernet_phase);
    } else if(ehci_battery_trial) {
        if(battery_trial.phase!=3 || s.child_errors)failed=1;
        desk_log("ehci-desktop-battery-ui: result=%s phases=%u\n",failed?"INCOMPLETE":"PASS",battery_trial.phase);
    } else if(ehci_telemetry_trial) {
        if(!ehci_timeout || s.child_errors)failed=1;
        desk_log("ehci-desktop-telemetry-ui: result=%s planned-exit=%u\n",failed?"INCOMPLETE":"PASS",ehci_timeout);
    } else if(ehci_wifi_startup) {
        if(!wifi_startup_complete || ehci_timeout || s.child_errors)failed=1;
        desk_log("ehci-desktop-wifi-startup-ui: result=%s connected=%u timeout=%u\n",
            failed?"INCOMPLETE":"PASS",wifi_startup_complete,ehci_timeout);
    } else if(ehci_wifi_range) {
        if(!wifi_range_complete || ehci_timeout || s.child_errors)failed=1;
        desk_log("ehci-desktop-wifi-range-ui: result=%s phase=%u timeout=%u\n",
            failed?"INCOMPLETE":"PASS",wifi_range_phase,ehci_timeout);
    } else if(ehci_wifi_gap) {
        if(!ehci_timeout || s.child_errors)failed=1;
        desk_log("ehci-desktop-wifi-gap-ui: result=%s planned-exit=%u\n",failed?"INCOMPLETE":"PASS",ehci_timeout);
    } else if(ehci_wifi_trial) {
        if(!ehci_wifi_exit || ehci_timeout || s.child_errors)failed=1;
        desk_log("ehci-desktop-wifi-ui: result=%s checklist-exit=%u\n",failed?"INCOMPLETE":"PASS",ehci_wifi_exit);
    } else if(pro81_present) {
        if(!present_lease || !ehci_drags || !ehci_pointer_exit || ehci_timeout || s.child_errors ||
           !drag_frames || (!pro81_reopen && (drag_frames<30 || ehci_scroll_directions!=3 || ehci_zoom_clicks<2)))
            failed=1;
        desk_log("pro81-drag: starts=%u releases=%u cancels=%u outside=%u active=%u\n",
            capture_starts,capture_releases,capture_cancels,capture_edges,(unsigned)(drag>=0));
        desk_log("pro81-ui: pass=%u result=%s drags=%u drag_frames=%llu scroll=%u zoom=%u exit=%u timeout=%u\n",
            pro81_reopen?2u:1u,failed?"INCOMPLETE":"PASS",ehci_drags,(unsigned long long)drag_frames,
            ehci_scroll_directions,ehci_zoom_clicks,ehci_pointer_exit,ehci_timeout);
    } else if(ehci_trial) {
        if(ehci_axes!=3 || ehci_zoom_clicks<2 || !ehci_pointer_exit || (!ehci_file_trial && !ehci_keyboard) || ehci_timeout || s.child_errors)failed=1;
        if(ehci_lid_trial && !ehci_lid_resumed)failed=1;
        if(regular_lid_trial) {
            if(lid_cycles<2)failed=1;
            desk_log("ehci-desktop-lid-ui: regular_cycles=%u\n",lid_cycles);
        }
        if(wifi_lid_trial && lid_keyboard_wakes!=3)failed=1;
        if(ehci_gesture_trial) {
            if(ehci_scroll_directions!=3 || ehci_drags<2)failed=1;
            desk_log("ehci-gesture-ui: scroll_directions=%u drags=%u\n",ehci_scroll_directions,ehci_drags);
        }
        desk_log("ehci-desktop-ui: result=%s axes=%u checklist-zoom-clicks=%u pointer-exit=%u timeout=%u\n",
            failed?"INCOMPLETE":"PASS",ehci_axes,ehci_zoom_clicks,ehci_pointer_exit,ehci_timeout);
    }
    desk_log("deskd: %s frames=%llu fb_bytes=%llu\n",failed?"FAIL":"exited",
        (unsigned long long)frames,(unsigned long long)bytes);
    if(ssd_auto && (!ssd.done || !s.exiting || s.child_errors || s.child_reaped!=(ssd.files && !ssd.text_pass?2u:3u)))failed=1;
    if(ssd_auto && ssd.write && ssd.executable && !failed) {
        mode_t previous=umask(0077);
        if(ssd_trial_copies(&ssd))failed=1;
        umask(previous);
        desk_log("desktop-ssd: permissions=%s\n",failed?"FAIL":"PASS");
    }
    if(ssd_auto)desk_log("desktop-ssd: result=%s reaped=%u errors=%u\n",failed?"FAIL":"PASS",s.child_reaped,s.child_errors);
    return failed?1:s.session_child && s.end_committed?s.end_action:0;
}
