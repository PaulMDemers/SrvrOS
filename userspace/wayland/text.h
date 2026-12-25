#pragma once

#include <stdint.h>

int text_init(void);
int text_draw(uint8_t *pixels, int width, int height, int stride, int night, const char *title);
void text_finish(void);
