#ifndef DESKD_SCENE_H
#define DESKD_SCENE_H
#include <srvros/desktop_preferences.h>
#include <srvros/display_layout.h>
#include <srvros/desktop_protocol.h>
#include <srvros/desktop_pointer.h>
#include <srvros/desk_render.h>
#include <srvros/desk_menu.h>
#include <srvros/desk_popup.h>
#include <srvros/desk_palette.h>
#include "notification_view.h"
#define DESKD_WINDOWS DESK_MAX_WINDOWS
struct desktop_window {
    struct desk_rect frame;
    const uint32_t *pixels;
    unsigned scale;
    /* maximized stores DESK_WINDOW_MAXIMIZED and DESK_WINDOW_FULLSCREEN.
     * Both bits mean restore to maximized on leaving fullscreen. */
    int width,height,visible,minimized,application,maximized,dialog;
    uint64_t z;
    struct desk_rect restore;
    char title[96];
};
struct desktop_bitmap {
    uint32_t *pixels;
    int x,y;
    unsigned width,height;
};

struct desktop_scene {
    const struct desktop_bitmap *pointer_image;
    struct desktop_window windows[DESKD_WINDOWS]; /* Inline compatibility storage. */
    struct desktop_window **records;
    int capacity,*order;
    int focus,cursor_x,cursor_y,cursor_shape,trackpad_trial,apps,sound_visible;
    unsigned cursor_icon,cursor_scale;
    struct desk_menu menu;
    struct desk_popup context;
    struct desktop_notice_view notifications;
    struct desk_palette launcher;
    int launcher_open;
    unsigned snap_preview;
    struct desk_rect snap_frame;
    struct desk_calendar calendar;
    struct desk_ui calendar_ui;
    struct desk_button calendar_today,calendar_close;
    struct desk_rect calendar_frame;
    int calendar_open;
    char calendar_date[64],calendar_zone[32];
    uint64_t stack_serial;
    char notice[96],clock[64],battery[32],wifi[24];
    int automatic_test;
    unsigned connection_frame;
    int wallpaper;
    const uint32_t *wallpaper_pixels;
    unsigned wallpaper_width,wallpaper_height,wallpaper_layout,wallpaper_output_scale;
    struct desk_theme theme;
    char io_status[160],io_check[160],io_next[160];
};
enum desktop_resize_edge { DESKTOP_RESIZE_LEFT=1, DESKTOP_RESIZE_RIGHT=2,
    DESKTOP_RESIZE_TOP=4, DESKTOP_RESIZE_BOTTOM=8 };
unsigned desktop_resize_hit(struct desk_rect frame,int x,int y);
int desktop_window_resize(int screen_width,int screen_height,struct desk_rect original,
    unsigned edges,int64_t dx,int64_t dy,struct desk_rect *result);
enum desktop_window_control { DESKTOP_CLOSE=1,DESKTOP_MAXIMIZE,DESKTOP_MINIMIZE };
struct desk_rect desktop_window_control_rect(struct desk_rect frame,unsigned control);
unsigned desktop_titlebar_hit(struct desk_rect frame,int standard,int x,int y);
enum desktop_placement { DESKTOP_TILE_LEFT=1,DESKTOP_TILE_RIGHT,DESKTOP_CENTER,DESKTOP_MAXIMIZE_PLACEMENT };
/* Pure geometry: keep decorated windows below the menu and above the dock,
 * honor client surface bounds, and leave output unchanged if there is no room. */
/* Slot numbers survive reordering. A zero rectangle is disconnected. */
struct desktop_layout { struct desk_rect views[SRV_DISPLAY_SLOTS]; };
void desktop_project(struct desktop_layout *layout,const struct srv_display_layout *physical,
                     unsigned pw,unsigned ph,int width,int height);
unsigned desktop_nearest(const struct desktop_layout *layout,int x,int y);
void desktop_project_point(const struct desktop_layout *layout,int *x,int *y);
/* Legacy two-column layout, before the kernel supplied rectangles. */
struct desk_rect desktop_viewport(int width,int height,int pair,int64_t anchor);
int desktop_place_in(struct desk_rect viewport,struct desk_rect original,
    unsigned placement,struct desk_rect *result);
int desktop_window_placement(int screen_width,int screen_height,struct desk_rect original,
    unsigned placement,struct desk_rect *result);
void desktop_snap_damage(struct desk_damage *damage,struct desk_rect frame);
unsigned desktop_snap_trigger(int width,int height,int x,int y);
int desktop_drag_restore(int width,int height,struct desk_rect placed,struct desk_rect restore,int *grabx,int graby,int x,int y,struct desk_rect *result);
/* Movement may put content outside the output. Keep a useful titlebar segment
 * below the menu and above the dock; do not resize or allocate a surface. */
int desktop_window_drag(int width,int height,struct desk_rect original,
    int64_t x,int64_t y,struct desk_rect *result);
struct desk_rect desktop_wifi_rect(int width,const char *clock);
struct desk_rect desktop_battery_rect(int width,const char *clock);
struct desk_rect desktop_sound_rect(int width,const char *clock);
struct desk_rect desktop_alert_rect(int width,const char *clock);
struct desk_rect desktop_clock_rect(int width,const char *clock);
struct desk_rect desktop_cursor_bounds(const struct desktop_scene *s);
void desktop_cursor_draw(struct desk_canvas *c,int x,int y,unsigned icon,unsigned scale,unsigned resize_edges);
static inline struct desk_rect desktop_connection_track(int width,int height) {
    return (struct desk_rect){width-192,height-96,160,4};
}
void desktop_draw(struct desk_canvas *c,const struct desktop_scene *s);
/* Borrow one desktop_stack() result for an immutable frame's damage clips.
 * Occlusion=0 retains the unculled pixel oracle; neither path allocates or
 * changes scene/cache lifetime. Order must cover desktop_capacity(s) entries. */
/* Returns zero without drawing if the ordinary renderer is needed. */
int desktop_draw_translation(struct desk_canvas *,const struct desktop_scene *,const int *order);
void desktop_draw_ordered(struct desk_canvas *c,const struct desktop_scene *s,
    const int *order,int occlusion);
/* Registry/scratch storage belongs to the compositor. Scene code never allocates. */
#define desktop_window_at(s,i) ((s)->records?(s)->records[(i)]:&(s)->windows[(i)])
static inline struct desk_rect desktop_body(struct desk_rect frame) {
    return (struct desk_rect){frame.x+1,frame.y+44,frame.w-2,frame.h-45};
}
static inline int desktop_fullscreen_at(const struct desktop_scene *s,int x,int y) {
    if(s->focus<0)return 0;
    const struct desktop_window *w=desktop_window_at(s,s->focus);
    return (w->maximized&DESK_WINDOW_FULLSCREEN) && desk_widget_contains(desktop_body(w->frame),x,y);
}
static inline int desktop_capacity(const struct desktop_scene *s) { return s->capacity?s->capacity:DESKD_WINDOWS; }
struct desktop_scroll_trial { unsigned up,down,secondary; };
void desktop_scroll_feedback(struct desktop_scene *,struct desktop_scroll_trial *,int wheel_y,int secondary);
void desktop_stack(const struct desktop_scene *scene,int *order);
struct desktop_dock_entry {
    unsigned application,windows,minimized;
    int active;
    struct desk_rect frame;
};
/* Pinned apps first, then other admitted apps; one entry per catalog app,
 * independent of the number of windows. No allocation or retained pointers. */
unsigned desktop_dock_entries(const struct desktop_scene *,int width,int height,
    struct desktop_dock_entry entries[DESK_APP_COUNT]);
struct desk_rect desktop_dock_frame(const struct desktop_scene *,int width,int height);
unsigned desktop_dock_hit(const struct desktop_scene *,int width,int height,int x,int y);
#endif
