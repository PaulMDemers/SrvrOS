#include "dialog_service.h"
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <srvros/desk_chooser.h>
#include <srvros/desk_clipboard.h>
#include <srvros/desk_log.h>
#include <srvros/desk_path.h>
#include <srvros/desk_theme_preferences.h>

_Static_assert(SRV_DOCUMENT_PATH == DESK_PICKER_PATH, "document selection size");

static struct {
    int fd, replying, announce;
    struct srv_document_message reply;
    struct desk_app window;
    struct desk_clipboard_client clipboard;
    unsigned char bytes[DESK_CLIPBOARD_BYTES + 1];
    struct desk_edit *field;
    unsigned operation;
    uint64_t revision;
    size_t caret, anchor;
    struct desk_chooser chooser;
    struct desk_file_picker picker;
    struct desk_file_job job;
    struct desk_file_entry entries[DESK_FILE_ENTRIES];
    struct desk_list_item items[DESK_FILE_ENTRIES];
    char details[DESK_FILE_ENTRIES][32];
} service = {.fd = -1};

int dialog_channel(int *client) {
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, pair)) return -1;
    if (fcntl(pair[0], F_SETFL, O_NONBLOCK) < 0 || fcntl(pair[0], F_SETFD, FD_CLOEXEC) < 0) {
        close(pair[0]);
        close(pair[1]);
        return -1;
    }
    service.fd = pair[0];
    *client = pair[1];
    return 0;
}

int dialog_interest(struct srv_gui_wait *wait) {
    if (service.job.busy || service.replying || service.clipboard.mode) return 0;
    if (service.fd >= 0 && !service.window.connection) {
        if (wait->count >= SRV_GUI_WAIT_FDS) return 0;
        wait->fds[wait->count++] = (struct srv_gui_wait_fd){.fd = service.fd, .events = POLLIN};
    }
    return 1;
}

int dialog_owns_parent(const struct desk_app *parent) {
    return service.window.connection && service.window.parent_window == parent->window;
}

static void finish(int failed) {
    service.clipboard.mode = 0;
    desk_chooser_cancel(&service.chooser);
    desk_window_close(&service.window);
    if (failed) service.reply.mode = 0;
    service.replying = 1;
}

int dialog_dispose(void) {
    if (!service.window.connection || !service.window.closed) return 0;
    if (!service.replying) finish(1);
    return desk_window_dispose(&service.window);
}

static int on_volume(const char *path) {
    return !strcmp(path, "/fat") || !strncmp(path, "/fat/", 5);
}

static int begin(struct desk_app *parent, const struct srv_document_message *m) {
    if (!parent || m->version != 1 || (m->mode != SRV_DOCUMENT_OPEN && m->mode != SRV_DOCUMENT_SAVE_AS)
        || m->path[sizeof(m->path)-1]) return -1;
    int save = m->mode == SRV_DOCUMENT_SAVE_AS;
    char dir[DESK_PICKER_PATH] = "/fat/tmp", path[DESK_PICKER_PATH];
    const char *name = "";
    if (*m->path && !desk_path_normalize(path, sizeof(path), m->path) && on_volume(path)) {
        /* Toolkits can supply a starting directory without a filename. */
        if (m->path[strlen(m->path)-1] == '/' || !strcmp(path, "/fat")) {
            strcpy(dir, path);
        } else {
            if (desk_path_parent(dir, sizeof(dir), path)) return -1;
            const char *base = strrchr(path, '/') + 1;
            if (save && strlen(base) < DESK_PICKER_NAME) name = base;
        }
    }
    if (service.job.broken) desk_file_job_close(&service.job);
    if (!service.job.pid) {
        if (desk_file_job_init(&service.job)) return -1;
        desk_chooser_init(&service.chooser, &service.picker, &service.job,
                          service.entries, service.items, service.details);
    }
    if (desk_chooser_open(&service.chooser, save ? DESK_PICKER_SAVE : DESK_PICKER_OPEN, dir, name) ||
        desk_window_open_dialog(parent->connection, &service.window, parent,
                                save ? "Save As" : "Open", 500, 360)) return -1;
    service.announce = 0;
    desk_clipboard_init(&service.clipboard, service.bytes);
    service.clipboard.window = service.window.window;
    desk_picker_configure(&service.picker, (struct desk_rect){0, 0, 500, 360});
    desk_chooser_browse(&service.chooser);
    return 0;
}

/* The native widget accepts a basename. Also keep the editors' shortcut
 * for submitting a complete path or relative folder in the Name field. */
static void typed_path(struct desk_picker_result *action) {
    struct desk_file_picker *p = &service.picker;
    const char *name = p->name_text.data;
    if (p->busy || (!strchr(name, '/') && strcmp(name, ".") && strcmp(name, ".."))) return;
    char input[DESK_PICKER_PATH + DESK_PICKER_NAME + 1];
    if (*name == '/') strcpy(input, name);
    else snprintf(input, sizeof(input), "%s/%s", p->directory, name);
    if (!desk_path_normalize(p->target, sizeof(p->target), input)) action->operation = DESK_PICKER_ACCEPT;
    else desk_picker_message(p, "Invalid path or path too long.");
    action->flags |= DESK_WIDGET_REDRAW;
}

static void checked_target(int done) {
    struct desk_file_job *job = &service.job;
    struct desk_file_picker *p = &service.picker;
    if (!service.chooser.active) return; /* Canceled while checking. */
    struct desk_file_info info = {0};
    if (done > 0 && !job->response.status) memcpy(&info, job->incoming, sizeof(info));
    if (info.kind == DESK_FILE_KIND_FOLDER) {
        desk_text_buffer_set(&p->name_text, "", 0);
        desk_chooser_browse(&service.chooser);
        return;
    }
    if (info.kind != DESK_FILE_KIND_FILE &&
        !(done > 0 && job->response.status == DESK_FILE_NOT_FOUND && p->mode == DESK_PICKER_SAVE)) {
        desk_picker_error(p, "Cannot open this file. Check the path and try again.");
#ifdef SRVROS_WAYLAND_TEST_TITLES
        desk_log("wayland-test: picker kept invalid target open\n");
#endif
        desk_ui_focus(&p->ui, DESK_PICKER_FILENAME);
        return;
    }
    struct desk_chooser_selection selection;
    struct desk_picker_result accept = {.operation = DESK_PICKER_ACCEPT};
    if (desk_chooser_action(&service.chooser, accept, &selection) != DESK_CHOOSER_ACCEPTED) {
        finish(1);
        return;
    }
    strcpy(service.reply.path, selection.path);
    finish(0);
}

static void listing_ready(void) {
    struct desk_chooser *c = &service.chooser;
    int visible = 0;
    for (int i = 0; i < c->count; ++i)
        if (c->items[i].label[0] != '.') c->items[visible++] = c->items[i];
    if (visible != c->count) {
        c->count = visible;
        desk_picker_listing(c->picker, c->job->request.path, c->items, visible);
    }
    if (c->job->response.truncated)
        desk_picker_message(c->picker, "Partial listing. Type a name to select another file.");
    service.announce = 1;
}

static void clipboard_start(struct desk_picker_result action) {
    unsigned op = action.flags & (DESK_EDIT_CUT | DESK_EDIT_COPY | DESK_EDIT_PASTE);
    if (!op || service.clipboard.mode) return;
    struct desk_edit *field = action.field == DESK_PICKER_LOCATION ? &service.picker.location :
                              action.field == DESK_PICKER_FILENAME ? &service.picker.name : NULL;
    if (!field || !field->enabled) return;
    struct desk_text_buffer *text = field->text;
    size_t first = text->anchor < text->caret ? text->anchor : text->caret;
    size_t last = text->anchor > text->caret ? text->anchor : text->caret;
    if (op != DESK_EDIT_PASTE && first == last) return;
    service.operation = op;
    service.field = field;
    service.revision = text->revision;
    service.caret = text->caret;
    service.anchor = text->anchor;
    if (op == DESK_EDIT_PASTE)
        desk_clipboard_paste(&service.clipboard, service.window.server, srv_ticks());
    else desk_clipboard_copy(&service.clipboard, service.window.server, text->data + first, last - first, srv_ticks());
}

static void clipboard_complete(int result) {
    if (!result || service.operation == DESK_EDIT_COPY) return;
    struct desk_edit *field = service.field;
    struct desk_text_buffer *text = field->text;
    size_t n = service.operation == DESK_EDIT_CUT ? 0 : service.clipboard.length;
    if (!field->enabled || !field->focused || service.revision != text->revision ||
        service.caret != text->caret || service.anchor != text->anchor) return;
    if (result < 0 || memchr(service.bytes, '\n', n) || memchr(service.bytes, '\r', n))
        desk_picker_message(&service.picker, "Could not transfer a single line of text.");
    else if (n || service.operation == DESK_EDIT_CUT) {
        if (desk_text_buffer_insert(text, (const char *)service.bytes, n) < 0)
            desk_picker_message(&service.picker, "Invalid text or text too long.");
        else desk_edit_reveal(field);
    }
    service.window.dirty = 1;
}

int dialog_event(struct desk_app *w, const struct desk_packet *p) {
    if (w != &service.window) return 0;
    if (service.replying) return 1;
    struct desk_file_picker *picker = &service.picker;
    struct desk_picker_result action = {0};
    if (p->type == DESK_CLIPBOARD_DATA || p->type == DESK_CLIPBOARD_ACK)
        clipboard_complete(desk_clipboard_receive(&service.clipboard, p));
    else if (p->type == DESK_CLOSE_REQUEST) finish(0);
    else if (p->type == DESK_WINDOW_FAILED || (p->type == DESK_OPEN_REPLY && p->value != DESK_OPEN_OK))
        finish(1);
    else if (p->type == DESK_FOCUS) {
        desk_picker_focus(picker, w->focused);
        w->dirty = 1;
    } else if (p->type == DESK_KEY) {
        struct srv_key_event key;
        memcpy(&key, p->text, sizeof(key));
        int submit = picker->name.focused && (key.flags & SRV_KEY_DOWN_EVENT) && key.usage == SRV_KEY_ENTER;
        action = desk_picker_key(picker, &key);
        if (submit && !action.operation) typed_path(&action);
    } else if (p->type == DESK_POINTER) {
        struct desk_widget_event e = {
            .type = p->value & DESK_POINTER_CANCEL ? DESK_WIDGET_CANCEL : DESK_WIDGET_POINTER,
            .x = p->x, .y = p->y, .down = !!(p->value & DESK_POINTER_LEFT),
            .pressed = !!(p->value & DESK_POINTER_PRESS)
        };
        struct desk_button *ok = &picker->buttons[2];
        int submit = ok->armed && e.type == DESK_WIDGET_POINTER && !e.down &&
                     desk_widget_contains(ok->frame, e.x, e.y);
        action = desk_picker_pointer(picker, e, srv_monotonic_us());
        if (submit && !action.operation) typed_path(&action);
    } else if (p->type == DESK_SCROLL) action = desk_picker_scroll(picker, p->width, p->height, p->y);
    clipboard_start(action);
    if (action.flags & DESK_WIDGET_REDRAW) w->dirty = 1;
    if (!action.operation) return 1;
    if ((action.operation == DESK_PICKER_BROWSE || action.operation == DESK_PICKER_ACCEPT) &&
        !on_volume(picker->target)) {
        desk_picker_message(picker, "Choose a location on /fat.");
        w->dirty = 1;
        return 1;
    }
    if (action.operation == DESK_PICKER_ACCEPT) {
        struct desk_file_probe probe = {0};
        if (desk_file_job_start(&service.job, DESK_FILE_STAT, picker->target, &probe, sizeof(probe), 0, 0))
            desk_picker_error(picker, "Could not check the file.");
        else {
            desk_picker_loading(picker);
            desk_picker_message(picker, "Checking file…");
        }
        w->dirty = 1;
    } else if (desk_chooser_action(&service.chooser, action, NULL) == DESK_CHOOSER_CANCELED) finish(0);
    return 1;
}

static void disconnect(void) {
    close(service.fd);
    service.fd = -1;
}

void dialog_pump(struct desk_app *parent) {
    struct desk_app *w = &service.window;
    if (service.job.busy) {
        int done = desk_file_job_poll(&service.job);
        if (done) {
            if (service.chooser.pending) {
                if (desk_chooser_finish(&service.chooser, service.chooser.pending_id, done) == DESK_CHOOSER_READY)
                    listing_ready();
            } else checked_target(done);
            w->dirty = 1;
        }
    }
    if (w->connection) {
        if (w->opening || w->closing || w->closed) return;
        clipboard_complete(desk_clipboard_tick(&service.clipboard, srv_ticks()));
        struct desk_canvas canvas;
        if (desk_app_canvas(w, &canvas) != 1) return;
        struct desk_theme theme = desk_app_theme(w);
        desk_picker_configure(&service.picker, (struct desk_rect){0, 0, w->width, w->height});
        desk_picker_focus(&service.picker, w->focused);
        desk_fill(&canvas, canvas.clip, theme.surface);
        desk_picker_draw(&canvas, &service.picker, &theme);
        int shown = desk_app_present(w);
        if (shown < 0) finish(1);
#ifdef SRVROS_WAYLAND_TEST_TITLES
        if (shown == 1 && service.announce && w->focused) {
            desk_log("wayland-test: native picker mode=%d path=%s\n", service.picker.mode, service.picker.directory);
            service.announce = 0;
        }
#endif
        return;
    }
    /* Drain canceled listings and retire the modal before unblocking the
     * client. Its next operation may immediately open an overwrite prompt. */
    if (service.fd < 0 || service.job.busy) return;
    if (service.replying) {
        ssize_t n = write(service.fd, &service.reply, sizeof(service.reply));
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
        if (n != sizeof(service.reply)) disconnect();
        service.replying = 0;
        return;
    }
    struct srv_document_message request;
    ssize_t n = read(service.fd, &request, sizeof(request));
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
    if (n != sizeof(request)) { disconnect(); return; }
    service.reply = (struct srv_document_message){1, request.mode, {0}};
    if (begin(parent, &request)) finish(1);
}

void dialog_shutdown(void) {
    if (service.fd >= 0) disconnect();
    desk_window_close(&service.window);
    if (service.job.pid) desk_file_job_close(&service.job);
}
