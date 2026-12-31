#ifndef SRVROS_WAYLAND_CLIPBOARD_H
#define SRVROS_WAYLAND_CLIPBOARD_H

#include <wayland-server.h>
#include <srvros/desk_app.h>

struct wl_resource *clipboard_device(void);
void clipboard_bind(struct wl_client *, void *, uint32_t version, uint32_t id);
void clipboard_focus(struct desk_app *window);
void clipboard_input(uint32_t serial);
int clipboard_recent_input(uint32_t serial);
void clipboard_packet(const struct desk_packet *packet);
int clipboard_pending(void);
void clipboard_pump(void);

#endif
