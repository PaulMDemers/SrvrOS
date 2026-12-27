#pragma once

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
                  srv_bundle_resource_path(path, sizeof(path), "DejaVuSansMono.ttf") &&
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

static gboolean start_gtk(int *argc, char ***argv) {
    if (!g_getenv("WAYLAND_SOCKET")) return FALSE;
#ifdef SRVROS_GTK_BUNDLE
    if (!setup_bundle()) return FALSE;
#endif
    gdk_set_allowed_backends("wayland");
    if (!gtk_init_check(argc, argv) || !GDK_IS_WAYLAND_DISPLAY(gdk_display_get_default())) return FALSE;
#ifdef SRVROS_GTK_BUNDLE
    g_object_set(gtk_settings_get_default(), "gtk-font-name", "DejaVu Sans 12", NULL);
    fprintf(stderr, "gtk: Wayland display ready GTK %u.%u.%u\n",
            gtk_get_major_version(), gtk_get_minor_version(), gtk_get_micro_version());
#endif
    return TRUE;
}
