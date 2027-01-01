/* One seat, one trusted client. The native clipboard owns a snapshot, so
 * fetch a selection while the source still exists, never on another app's
 * paste. Neither direction may block the compositor on pipe capacity. */
#include "clipboard.h"
#include "drag.h"
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <srvros/desk_clipboard.h>
#include <srvros/sys.h>
#ifdef SRVROS_WAYLAND_TEST_TITLES
#include <srvros/desk_log.h>
#endif

typedef struct wl_resource Resource;
typedef struct wl_client Client;
/* Advertise only representations actually copied. Charset aliases share
 * one slot. Prefer explicit UTF-8 when a source also offers plain text. */
static const struct { const char *name; unsigned slot; } formats[] = {
    {"text/plain;charset=utf-8", DESK_CLIP_TEXT},
    {"text/plain;charset=UTF-8", DESK_CLIP_TEXT},
    {"text/plain", DESK_CLIP_TEXT},
    {"text/html", DESK_CLIP_HTML},
    {"text/rtf", DESK_CLIP_RTF},
    {"text/uri-list", DESK_CLIP_URI},
    {"image/png", DESK_CLIP_PNG},
    {"image/jpeg", DESK_CLIP_JPEG},
};
#define FORMAT_COUNT (sizeof(formats)/sizeof(formats[0]))

static struct {
    struct desk_clipboard_client native;
    struct desk_app *focus;
    Resource *device, *source, *offer;
    uint32_t serials[8], next;
    unsigned char bytes[DESK_CLIP_WIRE + 1];
    struct desk_clip_formats sizes;
    const char *requested[DESK_CLIP_COUNT];
    unsigned slot;
    size_t start, limit;
    int fd, reading;
    size_t offset;
    int64_t deadline;
} clip = {.fd = -1};

static uint64_t tick(void) { return srv_monotonic_us() / 10000; }

static void stop_pipe(void) {
    if (clip.fd >= 0) close(clip.fd);
    clip.fd = -1;
}

static int start_pipe(int fd, int reading) {
    int flags = fcntl(fd, F_GETFL);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
        close(fd);
        return -1;
    }
    clip.fd = fd;
    clip.offset = 0;
    clip.reading = reading;
    clip.deadline = srv_monotonic_us() + 5000000;
    return 0;
}

static void reset_selection(void) {
    stop_pipe();
    clip.native.mode = 0;
    if (clip.source) wl_data_source_send_cancelled(clip.source);
    clip.source = NULL;
    clip.offer = NULL;
}

static void refresh(void) {
    if (!clip.focus || !clip.device) return;
    clip.native.window = clip.focus->window;
    clip.native.buffer = clip.bytes;
    desk_clipboard_paste_formats(&clip.native, clip.focus->server, tick());
}

void clipboard_focus(struct desk_app *window) {
    if (window == clip.focus) return;
    drag_cancel();
    reset_selection();
    if (clip.device && clip.focus) wl_data_device_send_selection(clip.device, NULL);
    memset(clip.serials, 0, sizeof(clip.serials));
    clip.focus = window;
    refresh();
}

void clipboard_input(uint32_t serial) {
    clip.serials[clip.next++ % 8] = serial;
}

int clipboard_recent_input(uint32_t serial) {
    if (!clip.focus || !serial) return 0;
    for (int i = 0; i < 8; i++) if (clip.serials[i] == serial) return 1;
    return 0;
}

static void destroy(Client *c, Resource *r) { wl_resource_destroy(r); }
static void accept(Client *c, Resource *r, uint32_t serial, const char *type) {}

static void receive(Client *c, Resource *r, const char *type, int fd) {
    if (r == clip.offer && clip.focus && clip.fd < 0) {
        for (unsigned i = 0; i < FORMAT_COUNT; ++i) {
            unsigned slot = formats[i].slot;
            if (!clip.sizes.size[slot] || strcmp(type, formats[i].name)) continue;
            clip.start = 0;
            for (unsigned j = 0; j < slot; ++j) clip.start += clip.sizes.size[j];
            clip.limit = clip.sizes.size[slot];
            if (!start_pipe(fd, 0)) clipboard_pump();
            return;
        }
    }
    close(fd);
}

static void drop_offer(Resource *r) {
    if (r == clip.offer) clip.offer = NULL;
}

static void invalid_finish(Client *c, Resource *r) {
    wl_resource_post_error(r, WL_DATA_OFFER_ERROR_INVALID_FINISH, "clipboard offer");
}

static void invalid_actions(Client *c, Resource *r, uint32_t mask, uint32_t preferred) {
    wl_resource_post_error(r, WL_DATA_OFFER_ERROR_INVALID_OFFER, "clipboard offer");
}

void clipboard_packet(const struct desk_packet *p) {
    static const struct wl_data_offer_interface impl = {
        .accept = accept, .receive = receive, .destroy = destroy,
        .finish = invalid_finish, .set_actions = invalid_actions
    };
    int paste = clip.native.mode == 2;
    int status = desk_clipboard_receive(&clip.native, p);
    if (!status) return;
    if (status < 0) {
        reset_selection();
        if (!paste) refresh();
        return;
    }
    if (paste) {
        clip.sizes = (struct desk_clip_formats){0};
        if (clip.native.formats) {
            if (desk_clip_unpack(&clip.sizes, clip.bytes, clip.native.length)) return;
        } else clip.sizes.size[DESK_CLIP_TEXT] = clip.native.length;
    }
#ifdef SRVROS_WAYLAND_TEST_TITLES
    desk_log("wayland-test: clipboard %s %u bytes\n", paste ? "read" : "wrote", clip.sizes.size[DESK_CLIP_TEXT]);
#endif
    if (!paste) return;
    if (clip.native.length) {
        Client *c = wl_resource_get_client(clip.device);
        clip.offer = wl_resource_create(c, &wl_data_offer_interface, wl_resource_get_version(clip.device), 0);
        if (!clip.offer) { wl_client_post_no_memory(c); return; }
        wl_resource_set_implementation(clip.offer, &impl, NULL, drop_offer);
        wl_data_device_send_data_offer(clip.device, clip.offer);
        for (unsigned i = 0; i < FORMAT_COUNT; ++i)
            if (clip.sizes.size[formats[i].slot])
                wl_data_offer_send_offer(clip.offer, formats[i].name);
    }
    wl_data_device_send_selection(clip.device, clip.offer);
}

static void failed_copy(void) {
    reset_selection();
    refresh();
}

/* Request one fd at a time. Do not publish until every selected
 * representation has reached EOF. The first extra byte detects overflow. */
static void next_format(void) {
    while (clip.slot < DESK_CLIP_COUNT && !clip.requested[clip.slot]) ++clip.slot;
    if (clip.slot == DESK_CLIP_COUNT) {
        if (clip.start == clip.sizes.size[DESK_CLIP_TEXT]) {
            if (desk_clipboard_copy(&clip.native, clip.focus->server, clip.bytes, clip.start, tick()))
                failed_copy();
        } else if (desk_clipboard_copy_formats(&clip.native, clip.focus->server, &clip.sizes, tick()))
            failed_copy();
        return;
    }
    int fds[2];
    if (!clip.source || pipe2(fds, O_CLOEXEC)) { failed_copy(); return; }
    clip.limit = clip.slot == DESK_CLIP_TEXT ? DESK_CLIPBOARD_BYTES : DESK_CLIP_PAYLOAD - clip.start;
    if (start_pipe(fds[0], 1)) failed_copy();
    else wl_data_source_send_send(clip.source, clip.requested[clip.slot], fds[1]);
    close(fds[1]);
}

int clipboard_pending(void) { return clip.fd >= 0 || clip.native.mode; }

void clipboard_pump(void) {
    if (desk_clipboard_tick(&clip.native, tick()) < 0) reset_selection();
    if (clip.fd < 0) return;
    if (srv_monotonic_us() >= clip.deadline) {
        if (clip.reading) failed_copy();
        else stop_pipe();
        return;
    }
    unsigned char *data = clip.bytes + clip.start + clip.offset;
    ssize_t n = clip.reading ? read(clip.fd, data, clip.limit + 1 - clip.offset)
                             : write(clip.fd, data, clip.limit - clip.offset);
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
    if (n > 0) clip.offset += n;
    if (!clip.reading) {
        if (n <= 0 || clip.offset == clip.limit) stop_pipe();
    } else if (n < 0 || clip.offset > clip.limit) {
        failed_copy();
    } else if (!n) {
        stop_pipe();
        clip.sizes.size[clip.slot++] = clip.offset;
        clip.start += clip.offset;
        next_format();
    }
}

static void offer(Client *c, Resource *r, const char *type) {
    struct source *s = wl_resource_get_user_data(r);
    if (s->used || !*type || strlen(type) >= DRAG_MIME) return;
    for (unsigned i = 0; i < s->count; ++i)
        if (!strcmp(s->mime[i], type)) return;
    if (s->count == DRAG_TYPES) return;
    strcpy(s->mime[s->count++], type);
}

static void drop_source(Resource *r) {
    drag_forget(r);
    if (clip.source == r) clip.source = NULL;
    free(wl_resource_get_user_data(r));
}

static void create_source(Client *c, Resource *r, uint32_t id) {
    static const struct wl_data_source_interface impl = {.offer = offer, .destroy = destroy, .set_actions = drag_source_actions};
    struct source *s = calloc(1, sizeof(*s));
    Resource *source = s ? wl_resource_create(c, &wl_data_source_interface, wl_resource_get_version(r), id) : NULL;
    if (!source) { free(s); wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(source, &impl, s, drop_source);
}

static void select_source(Client *c, Resource *r, Resource *source, uint32_t serial) {
    struct source *s = source ? wl_resource_get_user_data(source) : NULL;
    /* GTK advertises SAVE_TARGETS and repeats set_selection immediately.
     * Keep the existing transfer and its original input authorization. */
    if (source && source == clip.source) return;
    if (s && (s->used || s->has_actions)) {
        wl_resource_post_error(r, WL_DATA_DEVICE_ERROR_USED_SOURCE, "source already used or reserved for drag");
        return;
    }
    const char *requested[DESK_CLIP_COUNT] = {0};
    int supported = 0;
    if (s) {
        for (unsigned i = 0; i < FORMAT_COUNT; ++i) {
            if (requested[formats[i].slot]) continue;
            for (unsigned j = 0; j < s->count; ++j) {
                if (strcmp(s->mime[j], formats[i].name)) continue;
                requested[formats[i].slot] = formats[i].name;
                supported = 1;
                break;
            }
        }
    }
    if (!clipboard_recent_input(serial) || (s && !supported)) {
        if (source) wl_data_source_send_cancelled(source);
        return;
    }
    reset_selection();
    clip.source = source;
    if (s) s->used = 1;
    clip.sizes = (struct desk_clip_formats){0};
    memcpy(clip.requested, requested, sizeof(requested));
    clip.slot = clip.start = 0;
    next_format();
}

static void drop_device(Resource *r) {
    drag_forget(r);
    clip.device = NULL;
    reset_selection();
}

static void get_device(Client *c, Resource *r, uint32_t id, Resource *seat) {
    static const struct wl_data_device_interface impl = {
        .start_drag = drag_start, .set_selection = select_source, .release = destroy
    };
    if (clip.device) { wl_client_post_implementation_error(c, "duplicate data device"); return; }
    clip.device = wl_resource_create(c, &wl_data_device_interface, wl_resource_get_version(r), id);
    if (!clip.device) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(clip.device, &impl, NULL, drop_device);
    refresh();
}

struct wl_resource *clipboard_device(void) { return clip.device; }

void clipboard_bind(Client *c, void *data, uint32_t version, uint32_t id) {
    static const struct wl_data_device_manager_interface impl = {
        .create_data_source = create_source, .get_data_device = get_device
    };
    Resource *r = wl_resource_create(c, &wl_data_device_manager_interface, version, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &impl, NULL, NULL);
}
