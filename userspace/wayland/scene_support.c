/* Optional GTK prerequisites for the standalone Alpine Lake client. */
#include "scene_support.h"
#include <atk/atk.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    AtkObject parent;
    int width, height;
    gboolean focused;
} LakeImage;

typedef struct { AtkObjectClass parent; } LakeImageClass;
static LakeImage *scene;

static void image_size(AtkImage *image, gint *width, gint *height) {
    LakeImage *lake = (LakeImage *)image;
    if (width) *width = lake->width;
    if (height) *height = lake->height;
}

static const gchar *image_description(AtkImage *image) {
    return atk_object_get_description(ATK_OBJECT(image));
}

static void image_interface(AtkImageIface *iface) {
    iface->get_image_size = image_size;
    iface->get_image_description = image_description;
}

G_DEFINE_TYPE_WITH_CODE(LakeImage, lake_image, ATK_TYPE_OBJECT,
                        G_IMPLEMENT_INTERFACE(ATK_TYPE_IMAGE, image_interface))

static AtkStateSet *image_states(AtkObject *object) {
    AtkStateSet *states = atk_state_set_new();
    atk_state_set_add_state(states, ATK_STATE_FOCUSABLE);
    if (((LakeImage *)object)->focused) atk_state_set_add_state(states, ATK_STATE_FOCUSED);
    return states;
}

static void lake_image_class_init(LakeImageClass *klass) {
    ATK_OBJECT_CLASS(klass)->ref_state_set = image_states;
}

static void lake_image_init(LakeImage *lake) {
    atk_object_set_role(ATK_OBJECT(lake), ATK_ROLE_IMAGE);
}

/* Observe through the public ATK interfaces. Do not log user text. */
static void changed(AtkObject *object, GParamSpec *property, gpointer data) {
    (void)data;
    if (!strcmp(property->name, "accessible-name"))
        fprintf(stderr, "wldemo: ATK name length=%zu\n", strlen(atk_object_get_name(object)));
    else if (!strcmp(property->name, "accessible-description"))
        fprintf(stderr, "wldemo: ATK description=%s\n", atk_image_get_image_description(ATK_IMAGE(object)));
}

static void focus_changed(AtkObject *object, const char *state, gboolean set, gpointer data) {
    (void)data;
    AtkStateSet *states = atk_object_ref_state_set(object);
    if (!strcmp(state, "focused") && atk_state_set_contains_state(states, ATK_STATE_FOCUSED) == set)
        fprintf(stderr, "wldemo: ATK focused=%d\n", set);
    g_object_unref(states);
}

/* A 1x1 GIF with a two-entry palette and pixel index zero. Exercise the
 * static loader without installing an external module cache. */
static gboolean check_gif(void) {
    static const guint8 gif[] = {
        'G','I','F','8','9','a', 1,0,1,0, 0x80,0,0,
        0x23,0x34,0x45, 0,0,0,
        0x2c, 0,0,0,0, 1,0,1,0, 0, 2,2,0x44,1,0,0x3b
    };
    g_autoptr(GInputStream) stream = g_memory_input_stream_new_from_data(gif, sizeof(gif), NULL);
    g_autoptr(GdkPixbuf) image = gdk_pixbuf_new_from_stream(stream, NULL, NULL);
    return image && gdk_pixbuf_get_width(image)==1 && gdk_pixbuf_get_height(image)==1 &&
           !memcmp(gdk_pixbuf_read_pixels(image), gif+13, 3);
}

void scene_init(void) {
    fprintf(stderr, "wldemo: GIF pixel %s\n", check_gif() ? "verified" : "FAIL");
    scene = g_object_new(lake_image_get_type(), NULL);
    g_signal_connect(scene, "notify", G_CALLBACK(changed), NULL);
    g_signal_connect(scene, "state-change::focused", G_CALLBACK(focus_changed), NULL);
}

void scene_focus(int focused) {
    if (scene->focused == focused) return;
    scene->focused = focused;
    atk_object_notify_state_change(ATK_OBJECT(scene), ATK_STATE_FOCUSED, focused);
}

void scene_update(const char *title, int width, int height, int night) {
    AtkObject *object = ATK_OBJECT(scene);
    const char *description = night ? "Sailboat on a moonlit mountain lake" :
                                      "Sailboat on a sunlit mountain lake";
    if (g_strcmp0(atk_object_get_name(object), title)) atk_object_set_name(object, title);
    if (g_strcmp0(atk_object_get_description(object), description))
        atk_object_set_description(object, description);
    if (width != scene->width || height != scene->height) {
        scene->width = width;
        scene->height = height;
        g_signal_emit_by_name(object, "visible-data-changed");
        int w, h;
        atk_image_get_image_size(ATK_IMAGE(object), &w, &h);
        fprintf(stderr, "wldemo: ATK %s %dx%d\n", atk_role_get_name(atk_object_get_role(object)), w, h);
    }
}

void scene_finish(void) {
    g_clear_object(&scene);
}

/* Convert the client's padded little-endian XRGB8888 rows before wl_buffer.release.
 * The unused high byte is not an alpha channel. */
static GdkPixbuf *snapshot(const uint8_t *pixels, int width, int height, int stride) {
    GdkPixbuf *image = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, width, height);
    if (!image) return NULL;
    uint8_t *rgb = gdk_pixbuf_get_pixels(image);
    for (int y = 0; y < height; ++y) {
        const uint8_t *src = pixels + y * stride;
        uint8_t *dst = rgb + y * gdk_pixbuf_get_rowstride(image);
        for (int x = 0; x < width; ++x, src += 4, dst += 3) {
            dst[0] = src[2];
            dst[1] = src[1];
            dst[2] = src[0];
        }
    }
    return image;
}

static gboolean same_pixels(GdkPixbuf *a, GdkPixbuf *b) {
    int width = gdk_pixbuf_get_width(a), height = gdk_pixbuf_get_height(a);
    if (!b || gdk_pixbuf_get_width(b) != width || gdk_pixbuf_get_height(b) != height ||
        gdk_pixbuf_get_n_channels(b) != 3 || gdk_pixbuf_get_bits_per_sample(b) != 8) return FALSE;
    for (int y = 0; y < height; y++)
        if (memcmp(gdk_pixbuf_read_pixels(a) + y * gdk_pixbuf_get_rowstride(a),
                   gdk_pixbuf_read_pixels(b) + y * gdk_pixbuf_get_rowstride(b), width * 3)) return FALSE;
    return TRUE;
}

void scene_export(const uint8_t *pixels, int width, int height, int stride) {
    g_autoptr(GdkPixbuf) image = snapshot(pixels, width, height, stride);
    g_autoptr(GError) error = NULL;
    if (!image) {
        fprintf(stderr, "wldemo: no memory for snapshot\n");
        return;
    }
    for (int i = 1; i <= 99; ++i) {
        char path[64];
        snprintf(path, sizeof(path), "/fat/tmp/lake-%d.png", i);
        g_autoptr(GFile) file = g_file_new_for_path(path);
        g_autoptr(GFileOutputStream) out = g_file_create(file, G_FILE_CREATE_PRIVATE, NULL, &error);
        if (!out) {
            if (!g_error_matches(error, G_IO_ERROR, G_IO_ERROR_EXISTS)) break;
            g_clear_error(&error);
            continue;
        }
        if (!gdk_pixbuf_save_to_stream(image, G_OUTPUT_STREAM(out), "png", NULL, &error, NULL) ||
            !g_output_stream_close(G_OUTPUT_STREAM(out), NULL, &error)) {
            g_clear_object(&out);
            g_file_delete(file, NULL, NULL);
            break;
        }
        g_autoptr(GdkPixbuf) decoded = gdk_pixbuf_new_from_file(path, &error);
        if (!same_pixels(image, decoded)) {
            fprintf(stderr, "wldemo: PNG verification failed: %s\n",
                    error ? error->message : "pixel mismatch");
            return;
        }
        fprintf(stderr, "wldemo: GdkPixbuf %s verified %dx%d %s\n",
                gdk_pixbuf_version, width, height, path);
        return;
    }
    fprintf(stderr, "wldemo: PNG export failed: %s\n", error ? error->message : "no free filename");
}
