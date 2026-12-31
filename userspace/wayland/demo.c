/* A software-only xdg-shell client. No SrvrOS display or input calls. */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>
#include "xdg-client.h"
#include "cursor-client.h"
#include "text.h"
#ifdef SRVROS_WAYLAND_GTK_DEPS
#include "scene_support.h"
static int export_pending;
#endif

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct wl_subcompositor *subcompositor;
static struct xdg_wm_base *wm;
static struct wl_surface *surface;
static struct xdg_toplevel *top;
static struct wl_pointer *pointer;
static struct wl_data_device_manager *data_manager;
static struct wl_data_device *data_device;
static struct wl_surface *cursor_image, *icon_image, *leaf;
static int drag_next;
static struct wl_seat *input_seat;
static int resize_next, maximized, fullscreen;
static int marker;
enum { MARKER_ONLY = 2 };
static uint32_t enter_serial;
static struct wp_cursor_shape_manager_v1 *cursor_manager;
static struct wp_cursor_shape_device_v1 *cursor_device;
static int width, height, night, dirty, configured, done, busy, waiting;
static uint8_t *mapping;
static size_t length;

/* The title is a small US-ASCII text field while editing. Keep arbitrary
 * typed text out of the guest console. */
static char title[40] = "Alpine Lake", draft[sizeof(title)];
static int editing;

static void fail(const char *action) {
    fprintf(stderr, "wldemo: FAIL %s errno=%d\n", action, errno);
    exit(1);
}

static void released(void *data, struct wl_buffer *buffer) {
    /* Deliberately overwrite released storage before the next repaint. */
    memset(mapping, 0, length);
    munmap(mapping, length);
    wl_buffer_destroy(buffer);
    busy = 0;
}

static void presented(void *data, struct wl_callback *callback, uint32_t time) {
    wl_callback_destroy(callback);
    waiting = 0;
    fprintf(stderr, "wldemo: frame %dx%d night=%d released=%d\n", width, height, night, !busy);
}

#ifdef SRVROS_WAYLAND_CAIRO
#include "cairo_scene.h"
#else
static uint32_t landscape(int x, int y) {
    int dx = x - 318, dy = y - 109;
    int far = 104 + abs(x - 138) * 2 / 3;
    int near = 172 + abs(x - 375) / 2;
    if (y > 256) {
        int reflection = abs(dx) < 8 + (y * 23 % 42) && y % 6 < 3;
        if (reflection) return night ? 0x99dedc : 0xffc570;
        return night ? 0x164258 : 0x27879a;
    }
    if (y >= near || y > 203 + x / 4) return night ? 0x0e2438 : 0x134960;
    if (y >= far || y >= 144 + abs(x - 246) * 2 / 3)
        return night ? 0x23445f : 0x31718a;
    if (dx * dx + dy * dy <= 43 * 43) return night ? 0xe7ffff : 0xfff4ba;
    if (night && (x * 37 + y * 79) % 977 < 2) return 0xaedddd;
    return night ? 0x12203d : 0xf58d65;
}
#endif

/* The server must snapshot these pixels before releasing the buffer. */
static void solid(struct wl_surface *target, int w, int h, uint32_t color, int x, int y) {
    char path[256];
    if (snprintf(path, sizeof(path), "%s/sub-XXXXXX", getenv("TMPDIR")) >= sizeof(path)) fail("layer path");
    int fd = mkstemp(path);
    uint32_t pixels[32 * 24];
    if (w * h > 32 * 24) fail("layer size");
    for (int i = 0; i < w * h; i++) pixels[i] = color;
    size_t bytes = w * h * sizeof(*pixels);
    if (fd < 0 || unlink(path) || write(fd, pixels, bytes) != (ssize_t)bytes) fail("layer storage");
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, bytes);
    close(fd);
    struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, w, h, w * 4, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    wl_surface_attach(target, buffer, x, y);
    wl_surface_damage(target, 0, 0, w, h);
    wl_surface_commit(target);
    wl_buffer_destroy(buffer);
}

/* A desynchronized leaf still waits for its synchronized ancestor.
 * Its right edge extends beyond the immediate parent's buffer. */
static void sample_layer(void) {
    static struct wl_surface *child, *middle;
    static struct wl_subsurface *sub, *branch, *tip;
    static int step;
    if (!subcompositor) fail("subcompositor");
    if (!step) {
        child = wl_compositor_create_surface(compositor);
        sub = wl_subcompositor_get_subsurface(subcompositor, child, surface);
        wl_subsurface_set_position(sub, -8, 10);
        solid(child, 32, 24, 0xffef2db4, 0, 0);
        wl_subsurface_set_desync(sub);
        middle = wl_compositor_create_surface(compositor);
        branch = wl_subcompositor_get_subsurface(subcompositor, middle, child);
        wl_subsurface_set_position(branch, 24, 6);
        leaf = wl_compositor_create_surface(compositor);
        tip = wl_subcompositor_get_subsurface(subcompositor, leaf, middle);
        wl_subsurface_set_position(tip, 8, 4);
        wl_subsurface_set_desync(tip);
        solid(leaf, 12, 8, 0xff32eb85, 0, 0);
        solid(middle, 16, 14, 0xff22aaf2, 0, 0);
        /* This later position must not leak into the cached branch. */
        wl_subsurface_set_position(tip, 60, 60);
        step++;
        return;
    } else if (step == 1) {
        wl_subsurface_set_sync(sub);
        wl_surface_commit(child);
    } else if (step == 2) {
        wl_subsurface_place_below(sub, surface);
    } else {
        wl_subsurface_destroy(sub);
        wl_surface_destroy(child);
        wl_subsurface_destroy(branch);
        wl_surface_destroy(middle);
        wl_subsurface_destroy(tip);
        wl_surface_destroy(leaf);
        leaf = NULL;
    }
    step = (step + 1) % 4;
    dirty = 1;
}

static void draw(void) {
    /* Exercise a nonzero offset and padding beyond the last visible pixel. */
    int stride = width * 4 + 16;
    length = 64 + stride * height;
    char path[256];
    const char *tmp = getenv("TMPDIR");
    if (snprintf(path, sizeof(path), "%s/wl-XXXXXX", tmp ? tmp : "/tmp") >= sizeof(path)) fail("TMPDIR");
    int fd = mkstemp(path);
    if (fd < 0) fail("mkstemp");
    if (unlink(path) || ftruncate(fd, length)) fail("prepare pool");
    mapping = mmap(NULL, length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (mapping == MAP_FAILED) fail("mmap");
#ifdef SRVROS_WAYLAND_CAIRO
    if (!cairo_scene(mapping + 64, width, height, stride, night)) fail("draw Cairo scene");
#else
    for (int y = 0; y < height; y++) {
        uint32_t *row = (uint32_t *)(mapping + 64 + y * stride);
        for (int x = 0; x < width; x++)
            row[x] = landscape(x * 480 / width, y * 320 / height);
    }
#endif
    if (!text_draw(mapping + 64, width, height, stride, night, title)) fail("draw text");
#ifdef SRVROS_WAYLAND_GTK_DEPS
    scene_update(title, width, height, night);
    if (export_pending) {
        scene_export(mapping + 64, width, height, stride);
        export_pending = 0;
    }
#endif
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, length);
    close(fd);
    if (!pool) fail("shm pool");
    struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 64, width, height, stride,
                                                         WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    if (!buffer) fail("buffer");
    static const struct wl_buffer_listener release = {.release = released};
    static const struct wl_callback_listener frame = {.done = presented};
    wl_buffer_add_listener(buffer, &release, NULL);
    wl_surface_attach(surface, buffer, 0, 0);
    if (marker && width >= 92 && height >= 68) {
        for (int y = 60; y < 68; y++) {
            uint32_t *row = (uint32_t *)(mapping + 64 + y * stride);
            for (int x = 80; x < 92; x++) row[x] = 0xef2db4;
        }
    }
    if (dirty == MARKER_ONLY) wl_surface_damage(surface, 80, 60, 12, 8);
    else wl_surface_damage(surface, 0, 0, width, height);
    wl_callback_add_listener(wl_surface_frame(surface), &frame, NULL);
    wl_surface_commit(surface);
    busy = waiting = 1;
    dirty = 0;
}

static void size(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *states) {
    int resizing = 0;
    maximized = fullscreen = 0;
    uint32_t *state;
    wl_array_for_each(state, states) {
        maximized |= *state == XDG_TOPLEVEL_STATE_MAXIMIZED;
        fullscreen |= *state == XDG_TOPLEVEL_STATE_FULLSCREEN;
        resizing |= *state == XDG_TOPLEVEL_STATE_RESIZING;
    }
    fprintf(stderr, "wldemo: size %dx%d max=%d fullscreen=%d resizing=%d\n",
            w, h, maximized, fullscreen, resizing);
    width = w ? w : 480;
    height = h ? h : 320;
    if (width < 1 || height < 1 || width > 1440 || height > 900) fail("size");
}

static void configure(void *d, struct xdg_surface *s, uint32_t serial) {
    xdg_surface_ack_configure(s, serial);
    xdg_surface_set_window_geometry(s, 0, 0, width, height);
    struct wl_region *region = wl_compositor_create_region(compositor);
    wl_region_add(region, 0, 0, width, height);
    wl_surface_set_opaque_region(surface, region);
    wl_region_destroy(region);
    configured = dirty = 1;
}

static void close_window(void *d, struct xdg_toplevel *t) { done = 1; }
static void ping(void *d, struct xdg_wm_base *w, uint32_t serial) { xdg_wm_base_pong(w, serial); }
static void enter(void *d, struct wl_pointer *p, uint32_t s, struct wl_surface *w,
                  wl_fixed_t x, wl_fixed_t y) {
    enter_serial = s;
    if (w == leaf) fprintf(stderr, "wldemo: leaf enter %d,%d\n", wl_fixed_to_int(x), wl_fixed_to_int(y));
    if (!cursor_device)
        cursor_device = wp_cursor_shape_manager_v1_get_pointer(cursor_manager, p);
    wp_cursor_shape_device_v1_set_shape(cursor_device, s, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT);
}
static void leave(void *d, struct wl_pointer *p, uint32_t s, struct wl_surface *w) { enter_serial = 0; }
static void motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t x, wl_fixed_t y) {}
static void axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t a, wl_fixed_t delta) {}
static void button(void *d, struct wl_pointer *p, uint32_t s, uint32_t t, uint32_t b, uint32_t state) {
    if (b == 0x110 && state == WL_POINTER_BUTTON_STATE_PRESSED) {
        if (drag_next) {
            drag_next = 0;
            if (!icon_image) icon_image = wl_compositor_create_surface(compositor);
            wl_data_device_start_drag(data_device, NULL, surface, icon_image, s);
            solid(icon_image, 16, 12, 0xffe47023, 18, 14);
            return;
        }
        if (resize_next) {
            resize_next = 0;
            xdg_toplevel_resize(top, input_seat, s, XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT);
            return;
        }
        night = !night;
        dirty = 1;
    }
}

static struct wl_keyboard *keyboard;
static struct xkb_state *keys;
static int focused, named_seat;
static unsigned keyboard_entries;

static void keymap(void *data, struct wl_keyboard *device, uint32_t format, int fd, uint32_t size) {
    if (!named_seat) fail("missing seat name");
    if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 || !size || size > 1024 * 1024) fail("keymap format");
    char *text = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (text == MAP_FAILED || text[size - 1] != 0) fail("keymap mapping");
    struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_DEFAULT_INCLUDES |
                                                  XKB_CONTEXT_NO_ENVIRONMENT_NAMES);
    if (!context) fail("XKB context");
    struct xkb_keymap *map = xkb_keymap_new_from_string(context, text, XKB_KEYMAP_FORMAT_TEXT_V1,
                                                       XKB_KEYMAP_COMPILE_NO_FLAGS);
    munmap(text, size);
    if (!map) fail("XKB parse");
    xkb_state_unref(keys);
    keys = xkb_state_new(map);
    xkb_keymap_unref(map);
    xkb_context_unref(context);
    if (!keys) fail("XKB state");
    fprintf(stderr, "wldemo: XKB ready\n");
}

static void keyboard_enter(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s,
                           struct wl_array *pressed) {
    if (focused || !keys || s != surface) fail("keyboard enter");
    focused = 1;
    ++keyboard_entries;
#ifdef SRVROS_WAYLAND_GTK_DEPS
    scene_focus(focused);
#endif
    fprintf(stderr, "wldemo: keyboard enter\n");
}

static void keyboard_leave(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s) {
    if (!focused || s != surface) fail("keyboard leave");
    xkb_state_update_mask(keys, 0, 0, 0, 0, 0, 0);
    focused = 0;
#ifdef SRVROS_WAYLAND_GTK_DEPS
    scene_focus(focused);
#endif
    fprintf(stderr, "wldemo: keyboard leave\n");
}

static void keyboard_modifiers(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t depressed,
                               uint32_t latched, uint32_t locked, uint32_t group) {
    if (!keys) fail("modifiers before keymap");
    xkb_state_update_mask(keys, depressed, latched, locked, 0, 0, group);
}

static int active(const char *name) {
    return xkb_state_mod_name_is_active(keys, name, XKB_STATE_MODS_EFFECTIVE) > 0;
}

static void edit_title(xkb_keysym_t sym, uint32_t keycode) {
    size_t length = strlen(draft);
    if (sym == XKB_KEY_Escape || sym == XKB_KEY_Return) {
        if (sym == XKB_KEY_Return && length) {
            memcpy(title, draft, length + 1);
            dirty = 1;
            fprintf(stderr, "wldemo: title updated length=%u\n", (unsigned)length);
        }
        editing = 0;
        xdg_toplevel_set_title(top, title);
        return;
    }
    if (active(XKB_MOD_NAME_CTRL) && (sym == XKB_KEY_u || sym == XKB_KEY_U)) {
        draft[0] = 0;
    } else if (sym == XKB_KEY_BackSpace && length) {
        draft[length - 1] = 0;
    } else if (!active(XKB_MOD_NAME_CTRL) && !active(XKB_MOD_NAME_ALT) &&
               !active(XKB_MOD_NAME_LOGO) && length + 1 < sizeof(draft)) {
        uint32_t ch = xkb_state_key_get_utf32(keys, keycode);
        if (ch < 32 || ch > 126) return;
        draft[length] = (char)ch;
        draft[length + 1] = 0;
    }
    xdg_toplevel_set_title(top, *draft ? draft : "Type a title");
}

static void keyboard_key(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t time,
                         uint32_t code, uint32_t state) {
    if (!focused) fail("key outside focus");
    if (state != WL_KEYBOARD_KEY_STATE_PRESSED) return;
    xkb_keysym_t sym = xkb_state_key_get_one_sym(keys, code + 8);
    if (editing) {
        edit_title(sym, code + 8);
        return;
    }
#ifdef SRVROS_WAYLAND_GTK_DEPS
    if (active(XKB_MOD_NAME_CTRL) && !active(XKB_MOD_NAME_ALT) && !active(XKB_MOD_NAME_LOGO) &&
        (sym == XKB_KEY_s || sym == XKB_KEY_S)) {
        export_pending = dirty = 1;
        return;
    }
#endif
    if (active(XKB_MOD_NAME_CTRL) || active(XKB_MOD_NAME_ALT) || active(XKB_MOD_NAME_LOGO)) return;
    if (sym == XKB_KEY_p && width >= 92 && height >= 68) {
        marker = !marker;
        if (!dirty) dirty = MARKER_ONLY;
        return;
    }
    if (sym == XKB_KEY_b && enter_serial) {
        if (!cursor_image) cursor_image = wl_compositor_create_surface(compositor);
        wl_pointer_set_cursor(pointer, enter_serial, cursor_image, 4, 6);
        solid(cursor_image, 12, 10, 0xff64f339, 0, 0);
        return;
    }
    if (sym == XKB_KEY_g && data_manager) {
        if (!data_device) data_device = wl_data_device_manager_get_data_device(data_manager, input_seat);
        drag_next = 1;
        return;
    }
    if (sym == XKB_KEY_s) { sample_layer(); return; }
    if (sym == XKB_KEY_t && enter_serial) {
        wp_cursor_shape_device_v1_set_shape(cursor_device, enter_serial, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT);
        return;
    }
    if (sym == XKB_KEY_m) {
        if (maximized) xdg_toplevel_unset_maximized(top);
        else xdg_toplevel_set_maximized(top);
        return;
    }
    if (sym == XKB_KEY_f) {
        if (fullscreen) xdg_toplevel_unset_fullscreen(top);
        else xdg_toplevel_set_fullscreen(top, NULL);
        return;
    }
    if (sym == XKB_KEY_i) { xdg_toplevel_set_minimized(top); return; }
    if (sym == XKB_KEY_r) { resize_next = 1; return; }
    if (sym == XKB_KEY_Return) {
        editing = 1;
        draft[0] = 0;
        xdg_toplevel_set_title(top, "Type a title");
        return;
    }
    if (sym == XKB_KEY_Escape) {
        done = 1;
        return;
    }
    if (sym == XKB_KEY_space) {
        night = !night;
    } else if (sym == XKB_KEY_d || sym == XKB_KEY_D) {
        night = 0;
    } else if (sym == XKB_KEY_n || sym == XKB_KEY_N) {
        night = 1;
    } else {
        return;
    }
    fprintf(stderr, "wldemo: scene shortcut uppercase=%d shift=%d caps=%d entries=%u\n",
            sym == XKB_KEY_D || sym == XKB_KEY_N,
            xkb_state_mod_name_is_active(keys, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE),
            xkb_state_mod_name_is_active(keys, XKB_MOD_NAME_CAPS, XKB_STATE_MODS_LOCKED), keyboard_entries);
    dirty = 1;
}

static const struct wl_keyboard_listener keyboard_events = {
    .keymap = keymap, .enter = keyboard_enter, .leave = keyboard_leave,
    .modifiers = keyboard_modifiers, .key = keyboard_key
};

static void capabilities(void *d, struct wl_seat *seat, uint32_t caps) {
    static const struct wl_pointer_listener events = {
        .enter = enter, .leave = leave, .motion = motion, .button = button, .axis = axis
    };
    if (!keyboard && (caps & WL_SEAT_CAPABILITY_KEYBOARD)) {
        keyboard = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(keyboard, &keyboard_events, NULL);
    }
    if (!pointer && (caps & WL_SEAT_CAPABILITY_POINTER)) {
        pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(pointer, &events, NULL);
    }
}

static void seat_name(void *d, struct wl_seat *seat, const char *name) {
    if (strcmp(name, "seat0")) fail("seat name");
    named_seat = 1;
}

/* Exercise the protocol as an ordinary client. Output names survive
 * reconnect even when the registry assigns a different global number. */
struct screen {
    struct wl_output *output;
    uint32_t global;
    int x, y, width, height;
    char name[24];
};
static struct screen screens[16];

static void screen_geometry(void *data, struct wl_output *o, int32_t x, int32_t y,
                            int32_t pw, int32_t ph, int32_t subpixel, const char *make,
                            const char *model, int32_t transform) {
    struct screen *s = data;
    s->x = x;
    s->y = y;
}

static void screen_mode(void *data, struct wl_output *o, uint32_t flags,
                        int32_t width, int32_t height, int32_t refresh) {
    struct screen *s = data;
    if (flags & WL_OUTPUT_MODE_CURRENT) {
        s->width = width;
        s->height = height;
    }
}

static void screen_name(void *data, struct wl_output *o, const char *name) {
    struct screen *s = data;
    snprintf(s->name, sizeof(s->name), "%s", name);
}

static void screen_done(void *data, struct wl_output *o) {
    struct screen *s = data;
    fprintf(stderr, "wldemo: output %s at %d,%d %dx%d\n", s->name, s->x, s->y, s->width, s->height);
}

static void screen_scale(void *d, struct wl_output *o, int32_t scale) {}
static void screen_description(void *d, struct wl_output *o, const char *text) {}
static void screen_enter(void *d, struct wl_surface *w, struct wl_output *o) {
    struct screen *s = wl_output_get_user_data(o);
    fprintf(stderr, "wldemo: entered %s\n", s->name);
}
static void screen_leave(void *d, struct wl_surface *w, struct wl_output *o) {
    struct screen *s = wl_output_get_user_data(o);
    fprintf(stderr, "wldemo: left %s\n", s->name);
}

static void global(void *d, struct wl_registry *r, uint32_t id, const char *name, uint32_t version) {
    static const struct wl_seat_listener seats = {.capabilities = capabilities, .name = seat_name};
    static const struct xdg_wm_base_listener shell = {.ping = ping};
    if (!strcmp(name, "wl_output") && version >= 4) {
        static const struct wl_output_listener monitor = {
            .geometry = screen_geometry, .mode = screen_mode, .name = screen_name,
            .scale = screen_scale, .description = screen_description, .done = screen_done
        };
        for (unsigned i = 0; i < sizeof(screens)/sizeof(*screens); i++) {
            struct screen *s = &screens[i];
            if (s->output) continue;
            s->global = id;
            s->output = wl_registry_bind(r, id, &wl_output_interface, 4);
            if (!s->output || wl_output_add_listener(s->output, &monitor, s)) fail("output bind");
            break;
        }
    } else if (!strcmp(name, "wl_compositor"))
        compositor = wl_registry_bind(r, id, &wl_compositor_interface, 1);
    else if (!strcmp(name, "wl_data_device_manager"))
        data_manager = wl_registry_bind(r, id, &wl_data_device_manager_interface, 3);
    else if (!strcmp(name, "wl_subcompositor"))
        subcompositor = wl_registry_bind(r, id, &wl_subcompositor_interface, 1);
    else if (!strcmp(name, "wl_shm"))
        shm = wl_registry_bind(r, id, &wl_shm_interface, 1);
    else if (!strcmp(name, "xdg_wm_base")) {
        wm = wl_registry_bind(r, id, &xdg_wm_base_interface, 1);
        xdg_wm_base_add_listener(wm, &shell, NULL);
    } else if (!strcmp(name, "wp_cursor_shape_manager_v1")) {
        cursor_manager = wl_registry_bind(r, id, &wp_cursor_shape_manager_v1_interface, 1);
    } else if (!strcmp(name, "wl_seat")) {
        if (version < 2) fail("seat version");
        input_seat = wl_registry_bind(r, id, &wl_seat_interface, 2);
        wl_seat_add_listener(input_seat, &seats, NULL);
    }
}

static void removed(void *d, struct wl_registry *r, uint32_t name) {
    for (unsigned i = 0; i < sizeof(screens)/sizeof(*screens); i++) {
        struct screen *s = &screens[i];
        if (!s->output || s->global != name) continue;
        fprintf(stderr, "wldemo: removed %s\n", s->name);
        wl_output_release(s->output);
        *s = (struct screen){0};
    }
}

int main(void) {
    static const struct wl_registry_listener globals = {.global = global, .global_remove = removed};
    static const struct xdg_surface_listener surface_events = {.configure = configure};
    static const struct xdg_toplevel_listener top_events = {.configure = size, .close = close_window};
    if (!text_init()) fail("text init");
#ifdef SRVROS_WAYLAND_GTK_DEPS
    scene_init();
#endif
    struct wl_display *display = wl_display_connect(NULL);
    if (!display) fail("connect");
    struct wl_registry *registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &globals, NULL);
    if (wl_display_roundtrip(display) < 0 || !wm || !compositor || !shm || !cursor_manager) fail("registry");
    surface = wl_compositor_create_surface(compositor);
    static const struct wl_surface_listener membership = {.enter = screen_enter, .leave = screen_leave};
    wl_surface_add_listener(surface, &membership, NULL);
    struct xdg_surface *xdg = xdg_wm_base_get_xdg_surface(wm, surface);
    xdg_surface_add_listener(xdg, &surface_events, NULL);
    top = xdg_surface_get_toplevel(xdg);
    xdg_toplevel_add_listener(top, &top_events, NULL);
    xdg_toplevel_set_min_size(top, 0, 0);
    xdg_toplevel_set_max_size(top, 0, 0);
    xdg_toplevel_set_title(top, title);
    wl_surface_commit(surface);
    while (!done) {
        if (wl_display_dispatch(display) < 0) fail("dispatch");
        if (!done && configured && dirty && !busy && !waiting) draw();
    }
    xkb_state_unref(keys);
    if (keyboard) wl_keyboard_destroy(keyboard);
    if (cursor_device) wp_cursor_shape_device_v1_destroy(cursor_device);
    wp_cursor_shape_manager_v1_destroy(cursor_manager);
    if (subcompositor) wl_subcompositor_destroy(subcompositor);
    if (data_device) wl_data_device_release(data_device);
    if (icon_image) wl_surface_destroy(icon_image);
    if (cursor_image) wl_surface_destroy(cursor_image);
    xdg_toplevel_destroy(top);
    xdg_surface_destroy(xdg);
    wl_surface_attach(surface, NULL, 0, 0);
    wl_surface_commit(surface);
    wl_surface_destroy(surface);
    if (wl_display_roundtrip(display) < 0) fail("surface teardown");
    wl_display_disconnect(display);
#ifdef SRVROS_WAYLAND_GTK_DEPS
    scene_finish();
#endif
    text_finish();
    fprintf(stderr, "wldemo: closed\n");
    return 0;
}
