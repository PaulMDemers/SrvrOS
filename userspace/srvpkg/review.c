#include "package.h"

#include <srvros/desk_theme_preferences.h>
#include <srvros/desk_ui.h>
#include <srvros/desk_app.h>
#include <srvros/desk_log.h>
#include <srvros/sys.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

enum phase { VERIFYING, READY, INSTALLING, INSTALLED, BLOCKED, FAILED };
enum { CANCEL = 1, INSTALL };

struct review {
    struct desk_app window;
    struct desk_ui ui;
    struct desk_button cancel, install;
    struct package *pkg;
    const char *home, *path, *error;
    pthread_t worker;
    atomic_int done;
    enum phase phase;
    int worker_running, quit;
};

static void layout(struct review *review) {
    int right = review->window.width - 20, bottom = review->window.height - 43;
    desk_button_configure(&review->cancel, (struct desk_rect){right - 200, bottom, 92, 30},
        review->phase != INSTALLING);
    desk_button_configure(&review->install, (struct desk_rect){right - 100, bottom, 100, 30},
        review->phase == READY);
    review->ui.controls[0].label = review->phase >= INSTALLED ? "Close" : "Cancel";
    desk_ui_layout_changed(&review->ui);
    desk_ui_window_focus(&review->ui, review->window.focused);
    review->window.dirty = 1;
}

static void *work(void *context) {
    struct review *review = context;
    if (review->phase == VERIFYING)
        review->error = package_read(review->pkg, review->path, review->home);
    else {
        review->error = package_install(review->pkg, review->home, 0);
        if (!review->error) package_clean_after_install(review->home);
    }
    if (review->phase == VERIFYING && !review->error)
        review->error = package_ready(review->pkg, review->home);
    atomic_store_explicit(&review->done, 1, memory_order_release);
    return NULL;
}

static int start(struct review *review, enum phase phase) {
    review->phase = phase;
    atomic_store_explicit(&review->done, 0, memory_order_relaxed);
    review->worker_running = !pthread_create(&review->worker, NULL, work, review);
    if (!review->worker_running) {
        review->phase = FAILED;
        review->error = "Could not start package processing.";
    }
    layout(review);
    return review->worker_running;
}

static void action(struct review *review, struct desk_action event) {
    if (event.flags & DESK_WIDGET_REDRAW) review->window.dirty = 1;
    if (!(event.flags & DESK_WIDGET_ACTIVATED)) return;
    if (event.id == CANCEL && review->phase != INSTALLING) review->quit = 1;
    if (event.id == INSTALL && review->phase == READY) start(review, INSTALLING);
}

static void line(struct desk_canvas *canvas, int top, const struct desk_font *font,
                 const char *text, uint32_t color) {
    desk_label_draw(canvas, (struct desk_rect){20, top, canvas->width - 40, 25}, font, text, color);
}

static void draw(struct review *review, struct desk_canvas *canvas) {
    const struct package *pkg = review->pkg;
    struct desk_theme theme = desk_app_theme(&review->window);
    desk_fill(canvas, (struct desk_rect){0, 0, canvas->width, canvas->height}, theme.surface);
    const char *title = "Install Package";
    if (review->phase == INSTALLED) title = "Package installed";
    if (review->phase == FAILED) title = "Package could not be opened";
    line(canvas, 15, &desk_font_20, title, theme.text);
    if (review->phase != VERIFYING && review->phase != FAILED) {
        char text[200];
        line(canvas, 51, theme.body, pkg->name, theme.text);
        snprintf(text, sizeof(text), "%s  %s-%u", pkg->receipt.package.id,
            pkg->receipt.package.version, pkg->receipt.package.revision);
        line(canvas, 80, theme.body, text, theme.muted);
        snprintf(text, sizeof(text), "Verified publisher: %s", pkg->publisher);
        line(canvas, 108, theme.body, text, theme.text);
        line(canvas, 135, theme.body, pkg->receipt.signer, theme.muted);
        snprintf(text, sizeof(text), "Install to this profile: %s", review->home);
        line(canvas, 163, theme.body, text, theme.text);
        snprintf(text, sizeof(text), "Payload: %u bytes  ·  Exact dependencies: %u",
            pkg->unpacked_size, pkg->receipt.dependencies);
        line(canvas, 190, theme.body, text, theme.muted);
    }
    const char *status = review->phase == VERIFYING ? "Verifying signature and files…" :
        review->phase == INSTALLING ? "Staging and activating the application…" :
        review->phase == INSTALLED ? "The application is available in Search." :
        review->error ? review->error : "Ready to install.";
    line(canvas, review->phase == FAILED ? 58 : 224, theme.body, status, theme.text);
    desk_ui_draw(canvas, &review->ui, &theme);
}

int package_review(const char *path, const char *home) {
    struct review review = {.home = home, .path = path, .phase = FAILED};
    review.pkg = calloc(1, sizeof(*review.pkg));
    if (!review.pkg) return 1;
    desk_ui_init(&review.ui);
    desk_button_centered(&review.cancel, 1);
    desk_button_centered(&review.install, 1);
    desk_ui_add(&review.ui, CANCEL, DESK_CONTROL_BUTTON, &review.cancel, "Cancel");
    desk_ui_add(&review.ui, INSTALL, DESK_CONTROL_BUTTON, &review.install, "Install");
    if (desk_app_open(&review.window, "Packages", 690, 310)) {
        package_release(review.pkg);
        return 1;
    }
    if (path && *path && home) start(&review, VERIFYING);
    else review.error = !path || !*path ? "Open a .srvpkg file in Files to review it." :
        "An active persistent profile is required.";
    layout(&review);
    desk_ui_focus(&review.ui, CANCEL);
    while (!review.quit && !review.window.failed && !review.window.closed) {
        if (review.worker_running && atomic_load_explicit(&review.done, memory_order_acquire)) {
            pthread_join(review.worker, NULL);
            review.worker_running = 0;
            if (review.phase == VERIFYING) {
                review.phase = !review.error ? READY : review.pkg->receipt.archive[0] ? BLOCKED : FAILED;
                desk_log("srvpkg: review %s\n", review.phase == READY ? "ready" : review.error);
            } else {
                review.phase = review.error ? BLOCKED : INSTALLED;
                desk_log("srvpkg: activation %s\n", review.error ? review.error : "complete");
            }
            layout(&review);
        }
        for (unsigned batch = 0; batch < 32; batch++) {
            struct desk_packet p;
            int rc = desk_app_poll(&review.window, &p);
            if (rc <= 0) break;
            if (rc == 2) continue;
            if (p.type == DESK_CONFIGURE || p.type == DESK_FOCUS) layout(&review);
            if (p.type == DESK_CLOSE_REQUEST) {
                if (review.phase == INSTALLING) desk_app_cancel_close(&review.window);
                else review.quit = 1;
            } else if (p.type == DESK_KEY) {
                struct srv_key_event key;
                memcpy(&key, p.text, sizeof(key));
                if (key.usage == SRV_KEY_ESCAPE && (key.flags & SRV_KEY_DOWN_EVENT))
                    action(&review, (struct desk_action){CANCEL, DESK_WIDGET_ACTIVATED});
                else action(&review, desk_ui_key(&review.ui, &key));
            } else if (p.type == DESK_POINTER) {
                struct desk_widget_event event = {
                    .type = p.value & DESK_POINTER_CANCEL ? DESK_WIDGET_CANCEL : DESK_WIDGET_POINTER,
                    .x = p.x, .y = p.y, .down = (p.value & DESK_POINTER_LEFT) != 0,
                    .pressed = (p.value & DESK_POINTER_PRESS) != 0,
                };
                action(&review, desk_ui_pointer(&review.ui, event, srv_monotonic_us()));
            }
        }
        struct desk_canvas canvas;
        if (desk_app_canvas(&review.window, &canvas) == 1) {
            draw(&review, &canvas);
            desk_app_present(&review.window);
        }
        srv_sleep_ticks(1);
    }
    if (review.worker_running) pthread_join(review.worker, NULL);
    desk_app_close(&review.window);
    package_release(review.pkg);
    return review.window.failed ? 1 : 0;
}
