#pragma once

#include <stdint.h>

void scene_init(void);
void scene_focus(int focused);
void scene_update(const char *title, int width, int height, int night);
void scene_export(const uint8_t *pixels, int width, int height, int stride);
void scene_finish(void);
