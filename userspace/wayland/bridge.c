/* Experimental single-client Wayland host. Only this process talks to deskd. */
#include <errno.h>
#include <poll.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <srvros/app_bundle.h>
#include <srvros/desk_connection.h>
#include <srvros/desktop_pointer.h>
#include <srvros/desk_application.h>
#include "document_drop.h"
#include "startup.h"
#include <srvros/profile_session.h>
#ifdef __SRVROS__
#include "dialog_service.h"
#else
/* Linux fixtures run the toolkit-local dialog implementations. */
static int dialog_owns_parent(const struct desk_app *parent) { (void)parent; return 0; }
#endif
#include <srvros/desk_log.h>
#include "outputs.h"
#include "runtime.h"
#include <wayland-server.h>
#include "xdg-server.h"
#include "cursor-server.h"
#include "keyboard.h"
#include "clipboard.h"
#include "drag.h"
#include "buffer.h"
#include "input_region.h"

typedef struct wl_resource Resource;
typedef struct wl_client Client;
struct view {
    struct input_shape input, next_input;
    int input_changed;
    Resource *surface, *xdg, *top, *popup, *attachment, *frame, *submitted;
    struct wl_listener destroyed;
    struct desk_app app;
    struct desk_output_view output;
    struct view *parent, *child, *root;
    Resource *sub, *cached_frame;
    struct view *sub_parent, *stack[MAX_SURFACES], *pending_stack[MAX_SURFACES];
    struct view *latched_stack[MAX_SURFACES];
    int count, pending_count, latched_count, local_x, local_y, next_x, next_y, latched_x, latched_y;
    int desync, cached, cache_alpha, cached_input, cached_mapping;
    struct input_shape cache_input;
    struct buffer_state cache_state;
    uint32_t *cache, cache_w, cache_h;
    int drag_icon, cursor;
    int attach_x, attach_y, offset_x, offset_y;
    uint32_t *bitmap, bitmap_w, bitmap_h, upload_offset;
    uint64_t revision, sent_revision, upload_revision, upload_generation, upload_serial;
    int opened, queued, configured, reconfigure, unmap, dismissed, grab;
    int x, y, alpha;
    int64_t close_requested;
    uint32_t serial, width, height;
    uint32_t state, requested, changed, resize_edge;
    uint64_t resize_press;
    unsigned pointer_shape, sent_shape;
    uint64_t shape_generation;
    uint32_t *image;
    uint32_t raw_width, raw_height;
    struct buffer_state current, pending;
    struct buffer_damage damage, repaint;
    char title[sizeof(((struct desk_packet *)0)->text)];
};

static struct {
    struct desk_connection connection;
    struct wl_display *display;
    struct outputs outputs;
    struct runtime runtime;
    struct view views[MAX_SURFACES], *focus, *hover;
    struct view *cursor, *icon;
    uint64_t image_serial;
    Resource *pointer, *keyboard;
    struct keyboard_state keys;
    struct wl_listener disconnected;
    pid_t child;
    struct desk_open_document drop;
    int drop_fd, size_fd;
    unsigned char text_size, sent_size;
    int private_fd, socket_fd, done, pressed, swallow;
    uint32_t frames, scale, press_serial, enter_serial;
    uint64_t native_press;
} host = {.private_fd = -1, .drop_fd = -1, .size_fd = -1};

#define FOR_VIEWS(v) for (struct view *v = host.views; v < host.views + MAX_SURFACES; v++)

static struct view *lookup(Resource *r) {
    if (r) FOR_VIEWS(v)
        if (r == v->surface || r == v->xdg || r == v->top || r == v->popup || r == v->sub) return v;
    return NULL;
}

static uint32_t now(void) { return (uint32_t)(srv_monotonic_us() / 1000); }

/* This SDK has no peer credentials. Accept exactly the endpoint paired with
 * the descriptor passed to our child. Neither identity nor fd is reusable. */
int srvros_private_peer(int fd, uid_t *uid, gid_t *gid, pid_t *pid) {
    if (fd < 0 || fd != host.private_fd || host.child <= 0) {
        errno = EPERM;
        return -1;
    }
    host.private_fd = -1;
    *uid = getuid();
    *gid = getgid();
    *pid = host.child;
    return 0;
}

static void keyboard_focus(struct view *v);
static void pointer_leave(void);

static void disconnect_client(struct wl_listener *listener, void *data) {
    host.done = 1;
}

static void clear_resource(Resource *r) {
    Resource **ref = wl_resource_get_user_data(r);
    if (ref) *ref = NULL;
}

static Resource *create_version(Client *c, uint32_t id, int version, const struct wl_interface *type,
                                const void *impl, Resource **ref) {
    if (ref && *ref) {
        wl_client_post_implementation_error(c, "only one %s supported", type->name);
        return NULL;
    }
    Resource *r = wl_resource_create(c, type, version, id);
    if (!r) {
        wl_client_post_no_memory(c);
        return NULL;
    }
    if (ref) *ref = r;
    wl_resource_set_implementation(r, impl, ref, clear_resource);
    return r;
}

static Resource *create(Client *c, uint32_t id, const struct wl_interface *type,
                        const void *impl, Resource **ref) {
    return create_version(c, id, 1, type, impl, ref);
}

static void detach(struct wl_listener *listener, void *data) {
    struct view *v = wl_container_of(listener, v, destroyed);
    wl_list_remove(&listener->link);
    v->attachment = NULL;
}

/* A structural change can expose pixels outside the attached buffer.
 * Accumulate until publication succeeds, including across sealed frames. */
static void repaint_all(struct view *v) {
    v->root->repaint = (struct buffer_damage){0, 0, DESK_MAX_WIDTH, DESK_MAX_HEIGHT};
    v->root->app.dirty = 1;
}

#include "subsurface.h"
#include "pointer_image.h"

static void dismiss(struct view *v) {
    if (v->child) dismiss(v->child);
    if (v->popup && !v->dismissed) {
        v->dismissed = 1;
        xdg_popup_send_popup_done(v->popup);
        repaint_all(v);
        if (host.hover == v) pointer_leave();
        outputs_map(&host.outputs, v - host.views, NULL, NULL);
    }
}

static void unmap(struct view *v, int destroying) {
    if (host.icon == v) host.icon = NULL;
    if (host.cursor == v) host.cursor = NULL;
    free(v->bitmap);
    v->bitmap = NULL;
    if (v->sub) sub_detach(v);
    if (destroying) {
        FOR_VIEWS(w) if (w->sub_parent == v) sub_detach(w);
        v->count = v->pending_count = v->latched_count = 0;
    } else {
        struct view *hidden[MAX_SURFACES];
        int count = 0;
        collect_layers(v, hidden, &count, 0);
    }
    drag_forget(v->surface);
    if (v->child) {
        dismiss(v->child);
        v->child->parent = NULL;
        v->child = NULL;
    }
    if (v->parent && v->parent->child == v) v->parent->child = NULL;
    FOR_VIEWS(w) if (w->parent == v) w->parent = NULL;
    if (host.focus == v) keyboard_focus(NULL);
    if (host.hover == v) pointer_leave();
    if (!v->dismissed) repaint_all(v);
    outputs_map(&host.outputs, v - host.views, NULL, NULL);
    if (v->attachment) detach(&v->destroyed, NULL);
    if (v->submitted) wl_resource_destroy(v->submitted);
    if (v->frame) wl_resource_destroy(v->frame);
    free(v->image);
    v->image = NULL;
    v->queued = v->configured = v->unmap = 0;
    v->close_requested = 0;
    v->serial = 0;
    v->state = v->changed = v->requested = v->resize_edge = 0;
    if (v->opened) desk_window_close(&v->app);
}

static void destroy(Client *c, Resource *r) {
    struct view *v = lookup(r);
    if (v && (r == v->top || r == v->popup || r == v->surface)) unmap(v, 1);
    if (r == host.keyboard) keyboard_focus(NULL);
    if (r == host.pointer) pointer_leave();
    wl_resource_destroy(r);
}

#include "positioner.h"

static void attach(Client *c, Resource *r, Resource *buffer, int32_t x, int32_t y) {
    struct view *v = lookup(r);
    v->attach_x = x;
    v->attach_y = y;
    if (((x || y) && (v->xdg || v->sub)) || (buffer && !wl_shm_buffer_get(buffer))) {
        wl_client_post_implementation_error(c, "expected an unshifted shm buffer");
        return;
    }
    if (v->attachment) detach(&v->destroyed, NULL);
    v->unmap = !buffer;
    if (!buffer) return;
    v->attachment = buffer;
    v->destroyed.notify = detach;
    wl_resource_add_destroy_listener(buffer, &v->destroyed);
}

static void damage(Client *c, Resource *r, int32_t x, int32_t y, int32_t w, int32_t h) {
    buffer_damage_add(&lookup(r)->damage, x, y, w, h);
}

static void frame(Client *c, Resource *r, uint32_t id) {
    create(c, id, &wl_callback_interface, NULL, &lookup(r)->frame);
}

static void configure(struct view *v) {
    if (!v->top || !v->xdg || !v->app.width || v->serial) return;
    uint32_t list[4];
    unsigned count = 0;
    if (v->app.focused) list[count++] = XDG_TOPLEVEL_STATE_ACTIVATED;
    if (v->state & DESK_WINDOW_MAXIMIZED) list[count++] = XDG_TOPLEVEL_STATE_MAXIMIZED;
    if (v->state & DESK_WINDOW_FULLSCREEN) list[count++] = XDG_TOPLEVEL_STATE_FULLSCREEN;
    if (v->state & DESK_WINDOW_RESIZING) list[count++] = XDG_TOPLEVEL_STATE_RESIZING;
    struct wl_array states = {.data = list, .size = count * sizeof(*list)};
    v->serial = wl_display_next_serial(host.display);
#ifdef SRVROS_WAYLAND_TEST_TITLES
    desk_log("wayland-test: configured %ux%u fullscreen=%u\n", v->app.width, v->app.height,
             (unsigned)!!(v->state & DESK_WINDOW_FULLSCREEN));
    if (v->state & DESK_WINDOW_FULLSCREEN) desk_log("wayland-test: resize start ms=%u\n", now());
#endif
    xdg_toplevel_send_configure(v->top, v->app.width, v->app.height, &states);
    xdg_surface_send_configure(v->xdg, v->serial);
    v->reconfigure = 0;
}

static void ack(Client *c, Resource *r, uint32_t serial) {
    struct view *v = lookup(r);
    if (!v->serial || v->serial != serial) {
        wl_resource_post_error(r, XDG_SURFACE_ERROR_INVALID_SERIAL, "unknown configure");
        return;
    }
    v->configured = 1;
    v->serial = 0;
    if (v->reconfigure) configure(v);
}

static void buffer_scale(Client *c, Resource *r, int32_t scale) {
    if (scale <= 0) {
        wl_resource_post_error(r, WL_SURFACE_ERROR_INVALID_SCALE, "nonpositive buffer scale");
        return;
    }
    lookup(r)->pending.scale = scale;
}

static void buffer_transform(Client *c, Resource *r, int32_t transform) {
    if (transform < 0 || transform > WL_OUTPUT_TRANSFORM_FLIPPED_270) {
        wl_resource_post_error(r, WL_SURFACE_ERROR_INVALID_TRANSFORM, "invalid buffer transform");
        return;
    }
    lookup(r)->pending.transform = transform;
}

/* Keep the original snapshot, since scale or transform may change on a
 * later commit without another buffer attachment. */
static int apply_mapping(struct view *v, uint32_t w, uint32_t h) {
    if (buffer_size(v->pending, w, h, &v->width, &v->height)) {
        wl_resource_post_error(v->surface, WL_SURFACE_ERROR_INVALID_SIZE,
                               "buffer dimensions must be multiples of scale");
        return -1;
    }
    v->current = v->pending;
    v->raw_width = w;
    v->raw_height = h;
    v->root->app.dirty = 1;
    return 0;
}

static void commit(Client *c, Resource *r) {
    struct view *v = lookup(r);
    struct buffer_damage area = v->damage;
    v->damage = (struct buffer_damage){0};
    if (v->sub && v->sub_parent) { sub_commit(c, v); return; }
    if (!v->xdg) {
        image_commit(c, v);
        if (v->frame) {
            wl_callback_send_done(v->frame, now());
            wl_resource_destroy(v->frame);
        }
        return;
    }
    if (v->input_changed) {
        v->input = v->next_input;
        v->input_changed = 0;
    }
    if (v->unmap) { sub_parent_commit(v); unmap(v, 0); return; }
    if (v->dismissed) return;
    if ((!v->top && !v->popup) || (!v->configured && v->attachment)) {
        wl_client_post_implementation_error(c, "expected configured xdg surface");
        return;
    }
    sub_parent_commit(v);
    if (v->top && (!v->opened || v->app.closing)) v->queued = 1;
    if (v->popup && !v->configured && !v->serial) {
        v->serial = wl_display_next_serial(host.display);
        xdg_popup_send_configure(v->popup, v->x - v->parent->x, v->y - v->parent->y,
                                 v->width, v->height);
        xdg_surface_send_configure(v->xdg, v->serial);
    }
    if (v->attachment) {
        struct wl_shm_buffer *b = wl_shm_buffer_get(v->attachment);
        uint32_t w = wl_shm_buffer_get_width(b), h = wl_shm_buffer_get_height(b);
        int stride = wl_shm_buffer_get_stride(b);
        if (!w || !h || w > DESK_MAX_WIDTH || h > DESK_MAX_HEIGHT || stride < (int)w * 4) {
            wl_client_post_implementation_error(c, "invalid buffer geometry");
            return;
        }
        int alpha = wl_shm_buffer_get_format(b) == WL_SHM_FORMAT_ARGB8888;
        if (!v->image || w != v->raw_width || h != v->raw_height || alpha != v->alpha ||
            v->current.scale != 1 || v->pending.scale != 1 || v->current.transform ||
            v->pending.transform || !area.right || area.left >= w || area.top >= h) {
            area = (struct buffer_damage){0, 0, w, h};
            repaint_all(v);
        }
        if (area.right > w) area.right = w;
        if (area.bottom > h) area.bottom = h;
        if (apply_mapping(v, w, h)) return;
        if (v->top)
            buffer_damage_add(&v->repaint, area.left, area.top,
                              area.right - area.left, area.bottom - area.top);
        else repaint_all(v);
        /* Keep a private snapshot across native surface release and resize.
         * The client may overwrite every byte immediately after release. */
        uint32_t *pixels = realloc(v->image, w * h * 4);
        if (!pixels) {
            wl_client_post_no_memory(c);
            return;
        }
        v->image = pixels;
        v->alpha = alpha;
        wl_shm_buffer_begin_access(b);
        const uint8_t *data = wl_shm_buffer_get_data(b);
        for (uint32_t y = area.top; y < area.bottom; y++)
            memcpy(pixels + y * w + area.left, data + (size_t)y * stride + area.left * 4,
                   (area.right - area.left) * 4);
        wl_shm_buffer_end_access(b);
#ifdef SRVROS_WAYLAND_TEST_TITLES
        if (v->popup) desk_log("wayland-test: popup mapped\n");
        if (v->top && (v->state & DESK_WINDOW_FULLSCREEN))
            desk_log("wayland-test: fullscreen buffer %ux%u ms=%u\n", w, h, now());
#endif
        outputs_map(&host.outputs, v - host.views, v->surface, &v->root->output);
        wl_buffer_send_release(v->attachment);
        detach(&v->destroyed, NULL);
        if (v->top && v->app.focused) keyboard_focus(v);
    } else if (v->image && (v->current.scale != v->pending.scale ||
                            v->current.transform != v->pending.transform)) {
        if (apply_mapping(v, v->raw_width, v->raw_height)) return;
        repaint_all(v);
    }
    if (v->frame) {
        if (v->submitted) {
            wl_client_post_implementation_error(c, "frame still pending");
            return;
        }
        v->submitted = v->frame;
        v->frame = NULL;
        wl_resource_set_user_data(v->submitted, &v->submitted);
        v->root->app.dirty = 1;
    }
}

/* Opacity hints do not change the surface format. */
static void opaque(Client *c, Resource *r, Resource *region) {}

static void region_add(Client *c, Resource *r, int32_t x, int32_t y, int32_t w, int32_t h) {
    shape_update(wl_resource_get_user_data(r), x, y, w, h, 1);
}

static void region_subtract(Client *c, Resource *r, int32_t x, int32_t y, int32_t w, int32_t h) {
    shape_update(wl_resource_get_user_data(r), x, y, w, h, 0);
}

static void input_region(Client *c, Resource *r, Resource *region) {
    struct view *v = lookup(r);
    if (region) {
        struct input_shape *shape = wl_resource_get_user_data(region);
        if (shape->count > MAX_REGION_RECTS) {
            wl_client_post_implementation_error(c, "input region too complex");
            return;
        }
        v->next_input = *shape;
    } else v->next_input = (struct input_shape){.full = 1};
    v->input_changed = 1;
}

static void free_region(Resource *r) { free(wl_resource_get_user_data(r)); }

static void region(Client *c, Resource *r, uint32_t id) {
    static const struct wl_region_interface impl = {
        .destroy = destroy, .add = region_add, .subtract = region_subtract
    };
    struct input_shape *shape = calloc(1, sizeof(*shape));
    if (!shape) { wl_client_post_no_memory(c); return; }
    Resource *res = wl_resource_create(c, &wl_region_interface, 1, id);
    if (!res) { free(shape); wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(res, &impl, shape, free_region);
}

static const struct wl_surface_interface surface_impl = {
    .set_buffer_scale = buffer_scale, .set_buffer_transform = buffer_transform,
    .set_opaque_region = opaque, .set_input_region = input_region,
    .destroy = destroy, .attach = attach, .commit = commit, .damage = damage, .frame = frame
};

static void surface(Client *c, Resource *r, uint32_t id) {
    FOR_VIEWS(v) {
        if (v->sub || v->surface || v->xdg || v->top || v->popup || v->opened) continue;
        *v = (struct view){.root = v, .pending.scale = 1, .input.full = 1};
        create_version(c, id, wl_resource_get_version(r), &wl_surface_interface, &surface_impl, &v->surface);
        return;
    }
    wl_client_post_implementation_error(c, "surface limit reached");
}

static void title(Client *c, Resource *r, const char *value) {
    struct view *v = lookup(r);
    snprintf(v->title, sizeof(v->title), "%s", value);
    if (v->opened && v->app.server) desk_app_title(&v->app, v->title);
#ifdef SRVROS_WAYLAND_TEST_TITLES
    desk_log("wayland-test: title=[%s]\n", v->title);
#endif
}

static void app_id(Client *c, Resource *r, const char *value) {
    /* Desktop identity comes from the native bundle. */
}

/* The native window manager owns sizing. Qt sends advisory bounds even
 * for a resizable window with no maximum. */
static void size_hint(Client *c, Resource *r, int32_t width, int32_t height) {
    if (width < 0 || height < 0)
        wl_resource_post_error(r, XDG_TOPLEVEL_ERROR_INVALID_SIZE, "negative size hint");
}

static void set_parent(Client *c, Resource *r, Resource *parent) {
    struct view *v = lookup(r), *owner = lookup(parent);
    if (owner == v || (owner && owner->parent && (owner->parent == v || owner->parent->parent))) {
        wl_client_post_implementation_error(c, "invalid transient parent");
        return;
    }
    if (!v->opened) v->parent = owner;
}

/* Coalesce setters until the native connection can accept the request.
 * Report only the state deskd actually applied, including native controls. */
static void request_mode(Resource *r, unsigned mode, int enable) {
    struct view *v = lookup(r);
    v->changed |= mode;
    if (enable) v->requested |= mode;
    else v->requested &= ~mode;
}

static void set_maximized(Client *c, Resource *r) { request_mode(r, DESK_WINDOW_MAXIMIZED, 1); }
static void unset_maximized(Client *c, Resource *r) { request_mode(r, DESK_WINDOW_MAXIMIZED, 0); }
static void set_minimized(Client *c, Resource *r) { request_mode(r, DESK_WINDOW_MINIMIZE, 1); }
static void set_fullscreen(Client *c, Resource *r, Resource *output) {
    /* Native policy chooses the output containing the window. */
    request_mode(r, DESK_WINDOW_FULLSCREEN, 1);
}
static void unset_fullscreen(Client *c, Resource *r) { request_mode(r, DESK_WINDOW_FULLSCREEN, 0); }

static void resize(Client *c, Resource *r, Resource *seat, uint32_t serial, uint32_t edge) {
    struct view *v = lookup(r);
    if (edge > 10 || (edge & 3) == 3) {
        wl_resource_post_error(r, XDG_TOPLEVEL_ERROR_INVALID_RESIZE_EDGE, "unknown resize edge");
        return;
    }
    if (!edge || !host.pressed || host.hover != v || drag_active() ||
        serial != host.press_serial || !host.native_press) return;
    v->resize_edge = edge;
    v->resize_press = host.native_press;
    host.native_press = 0;
}

static void send_request(struct view *v) {
    if ((!v->changed && !v->resize_edge) || v->app.opening || v->app.closing || !v->app.generation) return;
    struct desk_packet p = desk_packet_new(DESK_WINDOW_REQUEST);
    p.window = v->app.window;
    p.generation = v->app.generation;
    if (v->changed) {
        p.width = v->changed;
        p.value = v->requested;
    } else {
        p.height = v->resize_edge;
        p.serial = v->resize_press;
    }
    if (desk_send(v->app.server, &p)) return;
    if (v->changed) v->changed = v->requested = 0;
    else v->resize_edge = 0;
}

static const struct xdg_toplevel_interface top_impl = {
    .set_maximized = set_maximized, .unset_maximized = unset_maximized,
    .set_fullscreen = set_fullscreen, .unset_fullscreen = unset_fullscreen,
    .set_minimized = set_minimized, .resize = resize,
    .set_min_size = size_hint, .set_max_size = size_hint, .set_parent = set_parent,
    .destroy = destroy, .set_title = title, .set_app_id = app_id
};

static void toplevel(Client *c, Resource *r, uint32_t id) {
    struct view *v = lookup(r);
    if (v->popup || !v->surface) {
        wl_client_post_implementation_error(c, "invalid toplevel role");
        return;
    }
    create(c, id, &xdg_toplevel_interface, &top_impl, &v->top);
}

static void grab(Client *c, Resource *r, Resource *seat, uint32_t serial) {
    struct view *v = lookup(r);
    if (v->image || v->grab) {
        wl_resource_post_error(r, XDG_POPUP_ERROR_INVALID_GRAB, "late or repeated grab");
        return;
    }
    if (host.focus != v->root || !clipboard_recent_input(serial)) dismiss(v);
    else v->grab = 1;
}

static void popup(Client *c, Resource *r, uint32_t id, Resource *parent, Resource *position) {
    static const struct xdg_popup_interface impl = {.destroy = destroy, .grab = grab};
    struct view *v = lookup(r), *owner = lookup(parent);
    const struct positioner *p = wl_resource_get_user_data(position);
    if (!owner || !owner->image || owner->dismissed || owner->child || !v->surface ||
        v->top || v->popup || v == owner || !p->width || !p->w) {
        wl_client_post_implementation_error(c, "invalid popup parent or positioner");
        return;
    }
    if (!create(c, id, &xdg_popup_interface, &impl, &v->popup)) return;
    v->parent = owner;
    owner->child = v;
    v->root = owner->root;
    v->x = place_axis(p, 0, owner->x, v->root->app.width, &v->width);
    v->y = place_axis(p, 1, owner->y, v->root->app.height, &v->height);
}

static void geometry(Client *c, Resource *r, int32_t x, int32_t y, int32_t w, int32_t h) {
    if (w <= 0 || h <= 0)
        wl_resource_post_error(r, XDG_SURFACE_ERROR_INVALID_SIZE, "invalid window geometry");
    else if (x || y)
        wl_client_post_implementation_error(c, "window margins unsupported");
}

static const struct xdg_surface_interface xdg_impl = {
    .set_window_geometry = geometry,
    .destroy = destroy, .get_toplevel = toplevel, .get_popup = popup, .ack_configure = ack
};

static void role(Client *c, Resource *r, uint32_t id, Resource *s) {
    struct view *v = lookup(s);
    if (!v || v->sub || v->surface != s || v->drag_icon || v->cursor) {
        wl_client_post_implementation_error(c, "unknown surface");
        return;
    }
    create(c, id, &xdg_surface_interface, &xdg_impl, &v->xdg);
}

int drag_claim_icon(Resource *surface) {
    if (!surface) { host.icon = NULL; return 1; }
    struct view *v = lookup(surface);
    if (!v || v->sub || v->xdg || v->cursor || v->surface != surface) return 0;
    if (v->drag_icon) v->offset_x = v->offset_y = 0;
    v->drag_icon = 1;
    host.icon = v;
    return 1;
}

static void cursor(Client *c, Resource *r, uint32_t serial, Resource *s, int32_t x, int32_t y) {
    if (!host.hover || serial != host.enter_serial) return;
    if (!s) {
        host.cursor = NULL;
        host.hover->root->pointer_shape = DESK_SHAPE_HIDDEN;
        return;
    }
    struct view *v = lookup(s);
    if (!v || v->sub || v->xdg || v->drag_icon) {
        wl_resource_post_error(r, WL_POINTER_ERROR_ROLE, "cursor already has a role");
        return;
    }
    v->cursor = 1;
    v->offset_x = image_offset(-(int64_t)x);
    v->offset_y = image_offset(-(int64_t)y);
    v->revision = ++host.image_serial;
    host.cursor = v;
    host.hover->root->pointer_shape = DESK_SHAPE_ARROW;
}

static void pointer(Client *c, Resource *r, uint32_t id) {
    static const struct wl_pointer_interface impl = {.set_cursor = cursor, .release = destroy};
    create_version(c, id, wl_resource_get_version(r), &wl_pointer_interface, &impl, &host.pointer);
}

static void modifiers(void) {
    wl_keyboard_send_modifiers(host.keyboard, wl_display_next_serial(host.display),
                               host.keys.depressed, 0, host.keys.locked, host.keys.extended);
}

static uint32_t input_serial(void) {
    uint32_t serial = wl_display_next_serial(host.display);
    clipboard_input(serial);
    return serial;
}

static void keyboard_focus(struct view *v) {
    if (v && (!v->surface || !v->top || !v->image)) return;
    if (v != host.focus) {
        if (host.focus && host.focus->child) dismiss(host.focus->child);
        if (host.keyboard && host.keys.focused)
            wl_keyboard_send_leave(host.keyboard, wl_display_next_serial(host.display), host.focus->surface);
        keyboard_reset(&host.keys);
        drag_modifier(0);
        host.swallow = 0;
        host.focus = v;
        clipboard_focus(v ? &v->app : NULL);
    }
    if (v && host.keyboard && !host.keys.focused) {
        struct wl_array empty = {0};
        wl_keyboard_send_enter(host.keyboard, input_serial(), v->surface, &empty);
        host.keys.focused = 1;
        modifiers();
    }
}

static void keyboard(Client *c, Resource *r, uint32_t id) {
    static const struct wl_keyboard_interface impl = {.release = destroy};
    Resource *device = create_version(c, id, wl_resource_get_version(r), &wl_keyboard_interface, &impl, &host.keyboard);
    if (!device) return;
    /* Each client gets a private, immediately unlinked file. libwayland
     * duplicates the descriptor while queuing the NUL-terminated map. */
    char name[256];
    int length = snprintf(name, sizeof(name), "%s/keymap-XXXXXX", host.runtime.path);
    if (length < 0 || (size_t)length >= sizeof(name)) {
        wl_client_post_implementation_error(c, "keymap path too long");
        return;
    }
    int fd = mkostemp(name, O_CLOEXEC);
    if (fd < 0 || unlink(name)) goto failed;
    for (size_t offset = 0; offset < sizeof(us_keymap); ) {
        ssize_t n = write(fd, us_keymap + offset, sizeof(us_keymap) - offset);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) goto failed;
        offset += n;
    }
    if (lseek(fd, 0, SEEK_SET) != 0) goto failed;
    wl_keyboard_send_keymap(device, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd, sizeof(us_keymap));
    close(fd);
    keyboard_focus(host.focus);
    return;
failed:
    if (fd >= 0) close(fd);
    wl_client_post_implementation_error(c, "cannot publish keyboard map");
}

static void keyboard_input(const struct desk_packet *packet) {
    struct srv_key_event key;
    memcpy(&key, packet->text, sizeof(key));
    if (!host.keys.focused || key.abi_version != SRV_KEY_EVENT_VERSION ||
        key.struct_size != sizeof(key)) return;
    if (drag_active() && (key.flags & SRV_KEY_DOWN_EVENT) && key.usage == SRV_KEY_ESCAPE) {
        drag_cancel();
        pointer_leave();
        host.swallow = 1;
        return;
    }
    if (key.flags & SRV_KEY_CANCEL) {
        /* Reset held keys and client-side composition after an input gap. */
        struct view *focus = host.focus;
        keyboard_focus(NULL);
        keyboard_focus(focus);
        return;
    }

    int previous_group = host.keys.extended;
    unsigned code = keyboard_transition(&host.keys, &key);
    uint32_t depressed = keyboard_mask(&host.keys, key.modifiers);
    uint32_t locked = (key.modifiers & SRV_KEY_CAPS) ? 2u : 0;
    int changed = previous_group != host.keys.extended || depressed != host.keys.depressed || locked != host.keys.locked;
    int modifier = key.usage == 0x39 || (key.usage >= 0xe0 && key.usage <= 0xe7);
    host.keys.depressed = depressed;
    drag_modifier(!!(key.modifiers & SRV_KEY_SHIFT));
    host.keys.locked = locked;
    /* A modifier transition is followed by its mask. For ordinary keys,
     * resync first if the modifier changed while another app had focus. */
    if (changed && !modifier) modifiers();
    if (code) {
        wl_keyboard_send_key(host.keyboard, input_serial(),
                             (uint32_t)(key.time_us / 1000), code,
                             key.flags & SRV_KEY_DOWN_EVENT ? WL_KEYBOARD_KEY_STATE_PRESSED
                                                           : WL_KEYBOARD_KEY_STATE_RELEASED);
    }
    if (changed && modifier) modifiers();
}

/* The pointer is drawn by deskd, including while outside the source
 * during a drag. A stale enter serial cannot change another surface. */
static void set_shape(Client *c, Resource *r, uint32_t serial, uint32_t shape) {
    if (shape < WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT ||
        shape > WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ZOOM_OUT) {
        wl_resource_post_error(r, WP_CURSOR_SHAPE_DEVICE_V1_ERROR_INVALID_SHAPE, "invalid cursor shape");
        return;
    }
    if (!host.hover || serial != host.enter_serial) return;
    unsigned native = DESK_SHAPE_ARROW;
    switch (shape) {
    case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT: native = DESK_SHAPE_TEXT; break;
    case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER: native = DESK_SHAPE_LINK; break;
    case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_CROSSHAIR: native = DESK_SHAPE_CROSS; break;
    case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_COPY: native = DESK_SHAPE_COPY; break;
    case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_MOVE: native = DESK_SHAPE_MOVE; break;
    case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NO_DROP:
    case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NOT_ALLOWED: native = DESK_SHAPE_FORBIDDEN; break;
    default:
        if (shape >= WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_E_RESIZE &&
            shape <= WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ROW_RESIZE) {
            static const unsigned edges[] = {2,4,6,5,8,10,9,1,3,12,6,5,3,12};
            native = edges[shape - WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_E_RESIZE];
        }
    }
    host.cursor = NULL;
    host.hover->root->pointer_shape = native;
}


static void shape_pointer(Client *c, Resource *r, uint32_t id, Resource *device) {
    static const struct wp_cursor_shape_device_v1_interface impl = {
        .destroy = destroy, .set_shape = set_shape
    };
    if (!device || device != host.pointer) {
        wl_client_post_implementation_error(c, "unknown pointer");
        return;
    }
    create(c, id, &wp_cursor_shape_device_v1_interface, &impl, NULL);
}

static void bind_global(Client *c, void *data, uint32_t version, uint32_t id) {
    static const struct wl_compositor_interface compositor = {.create_surface = surface, .create_region = region};
    static const struct xdg_wm_base_interface wm = {
        .destroy = destroy, .get_xdg_surface = role, .create_positioner = positioner
    };
    static const struct wl_seat_interface seat = {.get_pointer = pointer, .get_keyboard = keyboard};
    static const struct wp_cursor_shape_manager_v1_interface shapes = {
        .destroy = destroy, .get_pointer = shape_pointer
    };
    static const struct wl_subcompositor_interface sub = {
        .destroy = destroy, .get_subsurface = get_subsurface
    };
    if (data == &wl_subcompositor_interface)
        create(c, id, data, &sub, NULL);
    else if (data == &wp_cursor_shape_manager_v1_interface)
        create(c, id, data, &shapes, NULL);
    else if (data == &wl_compositor_interface)
        create_version(c, id, version, data, &compositor, NULL);
    else if (data == &xdg_wm_base_interface)
        create(c, id, data, &wm, NULL);
    else {
        Resource *r = create_version(c, id, version, data, &seat, NULL);
        if (!r) return;
        if (version >= WL_SEAT_NAME_SINCE_VERSION) wl_seat_send_name(r, "seat0");
        wl_seat_send_capabilities(r, WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD);
    }
}

static uint32_t button(uint32_t code, int down) {
    uint32_t serial = input_serial();
    wl_pointer_send_button(host.pointer, serial, now(), code,
        down ? WL_POINTER_BUTTON_STATE_PRESSED : WL_POINTER_BUTTON_STATE_RELEASED);
    return serial;
}

static void pointer_leave(void) {
    if (!host.hover) return;
    drag_cancel();
    if (host.pressed) button(0x110, 0);
    host.pressed = 0;
    wl_pointer_send_leave(host.pointer, wl_display_next_serial(host.display), host.hover->surface);
    host.hover->root->pointer_shape = DESK_SHAPE_ARROW;
    host.cursor = host.icon = NULL;
    host.hover = NULL;
}

static int contains(struct view *v, int x, int y) {
    int64_t sx = (int64_t)x - v->x, sy = (int64_t)y - v->y;
    if (sx < 0 || sy < 0 || sx >= v->width || sy >= v->height) return 0;
    return shape_contains(&v->input, sx, sy);
}

static void input(struct view *v, const struct desk_packet *p) {
    if (p->type == DESK_CONTEXT && p->value) {
        if (host.keyboard && host.focus == v) {
            wl_keyboard_send_key(host.keyboard, input_serial(), now(), 127, WL_KEYBOARD_KEY_STATE_PRESSED);
            wl_keyboard_send_key(host.keyboard, input_serial(), now(), 127, WL_KEYBOARD_KEY_STATE_RELEASED);
        }
        return;
    }
    if (!host.pointer || !v->image) return;
    if (p->type == DESK_POINTER && (p->value & DESK_POINTER_CANCEL)) {
        host.swallow = 0;
        if (host.hover && host.hover->root == v) pointer_leave();
        return;
    }
    int scroll = p->type == DESK_SCROLL;
    if (scroll && (p->generation != v->app.generation ||
                   p->generation != v->app.configure.generation)) return;
    int x = scroll ? (int)p->width : p->x, y = scroll ? (int)p->height : p->y;
    int down = p->type == DESK_POINTER && (p->value & DESK_POINTER_LEFT);
    if (host.swallow && p->type == DESK_POINTER) {
        host.swallow = down;
        return;
    }
    struct view *target = v;
    if (host.pressed && !drag_active()) target = host.hover;
    else {
        struct view *layers[MAX_SURFACES];
        int count = surface_layers(v, layers);
        for (int i = 0; i < count; i++)
            if (contains(layers[i], x, y)) target = layers[i];
        struct view *owner = target;
        while (owner->sub_parent) owner = owner->sub_parent;
        struct view *popup = owner->child;
        if (!drag_active() && (down || p->type == DESK_CONTEXT) && popup &&
            popup->grab && !popup->dismissed) {
            host.swallow = down;
            dismiss(popup);
            return;
        }
    }
    /* A remote offer is already at its release coordinates. Local hover
     * packets cannot change its destination or perform an early drop. */
    if (drag_active() && !host.pressed) {
        if (!down) return;
        drag_cancel();
    }
    if (drag_active()) {
        if (p->type != DESK_POINTER) return;
        drag_motion(contains(target, x, y) ? target->surface : NULL, now(),
                    wl_fixed_from_int(x - target->x), wl_fixed_from_int(y - target->y));
        if (!down) {
            if (p->serial && p->surface) {
                /* The data device owns the release until the other seat
                 * replies. A second release on wl_pointer would end Qt's
                 * drag loop before it receives the confirmed action. */
                if (drag_export(&v->app, p)) host.pressed = 0;
                else drag_cancel();
            } else drag_release();
            pointer_leave();
        }
        return;
    }
    if (!host.pressed && !contains(target, x, y)) {
        pointer_leave();
        return;
    }
    wl_fixed_t sx = wl_fixed_from_int(x - target->x), sy = wl_fixed_from_int(y - target->y);
    if (host.hover != target) {
        pointer_leave();
        host.enter_serial = input_serial();
        wl_pointer_send_enter(host.pointer, host.enter_serial, target->surface, sx, sy);
        host.hover = target;
    }
    wl_pointer_send_motion(host.pointer, now(), sx, sy);
    if (scroll) {
        if (p->y) wl_pointer_send_axis(host.pointer, now(), WL_POINTER_AXIS_VERTICAL_SCROLL,
                                       wl_fixed_from_int(p->y));
        if (p->x) wl_pointer_send_axis(host.pointer, now(), WL_POINTER_AXIS_HORIZONTAL_SCROLL,
                                       wl_fixed_from_int(p->x));
    } else if (p->type == DESK_CONTEXT) {
        button(0x111, 1);
        button(0x111, 0);
    } else if (host.pressed != down) {
        uint32_t serial = button(0x110, down);
        if (down) {
            host.press_serial = serial;
            host.native_press = p->serial;
            drag_grab(target->surface, serial, sx, sy);
        }
        else drag_release();
        host.pressed = down;
    } else if (down) drag_motion(target->surface, now(), sx, sy);
}

/* ARGB8888 uses premultiplied channels. Every pixel in a scaled
 * logical cell has the same background after the previous layer. */
static uint32_t over(uint32_t src, uint32_t background) {
    uint32_t inverse = 255 - (src >> 24);
    uint32_t color = 0;
    for (unsigned shift = 0; shift < 24; shift += 8) {
        unsigned channel = ((src >> shift) & 255) +
            (((background >> shift) & 255) * inverse + 127) / 255;
        color |= (channel > 255 ? 255 : channel) << shift;
    }
    return color;
}

static int present(struct view *v) {
    if (!v->image || v->app.closing || v->app.closed) return 0;
    struct desk_canvas canvas;
    int ready = desk_app_canvas(&v->app, &canvas);
    if (ready <= 0) return ready;
    unsigned scale = desk_canvas_scale(&canvas);
    struct view *layers[MAX_SURFACES];
    int count = surface_layers(v, layers);
    if (!count) return 0;
    struct buffer_damage clip = {0, 0, canvas.width, canvas.height};
    if (count == 1 && v->app.serial && v->app.pending_generation == v->app.generation &&
        !v->app.retry_after && v->repaint.right && v->repaint.right <= (unsigned)canvas.width &&
        v->repaint.bottom <= (unsigned)canvas.height && v->width == (unsigned)canvas.width && v->height == (unsigned)canvas.height)
        clip = v->repaint;
    if (layers[0] != v)
        memset(canvas.pixels, 0, (size_t)canvas.stride * canvas.height * scale * 4);
    for (int i = 0; i < count; i++) {
        struct view *layer = layers[i];
        if (!layer->image) continue;
        int right = clip.right, bottom = clip.bottom;
        int left = clip.left, top = clip.top;
        if (layer != v) {
            if (right > layer->x + (int)layer->width) right = layer->x + layer->width;
            if (bottom > layer->y + (int)layer->height) bottom = layer->y + layer->height;
        }
        if (left < layer->x) left = layer->x;
        if (top < layer->y) top = layer->y;
        for (int y = top; y < bottom; y++) {
            for (int x = left; x < right; x++) {
                unsigned u = x - layer->x, t = y - layer->y;
                uint32_t pixel = (u < layer->width && t < layer->height)
                    ? layer->image[buffer_offset(layer->current, layer->raw_width,
                                                 layer->raw_height, u, t)] : 0;
                uint32_t *cell = canvas.pixels + y * scale * canvas.stride + x * scale;
                uint32_t rgb = (i && layer->alpha && (pixel >> 24) != 255)
                    ? over(pixel, *cell) : pixel & 0xffffff;
                for (unsigned n = 0; n < scale; n++)
                    for (unsigned m = 0; m < scale; m++) cell[n * canvas.stride + m] = rgb;
            }
        }
    }
    struct desk_rect rect = {clip.left, clip.top, clip.right - clip.left, clip.bottom - clip.top};
    int result = desk_app_present_rect(&v->app, rect);
    if (result > 0) {
        v->repaint = (struct buffer_damage){0};
#ifdef SRVROS_WAYLAND_TEST_TITLES
        if (rect.w < canvas.width || rect.h < canvas.height)
            desk_log("wayland-test: damage %d,%d %dx%d\n", rect.x, rect.y, rect.w, rect.h);
        if (v->state & DESK_WINDOW_FULLSCREEN)
            desk_log("wayland-test: published %ux%u ms=%u\n", v->width, v->height, now());
#endif
        for (int i = 0; i < count; i++) {
            struct view *layer = layers[i];
            if (!layer->submitted) continue;
            if (++host.frames == 8) desk_log("wayland: eight frames submitted\n");
            wl_callback_send_done(layer->submitted, now());
            wl_resource_destroy(layer->submitted);
        }
    }
    return result;
}

/* deskd admits one new window at a time. Keep processing other windows
 * while a parent opens or an older dialog waits for its close ACK. */
static int open_next(void) {
    if (host.connection.opening) return 0;
    FOR_VIEWS(v) {
        if (!v->queued || v->opened) continue;
        const char *name = *v->title ? v->title : "Wayland";
        if (v->parent) {
            struct desk_app *parent = &v->parent->app;
            if (!v->parent->opened || parent->opening) continue;
            int busy = 0;
            FOR_VIEWS(w) if (w->opened && w->app.parent_window == parent->window) busy = 1;
            if (busy || dialog_owns_parent(parent)) continue;
            if (desk_window_open_dialog(&host.connection, &v->app, parent, name, 420, 240)) return -1;
        } else if (desk_window_open(&host.connection, &v->app, name, 480, 320)) return -1;
        v->app.open_request.value |= DESK_OPEN_OUTPUT_VIEW | DESK_OPEN_WINDOW_STATE;
        v->app.open_request.surface = v->requested;
        v->changed = v->requested = 0;
        v->opened = 1;
        v->queued = 0;
        break;
    }
    return 0;
}

static int dispose_closed(void) {
#ifdef __SRVROS__
    if (dialog_dispose()) return -1;
#endif
    /* A closed parent can still have closed children awaiting disposal.
     * Connection list order is independent of the Wayland surface slots. */
    int progress;
    do {
        progress = 0;
        FOR_VIEWS(v) {
            if (!v->opened || !v->app.closed) continue;
            int busy = 0;
            FOR_VIEWS(w) if (w->opened && w->app.parent_window == v->app.window) busy = 1;
            if (busy || dialog_owns_parent(&v->app)) continue;
            if (desk_window_dispose(&v->app)) return -1;
            v->opened = 0;
            progress = 1;
        }
    } while (progress);
    return 0;
}

static int desktop(void) {
    if (open_next()) return -1;
    for (int i = 0; i < 32 && host.connection.windows; i++) {
        struct desk_packet p;
        struct desk_app *window;
        int event = desk_connection_poll(&host.connection, &window, &p);
        if (event < 0) {
            struct desk_app *a = host.connection.windows;
            desk_log("wayland: connection failure child=%d opening=%d pending=%llu\n",
                     host.child, a->opening, (unsigned long long)a->pending);
            return -1;
        }
        if (!event) break;
        if (event != 1) continue;
        if (!window) return -1;
#ifdef __SRVROS__
        if (dialog_event(window, &p)) continue;
#endif
        struct view *v = wl_container_of(window, v, app);
        if (p.type == DESK_WINDOW_FAILED || (p.type == DESK_OPEN_REPLY && p.value != DESK_OPEN_OK)) {
            /* A refused dialog must not take its parent document down. */
            if (!v->app.parent_window) return -1;
            v->dismissed = 1;
            if (v->top) xdg_toplevel_send_close(v->top);
            continue;
        }
        if (p.type == DESK_PREFERENCES && window->preferences_valid && !window->parent_window) {
            host.text_size = window->preferences.text_size;
        } else if (p.type == DESK_OPEN_DOCUMENT) {
            if (desk_open_document_receive(&host.drop, &p) == 1) {
                struct editor_document record = {.identity=host.drop.identity};
                strcpy(record.path, host.drop.path);
                int accepted = host.drop_fd >= 0 && !window->parent_window && !v->child &&
                    !dialog_owns_parent(window) &&
                    !v->close_requested && write(host.drop_fd, &record, sizeof(record)) == sizeof(record);
                desk_open_document_finish(&host.drop, accepted);
            }
        } else if (p.type == DESK_OUTPUT_VIEW || p.type == DESK_CONFIGURE) {
            if (p.type == DESK_OUTPUT_VIEW) {
                memcpy(&v->output, p.text, sizeof(v->output));
                host.outputs.view = v->output;
            }
            host.scale = window->scale;
            if (outputs_refresh(&host.outputs, host.display, host.scale, 1)) return -1;
            if (p.type == DESK_CONFIGURE) {
                v->state = p.serial;
                v->reconfigure = 1;
                configure(v);
            }
        } else if (p.type == DESK_WINDOW_STATE) {
            if (p.generation == window->generation) {
                v->state = p.value;
                v->reconfigure = 1;
                configure(v);
            } else if (p.generation == window->configure.generation) {
                window->configure.serial = p.value;
            }
        } else if (p.type == DESK_TEXT_DROP) {
            if (!p.width || (v->top && !v->child && !dialog_owns_parent(window) &&
                             !v->close_requested && contains(v, p.x, p.y)))
                drag_packet(window, v->surface, &p);
        } else if (p.type == DESK_POINTER || p.type == DESK_SCROLL || p.type == DESK_CONTEXT) {
            input(v, &p);
        } else if (p.type == DESK_FOCUS) {
            if (v->configured || v->serial) {
                v->reconfigure = 1;
                configure(v);
            }
            if (window->focused) keyboard_focus(v);
            else if (host.focus == v) keyboard_focus(NULL);
        } else if (p.type == DESK_KEY && host.focus == v) keyboard_input(&p);
        else if (p.type == DESK_CLOSE_REQUEST && v->top) {
            v->close_requested = srv_monotonic_us() + 2000000;
            xdg_toplevel_send_close(v->top);
        } else if (p.type == DESK_CLOSE_ACK && v->top && !v->dismissed && !v->queued) {
            xdg_toplevel_send_close(v->top);
        } else clipboard_packet(&p);
    }
    if (host.size_fd >= 0 && host.sent_size != host.text_size) {
        ssize_t n = write(host.size_fd, &host.text_size, 1);
        if (n == 1) host.sent_size = host.text_size;
        else if (errno != EINTR && errno != EAGAIN) {
            close(host.size_fd);
            host.size_fd = -1;
        }
    }
    desk_open_document_tick(&host.drop, host.connection.server);
    drag_pump();
    clipboard_pump();
    if (dispose_closed()) return -1;
#ifdef __SRVROS__
    dialog_pump(host.focus ? &host.focus->app : NULL);
#endif
    FOR_VIEWS(v) {
        if (!v->opened) continue;
        /* xdg-shell has no cancel reply. If the window remains mapped
         * (for example a save prompt), let deskd offer close again. */
        if (v->close_requested && srv_monotonic_us() >= v->close_requested &&
            !v->app.closing && !desk_app_cancel_close(&v->app)) v->close_requested = 0;
        send_request(v);
        send_cursor(v);
        if (present(v) < 0) return -1;
    }
    return 0;
}

static int start_client(const char *path, char *document) {
    struct desk_file_identity identity;
    if (desk_identity_parse(document ? getenv(DESK_DOCUMENT_ID_ENV) : NULL, &identity)) return -1;
#ifdef __SRVROS__
    struct srv_profile_session session;
    struct srv_profile_environment profile;
    if (!srv_profile_session_from_env(&session) ||
        !srv_profile_environment_init(&profile, &session, "/fat/bin:/bin")) return -1;
#endif
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair)) return -1;
    char socket_env[40];
    snprintf(socket_env, sizeof(socket_env), "WAYLAND_SOCKET=%d", pair[1]);
    const char *root = getenv(SRV_BUNDLE_ROOT_ENV);
    char bundle[sizeof(SRV_BUNDLE_ROOT_ENV) + SRV_BUNDLE_PATH];
    if (root) snprintf(bundle, sizeof(bundle), SRV_BUNDLE_ROOT_ENV "=%s", root);
    char tmp[sizeof("TMPDIR=") + sizeof(host.runtime.path)];
    char runtime[sizeof("XDG_RUNTIME_DIR=") + sizeof(host.runtime.path)];
    snprintf(tmp, sizeof(tmp), "TMPDIR=%s", host.runtime.path);
    snprintf(runtime, sizeof(runtime), "XDG_RUNTIME_DIR=%s", host.runtime.path);
    int drop[2] = {-1, -1};
    int sizes[2] = {-1, -1};
    char drop_env[48], size_env[48];
    int editor = root && (!strcmp(root, SRV_BUNDLE_SYSTEM_ROOT "/GtkEditor.app") ||
                          !strcmp(root, SRV_BUNDLE_SYSTEM_ROOT "/QtEditor.app"));
    if (editor || (root && !strcmp(root, SRV_BUNDLE_SYSTEM_ROOT "/ImageViewer.app"))) {
        if (pipe2(drop, O_NONBLOCK)) {
            close(pair[0]);
            close(pair[1]);
            return -1;
        }
        snprintf(drop_env, sizeof(drop_env), EDITOR_DROP_ENV "=%d", drop[0]);
    }
    if (editor && !pipe2(sizes, O_NONBLOCK))
        snprintf(size_env, sizeof(size_env), EDITOR_SIZE_ENV "=%d", sizes[0]);
    /* Eight bridge entries, the validated desktop profile and a terminator.
     * Keep the bundle's private TMPDIR even in a local account session. */
    char *env[9 + SRV_PROFILE_ENV_CAPACITY] = {socket_env, tmp, runtime};
    int count = 3;
    char tag[sizeof(DESK_DOCUMENT_ID_ENV) + DESK_DOCUMENT_ID_LENGTH + 1] = DESK_DOCUMENT_ID_ENV "=";
    if (identity.device) {
        desk_identity_format(tag + sizeof(DESK_DOCUMENT_ID_ENV), identity);
        env[count++] = tag;
    }
    if (root) env[count++] = bundle;
    if (drop[0] >= 0) env[count++] = drop_env;
    if (sizes[0] >= 0) env[count++] = size_env;
#ifdef __SRVROS__
    for (unsigned i = 0; i < profile.count; ++i)
        if (strncmp(profile.envp[i], "TMPDIR=", 7)) env[count++] = profile.envp[i];
    int dialog_fd = -1;
    char dialog_env[48];
    if (!dialog_channel(&dialog_fd)) {
        snprintf(dialog_env, sizeof(dialog_env), SRV_DOCUMENT_DIALOG_ENV "=%d", dialog_fd);
        env[count++] = dialog_env;
    }
#endif
    char *argv[] = {(char *)path, document, NULL};
    posix_spawn_file_actions_t actions;
    int err = posix_spawn_file_actions_init(&actions);
    if (!err) {
        err = posix_spawn_file_actions_addclose(&actions, pair[0]);
        if (!err && drop[1] >= 0) err = posix_spawn_file_actions_addclose(&actions, drop[1]);
        if (!err && sizes[1] >= 0) err = posix_spawn_file_actions_addclose(&actions, sizes[1]);
        if (!err) err = posix_spawn(&host.child, path, &actions, NULL, argv, env);
        posix_spawn_file_actions_destroy(&actions);
    }
    close(pair[1]);
#ifdef __SRVROS__
    if (dialog_fd >= 0) close(dialog_fd);
#endif
    if (drop[0] >= 0) close(drop[0]);
    host.drop_fd = drop[1];
    if (sizes[0] >= 0) close(sizes[0]);
    host.size_fd = sizes[1];
    if (err) {
        close(pair[0]);
        errno = err;
        return err == ENOMEM ? WAYLAND_STARTUP_NOMEM : -1;
    }
    if (runtime_record(&host.runtime, host.child)) {
        close(pair[0]);
        return -1;
    }
    int flags = fcntl(pair[0], F_GETFL);
    if (flags < 0 || fcntl(pair[0], F_SETFL, flags | O_NONBLOCK)) {
        close(pair[0]);
        return -1;
    }
    host.socket_fd = host.private_fd = pair[0];
    Client *client = wl_client_create(host.display, pair[0]);
    if (!client) {
        close(pair[0]);
        return -1;
    }
    host.disconnected.notify = disconnect_client;
    wl_client_add_destroy_listener(client, &host.disconnected);
    return 0;
}

static int dispatch_timeout(void) {
#ifdef __SRVROS__
    /* SrvrOS implements this local socketpair as a nonblocking duplex
     * pipe. Wait atomically for the client stream or native GUI input
     * when idle. Keep short retries for transfers, output and teardown. */
    if (!host.done && host.connection.windows && !drag_pending() && !clipboard_pending() &&
        !host.drop.reply_pending) {
        FOR_VIEWS(v) if (v->upload_serial || v->close_requested || v->changed || v->resize_edge) return 10;
        struct srv_gui_wait request = {
            .count = 1, .deadline_us = srv_monotonic_us() + 100000,
            .fds = {{.fd = host.socket_fd, .events = POLLIN}}
        };
        if (!dialog_interest(&request)) return 10;
        if (desk_connection_wait_io(&host.connection, &request) >= 0) {
#ifdef SRVROS_WAYLAND_TEST_TITLES
            static int reported;
            if (!reported) { desk_log("wayland-test: native idle wait\n"); reported = 1; }
#endif
            return 0;
        }
    }
#endif
    return 10;
}

static int run(const char *path, char *document) {
    wl_list_init(&host.outputs.monitors);
    if (outputs_refresh(&host.outputs, host.display, host.scale, 1)) return -1;
    const struct wl_interface *globals[] = {
        &wl_compositor_interface, &wl_subcompositor_interface, &xdg_wm_base_interface, &wl_seat_interface, &wp_cursor_shape_manager_v1_interface
    };
    for (unsigned i = 0; i < sizeof(globals)/sizeof(*globals); i++) {
        int version = globals[i] == &wl_compositor_interface ? 3 :
                      globals[i] == &wl_seat_interface ? 2 : 1;
        if (!wl_global_create(host.display, globals[i], version, (void *)globals[i], bind_global)) return -1;
    }
    if (!wl_global_create(host.display, &wl_data_device_manager_interface, 3, NULL, clipboard_bind)) return -1;
    if (wl_display_init_shm(host.display)) return -1;
    int launched = start_client(path, document);
    if (launched) return launched;
    signal(SIGPIPE, SIG_IGN);
    struct wl_event_loop *loop = wl_display_get_event_loop(host.display);
    while (!host.done) {
        if (desktop() < 0) return -1;
        if (outputs_refresh(&host.outputs, host.display, host.scale, 0)) return -1;
        wl_display_flush_clients(host.display);
        if (!host.done && wl_event_loop_dispatch(loop, dispatch_timeout()) < 0 && errno != EINTR) return -1;
    }
    return 0;
}

/* Keep the owning process alive until deskd has finished copying any sealed
 * surface. The connection runtime bounds missing releases and close replies. */
static int retire(void) {
    FOR_VIEWS(v) if (v->opened) desk_window_close(&v->app);
    while (host.connection.windows) {
        if (dispose_closed()) return -1;
        if (!host.connection.windows) break;
        struct desk_packet event;
        struct desk_app *window;
        int result = desk_connection_poll(&host.connection, &window, &event);
        if (result < 0) return -1;
        if (!result) srv_sleep_ticks(1);
    }
    return 0;
}

static int reap_child(void) {
    if (host.child > 0) {
        int status = 0;
        for (int i = 0; i < 100; i++) {
            pid_t pid = waitpid(host.child, &status, WNOHANG);
            if (pid == host.child) {
                desk_log("wayland: child reaped status=%d\n", status);
                return status != 0;
            }
            if (pid < 0 && errno != EINTR) return 1;
            srv_sleep_ticks(1);
        }
        kill(host.child, SIGKILL);
        waitpid(host.child, NULL, 0);
    }
    return 1;
}

int main(int argc, char **argv) {
    char path[SRV_BUNDLE_PATH];
    const char *root = getenv(SRV_BUNDLE_ROOT_ENV);
    const char *client = NULL;
    char *document = NULL;
    if (root) {
        /* A bundle owns its executable. Only the optional absolute document
         * path comes from the caller, as a single unmodified argument. */
        if (argc > 2 || (argc == 2 && argv[1][0] != '/')) return 1;
        if (argc == 2) document = argv[1];
        int n = snprintf(path, sizeof(path), "%s/Contents/bin/client", root);
        if (n <= 0 || (size_t)n >= sizeof(path)) return 1;
        client = path;
    } else if (argc == 2 && argv[1][0] == '/') {
        client = argv[1];
    } else {
        return 1;
    }
    if (runtime_create(&host.runtime)) {
        desk_log("wayland: private runtime unavailable\n");
        return 1;
    }
    desk_connection_init(&host.connection);
    host.display = wl_display_create();
    int result = host.display ? run(client, document) : -1;
    if (result == WAYLAND_STARTUP_NOMEM) desk_log("wayland: client launch refused, insufficient memory\n");
    else if (result) desk_log("wayland: bridge failed errno=%d\n", errno);
    if (host.drop_fd >= 0) close(host.drop_fd);
    if (host.size_fd >= 0) close(host.size_fd);
#ifdef __SRVROS__
    dialog_shutdown();
#endif
    if (host.display) {
        wl_display_destroy_clients(host.display);
        outputs_finish(&host.outputs);
        wl_display_destroy(host.display);
    }
    if (retire()) {
        desk_log("wayland: retirement failed\n");
        result = -1;
    }
    FOR_VIEWS(v) { free(v->image); free(v->cache); free(v->bitmap); }
    /* A refused spawn has no child. Keep the launch error through cleanup. */
    if (host.child > 0 && reap_child()) result = -1;
    if (runtime_remove(&host.runtime)) {
        desk_log("wayland: private runtime cleanup failed\n");
        result = -1;
    }
    return result == WAYLAND_STARTUP_NOMEM ? result : result != 0;
}
