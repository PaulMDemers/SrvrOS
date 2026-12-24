/* Browse one pinned profile or system catalog at a time. File-open review remains a
 * separate flow. The UI thread owns the visible snapshot and all widgets. */
#include "repository.h"

#include <srvros/desk_app.h>
#include <srvros/desk_log.h>
#include <srvros/desk_theme_preferences.h>
#include <srvros/desk_ui.h>
#include <srvros/sys.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <unistd.h>

enum action { FILTER = 1, TABLE, PRIMARY, BACK, UPDATES, REFRESH, SCOPE, SOURCE };
enum job { IDLE, LOAD, SYNC, REVIEW, APPLY };

static const struct desk_table_column catalog_columns[] = {
    {"Package", 0, 0, 0}, {"Installed", 135, 0, 0}, {"Available", 135, 0, 0}, {"Status", 124, 0, 0}
};
static const struct desk_table_column review_columns[] = {
    {"Package", 0, 0, 0}, {"Release", 120, 0, 0}, {"Publisher", 160, 0, 0}, {"Bytes", 114, 1, 0}
};
static const char *const statuses[] = {"Available", "Installed", "Update", "Local newer", "Held", "Suspended"};

struct browser {
    struct desk_app window;
    struct desk_ui ui;
    struct desk_table table;
    struct desk_table_row rows[REPO_ITEMS];
    struct desk_button primary, back, updates, refresh, scope, source;
    struct desk_edit filter;
    struct desk_text_buffer text;
    char query[80], history[80], versions[REPO_ITEMS][48], sizes[SRV_PACKAGE_GROUP_MAX][16];
    char update_label[32], status[256];
    struct package_sources sources;
    const char *home;
    unsigned selected_source, selected_target;
    int only_updates, confirming, quit, admin, all_users;
    struct repo_browser visible, pending;
    pthread_t worker;
    atomic_int done;
    enum job job;
    const char *error;
    int applied;
};

static const char *source_name(const struct browser *b) {
    return b->all_users ? "system" : b->sources.names[b->selected_source];
}

static int has_source(const struct browser *b) {
    return b->all_users || b->sources.count;
}

static int selected(const struct browser *b) {
    int row = b->table.body.selected;
    return row < 0 || row >= b->table.body.count ? -1 : (int)b->rows[row].id - 1;
}

static int available(const struct browser *b) {
    int index = selected(b);
    return index >= 0 && (b->visible.availability[index] == CAN_INSTALL ||
                          b->visible.availability[index] == CAN_UPDATE);
}

static int matches(const char *text, const char *query) {
    size_t length = strlen(query);
    if (!length) return 1;
    for (; *text; ++text) if (!strncasecmp(text, query, length)) return 1;
    return 0;
}

static int compare_rows(const void *left, const void *right) {
    const struct desk_table_row *a = left, *b = right;
    return strcasecmp(a->cells[0], b->cells[0]);
}

static void populate(struct browser *b) {
    const struct repo_browser *v = &b->visible;
    unsigned count = 0;
    desk_table_rows(&b->table, NULL, 0);
    desk_table_columns(&b->table, b->confirming ? review_columns : catalog_columns, 4);
    if (b->confirming) {
        for (unsigned i = 0; i < v->review.count; ++i) {
            const struct repo_review_item *item = v->review.items + i;
            snprintf(b->versions[i], sizeof(b->versions[i]), "%s-%u", item->release.version, item->release.revision);
            snprintf(b->sizes[i], sizeof(b->sizes[i]), "%u", item->size);
            b->rows[count++] = (struct desk_table_row){i + 1, {item->release.id, b->versions[i],
                                                             item->publisher, b->sizes[i]}};
        }
    } else {
        for (unsigned i = 0; i < v->catalog.count; ++i) {
            const struct repo_target *item = v->catalog.items + i;
            if (b->only_updates && v->availability[i] != CAN_UPDATE) continue;
            if (!matches(item->name, b->query) && !matches(item->package.id, b->query)) continue;
            snprintf(b->versions[i], sizeof(b->versions[i]), "%s-%u", item->package.version, item->package.revision);
            b->rows[count++] = (struct desk_table_row){i + 1, {item->name,
                *v->installed[i] ? v->installed[i] : "-", b->versions[i], statuses[v->availability[i]]}};
        }
        qsort(b->rows, count, sizeof(b->rows[0]), compare_rows);
    }
    desk_table_rows(&b->table, b->rows, (int)count);
    if (count) desk_list_select(&b->table.body, b->confirming ? (int)count - 1 : 0);
}

static void layout(struct browser *b) {
    int width = (int)b->window.width, height = (int)b->window.height;
    int ready = b->job == IDLE, browse = ready && !b->confirming;
    struct desk_theme theme = desk_app_theme(&b->window);
    int margin = 18, right = width - margin, footer = height - 47;
    int bar = 63, top = b->confirming ? 70 : 107;
    int filter_width = width - 368;
    if (filter_width < 40) filter_width = 40;
    desk_table_configure(&b->table, (struct desk_rect){margin, top, width - 2 * margin, height - top - 133}, ready);
    desk_edit_configure(&b->filter, b->confirming ? (struct desk_rect){0} : (struct desk_rect){margin + 62, bar, filter_width, 31}, theme.body, browse);
    desk_button_configure(&b->updates, b->confirming ? (struct desk_rect){0} : (struct desk_rect){right - 253, bar, 139, 31}, browse && has_source(b));
    desk_button_configure(&b->refresh, b->confirming ? (struct desk_rect){0} : (struct desk_rect){right - 105, bar, 105, 31}, browse && has_source(b));
    int multi = !b->all_users && b->sources.count > 1;
    desk_button_configure(&b->source, b->confirming || !multi ? (struct desk_rect){0} :
                          (struct desk_rect){right - 134, 15, 134, 31}, browse && multi);
    int scope_left = right - (multi ? 248 : 105);
    desk_button_configure(&b->scope, b->confirming || !b->admin ? (struct desk_rect){0} :
                          (struct desk_rect){scope_left, 15, 105, 31}, browse && b->admin);
    b->ui.controls[SCOPE - 1].label = b->all_users ? "Profile" : "System";
    desk_button_configure(&b->primary, (struct desk_rect){right - 121, footer, 121, 32},
                          ready && (b->confirming || available(b)));
    desk_button_configure(&b->back, (struct desk_rect){right - 220, footer, 90, 32}, ready);
    snprintf(b->update_label, sizeof(b->update_label), "Updates (%u)", b->visible.updates);
    b->ui.controls[UPDATES - 1].label = b->only_updates ? "Show all" : b->update_label;
    b->ui.controls[BACK - 1].label = b->confirming ? "Back" : "Close";
    b->ui.controls[PRIMARY - 1].label = !b->confirming ? "Review..." :
        b->visible.availability[b->selected_target] == CAN_UPDATE ? "Update" : "Install";
    desk_ui_layout_changed(&b->ui);
    desk_ui_window_focus(&b->ui, b->window.focused);
    b->window.dirty = 1;
}

/* The worker touches only its own copy of the catalog and the job arguments.
 * The table never borrows memory that a download thread can mutate. */
static void *work(void *context) {
    struct browser *b = context;
    const char *name = source_name(b);
    b->error = NULL;
    b->applied = 0;
    if (b->job == SYNC) {
        char *args[] = {"srvpkg", "update", NULL};
        b->error = b->all_users ? package_system(1, args + 1) : package_repository_for(b->home, 2, args, name);
    }
    if (!b->error && (b->job == REVIEW || b->job == APPLY)) {
        int preview = b->job == REVIEW;
        b->error = b->all_users ? repo_system_apply(&b->pending, b->selected_target, preview)
                                : repo_browser_apply(b->home, name, &b->pending, b->selected_target, preview);
    }
    b->applied = b->job == APPLY && !b->error;
    if (!b->error && b->job != REVIEW)
        b->error = b->all_users ? repo_system_browse(&b->pending) : repo_browse(b->home, name, &b->pending);
    atomic_store_explicit(&b->done, 1, memory_order_release);
    return NULL;
}

static void start(struct browser *b, enum job job) {
    if (b->job != IDLE || !has_source(b)) return;
    static const char *const messages[] = {"", "Reading the signed catalog...", "Refreshing the catalog...",
        "Verifying publishers and dependencies...", "Applying verified packages..."};
    if (job == REVIEW) {
        if (!available(b)) return;
        b->selected_target = (unsigned)selected(b);
    }
    b->pending = b->visible;
    b->job = job;
    snprintf(b->status, sizeof(b->status), "%s", messages[job]);
    atomic_store_explicit(&b->done, 0, memory_order_relaxed);
    if (pthread_create(&b->worker, NULL, work, b)) {
        b->job = IDLE;
        strcpy(b->status, "Could not start package processing.");
    }
    layout(b);
}

static void finish(struct browser *b) {
    enum job job = b->job;
    pthread_join(b->worker, NULL);
    b->job = IDLE;
    b->confirming = job == REVIEW && !b->error;
    if (!b->error) b->visible = b->pending;
    if (b->error) {
        if (b->applied) {
            memset(&b->visible, 0, sizeof(b->visible));
            strcpy(b->status, "Changes applied. Refresh to reload the catalog.");
        } else snprintf(b->status, sizeof(b->status), "%s", b->error);
        desk_log("srvpkg: browser error %s\n", b->error);
    } else if (b->confirming) {
        unsigned count = b->visible.review.count;
        snprintf(b->status, sizeof(b->status), "%u verified package%s for %s.", count, count == 1 ? "" : "s",
                 b->all_users ? "all users on this system" : "this profile");
        desk_log("srvpkg: browser reviewed %s packages=%u\n",
                 b->visible.catalog.items[b->selected_target].package.id, b->visible.review.count);
    } else {
        snprintf(b->status, sizeof(b->status), "%s", job == APPLY ?
                 (b->all_users ? "Changes applied to this system." : "Changes applied to this profile.") :
                 job == SYNC ? "Catalog refreshed." : "Choose a package to review.");
        desk_log("srvpkg: browser %s source=%s generation=%u updates=%u\n",
                 job == APPLY ? "applied" : "ready", source_name(b), b->visible.catalog.version, b->visible.updates);
    }
    populate(b);
    layout(b);
    desk_ui_focus(&b->ui, b->confirming ? TABLE : FILTER);
}

static void action(struct browser *b, struct desk_action event) {
    if (event.flags & DESK_WIDGET_REDRAW) b->window.dirty = 1;
    if (b->job != IDLE) return;
    if (event.flags & DESK_WIDGET_CHANGED) {
        if (event.id == FILTER) populate(b);
        layout(b);
    }
    if (!(event.flags & DESK_WIDGET_ACTIVATED)) return;
    if (event.id == BACK) {
        if (!b->confirming) { b->quit = 1; return; }
        b->confirming = 0;
        b->visible.review.count = 0;
        strcpy(b->status, "Review canceled.");
        populate(b);
        layout(b);
        desk_ui_focus(&b->ui, FILTER);
    } else if (event.id == PRIMARY) start(b, b->confirming ? APPLY : REVIEW);
    else if (!b->confirming) {
        if (event.id == TABLE || event.id == FILTER) start(b, REVIEW);
        else if (event.id == REFRESH) start(b, SYNC);
        else if (event.id == SCOPE && b->admin) {
            b->all_users ^= 1;
            b->only_updates = 0;
            desk_text_buffer_set(&b->text, "", 0);
            memset(&b->visible, 0, sizeof(b->visible));
            populate(b);
            if (has_source(b)) start(b, LOAD);
            else {
                strcpy(b->status, "No repositories configured for this profile.");
                layout(b);
                desk_ui_focus(&b->ui, FILTER);
            }
        } else if (event.id == SOURCE && !b->all_users && b->sources.count > 1) {
            b->selected_source = (b->selected_source + 1) % b->sources.count;
            memset(&b->visible, 0, sizeof(b->visible));
            populate(b);
            start(b, LOAD);
        } else if (event.id == UPDATES) {
            b->only_updates ^= 1;
            populate(b);
            desk_log("srvpkg: browser filter updates=%d visible=%d\n", b->only_updates, b->table.body.count);
            layout(b);
            desk_ui_focus(&b->ui, FILTER);
        }
    }
}

static void label(struct desk_canvas *canvas, int x, int y, int width,
                  const struct desk_font *font, const char *text, uint32_t color) {
    if (width > 0) desk_label_draw(canvas, (struct desk_rect){x, y, width, 25}, font, text, color);
}

static void draw(struct browser *b, struct desk_canvas *canvas) {
    struct desk_theme theme = desk_app_theme(&b->window);
    int width = canvas->width, height = canvas->height;
    const struct repo_browser *v = &b->visible;
    char text[416];
    desk_fill(canvas, (struct desk_rect){0, 0, width, height}, theme.surface);
    const char *title = b->only_updates ? "Available updates" : "Applications";
    if (b->all_users) title = b->only_updates ? "System updates" : "System packages";
    if (b->confirming) {
        const char *verb = v->availability[b->selected_target] == CAN_UPDATE ? "Update" : "Install";
        snprintf(text, sizeof(text), "%s %s%s", verb, v->catalog.items[b->selected_target].name,
                 b->all_users ? " for all users" : "");
        title = text;
    }
    int header = width - (b->admin && !b->all_users && b->sources.count > 1 ? 300 : 185);
    label(canvas, 18, 8, header, &desk_font_20, title, theme.text);
    if (has_source(b)) {
        snprintf(text, sizeof(text), "%s    %s", b->all_users ? "All users" : source_name(b), v->origin);
        label(canvas, 18, 34, header, theme.body, text, theme.muted);
    }
    if (!b->confirming) label(canvas, 18, 66, 62, theme.body, "Search", theme.text);
    desk_ui_draw(canvas, &b->ui, &theme);
    int index = selected(b);
    if (index >= 0 && b->confirming) {
        const struct repo_review_item *item = v->review.items + index;
        snprintf(text, sizeof(text), "Verified publisher   %s", item->publisher);
        label(canvas, 18, height - 124, width - 36, theme.body, text, theme.text);
        label(canvas, 18, height - 99, width - 36, theme.body, item->signer, theme.muted);
    } else if (index >= 0) {
        const struct repo_target *target = v->catalog.items + index;
        snprintf(text, sizeof(text), "%s    %u bytes", target->package.id, target->length);
        label(canvas, 18, height - 124, width - 36, theme.body, text, theme.text);
        snprintf(text, sizeof(text), "Showing %d of %u    Catalog %u", b->table.body.count, v->catalog.count, v->catalog.version);
        label(canvas, 18, height - 99, width - 36, theme.body, text, theme.muted);
    } else {
        const char *empty = b->only_updates ? "No matching updates." : "No matching applications.";
        if (!has_source(b)) empty = "Set up a repository in Terminal with srvpkg update.";
        else if (!v->catalog.count) empty = b->all_users ? "Use Refresh to load the system catalog." : "No catalog loaded.";
        else if (b->all_users && !b->only_updates) empty = "No matching packages.";
        label(canvas, 32, 168, width - 64, theme.body, empty, theme.muted);
    }
    label(canvas, 18, height - 73, width - 36, theme.body, b->status, theme.text);
}

static void dispatch(struct browser *b, const struct desk_packet *p) {
    if (p->type == DESK_CONFIGURE || p->type == DESK_FOCUS) layout(b);
    if (p->type == DESK_CLOSE_REQUEST) {
        if (b->job == APPLY) desk_app_cancel_close(&b->window);
        else b->quit = 1;
    } else if (p->type == DESK_KEY) {
        struct srv_key_event key;
        memcpy(&key, p->text, sizeof(key));
        int down = (key.flags & SRV_KEY_DOWN_EVENT) && !(key.flags & SRV_KEY_REPEAT);
        if (key.usage == SRV_KEY_ESCAPE && down) action(b, (struct desk_action){BACK, DESK_WIDGET_ACTIVATED});
        else if (key.usage == SRV_KEY_F5 && down && !b->confirming) start(b, SYNC);
        else if (key.usage == SRV_KEY_ENTER && down && b->ui.focus == FILTER - 1) start(b, REVIEW);
        else if (key.usage != SRV_KEY_ENTER || !(key.flags & SRV_KEY_REPEAT)) action(b, desk_ui_key(&b->ui, &key));
    } else if (p->type == DESK_POINTER) {
        struct desk_widget_event event = {
            .type = p->value & DESK_POINTER_CANCEL ? DESK_WIDGET_CANCEL : DESK_WIDGET_POINTER,
            .x = p->x, .y = p->y, .down = (p->value & DESK_POINTER_LEFT) != 0,
            .pressed = (p->value & DESK_POINTER_PRESS) != 0,
        };
        action(b, desk_ui_pointer(&b->ui, event, srv_monotonic_us()));
    } else if (p->type == DESK_SCROLL) action(b, desk_ui_scroll(&b->ui, p->width, p->height, p->x, p->y));
}

int package_browser(const char *home) {
    struct browser *b = calloc(1, sizeof(*b));
    if (!b) return 1;
    b->home = home;
    /* This only controls discovery. The live installer independently checks
     * both identities and trusted files on every operation. */
    b->admin = !getuid() && !geteuid() && !access("/etc/srvpkg-system.conf", R_OK) &&
               !access("/etc/srvpkg-system.pub", R_OK);
    desk_ui_init(&b->ui);
    desk_text_buffer_init(&b->text, b->query, b->history, sizeof(b->query));
    desk_edit_init(&b->filter, &b->text, 0);
    desk_table_init(&b->table);
    desk_ui_add(&b->ui, FILTER, DESK_CONTROL_EDIT, &b->filter, NULL);
    desk_ui_add(&b->ui, TABLE, DESK_CONTROL_TABLE, &b->table, NULL);
    struct desk_button *buttons[] = {&b->primary, &b->back, &b->updates, &b->refresh, &b->scope, &b->source};
    const char *labels[] = {"Review...", "Close", "Updates", "Refresh", "System", "Next source"};
    for (unsigned i = 0; i < sizeof(buttons) / sizeof(*buttons); ++i) {
        desk_button_centered(buttons[i], 1);
        desk_ui_add(&b->ui, PRIMARY + i, DESK_CONTROL_BUTTON, buttons[i], labels[i]);
    }
    if (desk_app_open(&b->window, "Packages", 770, 505)) { free(b); return 1; }
    const char *error = home ? package_sources(home, &b->sources, 0) : "An active persistent profile is required.";
    if (error || !b->sources.count) {
        b->sources.count = 0;
        snprintf(b->status, sizeof(b->status), "%s", error ? error : "No repositories configured for this profile.");
    }
    for (unsigned i = 0; i < b->sources.count; ++i)
        if (!strcmp(b->sources.names[i], "default")) b->selected_source = i;
    populate(b);
    layout(b);
    if (b->admin) desk_log("srvpkg: browser system available\n");
    if (b->sources.count) start(b, LOAD);
    while (!b->quit && !b->window.failed && !b->window.closed) {
        if (b->job != IDLE && atomic_load_explicit(&b->done, memory_order_acquire)) finish(b);
        for (unsigned batch = 0; batch < 32; ++batch) {
            struct desk_packet p;
            int result = desk_app_poll(&b->window, &p);
            if (result <= 0) break;
            if (result != 2) dispatch(b, &p);
        }
        struct desk_canvas canvas;
        if (desk_app_canvas(&b->window, &canvas) == 1) {
            draw(b, &canvas);
            desk_app_present(&b->window);
        }
        srv_sleep_ticks(1);
    }
    if (b->job != IDLE) pthread_join(b->worker, NULL);
    desk_app_close(&b->window);
    int failed = b->window.failed;
    free(b);
    return failed ? 1 : 0;
}
