#ifndef SRVROS_WAYLAND_OUTPUTS_H
#define SRVROS_WAYLAND_OUTPUTS_H

#include <stdint.h>
#include <wayland-server-core.h>

#define MAX_OUTPUTS 8

/* Complete desktop snapshot in logical pixels. IDs are stable across
 * reordering and reconnect. The desktop knows where the window is. */
struct monitor {
    uint32_t id;
    int32_t x, y, width, height;
    int intersects;
};

/* Return the number connected, including zero, or -1 if unavailable. */
int desktop_outputs(struct monitor layout[MAX_OUTPUTS], uint32_t scale);
int framebuffer_output(struct monitor *primary, uint32_t scale);

struct outputs {
    struct wl_list monitors;
    struct wl_resource *mapped;
    int64_t next_poll;
};

void outputs_map(struct outputs *outputs, struct wl_resource *surface);
int outputs_refresh(struct outputs *outputs, struct wl_display *display, uint32_t scale, int force);
void outputs_finish(struct outputs *outputs);

#endif
