/* Single-threaded, bundle-local TrueType rendering for the Wayland client. */
#include "text.h"
#ifdef SRVROS_WAYLAND_CAIRO
#include "cairo_scene.h"
#endif
#include <fcntl.h>
#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <harfbuzz/hb-ot.h>
#include <srvros/app_bundle.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

struct font {
    void *data;
    size_t size;
    FT_Face face;
    hb_font_t *shaper;
};

static FT_Library library;
static struct font sans, mono;

static void close_font(struct font *font) {
    if (font->shaper) hb_font_destroy(font->shaper);
    if (font->face) FT_Done_Face(font->face);
    if (font->data) munmap(font->data, font->size);
    *font = (struct font){0};
}

void text_finish(void) {
#ifdef SRVROS_WAYLAND_CAIRO
    /* Retire cached scaled fonts before the underlying FT_Face objects. */
    cairo_debug_reset_static_data();
#endif
    close_font(&mono);
    close_font(&sans);
    if (library) FT_Done_FreeType(library);
    library = NULL;
}

static int open_font(struct font *font, const char *path, int index) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    struct stat st;
    if (fstat(fd, &st) || st.st_size <= 0 || st.st_size > 2 * 1024 * 1024) {
        close(fd);
        return 0;
    }
    font->size = st.st_size;
    void *data = mmap(NULL, font->size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (data == MAP_FAILED) return 0;
    font->data = data;
    if (FT_New_Memory_Face(library, data, font->size, index, &font->face)) return 0;

    /* Both libraries read the same face and bytes for the lifetime of the font. */
    hb_blob_t *blob = hb_blob_create(data, font->size, HB_MEMORY_MODE_READONLY, NULL, NULL);
    hb_face_t *face = hb_face_create(blob, index);
    hb_blob_destroy(blob);
    font->shaper = hb_font_create(face);
    hb_face_destroy(face);
    hb_ot_font_set_funcs(font->shaper);
    return hb_font_get_face(font->shaper) != hb_face_get_empty();
}

static int match(FcConfig *config, const char *family, struct font *font) {
    FcPattern *pattern = FcPatternCreate();
    if (!pattern) return 0;
    FcResult result;
    FcPattern *best = NULL;
    if (FcPatternAddString(pattern, FC_FAMILY, (const FcChar8 *)family) &&
        FcConfigSubstitute(config, pattern, FcMatchPattern)) {
        FcDefaultSubstitute(pattern);
        best = FcFontMatch(config, pattern, &result);
    }
    FcPatternDestroy(pattern);
    if (!best) return 0;
    FcChar8 *name, *file;
    int index;
    int ok = FcPatternGetString(best, FC_FAMILY, 0, &name) == FcResultMatch &&
             !strcmp((const char *)name, family) &&
             FcPatternGetString(best, FC_FILE, 0, &file) == FcResultMatch &&
             FcPatternGetInteger(best, FC_INDEX, 0, &index) == FcResultMatch &&
             open_font(font, (const char *)file, index);
    FcPatternDestroy(best);
    return ok;
}

static int add_font(FcConfig *config, const char *resource) {
    char path[SRV_BUNDLE_PATH];
    return srv_bundle_resource_path(path, sizeof(path), resource) &&
           FcConfigAppFontAddFile(config, (const FcChar8 *)path);
}

static hb_buffer_t *shape(struct font *font, const char *text, int px) {
    hb_font_set_scale(font->shaper, px * 64, px * 64);
    hb_buffer_t *run = hb_buffer_create();
    hb_buffer_add_utf8(run, text, -1, 0, -1);
    hb_buffer_guess_segment_properties(run);
    hb_shape(font->shaper, run, NULL, 0);
    unsigned count;
    hb_glyph_info_t *info = hb_buffer_get_glyph_infos(run, &count);
    if (!hb_buffer_allocation_successful(run) || !count) goto fail;
    for (unsigned i = 0; i < count; i++)
        if (!info[i].codepoint) goto fail;
    return run;
fail:
    hb_buffer_destroy(run);
    return NULL;
}

int text_init(void) {
    FcConfig *config = FcConfigCreate();
    if (!config) return 0;
    int ok = add_font(config, "DejaVuSans.ttf") && add_font(config, "DejaVuSansMono.ttf") &&
             !FT_Init_FreeType(&library) && match(config, "DejaVu Sans", &sans) &&
             match(config, "DejaVu Sans Mono", &mono);
    FcConfigDestroy(config);
    FcFini();
    if (!ok) {
        fprintf(stderr, "wldemo: cannot match and open bundled DejaVu fonts\n");
        goto fail;
    }

    /* These pinned fonts form ffi and lam-alef ligatures. Check visual order, too. */
    hb_buffer_t *latin = shape(&sans, "office", 24);
    hb_buffer_t *arabic = shape(&sans, "سلام", 24);
    ok = latin && arabic && hb_buffer_get_length(latin) == 4 &&
         hb_buffer_get_length(arabic) == 3 && hb_buffer_get_direction(arabic) == HB_DIRECTION_RTL;
    if (ok) {
        const hb_glyph_info_t *g = hb_buffer_get_glyph_infos(arabic, NULL);
        ok = g[0].cluster > g[1].cluster && g[1].cluster > g[2].cluster;
    }
    if (latin) hb_buffer_destroy(latin);
    if (arabic) hb_buffer_destroy(arabic);
    if (!ok) goto fail;
    fprintf(stderr, "wldemo: fonts ready, ffi and RTL shaping passed\n");
    return 1;
fail:
    text_finish();
    return 0;
}

struct canvas {
    uint8_t *pixels;
    int width, height, stride;
};

#ifndef SRVROS_WAYLAND_CAIRO
static uint32_t blend(uint32_t bg, uint32_t fg, unsigned alpha) {
    uint32_t out = 0;
    for (int shift = 0; shift < 24; shift += 8) {
        unsigned a = (fg >> shift) & 255, b = (bg >> shift) & 255;
        out |= ((a * alpha + b * (255 - alpha) + 127) / 255) << shift;
    }
    return out;
}
#endif

static int line(struct canvas *c, struct font *font, const char *text,
                int x, int baseline, int px, uint32_t ink) {
    hb_buffer_t *run = shape(font, text, px);
    if (!run) return 0;
    unsigned count;
    hb_glyph_position_t *pos = hb_buffer_get_glyph_positions(run, &count);
    int advance = 0;
    for (unsigned i = 0; i < count; i++) advance += pos[i].x_advance;
    int available = (c->width - 2 * x) * 64;
    if (advance > available && available > 0) {
        /* Fit long edits by the shaped width, preserving the face's aspect ratio. */
        px = px * available / advance;
        if (px < 6) px = 6;
        hb_buffer_destroy(run);
        run = shape(font, text, px);
        if (!run) return 0;
        pos = hb_buffer_get_glyph_positions(run, &count);
    }
#ifdef SRVROS_WAYLAND_CAIRO
    if (!cairo_line(c->pixels, c->width, c->height, c->stride, font->face,
                    run, x, baseline, px, ink)) goto fail;
#else
    if (FT_Set_Pixel_Sizes(font->face, 0, px)) goto fail;
    hb_glyph_info_t *glyph = hb_buffer_get_glyph_infos(run, NULL);
    int pen = x * 64;
    /* Horizontal runs use 26.6 advances. Round only when painting a glyph. */
    for (unsigned i = 0; i < count; i++) {
        if (FT_Load_Glyph(font->face, glyph[i].codepoint,
                          FT_LOAD_RENDER | FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP)) goto fail;
        FT_GlyphSlot slot = font->face->glyph;
        FT_Bitmap *bitmap = &slot->bitmap;
        if (bitmap->pixel_mode != FT_PIXEL_MODE_GRAY) goto fail;
        int left = (pen + pos[i].x_offset + 32) / 64 + slot->bitmap_left;
        int top = baseline - (pos[i].y_offset + 32) / 64 - slot->bitmap_top;
        pen += pos[i].x_advance;
        for (int row = 0; row < (int)bitmap->rows; row++) {
            int y = top + row;
            if (y < 0 || y >= c->height) continue;
            int source = bitmap->pitch < 0 ? row + 1 - (int)bitmap->rows : row;
            const uint8_t *mask = bitmap->buffer + source * bitmap->pitch;
            uint32_t *dst = (uint32_t *)(c->pixels + y * c->stride);
            for (int col = 0; col < (int)bitmap->width; col++) {
                int at = left + col;
                if (at >= 0 && at < c->width) dst[at] = blend(dst[at], ink, mask[col]);
            }
        }
    }
#endif
    hb_buffer_destroy(run);
    return 1;
fail:
    hb_buffer_destroy(run);
    return 0;
}

int text_draw(uint8_t *pixels, int width, int height, int stride, int night, const char *title) {
    struct canvas canvas = {pixels, width, height, stride};
    int scale = width * 320 < height * 480 ? width * 100 / 480 : height * 100 / 320;
    if (scale < 50) scale = 50;
    int x = 24 * scale / 100;
    uint32_t ink = night ? 0xe7ffff : 0x12203d;
    uint32_t accent = night ? 0x99dedc : 0x134960;
    return line(&canvas, &mono, night ? "N I G H T F A L L" : "D A Y L I G H T",
                x, 29 * scale / 100, 12 * scale / 100, accent) &&
           line(&canvas, &sans, title, x - 2, 66 * scale / 100, 32 * scale / 100, ink) &&
           line(&canvas, &sans, night ? "مساء الخير" : "صباح الخير",
                x, 91 * scale / 100, 18 * scale / 100, ink);
}
