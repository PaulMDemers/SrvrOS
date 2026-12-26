#pragma once

#include <cairo-ft.h>
#include <harfbuzz/hb.h>
#include <stdint.h>

int cairo_scene(uint8_t *pixels, int width, int height, int stride, int night);
int cairo_line(uint8_t *pixels, int width, int height, int stride, FT_Face face,
               hb_buffer_t *run, int x, int baseline, int px, uint32_t ink);
