/* Software rendering into the client's padded XRGB8888 shm buffer. */
#include "cairo_scene.h"
#include <cairo-gobject.h>
#include <pixman.h>
#include <stdio.h>

static void color(cairo_t *cr, uint32_t rgb) {
    cairo_set_source_rgb(cr, (rgb >> 16) / 255., ((rgb >> 8) & 255) / 255., (rgb & 255) / 255.);
}

static void peak(cairo_t *cr, double x, double y, double span, uint32_t light, uint32_t shadow) {
    color(cr, light);
    cairo_move_to(cr, x - span, 246);
    cairo_line_to(cr, x, y);
    cairo_line_to(cr, x + span, 246);
    cairo_fill(cr);
    color(cr, shadow);
    cairo_move_to(cr, x, y);
    cairo_line_to(cr, x + span, 246);
    cairo_line_to(cr, x - span * .12, 246);
    cairo_line_to(cr, x + span * .08, y + (246 - y) * .3);
    cairo_fill(cr);
}

static void landscape(cairo_t *cr, int night, double sx, double sy) {
    cairo_scale(cr, sx, sy);
    color(cr, night ? 0x12203d : 0xf58d65);
    cairo_paint(cr);
    if (night) {
        color(cr, 0xaedddd);
        for (int i = 0; i < 45; i++) {
            int x = 8 + i * 139 % 463, y = 8 + i * i * 19 % 145;
            if (x > 245 || y > 98) cairo_rectangle(cr, x, y, 1.4, 1.4);
        }
        cairo_fill(cr);
    }
    /* Translucent halo, then a sun or a cut-out crescent. */
    cairo_save(cr);
    cairo_translate(cr, 338, 95);
    double scale = sx < sy ? sx : sy;
    cairo_scale(cr, scale / sx, scale / sy);
    cairo_set_source_rgba(cr, 1, 1, .85, .14);
    cairo_arc(cr, 0, 0, 54, 0, 6.283185307);
    cairo_fill(cr);
    color(cr, night ? 0xe7ffff : 0xfff4ba);
    cairo_arc(cr, 0, 0, 43, 0, 6.283185307);
    cairo_fill(cr);
    if (night) {
        color(cr, 0x12203d);
        cairo_arc(cr, 15, -9, 34, 0, 6.283185307);
        cairo_fill(cr);
    }
    cairo_restore(cr);
    uint32_t far = night ? 0x325277 : 0xffc570;
    uint32_t mid = night ? 0x23445f : 0x31718a;
    uint32_t near = night ? 0x0e2438 : 0x134960;
    color(cr, far);
    cairo_rectangle(cr, 0, 199, 480, 47);
    cairo_fill(cr);
    peak(cr, 220, 147, 133, far, mid);
    peak(cr, 104, 114, 158, mid, near);
    peak(cr, 418, 136, 141, mid, near);
    color(cr, near);
    cairo_move_to(cr, 0, 185);
    cairo_curve_to(cr, 160, 237, 285, 262, 480, 185);
    cairo_line_to(cr, 480, 246);
    cairo_line_to(cr, 0, 246);
    cairo_fill(cr);

    color(cr, night ? 0x164258 : 0x27879a);
    cairo_rectangle(cr, 0, 246, 480, 74);
    cairo_fill(cr);
    color(cr, night ? 0x99dedc : 0xffc570);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    for (int i = 0; i < 10; i++) {
        int r = 11 + i * 17 % 30;
        cairo_move_to(cr, 338 - r, 250 + i * 7);
        cairo_rel_line_to(cr, 2 * r, 0);
    }
    cairo_stroke(cr);

    /* A cream mainsail and vermilion jib above the waterline. */
    color(cr, 0xfff4d9);
    cairo_move_to(cr, 218, 205);
    cairo_line_to(cr, 218, 273);
    cairo_line_to(cr, 180, 273);
    cairo_fill(cr);
    color(cr, 0xff5438);
    cairo_move_to(cr, 222, 220);
    cairo_line_to(cr, 252, 273);
    cairo_line_to(cr, 222, 273);
    cairo_fill(cr);
    color(cr, 0x0c233b);
    cairo_move_to(cr, 174, 277);
    cairo_line_to(cr, 260, 277);
    cairo_line_to(cr, 248, 287);
    cairo_line_to(cr, 187, 287);
    cairo_fill(cr);
}

int cairo_scene(uint8_t *pixels, int width, int height, int stride, int night) {
    cairo_surface_t *surface = cairo_image_surface_create_for_data(
        pixels, CAIRO_FORMAT_RGB24, width, height, stride);
    /* Exercise the GTK boxed type's ownership of a native image surface. */
    GValue value = G_VALUE_INIT;
    g_value_init(&value, CAIRO_GOBJECT_TYPE_SURFACE);
    g_value_set_boxed(&value, surface);
    cairo_surface_destroy(surface);
    cairo_t *cr = cairo_create(g_value_get_boxed(&value));
    g_value_unset(&value);
    landscape(cr, night, width / 480., height / 320.);
    cairo_surface_flush(cairo_get_target(cr));
    int ok = cairo_status(cr) == CAIRO_STATUS_SUCCESS &&
             cairo_surface_status(cairo_get_target(cr)) == CAIRO_STATUS_SUCCESS;
    cairo_destroy(cr);
    static int reported;
    if (ok && !reported) {
        fprintf(stderr, "wldemo: Cairo %s Pixman %s boxed surface ready\n",
                cairo_version_string(), pixman_version_string());
        reported = 1;
    }
    return ok;
}

int cairo_line(uint8_t *pixels, int width, int height, int stride, FT_Face face,
               hb_buffer_t *run, int x, int baseline, int px, uint32_t ink) {
    unsigned count;
    hb_glyph_info_t *info = hb_buffer_get_glyph_infos(run, &count);
    hb_glyph_position_t *pos = hb_buffer_get_glyph_positions(run, NULL);
    cairo_glyph_t *glyphs = cairo_glyph_allocate(count);
    if (!glyphs) return 0;
    int pen = x * 64;
    for (unsigned i = 0; i < count; i++) {
        glyphs[i] = (cairo_glyph_t){info[i].codepoint, (pen + pos[i].x_offset) / 64.,
                                   baseline - pos[i].y_offset / 64.};
        pen += pos[i].x_advance;
    }
    cairo_surface_t *surface = cairo_image_surface_create_for_data(
        pixels, CAIRO_FORMAT_RGB24, width, height, stride);
    cairo_t *cr = cairo_create(surface);
    cairo_font_face_t *font = cairo_ft_font_face_create_for_ft_face(face, FT_LOAD_NO_HINTING);
    cairo_set_font_face(cr, font);
    cairo_set_font_size(cr, px);
    color(cr, ink);
    cairo_show_glyphs(cr, glyphs, count);
    cairo_surface_flush(surface);
    int ok = !cairo_status(cr) && !cairo_surface_status(surface);
    cairo_font_face_destroy(font);
    cairo_glyph_free(glyphs);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    return ok;
}
