#include "dialogs.h"
#include <string.h>

/* The desktop supplies the frame and a 420x240 modal client area. */
GtkDialog *editor_dialog(GtkWindow *parent, const char *title, const char *action) {
    GtkWidget *widget = gtk_dialog_new_with_buttons(title, parent, GTK_DIALOG_MODAL,
        "_Cancel", GTK_RESPONSE_CANCEL, action, GTK_RESPONSE_ACCEPT, NULL);
    gtk_window_set_decorated(GTK_WINDOW(widget), FALSE);
    gtk_window_set_default_size(GTK_WINDOW(widget), 420, 240);
    GtkDialog *dialog = GTK_DIALOG(widget);
    GtkWidget *box = gtk_dialog_get_content_area(dialog);
    gtk_container_set_border_width(GTK_CONTAINER(box), 10);
    gtk_box_set_spacing(GTK_BOX(box), 6);
    gtk_dialog_set_default_response(dialog, GTK_RESPONSE_ACCEPT);
    return dialog;
}

#ifdef __SRVROS__
#include <srvros/document_selection.h>
char *choose_document(GtkWindow *parent, const char *current, gboolean save,
                      struct srv_document_selection **selection) {
    GtkFileChooserNative *dialog = gtk_file_chooser_native_new(save ? "Save As" : "Open", parent,
        save ? GTK_FILE_CHOOSER_ACTION_SAVE : GTK_FILE_CHOOSER_ACTION_OPEN, NULL, NULL);
    GtkFileChooser *chooser = GTK_FILE_CHOOSER(dialog);
    g_autofree char *folder = current ? g_path_get_dirname(current) : g_strdup("/fat/tmp");
    gtk_file_chooser_set_current_folder(chooser, folder);
    if (save && current) {
        g_autofree char *name = g_path_get_basename(current);
        gtk_file_chooser_set_current_name(chooser, name);
    }
    int response = gtk_native_dialog_run(GTK_NATIVE_DIALOG(dialog));
    char *path = response == GTK_RESPONSE_ACCEPT ? gtk_file_chooser_get_filename(chooser) : NULL;
    *selection = g_object_steal_data(G_OBJECT(chooser), SRV_DOCUMENT_SELECTION_KEY);
    if (path && !srv_document_matches(*selection, save ? SRV_DOCUMENT_SAVE_AS : SRV_DOCUMENT_OPEN, 0, path)) {
        g_clear_pointer(&path, g_free);
        g_clear_pointer(selection, g_free);
    }
    g_object_unref(dialog);
    return path;
}
#else
#include "../wayland/document_picker.h"

typedef struct {
    GtkDialog *dialog;
    GtkEntry *name;
    GtkLabel *folder;
    GtkListStore *files;
    GtkTreeView *tree;
    char *dir;
} Picker;

enum { NAME, DISPLAY, COLUMNS };

typedef struct {
    const char *folder;
    GtkListStore *files;
} Entries;

static void append_entry(void *data, const char *name) {
    Entries *items = data;
    if (!g_utf8_validate(name, -1, NULL)) return;
    g_autofree char *path = g_build_filename(items->folder, name, NULL);
    gboolean folder = g_file_test(path, G_FILE_TEST_IS_DIR);
    g_autofree char *display = folder ? g_strconcat(name, "/", NULL) : g_strdup(name);
    gtk_list_store_insert_with_values(items->files, NULL, -1, NAME, name, DISPLAY, display, -1);
}

static void browse(Picker *p, const char *dir) {
    Entries items = {dir, gtk_list_store_new(COLUMNS, G_TYPE_STRING, G_TYPE_STRING)};
    int error = picker_list(dir, &items, append_entry);
    if (error) {
        gtk_label_set_text(p->folder, g_strerror(error));
        g_object_unref(items.files);
        return;
    }
    g_free(p->dir);
    p->dir = g_strdup(dir);
    gtk_label_set_text(p->folder, dir);
    gtk_tree_sortable_set_sort_column_id(GTK_TREE_SORTABLE(items.files), NAME, GTK_SORT_ASCENDING);
    gtk_tree_view_set_model(p->tree, GTK_TREE_MODEL(items.files));
    g_object_unref(p->files);
    p->files = items.files;
    gtk_entry_set_text(p->name, "");
}

static void up(GtkButton *button, Picker *p) {
    (void)button;
    if (!p->dir || !strcmp(p->dir, PICKER_ROOT)) return;
    g_autofree char *parent = g_path_get_dirname(p->dir);
    browse(p, parent);
}

static void selected(GtkTreeSelection *selection, Picker *p) {
    GtkTreeModel *model;
    GtkTreeIter iter;
    if (!gtk_tree_selection_get_selected(selection, &model, &iter)) return;
    g_autofree char *name = NULL;
    gtk_tree_model_get(model, &iter, NAME, &name, -1);
    gtk_entry_set_text(p->name, name);
}

static void activated(GtkTreeView *tree, GtkTreePath *path, GtkTreeViewColumn *column, Picker *p) {
    (void)tree;
    (void)column;
    GtkTreeIter iter;
    if (!gtk_tree_model_get_iter(GTK_TREE_MODEL(p->files), &iter, path)) return;
    g_autofree char *name = NULL;
    gtk_tree_model_get(GTK_TREE_MODEL(p->files), &iter, NAME, &name, -1);
    gtk_entry_set_text(p->name, name);
    gtk_dialog_response(p->dialog, GTK_RESPONSE_ACCEPT);
}

char *choose_document(GtkWindow *parent, const char *current, gboolean save,
                      struct srv_document_selection **selection) {
    *selection = NULL;
    Picker p = {0};
    p.dialog = editor_dialog(parent, save ? "Save As" : "Open", save ? "_Save" : "_Open");
    GtkBox *box = GTK_BOX(gtk_dialog_get_content_area(p.dialog));
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *back = gtk_button_new_with_mnemonic("_Up");
    g_signal_connect(back, "clicked", G_CALLBACK(up), &p);
    p.folder = GTK_LABEL(gtk_label_new(NULL));
    gtk_label_set_ellipsize(p.folder, PANGO_ELLIPSIZE_START);
    gtk_label_set_xalign(p.folder, 0);
    gtk_box_pack_start(GTK_BOX(row), back, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(row), GTK_WIDGET(p.folder), TRUE, TRUE, 0);
    gtk_box_pack_start(box, row, FALSE, FALSE, 0);

    p.files = gtk_list_store_new(COLUMNS, G_TYPE_STRING, G_TYPE_STRING);
    GtkWidget *tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(p.files));
    p.tree = GTK_TREE_VIEW(tree);
    gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(tree), FALSE);
    gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(tree), -1, "Name",
                                                gtk_cell_renderer_text_new(), "text", DISPLAY, NULL);
    g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(tree)), "changed", G_CALLBACK(selected), &p);
    g_signal_connect(tree, "row-activated", G_CALLBACK(activated), &p);
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_container_add(GTK_CONTAINER(scroll), tree);
    gtk_box_pack_start(box, scroll, TRUE, TRUE, 0);
    p.name = GTK_ENTRY(gtk_entry_new());
    gtk_entry_set_placeholder_text(p.name, "File name or /fat/path");
    gtk_entry_set_activates_default(p.name, TRUE);
    gtk_box_pack_start(box, GTK_WIDGET(p.name), FALSE, FALSE, 0);

    g_autofree char *start = current ? g_path_get_dirname(current) : g_canonicalize_filename(PICKER_START, NULL);
    browse(&p, start);
    if (!p.dir) browse(&p, PICKER_ROOT);
    if (save && current) {
        g_autofree char *base = g_path_get_basename(current);
        gtk_entry_set_text(p.name, base);
        gtk_editable_select_region(GTK_EDITABLE(p.name), 0, -1);
    }
    gtk_widget_show_all(GTK_WIDGET(p.dialog));
    gtk_widget_grab_focus(GTK_WIDGET(p.name));
    char *chosen = NULL;
    while (gtk_dialog_run(p.dialog) == GTK_RESPONSE_ACCEPT) {
        const char *input = gtk_entry_get_text(p.name);
        if (!*input) continue;
        g_autofree char *path = g_canonicalize_filename(input, p.dir ? p.dir : PICKER_ROOT);
        if (!picker_location(path)) {
            gtk_label_set_text(p.folder, "Choose a location on /fat.");
        } else if (g_file_test(path, G_FILE_TEST_IS_DIR)) {
            browse(&p, path);
        } else {
            chosen = g_steal_pointer(&path);
            break;
        }
    }
    gtk_widget_destroy(GTK_WIDGET(p.dialog));
    g_object_unref(p.files);
    g_free(p.dir);
    return chosen;
}
#endif
