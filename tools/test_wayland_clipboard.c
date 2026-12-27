/* Drive a real Wayland socket, including fd passing, and deskd's clipboard
 * packet state machine. Advance the clock explicitly for stalled clients. */
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include <wayland-client.h>
#include "../userspace/wayland/clipboard.h"
#include "../userspace/deskd/clipboard.h"

static long clock_us;
static struct wl_display *server, *client;
static struct wl_data_device_manager *manager;
static struct wl_seat *seat;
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
    if (!strcmp(name, "wl_seat")) seat = wl_registry_bind(r, id, &wl_seat_interface, 1);
    if (!strcmp(name, "wl_data_device_manager"))
        manager = wl_registry_bind(r, id, &wl_data_device_manager_interface, 1);
}

static void offered(void *d, struct wl_data_device *dev, struct wl_data_offer *offer) {}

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
    wl_data_source_offer(src, "image/png");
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

int main(void) {
    static const struct wl_registry_listener registry_events = {.global = global};
    static const struct wl_data_device_listener device_events = {.data_offer = offered, .selection = selected};
    signal(SIGPIPE, SIG_IGN);
    int pair[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
    server = wl_display_create();
    assert(server && wl_client_create(server, pair[0]));
    client = wl_display_connect_to_fd(pair[1]);
    assert(client && wl_global_create(server, &wl_seat_interface, 1, NULL, bind_seat));
    assert(wl_global_create(server, &wl_data_device_manager_interface, 1, NULL, clipboard_bind));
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
    wl_data_device_destroy(device);
    wl_data_device_manager_destroy(manager);
    wl_seat_destroy(seat);
    wl_registry_destroy(registry);
    wl_display_disconnect(client);
    wl_display_destroy_clients(server);
    wl_display_destroy(server);
}
