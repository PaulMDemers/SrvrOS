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
static int stage, greeted, editor, gtk, transfer, inserted, exported;
static const char selection[] = "café sample";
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
    if (transfer && packet->type == DESK_TEXT_DROP) {
        if (packet->window != 1 || packet->value != DESK_DROP_COPY) abort();
        if (packet->serial == 700 && !packet->width && !inserted) {
            inserted = 1;
        } else if (packet->serial == 701 && inserted && !exported &&
                   packet->width == sizeof(selection)-1 && !packet->height &&
                   !memcmp(packet->text, selection, sizeof(selection)-1)) {
            exported = 1;
            reply = (struct desk_packet){.window = 1, .type = DESK_TEXT_DROP, .serial = 701, .value = DESK_DROP_COPY};
            fprintf(stderr, "qt: text transfer round trip\n");
        } else abort();
        return 0;
    }
    if (target == peer.pid) {
        if (reply.type) return -1;
        reply = *packet;
    } else {
        desk_clipboard_request(&store, &peer, app->focused, packet, srv_monotonic_us()/10000);
        if (packet->type == DESK_CLIPBOARD_SET && (packet->value & 1)) {
            if (getenv("TEST_MIME") && store.wire_length) {
                FILE *wire = fopen("selection.bin", "wb");
                if (!wire || fwrite(store.data, 1, store.wire_length, wire) != store.wire_length || fclose(wire)) abort();
            }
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
    transfer = !!getenv("TEST_TRANSFER");
    gtk = !!getenv("TEST_GTK");
    app = connection->windows = window;
    app->connection = connection;
    app->window = 1;
    char seed[1024] = "SrvrOS • clipboard";
    for (int i = 1; editor && i <= 40; i++)
        snprintf(seed + strlen(seed), sizeof(seed) - strlen(seed), "\nLine %d", i);
    desk_clipboard_write_local(&store, seed, strlen(seed));
    if (getenv("TEST_MIME") && !strcmp(getenv("TEST_MIME"), "paste")) {
        FILE *wire = fopen("selection.bin", "rb");
        struct desk_clip_formats formats;
        if (!wire) abort();
        store.wire_length = fread(store.data, 1, sizeof(store.data), wire);
        if (fgetc(wire) != EOF || fclose(wire) || desk_clip_unpack(&formats, store.data, store.wire_length)) abort();
        store.length = formats.size[DESK_CLIP_TEXT];
    }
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
static int transfer_input(struct desk_packet *p, long now) {
    /* The native peer supplies a selection. Drag the inserted text back
     * through Qt's QDrag, the real Wayland connection and a second route. */
    if ((stage == 2 && !inserted) || (stage == 9 && !exported)) return 0;
    p->window = 1;
    switch (stage++) {
    case 1:
        p->type = DESK_TEXT_DROP;
        p->serial = 700;
        p->x = 25; p->y = 35;
        p->value = DESK_DROP_COPY;
        p->width = sizeof(selection)-1;
        memcpy(p->text, selection, p->width);
        break;
    case 2: case 3: case 9: case 10: {
        struct srv_key_event key = {
            .abi_version = SRV_KEY_EVENT_VERSION, .struct_size = sizeof(key),
            .time_us = now, .usage = stage <= 4 ? 4 : 0x1d,
            .flags = (stage == 3 || stage == 10) ? SRV_KEY_DOWN_EVENT : 0,
            .modifiers = SRV_KEY_CTRL
        };
        p->type = DESK_KEY;
        memcpy(p->text, &key, sizeof(key));
        break;
    }
    case 4: case 5: case 6: case 7: case 8:
        p->type = DESK_POINTER;
        p->x = stage < 7 ? 19 : stage == 7 ? 65 : 540;
        p->y = 34;
        if (stage == 6) next += 600000;
        if (stage > 5 && stage < 9) p->value = DESK_POINTER_LEFT;
        if (stage == 9) { p->serial = 701; p->surface = DESK_DROP_COPY; }
        break;
    case 11: p->type = DESK_CLOSE_REQUEST; break;
    default: return 0;
    }
    return 1;
}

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
    if (getenv("TEST_MIME")) {
        /* Exercise the same extended keymap in both toolkit text fields.
         * The input serial also authorizes the ensuing copy. */
        static const unsigned keys[] = {0x2c, 0x2c, 0xe6, 0x08, 0x08, 0xe6};
        static const unsigned mods[] = {3, 0, 64, 64, 64, 0};
        if (stage > sizeof(keys)/sizeof(*keys)) return 0;
        struct srv_key_event key = {
            .abi_version = SRV_KEY_EVENT_VERSION, .struct_size = sizeof(key),
            .time_us = now, .usage = keys[stage-1], .modifiers = mods[stage-1],
            .flags = (stage == 1 || stage == 3 || stage == 4) ? SRV_KEY_DOWN_EVENT : 0
        };
        event->type = DESK_KEY;
        memcpy(event->text, &key, sizeof(key));
        ++stage;
        next = now + 10000;
        return 1;
    }
    next = now + 80000;
    if (transfer) return transfer_input(event, now);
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

int desk_app_present_rect(struct desk_app *window, struct desk_rect damage) {
    (void)damage;
    return desk_app_present(window);
}

void desk_window_close(struct desk_app *window) { window->closed = window->closing = 1; }

int desk_window_dispose(struct desk_app *window) {
    window->connection->windows = window->next;
    if (window == dialog) {
        dialog = NULL;
        refocus = 1;
        return 0;
    }
    if (editor || getenv("TEST_MIME")) return 0;
    return stage == 10 && greeted ? 0 : -1;
}
