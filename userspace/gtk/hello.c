/* GTK 3 raster client for the private Wayland bridge. */
#include <gtk/gtk.h>
#include <gdk/gdkwayland.h>

#ifdef SRVROS_GTK_BUNDLE
#include <fontconfig/fontconfig.h>
#include <srvros/app_bundle.h>
#include <stdio.h>

/* Supply the font set before GDK asks Pango for a default font map. */
static gboolean setup_bundle(void) {
    char path[SRV_BUNDLE_PATH];
    FcConfig *fonts = FcConfigCreate();
    if (!fonts) return FALSE;
    gboolean ok = srv_bundle_resource_path(path, sizeof(path), "DejaVuSans.ttf") &&
                  FcConfigAppFontAddFile(fonts, (const FcChar8 *)path) &&
                  FcConfigSetCurrent(fonts);
    FcConfigDestroy(fonts);
    return ok && srv_bundle_resource_path(path, sizeof(path), "schemas") &&
           g_setenv("GSETTINGS_SCHEMA_DIR", path, TRUE) &&
           g_setenv("GDK_GL", "disable", TRUE) &&
           g_setenv("GSETTINGS_BACKEND", "memory", TRUE) &&
           g_setenv("GTK_IM_MODULE", "gtk-im-context-simple", TRUE) &&
           g_setenv("GTK_THEME", "Adwaita", TRUE);
}
#endif

static void greet(GtkWidget *widget, gpointer data) {
    GtkEntry *entry = GTK_ENTRY(data);
    GtkWidget *window = gtk_widget_get_toplevel(widget);
    const char *name = gtk_entry_get_text(entry);
    char *text = g_strdup_printf("Hello, %s", *name ? name : "SrvrOS");
    gtk_label_set_text(g_object_get_data(G_OBJECT(window), "heading"), text);
    gtk_window_set_title(GTK_WINDOW(window), text);
    g_free(text);
}

int main(int argc, char **argv) {
    if (!g_getenv("WAYLAND_SOCKET")) return 1;
#ifdef SRVROS_GTK_BUNDLE
    if (!setup_bundle()) return 1;
#endif
    gdk_set_allowed_backends("wayland");
    if (!gtk_init_check(&argc, &argv) || !GDK_IS_WAYLAND_DISPLAY(gdk_display_get_default())) return 1;
#ifdef SRVROS_GTK_BUNDLE
    g_object_set(gtk_settings_get_default(), "gtk-font-name", "DejaVu Sans 12", NULL);
    fprintf(stderr, "gtk: Wayland display ready GTK %u.%u.%u\n",
            gtk_get_major_version(), gtk_get_minor_version(), gtk_get_micro_version());
#endif
    GtkWidget *window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_decorated(GTK_WINDOW(window), FALSE);
    gtk_window_set_title(GTK_WINDOW(window), "Hello GTK");
    gtk_window_set_default_size(GTK_WINDOW(window), 480, 320);
    GtkWidget *form = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_valign(form, GTK_ALIGN_CENTER);
    gtk_container_set_border_width(GTK_CONTAINER(form), 40);
    gtk_container_add(GTK_CONTAINER(window), form);
    GtkWidget *label = gtk_label_new("Hello, SrvrOS");
    PangoAttrList *style = pango_attr_list_new();
    pango_attr_list_insert(style, pango_attr_scale_new(1.6));
    pango_attr_list_insert(style, pango_attr_weight_new(PANGO_WEIGHT_BOLD));
    gtk_label_set_attributes(GTK_LABEL(label), style);
    pango_attr_list_unref(style);
    gtk_widget_set_size_request(label, -1, 48);
    gtk_widget_set_halign(label, GTK_ALIGN_START);
    g_object_set_data(G_OBJECT(window), "heading", label);
    GtkWidget *entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(entry), "Enter a name");
    gtk_entry_set_max_length(GTK_ENTRY(entry), 24);
    gtk_widget_set_size_request(entry, -1, 40);
    GtkWidget *button = gtk_button_new_with_label("Say hello");
    gtk_widget_set_size_request(button, -1, 46);
    gtk_style_context_add_class(gtk_widget_get_style_context(button), GTK_STYLE_CLASS_SUGGESTED_ACTION);
    gtk_container_add(GTK_CONTAINER(form), label);
    gtk_container_add(GTK_CONTAINER(form), entry);
    gtk_container_add(GTK_CONTAINER(form), button);
    g_signal_connect(entry, "activate", G_CALLBACK(greet), entry);
    g_signal_connect(button, "clicked", G_CALLBACK(greet), entry);
    g_signal_connect(window, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    gtk_widget_show_all(window);
    gtk_widget_grab_focus(entry);
    gtk_main();
    return 0;
}
