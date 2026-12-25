/* Linux test double for the native desktop side of the actual Wayland bridge. */
#include "../userspace/wayland/outputs.h"
#include <srvros/desk_connection.h>
#include <srvros/key_event.h>
#include <srvros/gfx.h>
#include <srvros/sys.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static struct desk_app *app;
static uint32_t pixels[640 * 400];
static int stage, greeted;
static long next;

int gfx_info(struct gfx_info *info) {
    /* Change the desktop mode and session scale at the resize. The canvas
     * fixture continues to capture logical pixels for the image checks. */
    if (stage >= 9) *info = (struct gfx_info){.width = 2880, .height = 1800};
    else *info = (struct gfx_info){.width = 1280, .height = 800};
    return 0;
}

int desktop_outputs(struct monitor layout[MAX_OUTPUTS], uint32_t scale,
                    const struct desk_output_view *view) {
    if (framebuffer_outputs(layout, scale, view) < 0) return -1;
    if (stage < 2 || (stage >= 6 && stage < 9)) return 1;
    layout[1] = (struct monitor){.id = 2, .x = stage < 4 ? 1280 : -1024,
                                 .width = 1024, .height = 768, .intersects = stage >= 4};
    if (stage >= 4) {
        struct monitor first = layout[0];
        layout[0] = layout[1];
        layout[1] = first;
    }
    return 2;
}

long srv_monotonic_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000000L + ts.tv_nsec / 1000;
}
long srv_sleep_ticks(uint64_t ticks) { return usleep(ticks * 10000); }
void srv_puts(const char *text) { fputs(text, stderr); }
void desk_connection_init(struct desk_connection *connection) {}

int desk_window_open(struct desk_connection *connection, struct desk_app *window,
                     const char *title, uint32_t width, uint32_t height) {
    app = window;
    app->width = width;
    app->height = height;
    app->server = app->focused = 1;
    return 0;
}

int desk_app_title(struct desk_app *window, const char *title) {
    fprintf(stderr, "qt: title %s\n", title);
    greeted = !strcmp(title, "Hello, qt");
    return 0;
}

int desk_connection_poll(struct desk_connection *connection, struct desk_app **window,
                         struct desk_packet *event) {
    *window = app;
    *event = (struct desk_packet){0};
    if (!stage) {
        stage = 1;
        event->type = DESK_CONFIGURE;
        return 1;
    }
    long now = srv_monotonic_us();
    if (!next || now < next) return 0;
    next = now + 80000;
    if (stage <= 4) {
        struct srv_key_event key = {.abi_version = SRV_KEY_EVENT_VERSION, .struct_size = sizeof(key),
            .time_us = now, .usage = stage <= 2 ? 0x14 : 0x17, .flags = stage & 1 ? SRV_KEY_DOWN_EVENT : 0};
        event->type = DESK_KEY;
        memcpy(event->text, &key, sizeof(key));
    } else if (stage <= 7) {
        event->type = DESK_POINTER;
        event->x = 240;
        event->y = 225;
        event->value = stage == 6 ? DESK_POINTER_LEFT : 0;
    } else if (stage == 8) {
        if (!greeted) return 0;
        event->type = DESK_CONFIGURE;
        app->scale = 2;
        app->width = 640;
        app->height = 400;
        next = 0;
    } else {
        event->type = DESK_CLOSE_REQUEST;
        next = 0;
    }
    stage++;
    return 1;
}

int desk_app_canvas(struct desk_app *window, struct desk_canvas *canvas) {
    if (!app->dirty) return 0;
    *canvas = (struct desk_canvas){.pixels = pixels, .stride = app->width,
        .width = app->width, .height = app->height};
    return 1;
}

unsigned desk_canvas_scale(const struct desk_canvas *canvas) { return 1; }

int desk_app_present(struct desk_app *window) {
    app->dirty = 0;
    const char *file = stage == 1 ? "initial.rgb" : stage == 9 ? "resized.rgb" : "edited.rgb";
    FILE *out = fopen(file, "wb");
    size_t n = app->width * app->height;
    if (!out || fwrite(pixels, sizeof(*pixels), n, out) != n || fclose(out)) return -1;
    if (!next) next = srv_monotonic_us() + 200000;
    return 1;
}

void desk_window_close(struct desk_app *window) { window->closed = 1; }
int desk_window_dispose(struct desk_app *window) { return stage == 10 && greeted ? 0 : -1; }
