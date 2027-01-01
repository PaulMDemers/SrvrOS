#include "dialog_service.h"
#include "document_filter.h"
#include <srvros/io_limits.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <srvros/desk_chooser.h>
#include <srvros/desk_clipboard.h>
#include <srvros/desk_log.h>
#include <srvros/desk_path.h>
#include <srvros/desk_theme_preferences.h>

_Static_assert(SRV_DOCUMENT_PATH == DESK_PICKER_PATH, "document selection size");

_Static_assert(sizeof(struct srv_document_request) <= SRV_PIPE_BUF, "picker request");
_Static_assert(sizeof(struct srv_document_selection) <= SRV_PIPE_BUF, "picker response");
enum { FILTER_BUTTON = DESK_PICKER_LIST + 1, MARK_BUTTON };

static struct {
    int fd, replying, announce;
    int legacy, marked, checking;
    int identified, truncated;
    struct desk_file_type types[DESK_FILE_ENTRIES];
    struct srv_document_request request;
    struct srv_document_selection reply;
    struct desk_button filter, mark;
    char caption[72], mark_caption[12];
    struct desk_list_item visible[DESK_FILE_ENTRIES];
    const char *detail[DESK_FILE_ENTRIES];
    unsigned char marks[DESK_FILE_ENTRIES];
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
    if (failed) service.reply.result.mode = 0;
    service.reply.result.selected = service.request.selected;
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

static int begin(struct desk_app *parent, const struct srv_document_request *m) {
    if (!parent || !srv_document_request_valid(m)) return -1;
    for (unsigned i = 0; i < m->filters; ++i) {
        const struct srv_document_filter *f = &m->filter[i];
        if (!desk_text_utf8_valid(f->label, strlen(f->label))) return -1;
        for (const unsigned char *p = (const unsigned char *)f->label; *p; ++p)
            if (*p < 32 || *p == 127) return -1;
    }
    service.marked = service.checking = 0;
    service.mark = service.filter = (struct desk_button){0};
    int folder = m->mode == SRV_DOCUMENT_FOLDER;
    int many = m->mode == SRV_DOCUMENT_OPEN_MANY;
    int save = m->mode == SRV_DOCUMENT_SAVE_AS;
    char dir[DESK_PICKER_PATH] = "/fat/tmp", path[DESK_PICKER_PATH];
    const char *name = "";
    if (*m->path && !desk_path_normalize(path, sizeof(path), m->path) && on_volume(path)) {
        /* Toolkits can supply a starting directory without a filename. */
        if (folder || m->path[strlen(m->path)-1] == '/' || !strcmp(path, "/fat")) {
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
    if (desk_chooser_open(&service.chooser, folder ? DESK_PICKER_FOLDER : save ? DESK_PICKER_SAVE : DESK_PICKER_OPEN, dir, name) ||
        desk_window_open_dialog(parent->connection, &service.window, parent,
                                folder ? "Choose folder" : many ? "Open files" : save ? "Save As" : "Open", 500, 360)) return -1;
    if (m->filters)
        desk_ui_add(&service.picker.ui, FILTER_BUTTON, DESK_CONTROL_BUTTON, &service.filter, service.caption);
    if (many)
        desk_ui_add(&service.picker.ui, MARK_BUTTON, DESK_CONTROL_BUTTON, &service.mark, service.mark_caption);
    service.caption[0] = 0;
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

static void check_next(void) {
    struct desk_file_picker *p = &service.picker;
    const char *path = service.marked ? service.reply.result.paths[service.checking] : p->target;
    struct desk_file_identity id = desk_chooser_identity(&service.chooser, path);
    struct desk_file_probe probe = {.device=id.device, .inode=id.inode};
    if (desk_file_job_start(&service.job, DESK_FILE_STAT, path, &probe, sizeof(probe), 0, 0)) {
        desk_picker_error(p, "Could not check the selection.");
        return;
    }
    desk_picker_loading(p);
    desk_picker_message(p, "Checking selection…");
}

static void checked_target(int done) {
    struct desk_file_job *job = &service.job;
    struct desk_file_picker *p = &service.picker;
    if (!service.chooser.active) return; /* Canceled while checking. */
    struct desk_file_info info = {0};
    if (done > 0 && !job->response.status) memcpy(&info, job->incoming, sizeof(info));
    /* Typed paths may have no matching row. Use the worker's checked
     * target, including each member of a marked batch, in listing order. */
    service.reply.snapshots[service.checking] = (struct srv_document_snapshot){
        .identity = {info.device, info.inode}, .size = info.size, .modified = info.modified
    };
    if (service.marked) {
        if (info.kind != DESK_FILE_KIND_FILE) {
            desk_picker_error(p, "A marked file is unavailable. Refresh and try again.");
            return;
        }
        if (++service.checking < service.marked) check_next();
        else {
            service.reply.result.count = service.marked;
            finish(0);
        }
        return;
    }
    if (p->mode == DESK_PICKER_FOLDER) {
        if (info.kind != DESK_FILE_KIND_FOLDER) {
            desk_picker_error(p, "Folder unavailable. Refresh and try again.");
            return;
        }
    } else if (info.kind == DESK_FILE_KIND_FOLDER) {
        desk_text_buffer_set(&p->name_text, "", 0);
        desk_chooser_browse(&service.chooser);
        return;
    } else if (info.kind != DESK_FILE_KIND_FILE &&
        !(done > 0 && job->response.status == DESK_FILE_NOT_FOUND && p->mode == DESK_PICKER_SAVE &&
          !desk_chooser_identity(&service.chooser, p->target).inode)) {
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
    strcpy(service.reply.result.paths[0], selection.path);
    service.reply.result.count = 1;
    finish(0);
}

static void show_listing(void) {
    struct desk_chooser *c = &service.chooser;
    struct srv_document_request *r = &service.request;
    /* The sorted entries and list items share an index. Cache hints only
     * for this listing, including unknown results, across filter changes. */
    if (!service.identified && c->count > 0 && document_needs_content(r)) {
        service.identified = 1;
        if (!desk_file_job_start(c->job, DESK_FILE_IDENTIFY, c->picker->directory,
                                 c->entries, c->count * sizeof(*c->entries), 0, 0)) {
            desk_picker_loading(c->picker);
            desk_picker_message(c->picker, "Checking file types…");
            return;
        }
    }
    int visible = 0;
    service.marked = 0;
    memset(service.marks, 0, sizeof(service.marks));
    for (int i = 0; i < c->count; ++i) {
        const struct desk_list_item *item = &c->items[i];
        if (!document_visible(r, item->label, item->folder, service.types[i].mime)) continue;
        service.detail[visible] = item->detail;
        service.visible[visible++] = *item;
    }
    desk_picker_listing(c->picker, c->picker->directory, service.visible, visible);
    if (r->filters) {
        snprintf(service.caption, sizeof(service.caption), "%u/%u %s",
                 r->selected + 1, r->filters, r->filter[r->selected].label);
        if (!visible) desk_picker_message(c->picker, "No matching files.");
    }
    if (r->mode == SRV_DOCUMENT_OPEN_MANY)
        desk_picker_message(c->picker, "Use Space or Mark to toggle files, then Open.");
    if (service.truncated)
        desk_picker_message(c->picker, "Partial listing. Type a name to select another file.");
    service.announce = 1;
}

static void toggle_mark(void) {
    struct desk_file_picker *p = &service.picker;
    int i = p->list.selected;
    if (p->busy || i < 0 || service.visible[i].folder) return;
    if (!service.marks[i] && service.marked == SRV_DOCUMENT_FILES) {
        desk_picker_message(p, "Selection full. Unmark a file first.");
        return;
    }
    service.marks[i] ^= 1;
    service.marked += service.marks[i] ? 1 : -1;
    service.visible[i].detail = service.marks[i] ? "Selected" : service.detail[i];
    if (service.marked)
        snprintf(p->status, sizeof(p->status), "%d of %d marked. Open returns marked files.",
                 service.marked, SRV_DOCUMENT_FILES);
    else desk_picker_message(p, "Use Space or Mark to toggle files, then Open.");
    desk_ui_focus(&p->ui, DESK_PICKER_LIST);
}

static void accept_targets(void) {
    struct desk_file_picker *p = &service.picker;
    service.checking = 0;
    if (service.marked) {
        int count = 0;
        for (int i = 0; i < p->list.count; ++i) {
            if (!service.marks[i]) continue;
            if (desk_path_join(service.reply.result.paths[count++], SRV_DOCUMENT_PATH,
                               p->directory, service.visible[i].label)) {
                desk_picker_message(p, "Marked path is too long.");
                return;
            }
        }
        if (count != service.marked) return;
    }
    check_next();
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
        if (service.request.mode == SRV_DOCUMENT_OPEN_MANY && picker->list.focused &&
            key.usage == SRV_KEY_SPACE && (key.flags & SRV_KEY_DOWN_EVENT)) {
            if (!(key.flags & SRV_KEY_REPEAT)) toggle_mark();
            w->dirty = 1;
            return 1;
        }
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
    if (!picker->busy && (action.flags & DESK_WIDGET_ACTIVATED)) {
        w->dirty = 1;
        if (action.field == FILTER_BUTTON && service.chooser.count >= 0) {
            service.request.selected = (service.request.selected + 1) % service.request.filters;
            show_listing();
        } else if (action.field == MARK_BUTTON) toggle_mark();
    }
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
        accept_targets();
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
                if (desk_chooser_finish(&service.chooser, service.chooser.pending_id, done) == DESK_CHOOSER_READY) {
                    service.identified = 0;
                    service.truncated = service.job.response.truncated;
                    memset(service.types, 0, sizeof(service.types));
                    show_listing();
                }
            } else if (service.job.request.operation == DESK_FILE_IDENTIFY) {
                /* A dead transport cannot check a subsequent selection. */
                if (service.chooser.active && done < 0) finish(1);
                else if (service.chooser.active) {
                    if (!service.job.response.status) {
                        memcpy(service.types, service.job.incoming, service.job.response.length);
                        for (int i = 0; i < service.chooser.count; ++i) {
                            char *mime = service.types[i].mime;
                            if (mime[sizeof(service.types[i].mime)-1] || strchr(mime, '*') ||
                                !srv_document_mime_match(mime, NULL)) mime[0] = 0;
                        }
                    }
                    show_listing();
                }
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
        struct desk_file_picker *p = &service.picker;
        struct desk_rect frame = p->frame;
        int many = service.request.mode == SRV_DOCUMENT_OPEN_MANY;
        int width = frame.w - 228 - (many ? 90 : 0);
        if (service.request.filters)
            desk_button_configure(&service.filter, (struct desk_rect){frame.x+16, frame.y+frame.h-36, width, 28},
                                  !p->busy && service.chooser.count >= 0);
        if (many) {
            strcpy(service.mark_caption, p->list.selected >= 0 && service.marks[p->list.selected] ? "Unmark" : "Mark");
            desk_button_configure(&service.mark, (struct desk_rect){frame.x+16+width+8, frame.y+frame.h-36, 82, 28},
                                  !p->busy && p->list.selected >= 0 && !p->list.items[p->list.selected].folder);
        }
        desk_picker_focus(p, w->focused);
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
        struct srv_document_message old = {1, service.reply.result.mode, {0}};
        if (service.legacy && service.reply.result.count) strcpy(old.path, service.reply.result.paths[0]);
        const void *data = service.legacy ? (void *)&old : (void *)&service.reply;
        ssize_t size = service.legacy ? sizeof(old) :
            service.request.version == SRV_DOCUMENT_BOUND ? sizeof(service.reply) : sizeof(service.reply.result);
        ssize_t n = write(service.fd, data, size);
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
        if (n != size) disconnect();
        service.replying = 0;
        return;
    }
    union {
        struct srv_document_message old;
        struct srv_document_request request;
        unsigned char bytes[sizeof(struct srv_document_request) + 1];
    } input;
    ssize_t n = read(service.fd, input.bytes, sizeof(input.bytes));
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
    service.legacy = n == sizeof(input.old);
    if (service.legacy) {
        service.request = (struct srv_document_request){.version = 2, .mode = input.old.mode};
        if (input.old.version != 1 || input.old.mode > SRV_DOCUMENT_SAVE_AS) service.request.mode = 0;
        memcpy(service.request.path, input.old.path, sizeof(input.old.path));
    } else if (n == sizeof(input.request)) service.request = input.request;
    else { disconnect(); return; }
    service.reply = (struct srv_document_selection){
        .result = {.version = service.request.version, .mode = service.request.mode}
    };
    if (begin(parent, &service.request)) finish(1);
}

void dialog_shutdown(void) {
    if (service.fd >= 0) disconnect();
    desk_window_close(&service.window);
    if (service.job.pid) desk_file_job_close(&service.job);
}
