/* Single-document GTK editor for a private Wayland session. */
#include "platform.h"
#ifdef SRVROS_GTK_BUNDLE
#include "../wayland/document_drop.h"
#include <glib-unix.h>
#endif
#include "dialogs.h"
#ifdef __SRVROS__
#include <srvros/document_state.h>
#endif
#include "document.h"
#include <string.h>

typedef struct {
    char *text;
    int cursor;
} Revision;

typedef struct {
    GtkWindow *window;
    GtkTextView *view;
    GtkTextBuffer *buffer;
    GtkLabel *status;
    char *path, *query, *saved;
    TextFormat format;
    struct srv_document_state *state;
    GQueue undo, redo;
    gboolean busy;
#ifdef SRVROS_GTK_BUNDLE
    struct editor_drop drop;
#endif
} Editor;

#ifdef SRVROS_GTK_BUNDLE
/* GDK Wayland queues a DELETE request but retires the drag selection
 * synchronously on dnd-finished. Track the actual source range so a late
 * request cannot delete whatever the user selects next. */
typedef struct {
    GtkTextBuffer *buffer;
    GtkTextMark *first, *last;
    char *text;
} DragRange;

static void free_drag_range(gpointer data) {
    DragRange *range = data;
    gtk_text_buffer_delete_mark(range->buffer, range->first);
    gtk_text_buffer_delete_mark(range->buffer, range->last);
    g_object_unref(range->buffer);
    g_free(range->text);
    g_free(range);
}

static void finish_drag(GdkDragContext *context, DragRange *range) {
    if (gdk_drag_context_get_selected_action(context) != GDK_ACTION_MOVE) return;
    GtkTextIter a, b;
    gtk_text_buffer_get_iter_at_mark(range->buffer, &a, range->first);
    gtk_text_buffer_get_iter_at_mark(range->buffer, &b, range->last);
    if (gtk_text_iter_compare(&a, &b) >= 0) return;
    g_autofree char *current = gtk_text_buffer_get_text(range->buffer, &a, &b, TRUE);
    if (!strcmp(current, range->text))
        gtk_text_buffer_delete_interactive(range->buffer, &a, &b, TRUE);
}

static void begin_drag(GtkWidget *widget, GdkDragContext *context, Editor *e) {
    GtkTextIter a, b;
    if (!gtk_text_buffer_get_selection_bounds(e->buffer, &a, &b)) return;
    DragRange *range = g_new0(DragRange, 1);
    range->buffer = g_object_ref(e->buffer);
    range->first = gtk_text_buffer_create_mark(e->buffer, NULL, &a, FALSE);
    range->last = gtk_text_buffer_create_mark(e->buffer, NULL, &b, TRUE);
    range->text = gtk_text_buffer_get_text(e->buffer, &a, &b, TRUE);
    g_object_set_data_full(G_OBJECT(context), "editor-drag", range, free_drag_range);
    g_signal_connect(context, "dnd-finished", G_CALLBACK(finish_drag), range);
}

static void drag_delete(GtkWidget *widget, GdkDragContext *context, gpointer data) {
    if (g_object_get_data(G_OBJECT(context), "editor-drag"))
        g_signal_stop_emission_by_name(widget, "drag-data-delete");
}
#endif

static char *contents(Editor *e) {
    GtkTextIter start, end;
    gtk_text_buffer_get_bounds(e->buffer, &start, &end);
    return gtk_text_buffer_get_text(e->buffer, &start, &end, TRUE);
}

static GtkTextIter cursor(Editor *e) {
    GtkTextIter iter;
    gtk_text_buffer_get_iter_at_mark(e->buffer, &iter, gtk_text_buffer_get_insert(e->buffer));
    return iter;
}

static void position(Editor *e) {
    GtkTextIter iter = cursor(e);
    char label[96];
    g_snprintf(label, sizeof(label), "Ln %d   Col %d      UTF-8   %s",
               gtk_text_iter_get_line(&iter) + 1, gtk_text_iter_get_line_offset(&iter) + 1,
               e->format.crlf ? "CRLF" : "LF");
    gtk_label_set_text(e->status, label);
}

static void title(Editor *e) {
    g_autofree char *name = e->path ? g_path_get_basename(e->path) : g_strdup("Untitled");
    g_autofree char *text = g_strdup_printf("%s%s — GTK Editor",
        gtk_text_buffer_get_modified(e->buffer) ? "*" : "", name);
    gtk_window_set_title(e->window, text);
}

static void free_revision(gpointer data) {
    Revision *r = data;
    g_free(r->text);
    g_free(r);
}

static void remember(Editor *e, GQueue *history) {
    GtkTextIter iter = cursor(e);
    Revision *r = g_new(Revision, 1);
    r->cursor = gtk_text_iter_get_offset(&iter);
    r->text = contents(e);
    g_queue_push_head(history, r);
    gsize bytes = 0;
    for (GList *item = history->head; item; item = item->next)
        bytes += strlen(((Revision *)item->data)->text);
    while (history->length > 32 || bytes > 4 * DOCUMENT_LIMIT) {
        r = g_queue_pop_tail(history);
        bytes -= strlen(r->text);
        free_revision(r);
    }
}

static void begin_edit(Editor *e) {
    remember(e, &e->undo);
    g_queue_clear_full(&e->redo, free_revision);
}

static void restore(Editor *e, GQueue *from, GQueue *to) {
    Revision *r = g_queue_pop_head(from);
    if (!r) return;
    remember(e, to);
    gtk_text_buffer_set_text(e->buffer, r->text, -1);
    GtkTextIter iter;
    gtk_text_buffer_get_iter_at_offset(e->buffer, &iter, r->cursor);
    gtk_text_buffer_place_cursor(e->buffer, &iter);
    gtk_text_view_scroll_to_iter(e->view, &iter, 0, FALSE, 0, 0);
    gtk_text_buffer_set_modified(e->buffer, strcmp(r->text, e->saved) != 0);
    free_revision(r);
}

static int prompt(Editor *e, const char *heading, const char *message, const char *accept, gboolean discard) {
    GtkDialog *dialog = editor_dialog(e->window, heading, accept);
    if (discard) gtk_dialog_add_button(dialog, "_Discard", GTK_RESPONSE_REJECT);
    gtk_dialog_set_default_response(dialog, GTK_RESPONSE_CANCEL);
    GtkWidget *label = gtk_label_new(message);
    gtk_label_set_line_wrap(GTK_LABEL(label), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(label), 38);
    gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(dialog)), label);
    gtk_widget_show_all(GTK_WIDGET(dialog));
    int response = gtk_dialog_run(dialog);
    gtk_widget_destroy(GTK_WIDGET(dialog));
    return response;
}

static gboolean save(Editor *e, gboolean as) {
    g_autofree struct srv_document_selection *selection = NULL;
    g_autofree char *path = as || !e->path ? choose_document(e->window, e->path, TRUE, &selection) : g_strdup(e->path);
    if (!path) return FALSE;
#ifdef __SRVROS__
    gboolean replace = selection && selection->snapshots[0].identity.device;
#else
    gboolean replace = g_strcmp0(path, e->path) && g_file_test(path, G_FILE_TEST_EXISTS);
#endif
    if (replace &&
        prompt(e, "Replace file?", "Replace the existing file with this document?",
               "_Replace", FALSE) != GTK_RESPONSE_ACCEPT) return FALSE;
    g_autofree char *text = contents(e);
    g_autoptr(GError) error = NULL;
    if (!document_write_selected(path, text, e->format, selection, e->state, &error)) {
        prompt(e, "Cannot save", error->message, "_Close", FALSE);
        return FALSE;
    }
    g_free(e->path);
    e->path = g_steal_pointer(&path);
    g_free(e->saved);
    e->saved = g_steal_pointer(&text);
    gtk_text_buffer_set_modified(e->buffer, FALSE);
    title(e);
    return TRUE;
}

static gboolean may_replace(Editor *e) {
    if (!gtk_text_buffer_get_modified(e->buffer)) return TRUE;
    int response = prompt(e, "Unsaved changes", "Save your changes before continuing?", "_Save", TRUE);
    return response == GTK_RESPONSE_REJECT || (response == GTK_RESPONSE_ACCEPT && save(e, FALSE));
}

static void load(Editor *e, gboolean fresh, const char *document, struct desk_file_identity identity) {
    if (!may_replace(e)) return;
    g_autofree char *path = NULL;
    g_autofree char *text = NULL;
    TextFormat format = {0};
    if (fresh) {
#ifdef __SRVROS__
        srv_document_reset(e->state);
#endif
        text = g_strdup("");
    } else {
        g_autofree struct srv_document_selection *selection = NULL;
        path = document ? g_strdup(document) : choose_document(e->window, e->path, FALSE, &selection);
#ifdef __SRVROS__
        if (selection) identity = selection->snapshots[0].identity;
#endif
        if (!path) return;
        g_autoptr(GError) error = NULL;
        text = document_read_selected(path, &format, &error, identity, e->state);
        if (!text) {
            prompt(e, "Cannot open", error->message, "_Close", FALSE);
            return;
        }
    }
    g_free(e->path);
    e->path = g_steal_pointer(&path);
    g_free(e->saved);
    e->saved = g_steal_pointer(&text);
    e->format = format;
    gtk_text_buffer_set_text(e->buffer, e->saved, -1);
    gtk_text_buffer_set_modified(e->buffer, FALSE);
    g_queue_clear_full(&e->undo, free_revision);
    g_queue_clear_full(&e->redo, free_revision);
    GtkTextIter first;
    gtk_text_buffer_get_start_iter(e->buffer, &first);
    gtk_text_buffer_place_cursor(e->buffer, &first);
    title(e);
    position(e);
}

static void find(Editor *e, gboolean ask) {
    if (ask || !e->query) {
        GtkDialog *dialog = editor_dialog(e->window, "Find", "_Find");
        GtkWidget *input = gtk_entry_new();
        if (e->query) gtk_entry_set_text(GTK_ENTRY(input), e->query);
        gtk_entry_set_placeholder_text(GTK_ENTRY(input), "Find text");
        gtk_entry_set_activates_default(GTK_ENTRY(input), TRUE);
        gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(dialog)), input, FALSE, FALSE, 0);
        gtk_widget_show_all(GTK_WIDGET(dialog));
        gtk_widget_grab_focus(input);
        gboolean ok = gtk_dialog_run(dialog) == GTK_RESPONSE_ACCEPT;
        if (ok) {
            g_free(e->query);
            e->query = g_strdup(gtk_entry_get_text(GTK_ENTRY(input)));
        }
        gtk_widget_destroy(GTK_WIDGET(dialog));
        if (!ok) return;
    }
    if (!*e->query) return;
    GtkTextIter start = cursor(e), first, a, b;
    gtk_text_buffer_get_start_iter(e->buffer, &first);
    if (gtk_text_iter_forward_search(&start, e->query, GTK_TEXT_SEARCH_CASE_INSENSITIVE, &a, &b, NULL) ||
        gtk_text_iter_forward_search(&first, e->query, GTK_TEXT_SEARCH_CASE_INSENSITIVE, &a, &b, NULL)) {
        gtk_text_buffer_select_range(e->buffer, &b, &a);
        gtk_text_view_scroll_to_iter(e->view, &a, 0.1, FALSE, 0, 0);
    } else gtk_label_set_text(e->status, "No matches");
}

static gboolean closing(GtkWidget *window, GdkEvent *event, Editor *e) {
    (void)window;
    (void)event;
    if (e->busy) return TRUE;
    e->busy = TRUE;
    gboolean stop = !may_replace(e);
    e->busy = FALSE;
    return stop;
}

typedef enum { NEW, OPEN, SAVE, SAVE_AS, QUIT, UNDO, REDO, CUT, COPY, PASTE, ALL, FIND, NEXT, FULLSCREEN } Action;
typedef struct { const char *label, *shortcut; Action id; } Item;

static void activate(GtkMenuItem *item, Editor *e) {
    if (e->busy) return;
    Action action = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(item), "action"));
    if (action == QUIT) {
        gtk_window_close(e->window);
        return;
    }
    e->busy = TRUE;
    switch (action) {
        case NEW: case OPEN: load(e, action == NEW, NULL, (struct desk_file_identity){0}); break;
        case SAVE: case SAVE_AS: save(e, action == SAVE_AS); break;
        case FIND: case NEXT: find(e, action == FIND); break;
        case CUT: g_signal_emit_by_name(e->view, "cut-clipboard"); break;
        case COPY: g_signal_emit_by_name(e->view, "copy-clipboard"); break;
        case PASTE: g_signal_emit_by_name(e->view, "paste-clipboard"); break;
        case ALL: g_signal_emit_by_name(e->view, "select-all", TRUE); break;
        case UNDO: restore(e, &e->undo, &e->redo); break;
        case REDO: restore(e, &e->redo, &e->undo); break;
        case FULLSCREEN:
            if (gdk_window_get_state(gtk_widget_get_window(GTK_WIDGET(e->window))) & GDK_WINDOW_STATE_FULLSCREEN)
                gtk_window_unfullscreen(e->window);
            else gtk_window_fullscreen(e->window);
            break;
        case QUIT: break;
    }
    e->busy = FALSE;
    gtk_widget_grab_focus(GTK_WIDGET(e->view));
}

static void menu(Editor *e, GtkWidget *bar, GtkAccelGroup *keys, const char *name, const Item *items) {
    GtkWidget *button = gtk_menu_item_new_with_mnemonic(name);
    GtkWidget *popup = gtk_menu_new();
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(button), popup);
    gtk_menu_shell_append(GTK_MENU_SHELL(bar), button);
    for (; items->label; items++) {
        GtkWidget *item = gtk_menu_item_new_with_mnemonic(items->label);
        guint key;
        GdkModifierType mods;
        gtk_accelerator_parse(items->shortcut, &key, &mods);
        gtk_widget_add_accelerator(item, "activate", keys, key, mods, GTK_ACCEL_VISIBLE);
        g_object_set_data(G_OBJECT(item), "action", GINT_TO_POINTER(items->id));
        g_signal_connect(item, "activate", G_CALLBACK(activate), e);
        gtk_menu_shell_append(GTK_MENU_SHELL(popup), item);
    }
}

#ifdef SRVROS_GTK_BUNDLE
static gboolean resized_text(gint fd, GIOCondition events, gpointer data) {
    int size = editor_text_size(fd);
    if (size < 0) return G_SOURCE_REMOVE;
    if (size) g_object_set(gtk_settings_get_default(), "gtk-font-name",
                           size == 20 ? "DejaVu Sans 15" : "DejaVu Sans 12", NULL);
    return G_SOURCE_CONTINUE;
}

static gboolean dropped(gint fd, GIOCondition events, gpointer data) {
    Editor *e = data;
    int ready = editor_drop_read(&e->drop, fd);
    if (ready < 0) return G_SOURCE_REMOVE;
    if (ready && !e->busy && !gtk_grab_get_current()) {
        e->busy = TRUE;
        load(e, FALSE, e->drop.document.path, e->drop.document.identity);
        e->busy = FALSE;
    }
    return G_SOURCE_CONTINUE;
}
#endif

int main(int argc, char **argv) {
    if (!start_gtk(&argc, &argv)) return 1;
    /* The bridge positions popups by their visible extents. */
    GtkCssProvider *style = gtk_css_provider_new();
    gtk_css_provider_load_from_data(style,
        "window.popup decoration { margin: 0; padding: 0; box-shadow: none; border: none; }"
        "menu { border: 1px solid #a4adb7; }"
        "textview { font-family: 'DejaVu Sans Mono'; }", -1, NULL);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(style),
                                              GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(style);
    Editor e = {0};
#ifdef __SRVROS__
    struct srv_document_state state = {0};
    e.state = &state;
#endif
    e.window = GTK_WINDOW(gtk_window_new(GTK_WINDOW_TOPLEVEL));
    gtk_window_set_decorated(e.window, FALSE);
    gtk_window_set_default_size(e.window, 480, 320);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(e.window), box);
    GtkWidget *bar = gtk_menu_bar_new();
    gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);
    GtkAccelGroup *keys = gtk_accel_group_new();
    gtk_window_add_accel_group(e.window, keys);
    menu(&e, bar, keys, "_File", (Item[]){
        {"_New", "<Control>n", NEW}, {"_Open…", "<Control>o", OPEN},
        {"_Save", "<Control>s", SAVE}, {"Save _As…", "<Control><Shift>s", SAVE_AS},
        {"_Quit", "<Control>q", QUIT}, {0}});
    menu(&e, bar, keys, "_Edit", (Item[]){
        {"_Undo", "<Control>z", UNDO}, {"_Redo", "<Control><Shift>z", REDO},
        {"Cu_t", "<Control>x", CUT}, {"_Copy", "<Control>c", COPY},
        {"_Paste", "<Control>v", PASTE}, {"Select _All", "<Control>a", ALL}, {0}});
    menu(&e, bar, keys, "_Search", (Item[]){
        {"_Find…", "<Control>f", FIND}, {"Find _Next", "F3", NEXT}, {0}});
    menu(&e, bar, keys, "_View", (Item[]){{"_Full Screen", "F11", FULLSCREEN}, {0}});
    g_object_unref(keys);
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
    e.view = GTK_TEXT_VIEW(gtk_text_view_new());
    gtk_container_add(GTK_CONTAINER(scroll), GTK_WIDGET(e.view));
    gtk_text_view_set_monospace(e.view, TRUE);
    gtk_text_view_set_wrap_mode(e.view, GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_left_margin(e.view, 14);
    gtk_text_view_set_right_margin(e.view, 14);
    gtk_text_view_set_top_margin(e.view, 12);
    gtk_text_view_set_bottom_margin(e.view, 12);
    e.buffer = gtk_text_view_get_buffer(e.view);
#ifdef SRVROS_GTK_BUNDLE
    g_signal_connect(e.view, "drag-begin", G_CALLBACK(begin_drag), &e);
    g_signal_connect(e.view, "drag-data-delete", G_CALLBACK(drag_delete), NULL);
#endif
    e.status = GTK_LABEL(gtk_label_new(NULL));
    gtk_widget_set_margin_end(GTK_WIDGET(e.status), 12);
    gtk_widget_set_margin_top(GTK_WIDGET(e.status), 5);
    gtk_widget_set_margin_bottom(GTK_WIDGET(e.status), 5);
    gtk_label_set_xalign(e.status, 1);
    gtk_box_pack_start(GTK_BOX(box), GTK_WIDGET(e.status), FALSE, FALSE, 0);
    e.saved = g_strdup("");
    title(&e);
    position(&e);
    g_signal_connect_swapped(e.buffer, "notify::cursor-position", G_CALLBACK(position), &e);
    g_signal_connect_swapped(e.buffer, "modified-changed", G_CALLBACK(title), &e);
    g_signal_connect_swapped(e.buffer, "begin-user-action", G_CALLBACK(begin_edit), &e);
    g_signal_connect(e.window, "delete-event", G_CALLBACK(closing), &e);
    g_signal_connect(e.window, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    gtk_widget_show_all(GTK_WIDGET(e.window));
    gtk_widget_grab_focus(GTK_WIDGET(e.view));
    if (argc == 2) {
        e.busy = TRUE;
        struct desk_file_identity identity;
        if (desk_identity_parse(g_getenv(DESK_DOCUMENT_ID_ENV), &identity)) return 1;
        load(&e, FALSE, argv[1], identity);
        e.busy = FALSE;
    }
#ifdef SRVROS_GTK_BUNDLE
    int sizes = editor_channel_fd(EDITOR_SIZE_ENV);
    if (sizes >= 0) g_unix_fd_add(sizes, G_IO_IN | G_IO_HUP | G_IO_ERR, resized_text, NULL);
    int fd = editor_drop_fd();
    if (fd >= 0) g_unix_fd_add(fd, G_IO_IN | G_IO_HUP | G_IO_ERR, dropped, &e);
#endif
    gtk_main();
#ifdef __SRVROS__
    srv_document_reset(e.state);
#endif
    g_queue_clear_full(&e.undo, free_revision);
    g_queue_clear_full(&e.redo, free_revision);
    g_free(e.saved);
    g_free(e.path);
    g_free(e.query);
    return 0;
}
