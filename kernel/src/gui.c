#include <srvros/audio.h>
#include <srvros/gui.h>
#include <srvros/display_profile.h>
#include <srvros/backlight.h>
#include <srvros/brightness_keys.h>
#include <srvros/display_present.h>
#include <srvros/keyboard.h>
#include <srvros/smc.h>
#include <srvros/mouse.h>
#include <srvros/heap.h>
#ifdef SRVROS_GUI_HOST_TEST
#define SRVROS_SERVICE_WINDOW_HOST_TEST
#endif
#include <srvros/service_window.h>
#include <srvros/process.h>
#include <srvros/desktop_protocol.h>
#include <srvros/session_scope.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

_Static_assert(sizeof(struct desk_packet)<=GUI_TEXT_MAX,"desktop packet fits transport");

#define GUI_QUEUE_DEPTH DESK_GUI_QUEUE_DEPTH
#define GUI_SURFACE_MAX_PIXELS (DESK_MAX_WIDTH * DESK_MAX_HEIGHT * 4)

struct gui_queue {
    struct gui_queue *next;
    uint64_t pid;
    uint64_t head;
    uint64_t count,cancel_epoch;
    struct gui_message messages[GUI_QUEUE_DEPTH];
};

static struct gui_queue *queues;
static uint64_t queue_bytes;
static uint64_t server_pid;
static uint64_t server_scope;
static bool scoped_server;
struct gui_route { uint64_t pid,scope;unsigned park_reason; };
static struct gui_route parked_desktops[SRV_SCOPE_DESKTOP_LIMIT];
bool gui_server_is_owner(uint64_t pid) { return pid && server_pid == pid; }
static uint64_t next_surface_id = 1;

struct gui_surface {
    struct gui_surface *next;
    bool used;
    uint64_t id;
    uint64_t owner_pid;
    uint64_t width;
    uint64_t height;
    uint32_t *pixels;
    bool stream, sealed;
    uint64_t serial, generation, window;
};

static struct gui_surface *surfaces;
/* Charges include prepared and detached storage until it is actually freed. */
static uint64_t surface_pixel_bytes,surface_record_bytes,gui_retirement_epoch;
#ifdef SRVROS_GUI_HOST_TEST
static unsigned gui_test_irq_depth;
#endif

static uint64_t irq_save(void) {
#ifdef SRVROS_GUI_HOST_TEST
    return gui_test_irq_depth++;
#else
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    return flags;
#endif
}

static void irq_restore(uint64_t flags) {
#ifdef SRVROS_GUI_HOST_TEST
    gui_test_irq_depth=(unsigned)flags;
#else
    if ((flags & (1ull << 9)) != 0) {
        __asm__ volatile ("sti" : : : "memory");
    }
#endif
}

/* Lookup/publication is serialized; candidate allocation is deliberately not. */
static struct gui_queue *queue_for_pid(uint64_t pid) {
    for(struct gui_queue *q=queues;q;q=q->next)if(q->pid==pid)return q;
    return NULL;
}

/* Routing stays attached to the session while physical devices follow the
 * foreground server. All route lookups and transfers hold the GUI IRQ gate. */
static struct gui_route *parked_route(uint64_t scope) {
    if(scope)for(unsigned i=0;i<SRV_SCOPE_DESKTOP_LIMIT;i++)
        if(parked_desktops[i].scope==scope)return &parked_desktops[i];
    return NULL;
}
static struct gui_route route_for(uint64_t pid) {
    bool scoped=server_scope!=0;
    for(unsigned i=0;i<SRV_SCOPE_DESKTOP_LIMIT && !scoped;i++)scoped=parked_desktops[i].scope!=0;
    if(!scoped)return (struct gui_route){.pid=server_pid};
    uint64_t scope=process_lifetime_of(pid);
    if(scope && scope==server_scope)return (struct gui_route){.pid=server_pid,.scope=scope};
    const struct gui_route *parked=parked_route(scope);
    if(parked)return *parked;
    return (struct gui_route){.pid=scoped_server?0:server_pid};
}
bool gui_scoped_member(uint64_t pid) {
    uint64_t flags=irq_save();bool member=route_for(pid).scope!=0;
    irq_restore(flags);return member;
}
bool gui_scoped_peer(uint64_t pid,uint64_t peer) {
    uint64_t flags=irq_save();struct gui_route route=route_for(pid);
    bool same=route.scope && process_lifetime_of(peer)==route.scope;
    irq_restore(flags);return same;
}

/* Keep the first accepted compositor settings across exit for attended
 * reports. Never infer the application's settings from the boot defaults. */
static unsigned initial_speed,initial_options;
void gui_pointer_initial(unsigned *speed,unsigned *options) {
    uint64_t flags=irq_save();
    *speed=initial_speed; *options=initial_options;
    irq_restore(flags);
}
static void set_foreground(struct gui_route route) {
    if(route.pid && route.pid!=server_pid) initial_speed=initial_options=0;
    server_pid=route.pid;server_scope=route.scope;scoped_server=route.scope!=0;
}
int64_t gui_desktop_park(uint64_t pid,uint64_t scope,unsigned reason) {
    if(reason<SRV_DESKTOP_PARK_SWITCH || reason>SRV_DESKTOP_PARK_PASSWORD)return -1;
    uint64_t flags=irq_save();int64_t result=-1;
    if(scope && server_pid==pid && server_scope==scope && !parked_route(scope)) {
        for(unsigned i=0;i<SRV_SCOPE_DESKTOP_LIMIT;i++)if(!parked_desktops[i].pid) {
            parked_desktops[i]=(struct gui_route){pid,scope,reason};
            set_foreground((struct gui_route){0});
            keyboard_set_event_mode(false);mouse_discard_pending();mouse_trackpad_settings(3,0);
            process_file_poll_wake();result=0;break;
        }
    }
    irq_restore(flags);return result;
}
unsigned gui_desktop_parked(uint64_t scope) {
    uint64_t flags=irq_save();const struct gui_route *parked=parked_route(scope);
    unsigned reason=parked?parked->park_reason:0;
    irq_restore(flags);return reason;
}
int64_t gui_desktop_resume(uint64_t scope) {
    uint64_t flags=irq_save();int64_t result=-1;
    struct gui_route *parked=parked_route(scope);
    if(!server_pid && parked) {
        set_foreground(*parked);*parked=(struct gui_route){0};
        keyboard_set_event_mode(true);mouse_discard_pending();process_file_poll_wake();result=(int64_t)server_pid;
    }
    irq_restore(flags);return result;
}
static void queue_storage_free(struct gui_queue *queue) {
    if(!queue)return;
    kfree(queue);
    uint64_t flags=irq_save();queue_bytes-=sizeof(struct gui_queue);irq_restore(flags);
}
static struct gui_queue *queue_prepare(uint64_t pid) {
    uint64_t flags=irq_save();
    if(queue_bytes>DESK_GUI_QUEUE_BYTES-sizeof(struct gui_queue)) {
        irq_restore(flags);return NULL;
    }
    queue_bytes+=sizeof(struct gui_queue);irq_restore(flags);
    struct gui_queue *queue=kmalloc(sizeof(*queue));
    if(queue) {
        /* Unused message cells are never read; zero only the published header. */
        queue->next=NULL;queue->pid=pid;queue->head=0;queue->count=0;queue->cancel_epoch=0;
    } else {
        flags=irq_save();queue_bytes-=sizeof(struct gui_queue);irq_restore(flags);
    }
    return queue;
}
static int64_t push_message(struct gui_queue *queue,const struct gui_message *message) {
    if(!queue || queue->count>=GUI_QUEUE_DEPTH)return -1;
    uint64_t index=(queue->head+queue->count)%GUI_QUEUE_DEPTH;
    queue->messages[index]=*message;queue->count++;
    process_file_poll_wake();return 0;
}

static bool surface_access_allowed(const struct gui_surface *surface, uint64_t pid) {
    return surface != NULL && surface->used &&
        (surface->owner_pid == pid || (route_for(pid).pid==pid && route_for(surface->owner_pid).pid==pid));
}

static struct gui_surface *surface_for_id(uint64_t surface_id) {
    for(struct gui_surface *s=surfaces;s;s=s->next)
        if(s->id==surface_id)return s;
    return NULL;
}
/* Detach while serialized; release storage outside the GUI metadata section.
 * Uncharge last so another creator cannot spend bytes still being retired. */
static void surface_storage_free(struct gui_surface *surface) {
    uint64_t bytes=surface->width*surface->height*sizeof(uint32_t);
    kfree(surface->pixels);kfree(surface);
    uint64_t flags=irq_save();
    surface_pixel_bytes-=bytes;surface_record_bytes-=sizeof(struct gui_surface);
    irq_restore(flags);
}

static int64_t validate_surface_rect(const struct gui_surface *surface,
    uint64_t x,
    uint64_t y,
    uint64_t width,
    uint64_t height,
    uint64_t stride) {
    if (surface == NULL || width == 0 || height == 0 || stride < width ||
        x >= surface->width || y >= surface->height ||
        width > surface->width - x || height > surface->height - y ||
        height - 1 > UINT64_MAX / stride ||
        (height - 1) * stride > UINT64_MAX - width ||
        ((height - 1) * stride + width) > UINT64_MAX / sizeof(uint32_t)) {
        return -1;
    }
    return 0;
}

int64_t gui_audio_request(uint64_t operation,uint64_t value) {
    struct process *p=process_current();uint64_t flags=irq_save();int64_t result=-1;
    if(p && server_pid && process_pid(p)==server_pid && operation<=UINT32_MAX && value<=UINT32_MAX)
        result=audio_request((unsigned)operation,(unsigned)value);
    irq_restore(flags);return result;
}
static unsigned light_active;
static bool broker_light;
static struct gui_light_stats light_stats;
#ifdef SRVROS_PRO113_TRIAL
void gui_light_pro113(void) {
    light_stats=(struct gui_light_stats){0};
    broker_light=false;
    light_active=pro113_admitted()?SRVROS_PRO113_TRIAL:0;
}
#endif
void gui_light_air71(bool keyboard,bool range) {
    light_stats=(struct gui_light_stats){0};
    broker_light=true;
    light_active=!keyboard?SRV_LIGHT_AIR71_KEYS:
        range?SRV_LIGHT_AIR71_RANGE:SRV_LIGHT_AIR71_KEYLIGHT;
}
void gui_light_air72(void) {
    light_stats=(struct gui_light_stats){0};
    broker_light=display_profile_is_air72_board();
    light_active=broker_light?SRV_LIGHT_DESKTOP:0;
}
void gui_light_pro112(void) {
    light_stats=(struct gui_light_stats){0};
    broker_light=display_profile_is_pro112_board();
    light_active=broker_light?SRV_LIGHT_PRO112_KEYS:0;
}
void gui_light_air61(void) {
    light_stats=(struct gui_light_stats){0};
    light_active=display_profile_is_air61_board()?SRV_LIGHT_AIR61_KEYS:0;
}
void gui_light_pro121(void) {
    light_stats=(struct gui_light_stats){0};
    light_active=SRV_LIGHT_PRO121_KEYS;
}
void gui_light_start(void) {
    light_stats=(struct gui_light_stats){0};
    light_active=display_profile_is_air62_board();
}
void gui_light_desktop(bool power_trial) {
    light_stats=(struct gui_light_stats){0};
    if(display_profile_is_air62_board())
        light_active=power_trial?SRV_LIGHT_POWER_TRIAL:SRV_LIGHT_DESKTOP;
    else light_active=0;
}
void gui_light_air62_present(void) {
    gui_light_desktop(false);
    broker_light=light_active!=0;
}
void gui_light_sensors(void) {
    gui_light_desktop(true);
    if(light_active) light_active=SRV_LIGHT_SENSOR_TRIAL;
}
void gui_light_keyboard(void) {
    gui_light_sensors();
    if(light_active) light_active=SRV_LIGHT_KEYBOARD_TRIAL;
}
void gui_light_range(void) {
    gui_light_keyboard();
    if(light_active) light_active=SRV_LIGHT_RANGE_TRIAL;
}
void gui_light_audio(void) {
    gui_light_range();
    if(light_active) light_active=SRV_LIGHT_AUDIO_TRIAL;
}
struct gui_light_stats gui_light_stop(void) {
    light_active=false;
    broker_light=false;
    return light_stats;
}
static int gui_panel_percent(unsigned percent) {
#ifdef SRVROS_PRO113_TRIAL
    if(light_active==SRVROS_PRO113_TRIAL)return pro113_percent(percent);
#endif
    return broker_light?display_present_brightness(server_pid,percent):backlight_percent(percent);
}
int64_t gui_brightness(uint64_t percent) {
    struct process *p=process_current();uint64_t flags=irq_save();int64_t result=-1;
    if(p && server_pid && process_pid(p)==server_pid) {
        if(percent==0 || (percent>=5 && percent<=100)) result=gui_panel_percent((unsigned)percent);
        else if(percent==SRV_LIGHT_IDLE_DIM || percent==SRV_LIGHT_RESTORE)
            result=display_present_idle_dim(server_pid,percent==SRV_LIGHT_IDLE_DIM)?0:-1;
#ifdef SRVROS_PRO113_TRIAL
        else if(percent==SRV_LIGHT_ACTIVE && light_active==SRVROS_PRO113_TRIAL && pro113_range_selected())
            result=SRVROS_PRO113_TRIAL+1;
#endif
        else if(percent==SRV_LIGHT_ACTIVE) result=light_active;
        else if((
#ifdef SRVROS_PRO113_TRIAL
                 (light_active==SRVROS_PRO113_TRIAL && pro113_range_selected()) ||
#endif
                 light_active==SRV_LIGHT_AIR61_KEYS || light_active==SRV_LIGHT_AIR71_RANGE || light_active==SRV_LIGHT_AUDIO_TRIAL || light_active==SRV_LIGHT_RANGE_TRIAL || light_active==SRV_LIGHT_DESKTOP) &&
                (percent==SRV_LIGHT_KBD_QUERY || (percent>=SRV_LIGHT_KBD_SET && percent<SRV_LIGHT_KBD_SET+256)))
            result=smc_air62_slider(percent==SRV_LIGHT_KBD_QUERY?-1:(int)(percent-SRV_LIGHT_KBD_SET));
#ifdef SRVROS_PRO113_TRIAL
        else if(light_active==SRVROS_PRO113_TRIAL && pro113_keys_selected() &&
                (percent==SRV_LIGHT_KBD_DIM || percent==SRV_LIGHT_KBD_RAISE)) {
            result=smc_air62_light_key(percent==SRV_LIGHT_KBD_RAISE);
        }
#endif
        else if((light_active==SRV_LIGHT_AIR71_RANGE || light_active==SRV_LIGHT_AIR71_KEYLIGHT || light_active==SRV_LIGHT_AIR61_KEYS || light_active==SRV_LIGHT_PRO121_KEYS || light_active==SRV_LIGHT_SENSOR_TRIAL || light_active==SRV_LIGHT_KEYBOARD_TRIAL ||
                 light_active==SRV_LIGHT_AUDIO_TRIAL || light_active==SRV_LIGHT_RANGE_TRIAL || light_active==SRV_LIGHT_DESKTOP) &&
                (percent==SRV_LIGHT_KBD_DIM || percent==SRV_LIGHT_KBD_RAISE)) {
            /* Record the physical event even if the worker refuses it. */
            if(percent==SRV_LIGHT_KBD_DIM) light_stats.kbd_dim++;
            else light_stats.kbd_raise++;
            result=light_active!=SRV_LIGHT_SENSOR_TRIAL?
                smc_air62_light_key(percent==SRV_LIGHT_KBD_RAISE):0;
        }
        else if(light_active && light_active!=SRV_LIGHT_PRO121_KEYS && (percent==SRV_LIGHT_DIM || percent==SRV_LIGHT_RAISE)) {
            bool dim=percent==SRV_LIGHT_DIM;
            if(dim) light_stats.dim++; else light_stats.raise++;
            int old=gui_panel_percent(0);
            if(old>=5 && old<=100) {
                int next=dim?(old>10?old-5:5):(old<95?old+5:100);
                result=next==old?old:gui_panel_percent((unsigned)next);
                if(result==next && next!=old) {
                    if(dim) light_stats.lowered++; else light_stats.raised++;
                }
            }
        }
    }
    irq_restore(flags);return result;
}
int64_t gui_pointer_config(uint64_t speed,uint64_t options) {
    struct process *p=process_current();uint64_t flags=irq_save();int64_t result=-1;
    if(p && server_pid && process_pid(p)==server_pid) {
        if(!speed && !options) result=display_profile_is_air62_board()?SRV_POINTER_AIR62_DEFAULTS:0;
        else if(speed>=1 && speed<=5 && !(options&~(uint64_t)SRV_POINTER_FLAGS)) {
            if(!initial_speed) { initial_speed=(unsigned)speed; initial_options=(unsigned)options; }
            mouse_trackpad_settings((unsigned)speed,(unsigned)options);result=0;
        }
    }
    irq_restore(flags);return result;
}
int64_t gui_keyboard_mode(uint64_t enabled) {
    struct process *p=process_current();
    uint64_t flags=irq_save();
    int64_t result=-1;
    if (p && server_pid && process_pid(p)==server_pid && enabled<=1) {
        keyboard_set_event_mode(enabled!=0); result=0;
    }
    irq_restore(flags); return result;
}
int64_t gui_keyboard_read(struct srv_key_event *event) {
    struct process *p=process_current();
    uint64_t flags=irq_save();
    int64_t result=-1;
    if (p && server_pid && process_pid(p)==server_pid)
        result=keyboard_read_event(event)?1:0;
    irq_restore(flags); return result;
}
int64_t gui_register_server(bool scoped) {
    struct process *process=process_current();
    if(!process)return -1;
    uint64_t pid=process_pid(process),flags=irq_save(),epoch=gui_retirement_epoch;
    uint64_t original_server=server_pid;
    struct gui_queue *candidate=NULL;
    int64_t result=-1;
    if(server_pid && (server_pid!=pid || scoped_server!=scoped))goto done;
    if(!queue_for_pid(pid)) {
        irq_restore(flags);candidate=queue_prepare(pid);flags=irq_save();
        if(!candidate || epoch!=gui_retirement_epoch || server_pid!=original_server)goto done;
    }
    uint64_t scope=scoped?process_lifetime_of(pid):0;
    if(scoped && (!scope || parked_route(scope) || !process_scope_display_allowed(process)))goto done;
    if(!queue_for_pid(pid)) {
        candidate->next=queues;queues=candidate;candidate=NULL;
    }
    if(!server_pid && scoped) {
        keyboard_set_event_mode(true);
        mouse_discard_pending();
    }
    set_foreground((struct gui_route){.pid=pid,.scope=scope});result=0;
done:
    irq_restore(flags);queue_storage_free(candidate);return result;
}

int64_t gui_send(const struct gui_message *message) {
    struct process *process = process_current();
    uint64_t flags;
    int64_t result;
    if (process == NULL || message == NULL) {
        return -1;
    }

    struct gui_queue *candidate=NULL;
    bool prepared=false;
    uint64_t epoch=0,original_server=0,original_target=0;
    uint64_t source_pid=process_pid(process);
retry:
    flags = irq_save();
    struct gui_route route=route_for(source_pid);
    bool from_server=source_pid==route.pid;
    uint64_t target_pid=from_server?message->target_pid:route.pid;
    if(prepared && (epoch!=gui_retirement_epoch || original_server!=route.pid || original_target!=target_pid))goto rejected;
    if(!target_pid || route_for(target_pid).pid!=route.pid)goto rejected;

    struct gui_surface *transition = NULL;
    struct desk_packet packet = {0};
    bool publishing = false;
    if (message->type == DESK_TRANSPORT_MESSAGE) {
        for (size_t i=0;i<sizeof(packet);i++) ((uint8_t *)&packet)[i]=(uint8_t)message->text[i];
        if (packet.version != DESK_PROTOCOL_VERSION || packet.size != sizeof(packet) ||
            packet.reserved || packet.reserved2 || !packet.window || packet.type < DESK_OPEN || packet.type > DESK_WALLPAPER_RESULT)
            goto rejected;
        if ((!from_server && packet.type != DESK_APP_SERVICE && packet.type != DESK_OPEN_DOCUMENT_REPLY && packet.type != DESK_OPEN && packet.type != DESK_COMMIT && packet.type != DESK_CLOSE &&
             packet.type != DESK_RESIZE_REFUSED && packet.type != DESK_CANCEL_CLOSE && packet.type != DESK_TITLE && packet.type != DESK_LAUNCH && packet.type != DESK_PREFERENCES_SET && packet.type != DESK_CLIPBOARD_SET && packet.type != DESK_CLIPBOARD_GET && packet.type != DESK_MENU_SET && packet.type != DESK_NOTIFY && packet.type != DESK_BRIGHTNESS && packet.type != DESK_AUDIO && packet.type != DESK_DISPLAY && packet.type != DESK_WALLPAPER_REMOVE) ||
            (from_server && (packet.type == DESK_APP_SERVICE || packet.type == DESK_OPEN_DOCUMENT_REPLY || packet.type == DESK_RESIZE_REFUSED || packet.type == DESK_OPEN || packet.type == DESK_COMMIT ||
                            packet.type == DESK_CANCEL_CLOSE || packet.type == DESK_TITLE || packet.type == DESK_LAUNCH || packet.type == DESK_PREFERENCES_SET || packet.type == DESK_CLIPBOARD_SET || packet.type == DESK_CLIPBOARD_GET || packet.type == DESK_MENU_SET || packet.type == DESK_NOTIFY || packet.type == DESK_DISPLAY || packet.type == DESK_WALLPAPER_REMOVE))) goto rejected;
        if (packet.type == DESK_COMMIT || packet.type == DESK_RELEASE) {
            transition = surface_for_id(packet.surface);
            if (!transition || !transition->pixels || !transition->stream) goto rejected;
            publishing = packet.type == DESK_COMMIT;
            if (publishing) {
                if (transition->owner_pid != source_pid || transition->sealed ||
                    (transition->window && transition->window != packet.window) ||
                    !packet.serial || packet.serial <= transition->serial || !packet.generation ||
                    (packet.value > 2) || !packet.width || !packet.height ||
                    (uint64_t)packet.width * (packet.value?packet.value:1) != transition->width ||
                    (uint64_t)packet.height * (packet.value?packet.value:1) != transition->height) goto rejected;
            } else if (transition->owner_pid != target_pid || !transition->sealed ||
                packet.serial != transition->serial || packet.generation != transition->generation ||
                packet.window != transition->window) goto rejected;
        }
    }

    struct gui_queue *queue=queue_for_pid(target_pid);
    if(!queue && !prepared) {
        epoch=gui_retirement_epoch;original_server=route.pid;original_target=target_pid;
        irq_restore(flags);candidate=queue_prepare(target_pid);
        if(!candidate)return -1;
        prepared=true;goto retry;
    }
    /* A competing publisher may have installed the destination while this
     * candidate was prepared. Use its FIFO, then free our unused reservation. */
    if(!queue) {
        queue=candidate;candidate=NULL;queue->next=queues;queues=queue;
    }
    struct gui_message copy = *message;
    copy.source_pid = source_pid;
    copy.target_pid = target_pid;
    result = push_message(queue, &copy);
    /* Queue insertion and ownership transition are one transaction. A full
     * queue leaves the sender's buffer/release retryable, never stranded. */
    if (result == 0 && transition) {
        transition->sealed = publishing;
        if (publishing) { transition->serial=packet.serial; transition->generation=packet.generation; transition->window=packet.window; }
    }
    irq_restore(flags);queue_storage_free(candidate);
    return result;
rejected:
    irq_restore(flags);queue_storage_free(candidate);
    return -1;
}

int64_t gui_recv(struct gui_message *message) {
    struct process *process = process_current();
    uint64_t flags;
    int64_t result = 1;
    if (process == NULL || message == NULL) {
        return -1;
    }

    flags = irq_save();
    struct gui_queue *queue = queue_for_pid(process_pid(process));
    if (queue == NULL || queue->count == 0) {
        irq_restore(flags);
        return 0;
    }

    *message = queue->messages[queue->head];
    queue->head = (queue->head + 1) % GUI_QUEUE_DEPTH;
    queue->count--;
    irq_restore(flags);
    return result;
}

int64_t gui_server_ready(void) {
    struct process *process=process_current();
    if(!process) return -1;
    uint64_t flags=irq_save(),pid=process_pid(process);
    int64_t result=-1;
    if(route_for(pid).pid==pid) {
        struct gui_queue *queue=queue_for_pid(pid);
        result=(queue && queue->count) || (server_pid==pid && (keyboard_events_pending() || mouse_pending()));
    }
    irq_restore(flags);return result;
}

int64_t gui_client_ready(uint64_t expected_server) {
    struct process *process=process_current();
    if(!process || !expected_server) return -1;
    uint64_t flags=irq_save(),pid=process_pid(process);
    int64_t result=-1;
    if(route_for(pid).pid==expected_server && pid!=expected_server) {
        struct gui_queue *queue=queue_for_pid(pid);
        result=queue && queue->count?1:0;
    }
    irq_restore(flags);return result;
}

uint32_t gui_client_wait_state(uint64_t server,uint64_t expected_epoch,uint64_t *observed_epoch) {
    struct process *process=process_current();
    if(!process || !server)return SRV_GUI_DISCONNECTED;
    uint64_t flags=irq_save(),pid=process_pid(process);
    struct gui_queue *queue=queue_for_pid(pid);
    uint32_t result=SRV_GUI_DISCONNECTED;
    if(route_for(pid).pid==server && pid!=server && queue) {
        *observed_epoch=queue->cancel_epoch;
        result=queue->count?SRV_GUI_READY:0;
        if(queue->cancel_epoch!=expected_epoch || queue->cancel_epoch==INT64_MAX)result|=SRV_GUI_CANCELED;
    }
    irq_restore(flags);return result;
}
int64_t gui_cancel_wait(void) {
    struct process *process=process_current();if(!process)return -1;
    uint64_t flags=irq_save(),pid=process_pid(process);
    struct gui_queue *queue=queue_for_pid(pid);int64_t result=-1;
    uint64_t server=route_for(pid).pid;
    if(server && pid!=server && queue) {
        if(queue->cancel_epoch<INT64_MAX)queue->cancel_epoch++;
        result=queue->cancel_epoch;process_file_poll_wake();
    }
    irq_restore(flags);return result;
}

static int64_t gui_surface_create_impl(uint64_t owner_pid, uint64_t width, uint64_t height, uint64_t options,struct service_window *window) {
    if ((options & ~(uint64_t)DESK_SURFACE_STREAM) || owner_pid == 0 || width == 0 || height == 0 ||
        width > GUI_SURFACE_MAX_PIXELS || height > GUI_SURFACE_MAX_PIXELS ||
        width > UINT64_MAX / height || width * height > GUI_SURFACE_MAX_PIXELS ||
        width * height > SIZE_MAX / sizeof(uint32_t))return -1;
    uint64_t bytes=width*height*sizeof(uint32_t),flags=irq_save();
    if(surface_pixel_bytes>DESK_GUI_PIXEL_BYTES || bytes>DESK_GUI_PIXEL_BYTES-surface_pixel_bytes ||
       surface_record_bytes>DESK_GUI_SURFACE_RECORD_BYTES-sizeof(struct gui_surface) ||
       next_surface_id>INT64_MAX) { irq_restore(flags);return -1; }
    surface_pixel_bytes+=bytes;surface_record_bytes+=sizeof(struct gui_surface);
    uint64_t epoch=gui_retirement_epoch;
    irq_restore(flags);

    struct gui_surface *slot=kmalloc(sizeof(*slot));
    uint32_t *pixels=slot?kmalloc((size_t)bytes):NULL;
    if(pixels)for(uint64_t offset=0;offset<width*height;) {
        uint64_t end=offset+16384;if(end>width*height)end=width*height;
        while(offset<end)pixels[offset++]=0xff000000u;
        service_window_checkpoint(window);
    }
    flags=irq_save();
    /* Cleanup during preparation invalidates publication. A conservative
     * refusal on unrelated retirement is retryable by creating a new window;
     * it must never resurrect storage for a retired owner. */
    if(!pixels || epoch!=gui_retirement_epoch || next_surface_id>INT64_MAX) {
        irq_restore(flags);kfree(pixels);kfree(slot);
        flags=irq_save();surface_pixel_bytes-=bytes;surface_record_bytes-=sizeof(struct gui_surface);
        irq_restore(flags);return -1;
    }
    uint64_t id=next_surface_id++;
    *slot=(struct gui_surface){.next=surfaces,.used=true,.id=id,.owner_pid=owner_pid,
        .width=width,.height=height,.pixels=pixels,.stream=(options&DESK_SURFACE_STREAM)!=0};
    surfaces=slot;irq_restore(flags);return (int64_t)id;
}

int64_t gui_surface_create(uint64_t owner_pid,uint64_t width,uint64_t height,uint64_t options) {
    struct service_window window=service_window_begin();
    int64_t result=gui_surface_create_impl(owner_pid,width,height,options,&window);
    service_window_end(window);return result;
}

int64_t gui_surface_destroy(uint64_t pid, uint64_t surface_id) {
    uint64_t flags=irq_save();
    struct gui_surface **link=&surfaces;
    while(*link && (*link)->id!=surface_id)link=&(*link)->next;
    struct gui_surface *surface=*link;
    if(!surface_access_allowed(surface,pid) || surface->sealed) { irq_restore(flags);return -1; }
    *link=surface->next;surface->used=false;
    irq_restore(flags);surface_storage_free(surface);return 0;
}

int64_t gui_surface_blit(uint64_t pid,
    uint64_t surface_id,
    uint64_t x,
    uint64_t y,
    uint64_t width,
    uint64_t height,
    const uint32_t *pixels,
    uint64_t stride) {
    if (pixels == NULL) {
        return -1;
    }
    uint64_t flags_saved = irq_save();
    struct gui_surface *surface = surface_for_id(surface_id);
    if (!surface_access_allowed(surface, pid) || surface->sealed ||
        validate_surface_rect(surface, x, y, width, height, stride) != 0 ||
        surface->pixels == NULL) {
        irq_restore(flags_saved);
        return -1;
    }
    for (uint64_t row = 0; row < height; row++) {
        uint32_t *to = surface->pixels + (y + row) * surface->width + x;
        const uint32_t *from = pixels + row * stride;
        for (uint64_t col = 0; col < width; col++) {
            to[col] = from[col];
        }
    }
    irq_restore(flags_saved);
    return 0;
}

int64_t gui_surface_copy(uint64_t pid,
    uint64_t surface_id,
    uint64_t x,
    uint64_t y,
    uint64_t width,
    uint64_t height,
    uint32_t *pixels,
    uint64_t stride) {
    if (pixels == NULL) {
        return -1;
    }
    uint64_t flags_saved = irq_save();
    struct gui_surface *surface = surface_for_id(surface_id);
    if (!surface_access_allowed(surface, pid) ||
        validate_surface_rect(surface, x, y, width, height, stride) != 0 ||
        surface->pixels == NULL) {
        irq_restore(flags_saved);
        return -1;
    }
    for (uint64_t row = 0; row < height; row++) {
        const uint32_t *from = surface->pixels + (y + row) * surface->width + x;
        uint32_t *to = pixels + row * stride;
        for (uint64_t col = 0; col < width; col++) {
            to[col] = from[col];
        }
    }
    irq_restore(flags_saved);
    return 0;
}

bool gui_process_surfaces_owned(uint64_t pid) {
    for(struct gui_surface *s=surfaces;s;s=s->next)if(s->owner_pid==pid)return true;
    return false;
}
void gui_process_cleanup(uint64_t pid) {
    struct gui_surface *retired=NULL;
    uint64_t flags_saved=irq_save();
    gui_retirement_epoch++;
    struct gui_queue **queue_link=&queues,*retired_queue=NULL;
    while(*queue_link) {
        if((*queue_link)->pid==pid) {
            retired_queue=*queue_link;*queue_link=retired_queue->next;break;
        }
        queue_link=&(*queue_link)->next;
    }
    struct gui_route *parked=NULL;
    for(unsigned i=0;i<SRV_SCOPE_DESKTOP_LIMIT;i++)
        if(pid && parked_desktops[i].pid==pid)parked=&parked_desktops[i];
    if(server_pid==pid || parked) {
        /* A login screen retiring must never unseal another desktop's frame. */
        for(struct gui_surface *s=surfaces;s;s=s->next)
            if(route_for(s->owner_pid).pid==pid)s->sealed=false;
    }
    if(parked)*parked=(struct gui_route){0};
    if (server_pid == pid) {
        keyboard_set_event_mode(false);
        if(scoped_server) mouse_discard_pending();
        mouse_trackpad_settings(3,0);
        set_foreground((struct gui_route){0});
    }
    struct gui_surface **link=&surfaces;
    while(*link) {
        struct gui_surface *s=*link;
        if(s->owner_pid!=pid) { link=&s->next;continue; }
        *link=s->next;s->used=false;s->next=retired;retired=s;
    }
    process_file_poll_wake();
    irq_restore(flags_saved);
    queue_storage_free(retired_queue);
    while(retired) {
        struct gui_surface *next=retired->next;
        surface_storage_free(retired);retired=next;
    }
}
