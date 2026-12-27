#pragma once
#include <wayland-server.h>
#include <srvros/desk_app.h>

#define DRAG_TYPES 32
#define DRAG_MIME 128
struct source {
    const char *type; /* preferred clipboard encoding */
    int used, has_actions;
    uint32_t actions, count;
    char mime[DRAG_TYPES][DRAG_MIME];
};

void drag_start(struct wl_client *, struct wl_resource *device, struct wl_resource *source,
                struct wl_resource *origin, struct wl_resource *icon, uint32_t serial);
void drag_source_actions(struct wl_client *, struct wl_resource *, uint32_t);
void drag_grab(struct wl_resource *origin, uint32_t serial, wl_fixed_t x, wl_fixed_t y);
int drag_active(void);
void drag_motion(struct wl_resource *target, uint32_t time, wl_fixed_t x, wl_fixed_t y);
void drag_release(void);
void drag_cancel(void);
void drag_forget(struct wl_resource *);
int drag_claim_icon(struct wl_resource *);

void drag_modifier(int move);
int drag_export(struct desk_app *, const struct desk_packet *);
void drag_packet(struct desk_app *, struct wl_resource *surface, const struct desk_packet *);
int drag_pending(void);
void drag_pump(void);
