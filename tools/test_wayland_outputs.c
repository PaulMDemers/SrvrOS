/* In-process registry test. Drive both ends explicitly to race a late bind
 * against removal and keep old resources alive beyond the grace period. */
#include <assert.h>
#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <wayland-client.h>
#include <srvros/gfx.h>
#include <srvros/sys.h>
#include "../userspace/wayland/outputs.h"
#include "../userspace/wayland/buffer.h"
#include "../userspace/wayland/input_region.h"

static long clock_us;
static int count;
static struct gfx_info live;
static uint32_t added, removed, additions, removals;

long srv_monotonic_us(void) { return clock_us; }
int gfx_info(struct gfx_info *info) {
    if (live.width) { *info = live; return 0; }
    *info = (struct gfx_info){.width = 2881, .height = 1801, .scale_num = 2, .scale_den = 1};
    return 0;
}

int desktop_outputs(struct monitor layout[MAX_OUTPUTS], uint32_t scale,
                    const struct desk_output_view *view) {
    assert(framebuffer_outputs(layout, scale, view) == 1);
    assert(layout[0].width == 1441 && layout[0].height == 901);
    layout[1] = layout[0]; /* count == 2 simulates a duplicate connector ID */
    return count;
}

static void global(void *data, struct wl_registry *registry, uint32_t id,
                   const char *name, uint32_t version) {
    assert(!strcmp(name, "wl_output") && version == 4);
    added = id;
    additions++;
}

static void remove_global(void *data, struct wl_registry *registry, uint32_t id) {
    removed = id;
    removals++;
}

static void synced(void *data, struct wl_callback *callback, uint32_t serial) {
    *(int *)data = 1;
    wl_callback_destroy(callback);
}

static void requests(struct wl_display *server, struct wl_display *client) {
    assert(wl_display_flush(client) >= 0);
    assert(wl_event_loop_dispatch(wl_display_get_event_loop(server), 0) == 0);
    wl_display_flush_clients(server);
}

static void native_geometry(void) {
    struct monitor m[MAX_OUTPUTS];
    struct desk_output_view view = {0};
    live = (struct gfx_info){.width=1600, .height=1200, .flags=GFX_FLAG_LIVE_OUTPUTS};
    live.layout.outputs[0] = (struct srv_display_rect){0,0,800,800};
    live.layout.outputs[15] = (struct srv_display_rect){800,400,800,800};
    assert(framebuffer_outputs(m, 2, &view) == 2);
    assert(m[0].id == 1 && m[1].id == 16 && m[1].x == 400 && m[1].y == 200);
    assert(!m[0].intersects && !m[1].intersects);
    view = (struct desk_output_view){100,300,400,300,1000,750};
    assert(framebuffer_outputs(m, 2, &view) == 2 && m[0].intersects && !m[1].intersects);
    assert(m[0].width == 500 && m[1].x == 500 && m[1].y == 250);
    view.x++;
    assert(framebuffer_outputs(m, 2, &view) == 2 && m[0].intersects && m[1].intersects);
    view.x = 500;
    assert(framebuffer_outputs(m, 2, &view) == 2 && !m[0].intersects && m[1].intersects);
    view.y = -50;
    assert(framebuffer_outputs(m, 2, &view) == 2 && !m[0].intersects && !m[1].intersects);
    live.layout.outputs[15].x = UINT32_MAX;
    assert(framebuffer_outputs(m, 2, &view) == -1);
    live.layout = (struct srv_display_layout){0};
    assert(framebuffer_outputs(m, 2, &view) == 1 && m[0].width == 1000 && m[0].intersects);
    live = (struct gfx_info){0};
}

static void buffer_geometry(void) {
    struct buffer_damage area = {0};
    buffer_damage_add(&area, -2, 3, 1, 1);
    buffer_damage_add(&area, 3, 5, -10, 9);
    assert(!area.right && !area.bottom);
    buffer_damage_add(&area, 7, 6, 3, 3);
    buffer_damage_add(&area, -1, 4, 8, 2);
    assert(!area.left && area.top == 4 && area.right == 10 && area.bottom == 9);
    buffer_damage_add(&area, INT32_MAX, 2, INT32_MAX, 3);
    assert(area.right == UINT32_MAX-1 && area.top == 2);
    /* Six labelled squares in a 3 by 2 client buffer. Read the displayed
     * image in row order, including nonsquare quarter turns and flips. */
    static const unsigned order[8][6] = {
        {0,1,2,3,4,5}, {3,0,4,1,5,2}, {5,4,3,2,1,0}, {2,5,1,4,0,3},
        {2,1,0,5,4,3}, {0,3,1,4,2,5}, {3,4,5,0,1,2}, {5,2,4,1,3,0}
    };
    unsigned width, height;
    for (unsigned scale = 1; scale <= 3; scale++) {
        for (unsigned t = 0; t < 8; t++) {
            struct buffer_state state = {.scale = scale, .transform = t};
            unsigned w = 3 * scale, h = 2 * scale;
            assert(!buffer_size(state, w, h, &width, &height));
            assert(width == (t & 1 ? 2 : 3) && width * height == 6);
            for (unsigned i = 0; i < 6; i++) {
                unsigned n = buffer_offset(state, w, h, i % width, i / width);
                assert(n < w * h);
                assert((n / w / scale) * 3 + n % w / scale == order[t][i]);
            }
        }
    }
    assert(buffer_size((struct buffer_state){.scale = 0}, 6, 4, &width, &height));
    assert(buffer_size((struct buffer_state){.scale = 2}, 5, 4, &width, &height));
    assert(buffer_size((struct buffer_state){.scale = 2}, 6, 3, &width, &height));
}

static void input_shapes(void) {
    struct input_shape shape = {0};
    assert(!shape_contains(&shape, 0, 0));
    assert(shape_contains(&(struct input_shape){.full = 1}, 0, 0));
    shape_update(&shape, -2, -1, 12, 11, 1);
    struct input_shape snapshot = shape;
    shape_update(&shape, 1, 1, 4, 4, 0);
    assert(shape_contains(&snapshot, 2, 2));
    assert(!shape_contains(&shape, 2, 2));
    assert(shape_contains(&shape, 5, 2));
    assert(!shape_contains(&shape, 10, 2));
    shape_update(&shape, 2, 2, 1, 1, 1);
    assert(shape_contains(&shape, 2, 2));
    shape_update(&shape, INT32_MAX - 1, 0, 10, 2, 1);
    assert(shape_contains(&shape, INT32_MAX, 1));
    for (int i = 0; i < MAX_REGION_RECTS; i++) shape_update(&shape, 0, 0, 1, 1, 1);
    assert(shape.count > MAX_REGION_RECTS && !shape_contains(&shape, 0, 0));
}

int main(void) {
    input_shapes();
    buffer_geometry();
    native_geometry();
    int pair[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
    struct wl_display *server = wl_display_create();
    assert(server && wl_client_create(server, pair[0]));
    struct wl_display *client = wl_display_connect_to_fd(pair[1]);
    assert(client);
    struct outputs outputs = {0};
    wl_list_init(&outputs.monitors);
    count = -1;
    assert(outputs_refresh(&outputs, server, 0, 1) == -1);
    count = 1;
    assert(!outputs_refresh(&outputs, server, 0, 1));
    struct wl_registry *registry = wl_display_get_registry(client);
    static const struct wl_registry_listener listener = {global, remove_global};
    assert(!wl_registry_add_listener(registry, &listener, NULL));
    requests(server, client);
    assert(wl_display_dispatch(client) > 0 && additions == 1);
    uint32_t original = added;
    struct wl_output *early = wl_registry_bind(registry, original, &wl_output_interface, 4);
    requests(server, client);

    assert(wl_display_dispatch(client) >= 0);

    /* Neither a transient failure nor an invalid snapshot means unplug. */
    count = -1;
    assert(!outputs_refresh(&outputs, server, 0, 1));
    count = 2;
    assert(!outputs_refresh(&outputs, server, 0, 1));
    wl_display_flush_clients(server);
    char byte;
    assert(recv(pair[1], &byte, 1, MSG_PEEK | MSG_DONTWAIT) == -1 && errno == EAGAIN);
    count = 0;
    clock_us += 200000;
    assert(!outputs_refresh(&outputs, server, 0, 0));
    struct wl_output *late = wl_registry_bind(registry, original, &wl_output_interface, 4);
    requests(server, client);
    assert(wl_display_dispatch(client) > 0 && removals == 1 && removed == original);
    count = 1;
    assert(!outputs_refresh(&outputs, server, 0, 1));
    wl_display_flush_clients(server);
    assert(wl_display_dispatch(client) > 0 && added != original && additions == 2);

    clock_us += 6000000;
    assert(!outputs_refresh(&outputs, server, 0, 0));
    assert(wl_list_length(&outputs.monitors) == 1);
    wl_output_release(early);
    wl_output_release(late);
    int complete = 0;
    static const struct wl_callback_listener barrier = {.done = synced};
    assert(!wl_callback_add_listener(wl_display_sync(client), &barrier, &complete));
    requests(server, client);
    assert(wl_display_dispatch(client) > 0 && complete && !wl_display_get_error(client));
    wl_registry_destroy(registry);
    wl_display_disconnect(client);
    wl_display_destroy_clients(server);
    outputs_finish(&outputs);
    wl_display_destroy(server);
    return 0;
}
