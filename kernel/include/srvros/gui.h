#ifndef SRVROS_GUI_H
#define SRVROS_GUI_H

#include <stdint.h>
#include <stdbool.h>
bool gui_server_is_owner(uint64_t pid);
bool gui_scoped_member(uint64_t pid);
bool gui_scoped_peer(uint64_t pid,uint64_t peer);
int64_t gui_desktop_park(uint64_t pid,uint64_t scope,unsigned reason);
unsigned gui_desktop_parked(uint64_t scope);
/* Return the restored compositor PID, or a negative error. */
int64_t gui_desktop_resume(uint64_t scope);
#include <srvros/key_event.h>
#include <srvros/gui_wait.h>
#include <srvros/pointer_config.h>

#define GUI_TEXT_MAX 192

enum gui_message_type {
    GUI_MSG_NONE = 0,
    GUI_MSG_CREATE_WINDOW = 1,
    GUI_MSG_ADD_BUTTON = 2,
    GUI_MSG_ADD_LABEL = 3,
    GUI_MSG_SET_TEXT = 4,
    GUI_MSG_ADD_TEXT_ENTRY = 5,
    GUI_MSG_ADD_IMAGE = 6,
    GUI_MSG_SET_IMAGE_PIXEL = 7,
    GUI_MSG_FILL_IMAGE = 8,
    GUI_MSG_V2_CREATE_SURFACE_WINDOW = 20,
    GUI_MSG_V2_DAMAGE_SURFACE = 21,
    GUI_MSG_V2_DESTROY_SURFACE = 22,
    GUI_MSG_EVENT_CLICK = 100,
    GUI_MSG_EVENT_CLOSE = 101,
    GUI_MSG_EVENT_CHANGE = 102,
    GUI_MSG_EVENT_IMAGE_CLICK = 103,
    GUI_MSG_V2_EVENT_CONFIGURE = 120,
    GUI_MSG_V2_EVENT_FOCUS = 121,
    GUI_MSG_V2_EVENT_POINTER_MOVE = 122,
    GUI_MSG_V2_EVENT_POINTER_BUTTON = 123,
    GUI_MSG_V2_EVENT_KEY_DOWN = 124,
};

struct gui_message {
    uint64_t abi_version;
    uint64_t struct_size;
    uint64_t type;
    uint64_t source_pid;
    uint64_t target_pid;
    uint64_t window_id;
    uint64_t control_id;
    int64_t x;
    int64_t y;
    uint64_t width;
    uint64_t height;
    int64_t value;
    char text[GUI_TEXT_MAX];
};

int64_t gui_register_server(bool scoped);
int64_t gui_audio_request(uint64_t operation,uint64_t value);
struct gui_light_stats { unsigned dim,raise,lowered,raised,kbd_dim,kbd_raise; };
void gui_light_pro121(void);
void gui_light_air61(void);
void gui_light_air71(bool keyboard,bool range);
void gui_light_air72(void);
void gui_light_pro112(void);
void gui_light_start(void);
void gui_light_desktop(bool power_trial);
void gui_light_air62_present(void);
void gui_light_sensors(void);
void gui_light_keyboard(void);
void gui_light_range(void);
void gui_light_audio(void);
struct gui_light_stats gui_light_stop(void);
int64_t gui_brightness(uint64_t percent); /* 0 query; 5..100 set; server only. */
void gui_pointer_initial(unsigned *speed,unsigned *options);
int64_t gui_pointer_config(uint64_t speed,uint64_t options);
int64_t gui_keyboard_mode(uint64_t enabled);
int64_t gui_keyboard_read(struct srv_key_event *event);
int64_t gui_send(const struct gui_message *message);
int64_t gui_recv(struct gui_message *message);
/* Client-only readiness; 1 queued, 0 empty, -1 changed/absent server. */
int64_t gui_client_ready(uint64_t expected_server);
uint32_t gui_client_wait_state(uint64_t server,uint64_t expected_epoch,uint64_t *observed_epoch);
int64_t gui_cancel_wait(void);
/* Server-only combined queue/structured-key/pointer readiness; no dequeue. */
int64_t gui_server_ready(void);
int64_t gui_surface_create(uint64_t owner_pid, uint64_t width, uint64_t height, uint64_t flags);
int64_t gui_surface_destroy(uint64_t pid, uint64_t surface_id);
int64_t gui_surface_blit(uint64_t pid,
    uint64_t surface_id,
    uint64_t x,
    uint64_t y,
    uint64_t width,
    uint64_t height,
    const uint32_t *pixels,
    uint64_t stride);
int64_t gui_surface_copy(uint64_t pid,
    uint64_t surface_id,
    uint64_t x,
    uint64_t y,
    uint64_t width,
    uint64_t height,
    uint32_t *pixels,
    uint64_t stride);
void gui_process_cleanup(uint64_t pid);

/* Read-only presence snapshot; caller holds IF0 until consuming the result. */
bool gui_process_surfaces_owned(uint64_t pid);
#endif
