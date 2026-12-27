/* Linux test double for the native desktop side of the actual Wayland bridge. */
#include "../userspace/wayland/outputs.h"
#include <srvros/desk_connection.h>
#include <srvros/desk_application.h>
#include <srvros/key_event.h>
#include <srvros/gfx.h>
#include <srvros/sys.h>
#include <stdio.h>
#include <stdlib.h>
#include "../userspace/deskd/clipboard.h"
#include <string.h>
#include <time.h>
#include <unistd.h>

static struct desk_app *app;
static uint32_t pixels[640 * 400];
static int stage, greeted, editor, gtk;
static const char *capture;
static long next;
static struct desk_app *dialog;
static int configure_dialog, refocus;
static struct desk_clipboard_store store;
static struct desk_clipboard_peer peer = {.pid = 2, .window = 1};
static struct desk_packet reply;

struct desk_packet desk_packet_new(uint32_t type) {
    return (struct desk_packet){.type = type};
}

int desk_send(uint64_t target, const struct desk_packet *packet) {
    if (target == peer.pid) {
        if (reply.type) return -1;
        reply = *packet;
    } else {
        desk_clipboard_request(&store, &peer, app->focused, packet, srv_monotonic_us()/10000);
        if (packet->type == DESK_CLIPBOARD_SET && packet->value) {
            FILE *out = fopen("clipboard.txt", "wb");
            if (!out || fwrite(store.data, 1, store.length, out) != store.length || fclose(out)) abort();
        }
    }
    return 0;
}

/* Linux fixture launches unbundled clients. Document drop delivery is
 * exercised with the native connection and release bundles in QEMU. */
int desk_open_document_receive(struct desk_open_document *request, const struct desk_packet *packet) {
    abort();
}
void desk_open_document_finish(struct desk_open_document *request, int accepted) { abort(); }
void desk_open_document_tick(struct desk_open_document *request, uint64_t server) {
    if (request->reply_pending) abort();
}

int desk_app_cancel_close(struct desk_app *window) { return 0; }

int desk_window_open_dialog(struct desk_connection *connection, struct desk_app *window,
                            struct desk_app *parent, const char *title, uint32_t width, uint32_t height) {
    if (dialog || parent != app) return -1;
    dialog = window;
    *window = (struct desk_app){.width = width, .height = height, .server = 1, .window = 2,
        .parent_window = 1, .connection = connection, .next = app, .focused = 1};
    connection->windows = window;
    configure_dialog = 1;
    app->focused = 0;
    fprintf(stderr, "qt: dialog %s\n", title);
    return 0;
}

int gfx_info(struct gfx_info *info) {
    /* Change the desktop mode and session scale at the resize. The canvas
     * fixture continues to capture logical pixels for the image checks. */
    if (!editor && stage >= 9) *info = (struct gfx_info){.width = 2880, .height = 1800};
    else *info = (struct gfx_info){.width = 1280, .height = 800};
    return 0;
}

int desktop_outputs(struct monitor layout[MAX_OUTPUTS], uint32_t scale,
                    const struct desk_output_view *view) {
    if (framebuffer_outputs(layout, scale, view) < 0) return -1;
    if (editor || stage < 2 || (stage >= 6 && stage < 9)) return 1;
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
    editor = !!getenv("TEST_EDITOR");
    gtk = !!getenv("TEST_GTK");
    app = connection->windows = window;
    app->connection = connection;
    app->window = 1;
    char seed[1024] = "SrvrOS • clipboard";
    for (int i = 1; editor && i <= 40; i++)
        snprintf(seed + strlen(seed), sizeof(seed) - strlen(seed), "\nLine %d", i);
    desk_clipboard_write_local(&store, seed, strlen(seed));
    app->width = width;
    app->height = height;
    app->server = app->focused = 1;
    return 0;
}

int desk_app_title(struct desk_app *window, const char *title) {
    fprintf(stderr, "%s: title %s\n", gtk ? "gtk" : "qt", title);
    greeted = !strcmp(title, gtk ? "Hello, gtk" : "Hello, qt");
    return 0;
}

/* Exercise actual Qt actions through the bridge. Use the HID usage for
 * each key, both edges, and the modifier mask delivered by deskd. */
static int editor_input(struct desk_app **window, struct desk_packet *event, long now) {
    enum { CTRL = 256, CLICK = 512, RELEASE, SCROLL, CONTEXT, CLOSE,
           OUTSIDE, OUTSIDE_UP, SAVE, SAVE_UP };
    static const int script[] = {
        CTRL | 0x19, SRV_KEY_ENTER, 0x14, 0x17, CTRL | 0x04, CTRL | 0x06,
        SRV_KEY_RIGHT, SCROLL, CONTEXT, OUTSIDE, OUTSIDE_UP,
        CLICK, RELEASE, SAVE, SAVE_UP,
        0x07, 0x12, 0x06, SRV_KEY_ENTER,  // Save as doc
        CTRL | 0x11, CTRL | 0x12, 0x07, 0x12, 0x06, SRV_KEY_ENTER,
        CTRL | 0x09, 0x14, SRV_KEY_ENTER, 0x1d, CTRL | 0x1d,
        0x1b, CLOSE, SRV_KEY_ESCAPE, CTRL | 0x1d, CLOSE
    };
    static int index, release;
    if (index >= sizeof(script)/sizeof(*script)) return 0;
    *window = dialog ? dialog : app;
    int action = script[index];
    if (action == SRV_KEY_RIGHT) capture = "bottom.rgb";
    if (action == SCROLL) capture = "scroll.rgb";
    if (action == CONTEXT) { capture = "context.rgb"; next += 160000; }
    if (action == OUTSIDE) capture = NULL;
    if (action == CLICK) capture = "menu.rgb";
    if (action == SAVE) capture = NULL;
    if (action < CLICK) {
        struct srv_key_event key = {
            .abi_version = SRV_KEY_EVENT_VERSION, .struct_size = sizeof(key),
            .time_us = now, .usage = action & 255, .flags = release ? 0 : SRV_KEY_DOWN_EVENT,
            .modifiers = (action & CTRL) ? 1 : 0
        };
        event->type = DESK_KEY;
        memcpy(event->text, &key, sizeof(key));
        release = !release;
        if (release) return 1;
    } else if (action == SCROLL) {
        event->type = DESK_SCROLL;
        event->x = -12;
        event->y = -24;
        event->width = 120;
        event->height = 80;
    } else if (action == CONTEXT) {
        event->type = DESK_CONTEXT;
        event->x = 130;
        event->y = 85;
    } else if (action == CLOSE) {
        event->type = DESK_CLOSE_REQUEST;
    } else {
        event->type = DESK_POINTER;
        event->x = (action == OUTSIDE || action == OUTSIDE_UP) ? 410 : 18;
        event->y = (action == SAVE || action == SAVE_UP) ? 82 : 10;
        event->value = (action == CLICK || action == OUTSIDE || action == SAVE) ? DESK_POINTER_LEFT : 0;
    }
    index++;
    return 1;
}

int desk_connection_poll(struct desk_connection *connection, struct desk_app **window,
                         struct desk_packet *event) {
    *window = app;
    *event = (struct desk_packet){0};
    desk_clipboard_service(&store, &peer, srv_monotonic_us()/10000);
    if (reply.type) {
        *event = reply;
        reply.type = 0;
        return 1;
    }
    if (configure_dialog) {
        configure_dialog = 0;
        *window = dialog;
        event->type = DESK_CONFIGURE;
        return 1;
    }
    if (refocus) {
        refocus = 0;
        app->focused = 1;
        event->type = DESK_FOCUS;
        return 1;
    }
    if (!stage) {
        stage = 1;
        event->type = DESK_CONFIGURE;
        return 1;
    }
    long now = srv_monotonic_us();
    if (!next || now < next) return 0;
    next = now + 80000;
    if (editor) return editor_input(window, event, now);
    if (gtk && stage <= 4) {
        /* Paste the desktop selection and submit with Enter. Then replace
         * the entry with "gtk", copy it and submit via the pointer below. */
        enum { CTRL = 256 };
        static const unsigned script[] = {
            CTRL | 0x19, SRV_KEY_ENTER, CTRL | 0x04, 0x0a, 0x17, 0x0e, CTRL | 0x04, CTRL | 0x06
        };
        static unsigned edge;
        unsigned action = script[edge / 2];
        struct srv_key_event key = {
            .abi_version = SRV_KEY_EVENT_VERSION, .struct_size = sizeof(key),
            .time_us = now, .usage = action & 255, .flags = edge & 1 ? 0 : SRV_KEY_DOWN_EVENT,
            .modifiers = action & CTRL ? 1 : 0
        };
        event->type = DESK_KEY;
        memcpy(event->text, &key, sizeof(key));
        stage = ++edge == 2 * sizeof(script) / sizeof(*script) ? 5 : 2;
        return 1;
    }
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
    if (!window->dirty) return 0;
    *canvas = (struct desk_canvas){.pixels = pixels, .stride = window->width,
        .width = window->width, .height = window->height};
    return 1;
}

unsigned desk_canvas_scale(const struct desk_canvas *canvas) { return 1; }

int desk_app_present(struct desk_app *window) {
    window->dirty = 0;
    if (window == dialog) return 1;
    const char *file = stage == 1 ? "initial.rgb" : stage == 9 ? "resized.rgb" : "edited.rgb";
    if (capture) file = capture;
    FILE *out = fopen(file, "wb");
    size_t n = app->width * app->height;
    if (!out || fwrite(pixels, sizeof(*pixels), n, out) != n || fclose(out)) return -1;
    if (!next) next = srv_monotonic_us() + 200000;
    return 1;
}

void desk_window_close(struct desk_app *window) { window->closed = window->closing = 1; }

int desk_window_dispose(struct desk_app *window) {
    window->connection->windows = window->next;
    if (window == dialog) {
        dialog = NULL;
        refocus = 1;
        return 0;
    }
    if (editor) return 0;
    return stage == 10 && greeted ? 0 : -1;
}
