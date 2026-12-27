/* Forward descriptors directly within one private Wayland seat. A drop
 * between seats uses a bounded desktop route independent of the clipboard. */
#include "drag.h"
#include "clipboard.h"
#include <srvros/sys.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

typedef struct wl_resource Resource;
typedef struct wl_client Client;
#define COPY WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY
#define MOVE WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE
#define ACTIONS (COPY | WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE | WL_DATA_DEVICE_MANAGER_DND_ACTION_ASK)

static struct {
    Resource *origin;
    uint32_t serial, time;
    int moved;
    wl_fixed_t x, y;
} grab;

static struct {
    Resource *device, *source, *target, *offer;
    uint32_t serial, action, mask;
    int accepted, dropped;
} drag;

/* Text is relayed only between private seats that deskd paired at release.
 * Keep one bounded transaction independent of the clipboard. */
static struct {
    enum { IDLE, READING, SENDING, WAITING, RECEIVING, IMPORTED } state;
    uint64_t serial, server, window;
    int64_t deadline;
    int fd, read_by_target;
    unsigned action, size, offset;
    char bytes[DESK_DROP_TEXT_BYTES + 1];
} relay;
static int move_requested;
static const char *const formats[] = {"text/plain;charset=utf-8", "text/plain;charset=UTF-8", "text/plain"};
static void clear_relay(int success);
static int modern(Resource *r) { return r && wl_resource_get_version(r) >= 3; }
int drag_active(void) { return drag.device && !drag.dropped; }

static void leave(void) {
    if (drag.target && !drag.dropped) {
        wl_data_device_send_leave(drag.device);
        if (drag.source && drag.accepted) wl_data_source_send_target(drag.source, NULL);
        if (modern(drag.source) && drag.action) wl_data_source_send_action(drag.source, 0);
    }
    drag.target = drag.offer = NULL;
    drag.accepted = drag.action = drag.mask = 0;
}

static void end(int success) {
    leave();
    clear_relay(success);
    if (drag.source) {
        if (!success) wl_data_source_send_cancelled(drag.source);
        else if (modern(drag.source)) wl_data_source_send_dnd_finished(drag.source);
    }
    memset(&drag, 0, sizeof(drag));
}

void drag_cancel(void) {
    grab.origin = NULL;
    if (drag_active()) end(0);
}

void drag_forget(Resource *r) {
    if (!r) return;
    if (grab.origin == r) grab.origin = NULL;
    if (drag.source == r) {
        drag.source = NULL;
        end(0);
    } else if (drag.device == r) {
        drag.target = NULL;
        end(0);
    } else if (drag.target == r) {
        end(0);
    }
}

static int offered(const char *type) {
    if (!type) return 0;
    if (relay.state == IMPORTED) {
        for (unsigned i = 0; i < 3; ++i) if (!strcmp(type, formats[i])) return 1;
        return 0;
    }
    if (!drag.source) return 0;
    const struct source *s = wl_resource_get_user_data(drag.source);
    for (unsigned i = 0; i < s->count; ++i)
        if (!strcmp(type, s->mime[i])) return 1;
    return 0;
}

static void accept(Client *c, Resource *r, uint32_t serial, const char *type) {
    if (r != drag.offer || !drag_active() || serial != drag.serial) return;
    drag.accepted = offered(type);
    if (drag.source) wl_data_source_send_target(drag.source, drag.accepted ? type : NULL);
}

static void receive(Client *c, Resource *r, const char *type, int fd) {
    if (r == drag.offer && offered(type)) {
        if (relay.state == IMPORTED) {
            int flags = fcntl(fd, F_GETFL);
            if (flags >= 0 && !fcntl(fd, F_SETFL, flags | O_NONBLOCK) &&
                write(fd, relay.bytes, relay.size) == (ssize_t)relay.size)
                relay.read_by_target = 1;
        } else wl_data_source_send_send(drag.source, type, fd);
    }
    close(fd);
}

static void finish(Client *c, Resource *r) {
    if (r != drag.offer || !drag.dropped || !drag.accepted || !drag.action) {
        wl_resource_post_error(r, WL_DATA_OFFER_ERROR_INVALID_FINISH, "no accepted drop");
        return;
    }
    end(1);
}

static uint32_t source_actions(void) {
    if (relay.state == IMPORTED) return relay.action;
    const struct source *s = wl_resource_get_user_data(drag.source);
    return modern(drag.source) ? s->actions : COPY;
}

static void negotiate(uint32_t mask) {
    drag.mask = mask;
    uint32_t wanted = move_requested && modern(drag.offer) ? MOVE : COPY;
    if (relay.state == IMPORTED) wanted = relay.action;
    uint32_t action = source_actions() & mask & wanted;
    if (drag.action == action) return;
    drag.action = action;
    if (modern(drag.source)) wl_data_source_send_action(drag.source, action);
    if (modern(drag.offer)) wl_data_offer_send_action(drag.offer, action);
}

void drag_modifier(int move) {
    move_requested = move;
    if (drag_active() && drag.source && modern(drag.offer)) negotiate(drag.mask);
}

static void actions(Client *c, Resource *r, uint32_t mask, uint32_t preferred) {
    if (r != drag.offer || drag.dropped) return;
    if (mask & ~ACTIONS)
        wl_resource_post_error(r, WL_DATA_OFFER_ERROR_INVALID_ACTION_MASK, "unknown actions");
    else if ((preferred & ~mask) || (preferred & (preferred - 1)))
        wl_resource_post_error(r, WL_DATA_OFFER_ERROR_INVALID_ACTION, "invalid preference");
    else negotiate(mask);
}

void drag_source_actions(Client *c, Resource *r, uint32_t mask) {
    struct source *s = wl_resource_get_user_data(r);
    if (mask & ~ACTIONS)
        wl_resource_post_error(r, WL_DATA_SOURCE_ERROR_INVALID_ACTION_MASK, "unknown actions");
    else if (s->has_actions || s->used)
        wl_resource_post_error(r, WL_DATA_SOURCE_ERROR_INVALID_SOURCE, "actions already set");
    else {
        s->actions = mask;
        s->has_actions = 1;
    }
}

static void forget_offer(Resource *r) {
    if (r != drag.offer) return;
    if (drag.dropped) end(!modern(r));
    else {
        drag.offer = NULL;
        drag.accepted = 0;
    }
}

static void destroy(Client *c, Resource *r) { wl_resource_destroy(r); }

void drag_motion(Resource *target, uint32_t time, wl_fixed_t x, wl_fixed_t y) {
    static const struct wl_data_offer_interface impl = {
        .accept = accept, .receive = receive, .destroy = destroy,
        .finish = finish, .set_actions = actions
    };
    if (!drag_active()) {
        if (grab.origin) {
            grab.x = x;
            grab.y = y;
            grab.time = time;
            grab.moved = 1;
        }
        return;
    }
    if (target == drag.target) {
        if (target) wl_data_device_send_motion(drag.device, time, x, y);
        return;
    }
    leave();
    if (!target) return;
    Client *client = wl_resource_get_client(drag.device);
    if (wl_resource_get_client(target) != client) return;
    if (drag.source || relay.state == IMPORTED) {
        const struct source *s = drag.source ? wl_resource_get_user_data(drag.source) : NULL;
        Resource *offer = wl_resource_create(client, &wl_data_offer_interface,
                                             wl_resource_get_version(drag.device), 0);
        if (!offer) { wl_client_post_no_memory(client); end(0); return; }
        drag.offer = offer;
        wl_resource_set_implementation(offer, &impl, NULL, forget_offer);
        wl_data_device_send_data_offer(drag.device, offer);
        for (unsigned i = 0; i < (s ? s->count : 3); ++i)
            wl_data_offer_send_offer(offer, s ? s->mime[i] : formats[i]);
        if (modern(offer)) wl_data_offer_send_source_actions(offer, source_actions());
        else negotiate(COPY);
    }
    drag.target = target;
    drag.serial = wl_display_next_serial(wl_client_get_display(client));
    wl_data_device_send_enter(drag.device, drag.serial, target, x, y, drag.offer);
}

void drag_grab(Resource *origin, uint32_t serial, wl_fixed_t x, wl_fixed_t y) {
    if (relay.state) end(0);
    drag_cancel();
    grab.origin = origin;
    grab.serial = serial;
    grab.moved = 0;
    grab.x = x;
    grab.y = y;
}

void drag_start(Client *c, Resource *device, Resource *source, Resource *origin,
                Resource *icon, uint32_t serial) {
    struct source *s = source ? wl_resource_get_user_data(source) : NULL;
    if (s && s->used) {
        wl_resource_post_error(device, WL_DATA_DEVICE_ERROR_USED_SOURCE, "source already in use");
        return;
    }
    if (s) s->used = 1;
    if (!serial || !grab.origin || origin != grab.origin || serial != grab.serial || drag_active()) {
        if (source) wl_data_source_send_cancelled(source);
        return;
    }
    if (icon && !drag_claim_icon(icon)) {
        wl_resource_post_error(device, WL_DATA_DEVICE_ERROR_ROLE, "drag icon already has a role");
        return;
    }
    if (drag.dropped) end(0);
    drag.device = device;
    drag.source = source;
    grab.serial = 0;
    drag_motion(origin, 0, grab.x, grab.y);
    /* A toolkit may start the drag asynchronously after crossing its
     * threshold. Replay the latest motion so it can negotiate a drop
     * even if the pointer has already come to rest. */
    if (drag_active() && grab.moved)
        drag_motion(origin, grab.time, grab.x, grab.y);
}

void drag_release(void) {
    grab.origin = NULL;
    if (!drag_active()) return;
    if (!drag.target || (drag.source && (!drag.offer || !drag.action ||
        (modern(drag.offer) && !drag.accepted)))) {
        end(0);
        return;
    }
    wl_data_device_send_drop(drag.device);
    drag.dropped = 1;
    if (modern(drag.source)) wl_data_source_send_dnd_drop_performed(drag.source);
    if (!drag.source && relay.state != IMPORTED) end(1);
    /* Keep the offer alive for receive requests sent after the drop. */
}

static struct desk_packet transfer_packet(void) {
    struct desk_packet p = desk_packet_new(DESK_TEXT_DROP);
    p.window = relay.window;
    p.serial = relay.serial;
    p.value = relay.action;
    return p;
}

static void clear_relay(int success) {
    if (!relay.state) return;
    if (relay.state == READING) close(relay.fd);
    if (relay.state == IMPORTED) {
        struct desk_packet reply = transfer_packet();
        /* Finish alone cannot confirm that the receiver read the data. */
        if (!success || !relay.read_by_target) reply.value = 0;
        desk_send(relay.server, &reply);
    }
    memset(&relay, 0, sizeof(relay));
}

static void begin_relay(struct desk_app *app, uint64_t serial, unsigned action) {
    relay.window = app->window;
    relay.server = app->server;
    relay.serial = serial;
    relay.action = action;
    relay.deadline = srv_monotonic_us() + 5000000;
}

/* A native release outside this seat supplies a one-use route, never
 * another application's PID. Read asynchronously until EOF, including
 * one extra byte to detect oversize selections without truncating them. */
int drag_export(struct desk_app *app, const struct desk_packet *release) {
    if (!drag_active() || !drag.source || relay.state || !release->serial ||
        (release->surface != COPY && release->surface != MOVE) ||
        !(source_actions() & release->surface)) return 0;
    const char *type = NULL;
    for (unsigned i = 0; i < 3; ++i) if (offered(formats[i])) { type = formats[i]; break; }
    if (!type) return 0;
    int fds[2];
    if (pipe2(fds, O_CLOEXEC)) return 0;
    int flags = fcntl(fds[0], F_GETFL);
    if (flags < 0 || fcntl(fds[0], F_SETFL, flags | O_NONBLOCK)) {
        close(fds[0]); close(fds[1]); return 0;
    }
    leave();
    begin_relay(app, release->serial, release->surface);
    relay.state = READING;
    relay.fd = fds[0];
    drag.dropped = 1;
    wl_data_source_send_target(drag.source, type);
    if (modern(drag.source)) wl_data_source_send_action(drag.source, relay.action);
    wl_data_source_send_send(drag.source, type, fds[1]);
    close(fds[1]);
    return 1;
}

int drag_pending(void) { return drag.device || relay.state; }

void drag_pump(void) {
    if (!relay.state) return;
    if (srv_monotonic_us() >= relay.deadline) { end(0); return; }
    if (relay.state == IMPORTED) {
        if (drag_active() && drag.accepted && drag.action) drag_release();
        return;
    }
    if (relay.state == READING) {
        ssize_t n = read(relay.fd, relay.bytes + relay.size, sizeof(relay.bytes) - relay.size);
        if (n < 0 && (errno == EINTR || errno == EAGAIN)) return;
        if (n < 0 || (size_t)n + relay.size >= sizeof(relay.bytes)) { end(0); return; }
        if (n) { relay.size += n; return; }
        if (!relay.size) { end(0); return; }
        close(relay.fd);
        relay.state = SENDING;
    }
    while (relay.state == SENDING) {
        struct desk_packet p = transfer_packet();
        p.width = relay.size;
        p.height = relay.offset;
        unsigned length = p.width - p.height;
        if (length > sizeof(p.text)) length = sizeof(p.text);
        memcpy(p.text, relay.bytes + p.height, length);
        if (desk_send(relay.server, &p)) return;
        relay.offset += length;
        if (relay.offset == relay.size) relay.state = WAITING;
    }
}

void drag_packet(struct desk_app *app, Resource *target, const struct desk_packet *p) {
    if (!p->serial || app->window != p->window || app->closing) return;
    if (!p->width) {
        if (relay.state != WAITING || relay.serial != p->serial || relay.window != p->window) return;
        int success = p->value == relay.action && srv_monotonic_us() < relay.deadline;
        if (success && modern(drag.source)) wl_data_source_send_dnd_drop_performed(drag.source);
        end(success);
        return;
    }
    Resource *device = clipboard_device();
    if (drag.device || !target || !modern(device) || p->generation != app->generation ||
        app->generation != app->configure.generation || p->width > DESK_DROP_TEXT_BYTES ||
        p->height >= p->width || (p->value != COPY && p->value != MOVE)) return;
    if (!p->height && (!relay.state || relay.state == RECEIVING)) {
        clear_relay(0);
        begin_relay(app, p->serial, p->value);
        relay.state = RECEIVING;
        relay.size = p->width;
    }
    if (relay.state != RECEIVING || relay.serial != p->serial || relay.window != p->window ||
        relay.size != p->width || relay.offset != p->height || relay.action != p->value) return;
    unsigned length = p->width - p->height;
    if (length > sizeof(p->text)) length = sizeof(p->text);
    memcpy(relay.bytes + p->height, p->text, length);
    relay.offset += length;
    if (relay.offset < relay.size) return;
    relay.state = IMPORTED;
    drag.device = device;
    wl_fixed_t x = wl_fixed_from_int(p->x), y = wl_fixed_from_int(p->y);
    uint32_t time = srv_monotonic_us() / 1000;
    drag_motion(target, time, x, y);
    if (drag_active()) drag_motion(target, time, x, y);
}
