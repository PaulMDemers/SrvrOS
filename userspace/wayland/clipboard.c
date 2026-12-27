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
static const char *const types[] = {"text/plain;charset=utf-8", "text/plain"};
static const char upper_utf8[] = "text/plain;charset=UTF-8";
static struct {
    struct desk_clipboard_client native;
    struct desk_app *focus;
    Resource *device, *source, *offer;
    uint32_t serials[8], next;
    unsigned char bytes[DESK_CLIPBOARD_BYTES + 1];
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
    desk_clipboard_paste(&clip.native, clip.focus->server, tick());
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
    if (r != clip.offer || !clip.focus || clip.fd >= 0 ||
        (strcmp(type, types[0]) && strcmp(type, types[1]))) {
        close(fd);
        return;
    }
    if (!start_pipe(fd, 0)) clipboard_pump();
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
#ifdef SRVROS_WAYLAND_TEST_TITLES
    desk_log("wayland-test: clipboard %s %u bytes\n", paste ? "read" : "wrote", clip.native.length);
#endif
    if (!paste) return;
    if (clip.native.length) {
        Client *c = wl_resource_get_client(clip.device);
        clip.offer = wl_resource_create(c, &wl_data_offer_interface, wl_resource_get_version(clip.device), 0);
        if (!clip.offer) { wl_client_post_no_memory(c); return; }
        wl_resource_set_implementation(clip.offer, &impl, NULL, drop_offer);
        wl_data_device_send_data_offer(clip.device, clip.offer);
        wl_data_offer_send_offer(clip.offer, types[0]);
        wl_data_offer_send_offer(clip.offer, types[1]);
    }
    wl_data_device_send_selection(clip.device, clip.offer);
}

static void copy(size_t size) {
    desk_clipboard_copy(&clip.native, clip.focus->server, clip.bytes, size, tick());
}

int clipboard_pending(void) { return clip.fd >= 0 || clip.native.mode; }

void clipboard_pump(void) {
    if (desk_clipboard_tick(&clip.native, tick()) < 0) reset_selection();
    if (clip.fd < 0) return;
    if (srv_monotonic_us() >= clip.deadline) {
        if (clip.reading) { reset_selection(); refresh(); }
        else stop_pipe();
        return;
    }
    unsigned char *data = clip.bytes + clip.offset;
    ssize_t n = clip.reading ? read(clip.fd, data, sizeof(clip.bytes) - clip.offset)
                             : write(clip.fd, data, clip.native.length - clip.offset);
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
    if (n > 0) clip.offset += n;
    if (!clip.reading) {
        if (n <= 0 || clip.offset == clip.native.length) stop_pipe();
    } else if (n < 0 || clip.offset > DESK_CLIPBOARD_BYTES) {
        reset_selection();
        refresh();
    } else if (!n) {
        stop_pipe();
        copy(clip.offset);
    }
}

static void offer(Client *c, Resource *r, const char *type) {
    struct source *s = wl_resource_get_user_data(r);
    if (s->used || !*type || strlen(type) >= DRAG_MIME) return;
    for (unsigned i = 0; i < s->count; ++i)
        if (!strcmp(s->mime[i], type)) return;
    if (s->count == DRAG_TYPES) return;
    strcpy(s->mime[s->count++], type);
    if (!strcmp(type, types[0])) s->type = types[0];
    else if (!strcmp(type, upper_utf8)) s->type = upper_utf8;
    else if (!s->type && !strcmp(type, types[1])) s->type = types[1];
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
    if (!clipboard_recent_input(serial) || (s && !s->type)) {
        if (source && source != clip.source) wl_data_source_send_cancelled(source);
        return;
    }
    reset_selection();
    if (!s) { copy(0); return; }
    clip.source = source;
    s->used = 1;
    int fds[2];
    if (pipe2(fds, O_CLOEXEC)) { reset_selection(); return; }
    if (start_pipe(fds[0], 1)) reset_selection();
    else wl_data_source_send_send(source, s->type, fds[1]);
    close(fds[1]);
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
