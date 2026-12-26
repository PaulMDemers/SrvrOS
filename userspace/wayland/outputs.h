#ifndef SRVROS_WAYLAND_OUTPUTS_H
#define SRVROS_WAYLAND_OUTPUTS_H

#include <stdint.h>
#include <wayland-server-core.h>

#include <srvros/desktop_protocol.h>
#include <srvros/display_layout.h>

#define MAX_OUTPUTS SRV_DISPLAY_SLOTS

/* Complete desktop snapshot in logical pixels. IDs are stable across
 * reordering and reconnect. The desktop knows where the window is. */
struct monitor {
    uint32_t id;
    int32_t x, y, width, height;
    int intersects;
};

/* Return the number connected, including zero, or -1 if unavailable. */
int desktop_outputs(struct monitor layout[MAX_OUTPUTS], uint32_t scale,
                    const struct desk_output_view *view);
int framebuffer_outputs(struct monitor layout[MAX_OUTPUTS], uint32_t scale,
                        const struct desk_output_view *view);

#define MAX_SURFACES 12
struct outputs {
    struct wl_list monitors;
    struct wl_resource *mapped[MAX_SURFACES];
    const struct desk_output_view *windows[MAX_SURFACES];
    int64_t next_poll;
    struct desk_output_view view;
};

void outputs_map(struct outputs *outputs, int slot, struct wl_resource *surface,
                 const struct desk_output_view *view);
int outputs_refresh(struct outputs *outputs, struct wl_display *display, uint32_t scale, int force);
void outputs_finish(struct outputs *outputs);

#endif
