/* Pango owns itemization, shaping and line breaking for this renderer. */
#include "text.h"

#include <pango/pangocairo.h>
#include <pango/pangofc-fontmap.h>
#include <srvros/app_bundle.h>
#include <stdio.h>

static PangoFontMap *fonts;
static PangoLayout *layout;

static int add_font(FcConfig *config, const char *name) {
    char path[SRV_BUNDLE_PATH];
    return srv_bundle_resource_path(path, sizeof(path), name) &&
           FcConfigAppFontAddFile(config, (const FcChar8 *)path);
}

void text_finish(void) {
    g_clear_object(&layout);
    g_clear_object(&fonts);
}

static void set_line(const char *family, int px, const char *text) {
    PangoFontDescription *desc = pango_font_description_new();
    pango_font_description_set_family(desc, family);
    pango_font_description_set_absolute_size(desc, px * PANGO_SCALE);
    pango_layout_set_font_description(layout, desc);
    pango_font_description_free(desc);
    pango_layout_set_text(layout, text, -1);
}

/* Require both embedding directions in the same paragraph. */
static int mixed_line(void) {
    PangoLayoutLine *line = pango_layout_get_line_readonly(layout, 0);
    if (!line) return 0;
    int directions = 0;
    for (GSList *it = line->runs; it; it = it->next) {
        PangoLayoutRun *run = it->data;
        directions |= 1 << (run->item->analysis.level & 1);
    }
    return directions == 3;
}

int text_init(void) {
    /* Install a private set before Pango starts its Fontconfig worker. */
    FcConfig *config = FcConfigCreate();
    if (!config) return 0;
    int ok = add_font(config, "DejaVuSans.ttf") && add_font(config, "DejaVuSansMono.ttf") &&
             FcConfigSetCurrent(config);
    if (ok) fonts = pango_cairo_font_map_new_for_font_type(CAIRO_FONT_TYPE_FT);
    if (fonts) pango_fc_font_map_set_config(PANGO_FC_FONT_MAP(fonts), config);
    FcConfigDestroy(config);
    if (!fonts) return 0;

    PangoContext *context = pango_font_map_create_context(fonts);
    layout = pango_layout_new(context);
    g_object_unref(context);
    set_line("DejaVu Sans", 18, "Alpine Lake — سلام");
    if (!mixed_line() || pango_layout_get_unknown_glyphs_count(layout)) goto fail;
    /* Pango indexes UTF-8 by byte. RTL character rectangles extend left. */
    PangoRectangle latin, arabic;
    pango_layout_index_to_pos(layout, 0, &latin);
    pango_layout_index_to_pos(layout, sizeof("Alpine Lake — ") - 1, &arabic);
    if (latin.width <= 0 || arabic.width >= 0 || arabic.x <= latin.x) goto fail;
    pango_layout_set_width(layout, 85 * PANGO_SCALE);
    pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
    if (pango_layout_get_line_count(layout) < 2) goto fail;
    pango_layout_set_width(layout, -1);
    if (pango_layout_get_line_count(layout) != 1) goto fail;
    fprintf(stderr, "wldemo: Pango %s mixed directions and wrapping passed\n", pango_version_string());
    return 1;

fail:
    text_finish();
    return 0;
}

static int draw_line(cairo_t *cr, const char *family, int px, const char *text, int x,
                     int baseline, int available, uint32_t ink, int mixed) {
    set_line(family, px, text);
    int width;
    pango_layout_get_pixel_size(layout, &width, NULL);
    if (width > available && available > 0)
        set_line(family, MAX(6, px * available / width), text);
    if (pango_layout_get_unknown_glyphs_count(layout) || (mixed && !mixed_line())) return 0;
    cairo_set_source_rgb(cr, (ink >> 16) / 255., ((ink >> 8) & 255) / 255., (ink & 255) / 255.);
    cairo_move_to(cr, x, baseline - (double)pango_layout_get_baseline(layout) / PANGO_SCALE);
    pango_cairo_show_layout(cr, layout);
    return cairo_status(cr) == CAIRO_STATUS_SUCCESS;
}

int text_draw(uint8_t *pixels, int width, int height, int stride, int night, const char *title) {
    cairo_surface_t *surface = cairo_image_surface_create_for_data(
        pixels, CAIRO_FORMAT_RGB24, width, height, stride);
    cairo_t *cr = cairo_create(surface);
    pango_cairo_update_layout(cr, layout);
    int scale = MAX(50, MIN(width * 100 / 480, height * 100 / 320));
    int x = 24 * scale / 100, available = width - 2 * x;
    uint32_t ink = night ? 0xe7ffff : 0x12203d;
    int ok = draw_line(cr, "DejaVu Sans Mono", 12 * scale / 100,
                       night ? "N I G H T F A L L" : "D A Y L I G H T",
                       x, 29 * scale / 100, available, night ? 0x99dedc : 0x134960, 0) &&
             draw_line(cr, "DejaVu Sans", 32 * scale / 100, title,
                       x - 2, 66 * scale / 100, available, ink, 0) &&
             draw_line(cr, "DejaVu Sans", 18 * scale / 100,
                       night ? "Good evening  ·  مساء الخير" : "Good morning  ·  صباح الخير",
                       x, 91 * scale / 100, available, ink, 1);
    cairo_surface_flush(surface);
    ok = ok && !cairo_surface_status(surface);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    return ok;
}
