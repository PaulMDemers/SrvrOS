#ifndef SRVROS_DESKTOP_WALLPAPER_H
#define SRVROS_DESKTOP_WALLPAPER_H

#include <stdint.h>

enum desk_wallpaper_id { DESK_WALLPAPER_BLUE, DESK_WALLPAPER_SAND, DESK_WALLPAPER_SLATE, DESK_WALLPAPER_COUNT };

struct desk_wallpaper {
    const char *name;
    uint32_t top, bottom;
};

static inline const struct desk_wallpaper *desk_wallpaper_preset(unsigned id) {
    static const struct desk_wallpaper presets[DESK_WALLPAPER_COUNT] = {
        [DESK_WALLPAPER_BLUE] = {"Blue", 0x587fa4, 0xa4bfd3},
        [DESK_WALLPAPER_SAND] = {"Sand", 0xc8baa6, 0xeee7db},
        [DESK_WALLPAPER_SLATE] = {"Slate", 0x697887, 0xb5c1cc}
    };
    return &presets[id < DESK_WALLPAPER_COUNT ? id : DESK_WALLPAPER_BLUE];
}

#endif
