/* Two independent toolkit processes exchange a single desktop selection. */
#ifdef SRVROS_GTK_BUNDLE
#include "../userspace/gtk/platform.h"
#else
#include <gtk/gtk.h>
#endif
#include <stdio.h>

static GtkWidget *entry;
static const GtkTargetEntry targets[] = {
    {"text/plain;charset=utf-8", 0, 0}, {"text/html", 0, 1},
    {"text/uri-list", 0, 2}, {"image/png", 0, 3}
};
static const char *values[] = {"café", "<b>café</b>", "file:///fat/a%20b\r\n"};

static void provide(GtkClipboard *board, GtkSelectionData *data, guint index, gpointer opaque) {
    if (index == 3) {
        GdkPixbuf *image = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, 2, 2);
        gdk_pixbuf_fill(image, 0x233445ff);
        g_assert(gtk_selection_data_set_pixbuf(data, image));
        g_object_unref(image);
    } else {
        gtk_selection_data_set(data, gtk_selection_data_get_target(data), 8,
                               (const guchar *)values[index], strlen(values[index]));
    }
}
static gboolean exchange(gpointer mode) {
#ifndef SRVROS_GTK_BUNDLE
    g_assert_cmpstr(gtk_entry_get_text(GTK_ENTRY(entry)), ==, "é");
#endif
    GtkClipboard *board = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
    if (!strcmp(mode, "copy")) {
        g_assert(gtk_clipboard_set_with_data(board, targets, G_N_ELEMENTS(targets), provide, NULL, NULL));
    } else {
        for (unsigned i=0; i<G_N_ELEMENTS(values); ++i) {
            GtkSelectionData *data = gtk_clipboard_wait_for_contents(board, gdk_atom_intern_static_string(targets[i].target));
            g_assert(data);
            g_assert_cmpmem(gtk_selection_data_get_data(data), gtk_selection_data_get_length(data), values[i], strlen(values[i]));
            gtk_selection_data_free(data);
        }
        GdkPixbuf *image = gtk_clipboard_wait_for_image(board);
        g_assert(image && gdk_pixbuf_get_width(image)==2 && gdk_pixbuf_get_height(image)==2);
        g_assert_cmpmem(gdk_pixbuf_get_pixels(image), 3, "\x23\x34\x45", 3);
        const guchar *last = gdk_pixbuf_get_pixels(image) + gdk_pixbuf_get_rowstride(image)
                           + gdk_pixbuf_get_n_channels(image);
        if (!memcmp(last, "\xab\xcd\xef", 3))
            fprintf(stderr, "GTK decoded Qt PNG\n");
        else
            g_assert_cmpmem(last, 3, "\x23\x34\x45", 3);
        g_object_unref(image);
        fprintf(stderr, "GTK received all formats\n");
#ifndef SRVROS_GTK_BUNDLE
        gtk_main_quit();
#endif
    }
    return G_SOURCE_REMOVE;
}
#ifdef SRVROS_GTK_BUNDLE
static void changed(GtkEntry *field, gpointer unused) {
    const char *str = gtk_entry_get_text(field);
    if (!*str) return;
    if (!strcmp(str, "c")) g_idle_add(exchange, "copy");
    if (!strcmp(str, "p")) g_idle_add(exchange, "paste");
    gtk_entry_set_text(field, "");
}
#else
static gboolean finish(gpointer unused) { gtk_main_quit(); return G_SOURCE_REMOVE; }
#endif

int main(int argc, char **argv) {
#ifdef SRVROS_GTK_BUNDLE
    if (!start_gtk(&argc, &argv)) return 1;
#else
    gtk_init(&argc, &argv);
#endif
    GtkWidget *top = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_decorated(GTK_WINDOW(top), FALSE);
    gtk_window_set_default_size(GTK_WINDOW(top), 320, 200);
    gtk_window_set_title(GTK_WINDOW(top), "GTK clipboard");
    entry = gtk_entry_new();
    gtk_container_add(GTK_CONTAINER(top), entry);
    gtk_widget_show_all(top);
    gtk_widget_grab_focus(entry);
#ifdef SRVROS_GTK_BUNDLE
    g_signal_connect(entry, "changed", G_CALLBACK(changed), NULL);
    g_signal_connect(top, "destroy", G_CALLBACK(gtk_main_quit), NULL);
#else
    g_timeout_add(650, exchange, argv[1]);
    g_timeout_add(1500, finish, NULL);
#endif
    gtk_main();
    return 0;
}
