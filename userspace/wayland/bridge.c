/* Experimental single-client Wayland host. Only this process talks to deskd. */
#include <errno.h>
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
#include <srvros/desk_log.h>
#include <srvros/gfx.h>
#include <wayland-server.h>
#include "xdg-server.h"
#include "cursor-server.h"
#include "keyboard.h"

typedef struct wl_resource Resource;
typedef struct wl_client Client;
static struct {
    struct desk_connection connection;
    struct desk_app app;
    struct wl_display *display;
    struct wl_list outputs;
    int32_t output_width, output_height;
    int mapped;
    char runtime[224];
    struct stat runtime_stat;
    Resource *surface, *xdg, *top, *pointer, *attachment, *frame, *submitted;
    Resource *keyboard;
    struct keyboard_state keys;
    struct wl_listener disconnected, destroyed;
    pid_t child;
    int private_fd, done, opened, configured, resize, entered, pressed;
    uint32_t serial, width, height, frames;
    int64_t close_deadline;
    uint32_t *image;
    char title[sizeof(((struct desk_packet *)0)->text)];
} host = {.private_fd = -1};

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

static void keyboard_focus(int focus);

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

static void destroy(Client *c, Resource *r) {
    if (r == host.surface || r == host.top) keyboard_focus(0);
    if (r == host.surface) host.mapped = 0;
    wl_resource_destroy(r);
}

static void detach(struct wl_listener *listener, void *data) {
    wl_list_remove(&listener->link);
    host.attachment = NULL;
}

static void attach(Client *c, Resource *r, Resource *buffer, int32_t x, int32_t y) {
    /* Qt drops the xdg role, unmaps with a null attachment, then destroys
     * the wl_surface. Only accept that sequence for the retiring window. */
    if (!buffer && !x && !y && host.opened && !host.top && !host.xdg) {
        if (host.attachment) detach(&host.destroyed, NULL);
        return;
    }
    if (!buffer || x || y || !wl_shm_buffer_get(buffer)) {
        wl_client_post_implementation_error(c, "expected an unshifted shm buffer");
        return;
    }
    if (host.attachment) detach(&host.destroyed, NULL);
    host.attachment = buffer;
    host.destroyed.notify = detach;
    wl_resource_add_destroy_listener(buffer, &host.destroyed);
}

static void damage(Client *c, Resource *r, int32_t x, int32_t y, int32_t w, int32_t h) {
    /* Always copy the entire committed buffer. */
}

static void frame(Client *c, Resource *r, uint32_t id) {
    create(c, id, &wl_callback_interface, NULL, &host.frame);
}

static void configure(void) {
    if (!host.top || !host.xdg || !host.app.width || host.serial) return;
    struct wl_array states = {0};
    host.serial = wl_display_next_serial(host.display);
    xdg_toplevel_send_configure(host.top, host.app.width, host.app.height, &states);
    xdg_surface_send_configure(host.xdg, host.serial);
    host.resize = 0;
}

static void ack(Client *c, Resource *r, uint32_t serial) {
    if (!host.serial || host.serial != serial) {
        wl_resource_post_error(r, XDG_SURFACE_ERROR_INVALID_SERIAL, "unknown configure");
        return;
    }
    host.configured = 1;
    host.serial = 0;
    if (host.resize) configure();
}

static void set_mapped(int mapped) {
    if (host.mapped == mapped) return;
    host.mapped = mapped;
    Resource *output;
    wl_resource_for_each(output, &host.outputs) {
        if (mapped) wl_surface_send_enter(host.surface, output);
        else wl_surface_send_leave(host.surface, output);
    }
}

static void commit(Client *c, Resource *r) {
    if (host.opened && !host.top && !host.xdg && !host.attachment && !host.frame) {
        set_mapped(0);
        return;
    }
    if (!host.top || !host.xdg || (!host.configured && host.attachment)) {
        wl_client_post_implementation_error(c, "expected configured xdg_toplevel");
        return;
    }
    if (!host.opened) {
        const char *name = *host.title ? host.title : "Wayland";
        if (desk_window_open(&host.connection, &host.app, name, 480, 320)) {
            wl_client_post_implementation_error(c, "cannot open native window");
            return;
        }
        host.opened = 1;
    }
    if (host.attachment) {
        struct wl_shm_buffer *b = wl_shm_buffer_get(host.attachment);
        uint32_t w = wl_shm_buffer_get_width(b), h = wl_shm_buffer_get_height(b);
        int stride = wl_shm_buffer_get_stride(b);
        if (!w || !h || w > DESK_MAX_WIDTH || h > DESK_MAX_HEIGHT || stride < (int)w * 4) {
            wl_client_post_implementation_error(c, "invalid buffer geometry");
            return;
        }
        /* Keep a private snapshot across native surface release and resize.
         * The client may overwrite every byte immediately after release. */
        uint32_t *pixels = realloc(host.image, w * h * 4);
        if (!pixels) {
            wl_client_post_no_memory(c);
            return;
        }
        host.image = pixels;
        host.width = w;
        host.height = h;
        wl_shm_buffer_begin_access(b);
        const uint8_t *data = wl_shm_buffer_get_data(b);
        for (uint32_t y = 0; y < h; y++)
            memcpy(pixels + y * w, data + y * stride, w * 4);
        wl_shm_buffer_end_access(b);
        set_mapped(1);
        wl_buffer_send_release(host.attachment);
        detach(&host.destroyed, NULL);
        host.app.dirty = 1;
        keyboard_focus(host.app.focused);
    }
    if (host.frame) {
        if (host.submitted) {
            wl_client_post_implementation_error(c, "frame still pending");
            return;
        }
        host.submitted = host.frame;
        host.frame = NULL;
        wl_resource_set_user_data(host.submitted, &host.submitted);
        host.app.dirty = 1;
    }
}

/* Opaque regions are an optimization. We always copy the whole surface.
 * Do not accept input regions, which would change hit testing. */
static void region_rect(Client *c, Resource *r, int32_t x, int32_t y, int32_t w, int32_t h) {}
static void opaque(Client *c, Resource *r, Resource *region) {}

static void region(Client *c, Resource *r, uint32_t id) {
    static const struct wl_region_interface impl = {
        .destroy = destroy, .add = region_rect, .subtract = region_rect
    };
    create(c, id, &wl_region_interface, &impl, NULL);
}

static const struct wl_surface_interface surface_impl = {
    .set_opaque_region = opaque,
    .destroy = destroy, .attach = attach, .commit = commit, .damage = damage, .frame = frame
};

static void surface(Client *c, Resource *r, uint32_t id) {
    if (host.opened) {
        wl_client_post_implementation_error(c, "one surface per session");
        return;
    }
    create(c, id, &wl_surface_interface, &surface_impl, &host.surface);
}

static void title(Client *c, Resource *r, const char *value) {
    snprintf(host.title, sizeof(host.title), "%s", value);
    if (host.app.server) desk_app_title(&host.app, host.title);
#ifdef SRVROS_WAYLAND_TEST_TITLES
    desk_log("wayland-test: title=[%s]\n", host.title);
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

static const struct xdg_toplevel_interface top_impl = {
    .set_min_size = size_hint, .set_max_size = size_hint,
    .destroy = destroy, .set_title = title, .set_app_id = app_id
};

static void toplevel(Client *c, Resource *r, uint32_t id) {
    create(c, id, &xdg_toplevel_interface, &top_impl, &host.top);
}

static void geometry(Client *c, Resource *r, int32_t x, int32_t y, int32_t w, int32_t h) {
    if (w <= 0 || h <= 0)
        wl_resource_post_error(r, XDG_SURFACE_ERROR_INVALID_SIZE, "invalid window geometry");
    else if (x || y)
        wl_client_post_implementation_error(c, "window margins unsupported");
}

static const struct xdg_surface_interface xdg_impl = {
    .set_window_geometry = geometry,
    .destroy = destroy, .get_toplevel = toplevel, .ack_configure = ack
};

static void role(Client *c, Resource *r, uint32_t id, Resource *s) {
    if (!s || s != host.surface) {
        wl_client_post_implementation_error(c, "unknown surface");
        return;
    }
    create(c, id, &xdg_surface_interface, &xdg_impl, &host.xdg);
}

static void cursor(Client *c, Resource *r, uint32_t serial, Resource *s, int32_t x, int32_t y) {
    /* Native cursor stays in control. */
}

static void pointer(Client *c, Resource *r, uint32_t id) {
    static const struct wl_pointer_interface impl = {.set_cursor = cursor};
    create_version(c, id, wl_resource_get_version(r), &wl_pointer_interface, &impl, &host.pointer);
}

static void modifiers(void) {
    wl_keyboard_send_modifiers(host.keyboard, wl_display_next_serial(host.display),
                               host.keys.depressed, 0, host.keys.locked, 0);
}

static void keyboard_focus(int focus) {
    if (!host.keyboard || !host.surface || !host.top || !host.image) return;
    if (focus == host.keys.focused) return;
    uint32_t serial = wl_display_next_serial(host.display);
    if (focus) {
        struct wl_array empty = {0};
        wl_keyboard_send_enter(host.keyboard, serial, host.surface, &empty);
        host.keys.focused = 1;
        modifiers();
    } else {
        wl_keyboard_send_leave(host.keyboard, serial, host.surface);
        keyboard_reset(&host.keys);
    }
}

static void keyboard(Client *c, Resource *r, uint32_t id) {
    static const struct wl_keyboard_interface impl = {.release = destroy};
    Resource *device = create_version(c, id, wl_resource_get_version(r), &wl_keyboard_interface, &impl, &host.keyboard);
    if (!device) return;
    /* Each client gets a private, immediately unlinked file. libwayland
     * duplicates the descriptor while queuing the NUL-terminated map. */
    char name[256];
    int length = snprintf(name, sizeof(name), "%s/keymap-XXXXXX", host.runtime);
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
    keyboard_focus(host.app.focused);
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
    if (key.flags & SRV_KEY_CANCEL) {
        /* Reset held keys and client-side composition after an input gap. */
        keyboard_focus(0);
        keyboard_focus(host.app.focused);
        return;
    }

    unsigned code = keyboard_transition(&host.keys, &key);
    uint32_t depressed = xkb_depressed(key.modifiers);
    uint32_t locked = (key.modifiers & SRV_KEY_CAPS) ? 2u : 0;
    int changed = depressed != host.keys.depressed || locked != host.keys.locked;
    int modifier = key.usage == 0x39 || (key.usage >= 0xe0 && key.usage <= 0xe7);
    host.keys.depressed = depressed;
    host.keys.locked = locked;
    /* A modifier transition is followed by its mask. For ordinary keys,
     * resync first if the modifier changed while another app had focus. */
    if (changed && !modifier) modifiers();
    if (code) {
        wl_keyboard_send_key(host.keyboard, wl_display_next_serial(host.display),
                             (uint32_t)(key.time_us / 1000), code,
                             key.flags & SRV_KEY_DOWN_EVENT ? WL_KEYBOARD_KEY_STATE_PRESSED
                                                           : WL_KEYBOARD_KEY_STATE_RELEASED);
    }
    if (changed && modifier) modifiers();
}

/* Keep the desktop pointer. A shape request needs no cursor buffer or
 * additional surface. All valid v1 shapes resolve to the native arrow. */
static void set_shape(Client *c, Resource *r, uint32_t serial, uint32_t shape) {
    if (shape < WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT ||
        shape > WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ZOOM_OUT)
        wl_resource_post_error(r, WP_CURSOR_SHAPE_DEVICE_V1_ERROR_INVALID_SHAPE, "invalid cursor shape");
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

/* One virtual output. Native presentation already expands logical pixels,
 * so clients always render at buffer scale 1. Unknown mm and refresh are 0. */
static void send_mode(Resource *r) {
    wl_output_send_mode(r, WL_OUTPUT_MODE_CURRENT | WL_OUTPUT_MODE_PREFERRED,
                        host.output_width, host.output_height, 0);
    if (wl_resource_get_version(r) >= WL_OUTPUT_DONE_SINCE_VERSION)
        wl_output_send_done(r);
}

static int update_output(void) {
    struct gfx_info info = {0};
    if (gfx_info(&info) || !info.width || !info.height ||
        info.width > INT32_MAX || info.height > INT32_MAX)
        return -1;
    /* Use the same startup hint as deskd until it confirms the window scale. */
    uint32_t scale = host.app.scale;
    if (!scale)
        scale = info.scale_num == 2 && info.scale_den == 1 &&
                info.width >= 1280 && info.height >= 960 ? 2 : 1;
    int32_t width = (info.width + scale - 1) / scale;
    int32_t height = (info.height + scale - 1) / scale;
    if (width != host.output_width || height != host.output_height) {
        host.output_width = width;
        host.output_height = height;
        Resource *r;
        wl_resource_for_each(r, &host.outputs) send_mode(r);
    }
    return 0;
}

static void unbind_output(Resource *r) {
    wl_list_remove(wl_resource_get_link(r));
}

static void bind_output(Client *c, uint32_t version, uint32_t id) {
    static const struct wl_output_interface impl = {.release = destroy};
    Resource *r = wl_resource_create(c, &wl_output_interface, version, id);
    if (!r) {
        wl_client_post_no_memory(c);
        return;
    }
    wl_resource_set_implementation(r, &impl, NULL, unbind_output);
    wl_list_insert(&host.outputs, wl_resource_get_link(r));
    wl_output_send_geometry(r, 0, 0, 0, 0, WL_OUTPUT_SUBPIXEL_UNKNOWN,
                            "SrvrOS", "Desktop", WL_OUTPUT_TRANSFORM_NORMAL);
    if (version >= WL_OUTPUT_NAME_SINCE_VERSION) wl_output_send_name(r, "SRV-1");
    if (version >= WL_OUTPUT_DESCRIPTION_SINCE_VERSION)
        wl_output_send_description(r, "SrvrOS desktop");
    if (version >= WL_OUTPUT_SCALE_SINCE_VERSION) wl_output_send_scale(r, 1);
    send_mode(r);
    if (host.mapped) wl_surface_send_enter(host.surface, r);
}

static void bind_global(Client *c, void *data, uint32_t version, uint32_t id) {
    static const struct wl_compositor_interface compositor = {.create_surface = surface, .create_region = region};
    static const struct xdg_wm_base_interface wm = {.destroy = destroy, .get_xdg_surface = role};
    static const struct wl_seat_interface seat = {.get_pointer = pointer, .get_keyboard = keyboard};
    static const struct wp_cursor_shape_manager_v1_interface shapes = {
        .destroy = destroy, .get_pointer = shape_pointer
    };
    if (data == &wl_output_interface)
        bind_output(c, version, id);
    else if (data == &wp_cursor_shape_manager_v1_interface)
        create(c, id, data, &shapes, NULL);
    else if (data == &wl_compositor_interface)
        create(c, id, data, &compositor, NULL);
    else if (data == &xdg_wm_base_interface)
        create(c, id, data, &wm, NULL);
    else {
        Resource *r = create_version(c, id, version, data, &seat, NULL);
        if (!r) return;
        if (version >= WL_SEAT_NAME_SINCE_VERSION) wl_seat_send_name(r, "seat0");
        wl_seat_send_capabilities(r, WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD);
    }
}

static void input(const struct desk_packet *p) {
    if (!host.pointer || !host.surface || !host.image) return;
    int cancel = p->value & DESK_POINTER_CANCEL;
    if (!cancel) {
        wl_fixed_t x = wl_fixed_from_int(p->x), y = wl_fixed_from_int(p->y);
        if (!host.entered)
            wl_pointer_send_enter(host.pointer, wl_display_next_serial(host.display), host.surface, x, y);
        host.entered = 1;
        wl_pointer_send_motion(host.pointer, now(), x, y);
    }
    int pressed = !cancel && (p->value & DESK_POINTER_LEFT);
    if (host.pressed != pressed) {
        wl_pointer_send_button(host.pointer, wl_display_next_serial(host.display), now(),
                               0x110, pressed ? WL_POINTER_BUTTON_STATE_PRESSED : WL_POINTER_BUTTON_STATE_RELEASED);
        host.pressed = pressed;
    }
    if (cancel && host.entered) {
        wl_pointer_send_leave(host.pointer, wl_display_next_serial(host.display), host.surface);
        host.entered = 0;
    }
}

static int desktop(void) {
    if (!host.opened || host.app.closed) return 0;
    for (int i = 0; i < 32; i++) {
        struct desk_packet p;
        struct desk_app *window;
        int event = desk_connection_poll(&host.connection, &window, &p);
        if (event <= 0) {
            if (event < 0) return -1;
            break;
        }
        if (event != 1) continue;
        if (window != &host.app || p.type == DESK_WINDOW_FAILED ||
            (p.type == DESK_OPEN_REPLY && p.value != DESK_OPEN_OK)) return -1;
        if (p.type == DESK_CONFIGURE) {
            if (update_output()) return -1;
            host.resize = 1;
            configure();
        } else if (p.type == DESK_POINTER) input(&p);
        else if (p.type == DESK_FOCUS) keyboard_focus(host.app.focused);
        else if (p.type == DESK_KEY) keyboard_input(&p);
        else if (p.type == DESK_CLOSE_REQUEST || p.type == DESK_CLOSE_ACK) {
            if (!host.close_deadline && host.top) {
                xdg_toplevel_send_close(host.top);
                host.close_deadline = srv_monotonic_us() + 2000000;
            }
            return 0;
        }
    }
    if (!host.image || host.app.closing || host.close_deadline) return 0;
    struct desk_canvas canvas;
    int ready = desk_app_canvas(&host.app, &canvas);
    if (ready <= 0) return ready;
    unsigned scale = desk_canvas_scale(&canvas);
    for (int y = 0; y < canvas.height; y++) {
        for (int x = 0; x < canvas.width; x++) {
            uint32_t rgb = (x < host.width && y < host.height)
                ? host.image[y * host.width + x] & 0xffffff : 0;
            for (unsigned n = 0; n < scale; n++)
                for (unsigned m = 0; m < scale; m++)
                    canvas.pixels[(y * scale + n) * canvas.stride + x * scale + m] = rgb;
        }
    }
    int result = desk_app_present(&host.app);
    if (result > 0 && host.submitted) {
        if (++host.frames == 8) desk_log("wayland: eight frames submitted\n");
        wl_callback_send_done(host.submitted, now());
        wl_resource_destroy(host.submitted);
    }
    return result;
}

static int create_runtime(void) {
#ifdef __SRVROS__
    const char *parent = "/fat/tmp";
#else
    const char *parent = getenv("TMPDIR");
    if (!parent) parent = "/tmp";
#endif
    int n = snprintf(host.runtime, sizeof(host.runtime), "%s/wl-run-XXXXXX", parent);
    if (*parent != '/' || n < 0 || (size_t)n >= sizeof(host.runtime)) return -1;
    if (!mkdtemp(host.runtime)) return -1;
    if (lstat(host.runtime, &host.runtime_stat) || !S_ISDIR(host.runtime_stat.st_mode) ||
        (host.runtime_stat.st_mode & 07777) != 0700 || host.runtime_stat.st_uid != geteuid()) {
        rmdir(host.runtime);
        return -1;
    }
    return 0;
}

static int remove_runtime(void) {
    /* Never recursively remove client files or adopt an existing directory. */
    struct stat st;
    if (lstat(host.runtime, &st) || st.st_dev != host.runtime_stat.st_dev ||
        st.st_ino != host.runtime_stat.st_ino || !S_ISDIR(st.st_mode)) return -1;
    return rmdir(host.runtime);
}

static int start_client(const char *path) {
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair)) return -1;
    char socket_env[40];
    snprintf(socket_env, sizeof(socket_env), "WAYLAND_SOCKET=%d", pair[1]);
    const char *root = getenv(SRV_BUNDLE_ROOT_ENV);
    char bundle[sizeof(SRV_BUNDLE_ROOT_ENV) + SRV_BUNDLE_PATH];
    if (root) snprintf(bundle, sizeof(bundle), SRV_BUNDLE_ROOT_ENV "=%s", root);
    char tmp[sizeof("TMPDIR=") + sizeof(host.runtime)];
    char runtime[sizeof("XDG_RUNTIME_DIR=") + sizeof(host.runtime)];
    snprintf(tmp, sizeof(tmp), "TMPDIR=%s", host.runtime);
    snprintf(runtime, sizeof(runtime), "XDG_RUNTIME_DIR=%s", host.runtime);
    char *env[] = {socket_env, tmp, runtime, root ? bundle : NULL, NULL};
    char *argv[] = {(char *)path, NULL};
    posix_spawn_file_actions_t actions;
    int err = posix_spawn_file_actions_init(&actions);
    if (!err) {
        err = posix_spawn_file_actions_addclose(&actions, pair[0]);
        if (!err) err = posix_spawn(&host.child, path, &actions, NULL, argv, env);
        posix_spawn_file_actions_destroy(&actions);
    }
    close(pair[1]);
    if (err) {
        close(pair[0]);
        errno = err;
        return -1;
    }
    host.private_fd = pair[0];
    Client *client = wl_client_create(host.display, pair[0]);
    if (!client) {
        close(pair[0]);
        return -1;
    }
    host.disconnected.notify = disconnect_client;
    wl_client_add_destroy_listener(client, &host.disconnected);
    return 0;
}

static int run(const char *path) {
    wl_list_init(&host.outputs);
    if (update_output()) return -1;
    const struct wl_interface *globals[] = {
        &wl_output_interface,
        &wl_compositor_interface, &xdg_wm_base_interface, &wl_seat_interface, &wp_cursor_shape_manager_v1_interface
    };
    for (unsigned i = 0; i < sizeof(globals)/sizeof(*globals); i++) {
        int version = globals[i] == &wl_output_interface ? 4 :
                      globals[i] == &wl_seat_interface ? 2 : 1;
        if (!wl_global_create(host.display, globals[i], version, (void *)globals[i], bind_global)) return -1;
    }
    if (wl_display_init_shm(host.display) || start_client(path)) return -1;
    struct wl_event_loop *loop = wl_display_get_event_loop(host.display);
    while (!host.done) {
        if (host.close_deadline && srv_monotonic_us() >= host.close_deadline) {
            errno = ETIMEDOUT;
            return -1;
        }
        if (desktop() < 0) return -1;
        wl_display_flush_clients(host.display);
        /* The native GUI wait set does not accept sockets. Bound input lag. */
        if (!host.done && wl_event_loop_dispatch(loop, 10) < 0 && errno != EINTR) return -1;
    }
    return 0;
}

/* Keep the owning process alive until deskd has finished copying any sealed
 * surface. The connection runtime bounds missing releases and close replies. */
static int retire(void) {
    desk_window_close(&host.app);
    while (!host.app.closed) {
        struct desk_packet event;
        struct desk_app *window;
        int result = desk_connection_poll(&host.connection, &window, &event);
        if (result < 0) return -1;
        if (!result) srv_sleep_ticks(1);
    }
    return desk_window_dispose(&host.app);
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
    if (root) {
        int n = snprintf(path, sizeof(path), "%s/Contents/bin/client", root);
        if (n <= 0 || (size_t)n >= sizeof(path)) return 1;
        client = path;
    } else if (argc == 2 && argv[1][0] == '/') {
        client = argv[1];
    } else {
        return 1;
    }
    if (create_runtime()) {
        desk_log("wayland: private runtime unavailable\n");
        return 1;
    }
    desk_connection_init(&host.connection);
    host.display = wl_display_create();
    int result = host.display ? run(client) : -1;
    if (result) desk_log("wayland: bridge failed errno=%d\n", errno);
    if (host.display) {
        wl_display_destroy_clients(host.display);
        wl_display_destroy(host.display);
    }
    if (host.opened && retire()) {
        desk_log("wayland: retirement failed\n");
        result = -1;
    }
    free(host.image);
    if (reap_child()) result = -1;
    if (remove_runtime()) {
        desk_log("wayland: private runtime cleanup failed\n");
        result = -1;
    }
    return result != 0;
}
