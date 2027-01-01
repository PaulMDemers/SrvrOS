/* Drive a real Wayland socket, including fd passing, and deskd's clipboard
 * packet state machine. Advance the clock explicitly for stalled clients. */
#include <assert.h>
#include <stdlib.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include <wayland-client.h>
#include "../userspace/wayland/clipboard.h"
#include "../userspace/wayland/drag.h"
#include "../userspace/deskd/clipboard.h"

static long clock_us;
static struct wl_display *server, *client;
static struct wl_data_device_manager *manager;
static struct wl_seat *seat;
static struct wl_compositor *compositor;
static struct wl_resource *surfaces[2];
static unsigned surface_count, protocol = 3;
static struct wl_surface *origin, *destination;
static struct wl_data_offer *entered;
static unsigned enter_serial, drops, leaves, motions, finished, performed, action;
static int cancelled_drags;
static unsigned supported = 1, routed;
static struct desk_packet route[4];
static const char *mime, *payload;

int drag_claim_icon(struct wl_resource *surface) { return !surface; }

static void make_surface(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    assert(surface_count < 2);
    surfaces[surface_count++] = wl_resource_create(c, &wl_surface_interface, 1, id);
}
static void bind_compositor(struct wl_client *c, void *d, uint32_t version, uint32_t id) {
    static const struct wl_compositor_interface impl = {.create_surface = make_surface};
    struct wl_resource *r = wl_resource_create(c, &wl_compositor_interface, 1, id);
    wl_resource_set_implementation(r, &impl, NULL, NULL);
}
static struct wl_data_device *device;
static struct wl_data_offer *selection;
static struct desk_clipboard_store store;
static struct desk_clipboard_peer peer = {.pid = 2, .window = 1};
static struct desk_app window = {.server = 1, .window = 1};
static int writer = -1, cancellations;

long srv_monotonic_us(void) { return clock_us; }

struct desk_packet desk_packet_new(uint32_t type) {
    return (struct desk_packet){.type = type};
}

int desk_send(uint64_t target, const struct desk_packet *packet) {
    if (packet->type == DESK_TEXT_DROP) {
        assert(target == 1 && routed < 4);
        route[routed++] = *packet;
        return 0;
    }
    if (target == peer.pid) clipboard_packet(packet);
    else desk_clipboard_request(&store, &peer, 1, packet, clock_us / 10000);
    return 0;
}

static void requests(void) {
    assert(wl_display_flush(client) >= 0);
    assert(!wl_event_loop_dispatch(wl_display_get_event_loop(server), 0));
    clipboard_pump();
    desk_clipboard_service(&store, &peer, clock_us / 10000);
    wl_display_flush_clients(server);
}

static void events(void) {
    requests();
    assert(wl_display_dispatch(client) > 0);
}

static void bind_seat(struct wl_client *c, void *d, uint32_t version, uint32_t id) {
    assert(wl_resource_create(c, &wl_seat_interface, 1, id));
}

static void global(void *d, struct wl_registry *r, uint32_t id, const char *name, uint32_t version) {
    if (!strcmp(name, "wl_compositor")) compositor = wl_registry_bind(r, id, &wl_compositor_interface, 1);
    if (!strcmp(name, "wl_seat")) seat = wl_registry_bind(r, id, &wl_seat_interface, 1);
    if (!strcmp(name, "wl_data_device_manager"))
        manager = wl_registry_bind(r, id, &wl_data_device_manager_interface, protocol);
}

static void offer_type(void *d, struct wl_data_offer *o, const char *type) {
    if (mime) assert(!strcmp(type, mime));
}
static void offer_actions(void *d, struct wl_data_offer *o, uint32_t mask) { assert(mask == supported); }
static void offer_action(void *d, struct wl_data_offer *o, uint32_t chosen) { action = chosen; }
static void offered(void *d, struct wl_data_device *dev, struct wl_data_offer *offer) {
    static const struct wl_data_offer_listener listener = {
        .offer = offer_type, .source_actions = offer_actions, .action = offer_action
    };
    wl_data_offer_add_listener(offer, &listener, NULL);
}
static void enter(void *d, struct wl_data_device *dev, uint32_t serial, struct wl_surface *surface,
                  wl_fixed_t x, wl_fixed_t y, struct wl_data_offer *offer) {
    assert(surface == origin || surface == destination);
    entered = offer;
    enter_serial = serial;
}
static void leave(void *d, struct wl_data_device *dev) { ++leaves; }
static void motion(void *d, struct wl_data_device *dev, uint32_t time, wl_fixed_t x, wl_fixed_t y) {
    assert((x == 12 && y == 13) || (x == wl_fixed_from_int(7) && y == wl_fixed_from_int(9)));
    ++motions;
}
static void drop(void *d, struct wl_data_device *dev) { ++drops; }
static void send_drop(void *d, struct wl_data_source *src, const char *type, int fd) {
    assert(!strcmp(type, mime));
    assert(write(fd, payload, strlen(payload)) == (ssize_t)strlen(payload));
    close(fd);
}
static void target(void *d, struct wl_data_source *src, const char *type) {
    assert(!type || !strcmp(type, mime));
}
static void cancel_drop(void *d, struct wl_data_source *src) { ++cancelled_drags; }
static void complete(void *d, struct wl_data_source *src) { ++finished; }
static void performed_drop(void *d, struct wl_data_source *src) { ++performed; }
static void chosen(void *d, struct wl_data_source *src, uint32_t mask) { assert(mask == 1 || mask == 2 || mask == 0); }

static void selected(void *d, struct wl_data_device *dev, struct wl_data_offer *offer) {
    selection = offer;
}

static void send_data(void *d, struct wl_data_source *src, const char *type, int fd) {
    assert(!strcmp(type, "text/plain;charset=utf-8") && writer == -1);
    writer = fd;
}

static void cancelled(void *d, struct wl_data_source *src) { cancellations++; }

static struct wl_data_source *choose(uint32_t serial, int text) {
    static const struct wl_data_source_listener listener = {.send = send_data, .cancelled = cancelled};
    struct wl_data_source *src = wl_data_device_manager_create_data_source(manager);
    wl_data_source_add_listener(src, &listener, NULL);
    wl_data_source_offer(src, "application/x-unsupported");
    if (text) {
        wl_data_source_offer(src, "text/plain");
        wl_data_source_offer(src, "text/plain;charset=utf-8");
    }
    wl_data_device_set_selection(device, src, serial);
    events();
    return src;
}

static int receive(struct wl_data_offer *offer, const char *type) {
    int pair[2];
    assert(!pipe2(pair, O_NONBLOCK | O_CLOEXEC));
    wl_data_offer_receive(offer, type, pair[1]);
    close(pair[1]);
    requests();
    return pair[0];
}

static void close_writer(void) {
    close(writer);
    writer = -1;
    requests();
}

static struct wl_data_source *start(uint32_t serial) {
    static const struct wl_data_source_listener listener = {
        .send = send_drop, .target = target, .cancelled = cancel_drop,
        .dnd_drop_performed = performed_drop, .dnd_finished = complete, .action = chosen
    };
    struct wl_data_source *src = wl_data_device_manager_create_data_source(manager);
    wl_data_source_add_listener(src, &listener, NULL);
    wl_data_source_offer(src, mime);
    if (protocol >= 3) wl_data_source_set_actions(src, supported);
    wl_data_device_start_drag(device, src, origin, NULL, serial);
    events();
    return src;
}

static void transfer(const char *type, const char *data) {
    mime = type;
    payload = data;
    unsigned before = drops, moved = motions, left = leaves;
    drag_grab(surfaces[0], 99, 1, 2);
    drag_motion(surfaces[0], 8, 3, 4);
    drag_motion(surfaces[0], 9, 12, 13);
    struct wl_data_source *src = start(99);
    assert(drag_active() && entered && motions == moved + 1);
    struct wl_data_offer *old = entered;
    drag_motion(surfaces[1], 10, 7, 8);
    drag_motion(surfaces[1], 11, 12, 13);
    events();
    assert(entered != old && leaves == left + 1 && motions == moved + 2);
    char bytes[256];
    int fd = receive(old, type);
    assert(read(fd, bytes, sizeof(bytes)) == 0);
    close(fd);
    wl_data_offer_destroy(old);
    fd = receive(entered, "application/x-not-offered");
    assert(read(fd, bytes, sizeof(bytes)) == 0);
    close(fd);
    wl_data_offer_accept(entered, enter_serial, type);
    if (protocol >= 3) wl_data_offer_set_actions(entered, 1, 1);
    events();
    assert(protocol < 3 || action == 1);
    drag_release();
    events();
    assert(!drag_active() && drops == before + 1);
    fd = receive(entered, type);
    assert(wl_display_dispatch(client) > 0);
    assert(read(fd, bytes, sizeof(bytes)) == (ssize_t)strlen(data));
    assert(!memcmp(bytes, data, strlen(data)));
    close(fd);
    if (protocol >= 3) {
        wl_data_offer_finish(entered);
        events();
        assert(performed == drops && finished == drops);
    }
    wl_data_offer_destroy(entered);
    wl_data_source_destroy(src);
    requests();
    entered = NULL;
}

static void test_relay(void) {
    struct desk_packet release = {.serial = 501, .surface = DESK_DROP_MOVE};
    unsigned completed = finished, canceled = cancelled_drags;
    mime = "text/plain;charset=utf-8";
    payload = "A long UTF-8 text selection that spans more than one desktop packet. "
              "A second sentence with café and 日本語.";
    supported = 3;
    drag_grab(surfaces[0], 101, 0, 0);
    struct wl_data_source *src = start(101);
    wl_data_offer_accept(entered, enter_serial, mime);
    wl_data_offer_set_actions(entered, 3, 2);
    events();
    assert(action == DESK_DROP_COPY);
    drag_modifier(1);
    events();
    assert(action == DESK_DROP_MOVE);
    assert(drag_export(&window, &release));
    events();
    drag_pump();
    drag_pump();
    assert(routed == 2 && route[0].width == strlen(payload) && route[1].height == sizeof(route[0].text));
    assert(!memcmp(route[0].text, payload, sizeof(route[0].text)));
    assert(!memcmp(route[1].text, payload + route[1].height, strlen(payload) - route[1].height));
    struct desk_packet ack = {.serial = 500, .window = 1, .value = DESK_DROP_MOVE};
    drag_packet(&window, surfaces[0], &ack);
    assert(finished == completed);
    ack.serial++;
    drag_packet(&window, surfaces[0], &ack);
    events();
    assert(finished == completed + 1 && cancelled_drags == canceled);
    wl_data_offer_destroy(entered);
    wl_data_source_destroy(src);
    requests();

    /* Play the packets into the other surface as an independent seat. */
    mime = NULL;
    supported = DESK_DROP_MOVE;
    for (unsigned i = 0; i < 2; ++i) {
        route[i].x = 7; route[i].y = 9;
        drag_packet(&window, surfaces[1], &route[i]);
        assert(drag_active() == (i == 1));
    }
    events();
    wl_data_offer_accept(entered, enter_serial, "text/plain");
    wl_data_offer_set_actions(entered, 3, 2);
    events();
    drag_pump();
    events();
    assert(action == DESK_DROP_MOVE && !drag_active());
    char bytes[256];
    int fd = receive(entered, "text/plain");
    assert(read(fd, bytes, sizeof(bytes)) == (ssize_t)strlen(payload));
    assert(!memcmp(bytes, payload, strlen(payload)));
    close(fd);
    wl_data_offer_finish(entered);
    wl_data_offer_destroy(entered);
    requests();
    assert(routed == 3 && route[2].serial == 501 && route[2].value == DESK_DROP_MOVE && !route[2].width);

    /* A target that finishes without fetching the selection cannot
     * authorize removal of the original. */
    for (unsigned i = 0; i < 2; ++i) {
        route[i].serial = 503;
        drag_packet(&window, surfaces[1], &route[i]);
    }
    events();
    wl_data_offer_accept(entered, enter_serial, "text/plain");
    wl_data_offer_set_actions(entered, 3, 2);
    events();
    drag_pump();
    events();
    wl_data_offer_finish(entered);
    wl_data_offer_destroy(entered);
    requests();
    assert(routed == 4 && route[3].serial == 503 && !route[3].value);

    /* Missing acknowledgement must never complete a move. */
    mime = "text/plain";
    drag_grab(surfaces[0], 102, 0, 0);
    src = start(102);
    release.serial++;
    assert(drag_export(&window, &release));
    events();
    clock_us += 6000000;
    drag_pump();
    events();
    assert(cancelled_drags == canceled + 1 && finished == completed + 1);
    wl_data_offer_destroy(entered);
    wl_data_source_destroy(src);
    requests();
    drag_modifier(0);
    supported = 1;
}

static void test_drag(void) {
    origin = wl_compositor_create_surface(compositor);
    destination = wl_compositor_create_surface(compositor);
    requests();
    assert(surface_count == 2);
    mime = "text/plain";
    drag_grab(surfaces[0], 50, 0, 0);
    wl_data_source_destroy(start(49));
    assert(cancelled_drags == 1 && !drag_active());
    struct wl_data_source *src = start(50);
    assert(drag_active());
    drag_cancel();
    events();
    assert(!drag_active() && cancelled_drags == 2 && !drops);
    wl_data_offer_destroy(entered);
    wl_data_source_destroy(src);
    if (protocol >= 3) {
        /* A target offering only MOVE must never cause source deletion. */
        drag_grab(surfaces[0], 51, 0, 0);
        src = start(51);
        wl_data_offer_accept(entered, enter_serial, mime);
        wl_data_offer_set_actions(entered, WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE,
                                  WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE);
        events();
        drag_release();
        events();
        assert(!drag_active() && cancelled_drags == 3 && !drops && !performed);
        wl_data_offer_destroy(entered);
        wl_data_source_destroy(src);
    }
    drag_grab(surfaces[0], 52, 0, 0);
    src = start(52);
    unsigned before = leaves;
    wl_data_source_destroy(src);
    events();
    assert(!drag_active() && leaves == before + 1);
    wl_data_offer_destroy(entered);
    drag_release();
    transfer("text/plain;charset=utf-8", "selected café");
    transfer("text/uri-list", "file:///fat/notes%20one.txt\r\nfile:///fat/two.md\r\n");
    assert(drops == 2 && store.version == 2 && store.length == DESK_CLIPBOARD_BYTES);
    /* A client may supply its own internal payload and use the seat for
     * targeting alone. There must be no offer or clipboard change. */
    uint32_t previous = enter_serial;
    drag_grab(surfaces[0], 100, 0, 0);
    wl_data_device_start_drag(device, NULL, origin, NULL, 100);
    events();
    assert(drag_active() && enter_serial != previous && !entered);
    drag_release();
    events();
    assert(!drag_active() && drops == 3 && store.version == 2);
    if (protocol >= 3) test_relay();
    assert(store.version == 2);
    wl_proxy_destroy((struct wl_proxy *)origin);
    wl_proxy_destroy((struct wl_proxy *)destination);
    wl_compositor_destroy(compositor);
}

static const char png[] = "\x89PNG\r\n\032\n\0\0\0\rIHDR";
static const struct { const char *name, *data; unsigned length; } examples[] = {
    {"text/plain", "abc", 3}, {"text/html", "<b>abc</b>", 10},
    {"text/rtf", "{\\rtf1}", 7}, {"text/uri-list", "file:///a\r\n", 11},
    {"image/png", png, sizeof(png)-1}, {"image/jpeg", "\xff\xd8\xff\0", 4}
};
static unsigned sent_formats;
static void send_format(void *d, struct wl_data_source *src, const char *type, int fd) {
    for (unsigned i=0; i<sizeof(examples)/sizeof(*examples); ++i) {
        if (strcmp(type, examples[i].name)) continue;
        assert(write(fd, examples[i].data, examples[i].length) == examples[i].length);
        close(fd);
        ++sent_formats;
        return;
    }
    abort();
}

static void rich_selection(int image_only) {
    static const struct wl_data_source_listener listener = {.send=send_format, .cancelled=cancelled};
    struct wl_data_source *src = wl_data_device_manager_create_data_source(manager);
    wl_data_source_add_listener(src, &listener, NULL);
    unsigned count = sizeof(examples)/sizeof(*examples);
    for (unsigned i=count; i--;)
        if (!image_only || !strcmp(examples[i].name,"image/png")) wl_data_source_offer(src, examples[i].name);
    clipboard_input(900);
    wl_data_device_set_selection(device, src, 900);
    uint64_t old = store.version;
    sent_formats = 0;
    for (unsigned i=0; i<(image_only?1:count); ++i) {
        events();
        assert(store.version==old && sent_formats==i+1);
        requests(); /* Consume the bytes before polling for EOF. */
    }
    requests();
    requests();
    assert(store.version==old+1 && store.length==(image_only?0:3));
    wl_data_source_destroy(src);
    clipboard_focus(NULL);
    events();
    clipboard_focus(&window);
    events();
    assert(selection);
    for (unsigned i=0; i<count; ++i) {
        int fd = receive(selection,examples[i].name);
        char bytes[64];
        ssize_t n = read(fd,bytes,sizeof(bytes));
        assert(n==(image_only && strcmp(examples[i].name,"image/png") ? 0 : examples[i].length));
        assert(!memcmp(bytes,examples[i].data,n));
        close(fd);
    }
    wl_data_offer_destroy(selection);
    requests();
}

int main(int argc, char **argv) {
    if (argc > 1) protocol = 1;
    static const struct wl_registry_listener registry_events = {.global = global};
    static const struct wl_data_device_listener device_events = {.data_offer = offered, .selection = selected,
        .enter = enter, .motion = motion, .drop = drop, .leave = leave};
    signal(SIGPIPE, SIG_IGN);
    int pair[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
    server = wl_display_create();
    assert(server && wl_client_create(server, pair[0]));
    client = wl_display_connect_to_fd(pair[1]);
    assert(client && wl_global_create(server, &wl_seat_interface, 1, NULL, bind_seat));
    assert(wl_global_create(server, &wl_compositor_interface, 1, NULL, bind_compositor));
    assert(wl_global_create(server, &wl_data_device_manager_interface, protocol, NULL, clipboard_bind));
    struct wl_registry *registry = wl_display_get_registry(client);
    wl_registry_add_listener(registry, &registry_events, NULL);
    events();
    assert(seat && manager);
    device = wl_data_device_manager_get_data_device(manager, seat);
    wl_data_device_add_listener(device, &device_events, NULL);
    requests();

    assert(!desk_clipboard_write_local(&store, "old", 3));
    clipboard_focus(&window);
    events();
    assert(selection);
    char bytes[4096];
    int fd = receive(selection, "image/png");
    assert(read(fd, bytes, sizeof(bytes)) == 0);
    close(fd);
    struct wl_data_offer *stale = selection;
    clipboard_input(11);
    clipboard_focus(NULL);
    events();
    assert(!selection);
    fd = receive(stale, "text/plain");
    assert(read(fd, bytes, sizeof(bytes)) == 0);
    close(fd);
    wl_data_offer_destroy(stale);
    clipboard_focus(&window);
    events();
    assert(selection);
    wl_data_offer_destroy(selection);
    clipboard_input(12);
    wl_data_source_destroy(choose(11, 1));
    wl_data_source_destroy(choose(12, 0));
    assert(cancellations == 2 && writer < 0);

    struct wl_data_source *src = choose(12, 1);
    assert(writer >= 0);
    wl_data_source_offer(src, "SAVE_TARGETS");
    wl_data_device_set_selection(device, src, 12);
    requests();
    assert(writer >= 0 && cancellations == 2);
    clock_us += 6000000;
    events();
    assert(cancellations == 3 && write(writer, "x", 1) < 0 && errno == EPIPE);
    close_writer();
    wl_data_source_destroy(src);

    /* A byte too many must not publish a truncated snapshot. */
    memset(bytes, 'z', sizeof(bytes));
    for (int extra = 1; extra >= 0; extra--) {
        src = choose(12, 1);
        for (int i = 0; i < DESK_CLIPBOARD_BYTES / sizeof(bytes); i++) {
            assert(write(writer, bytes, sizeof(bytes)) == sizeof(bytes));
            requests();
        }
        if (extra) assert(write(writer, "!", 1) == 1);
        close_writer();
        if (extra) {
            assert(store.length == 3 && !memcmp(store.data, "old", 3));
            assert(wl_display_dispatch(client) > 0 && cancellations == 4);
        }
        wl_data_source_destroy(src);
        requests();
    }
    for (int i = 0; i < 512; i++) requests();
    assert(store.length == DESK_CLIPBOARD_BYTES && store.version == 2);
    clipboard_focus(NULL);
    events();
    clipboard_focus(&window);
    for (int i = 0; i < 512; i++) requests();
    assert(wl_display_dispatch(client) > 0 && selection);
    fd = receive(selection, "text/plain");
    int total = 0;
    for (;;) {
        requests();
        ssize_t n = read(fd, bytes, sizeof(bytes));
        if (!n) break;
        assert(n > 0);
        for (int i = 0; i < n; i++) assert(bytes[i] == 'z');
        total += n;
    }
    assert(total == DESK_CLIPBOARD_BYTES);
    close(fd);
    wl_data_offer_destroy(selection);
    test_drag();
    mime = NULL;
    rich_selection(0);
    rich_selection(1);
    wl_data_device_destroy(device);
    wl_data_device_manager_destroy(manager);
    wl_seat_destroy(seat);
    wl_registry_destroy(registry);
    wl_display_disconnect(client);
    wl_display_destroy_clients(server);
    wl_display_destroy(server);
}
