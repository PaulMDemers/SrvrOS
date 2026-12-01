#ifndef SRVROS_DESKTOP_WALLPAPER_H
#define SRVROS_DESKTOP_WALLPAPER_H

#include <stdint.h>
#include <stdio.h>

enum desk_wallpaper_id { DESK_WALLPAPER_BLUE, DESK_WALLPAPER_SAND, DESK_WALLPAPER_SLATE, DESK_WALLPAPER_COUNT };
enum desk_wallpaper_layout { DESK_WALLPAPER_FILL, DESK_WALLPAPER_FIT, DESK_WALLPAPER_STRETCH,
    DESK_WALLPAPER_CENTER, DESK_WALLPAPER_TILE, DESK_WALLPAPER_LAYOUT_COUNT };
enum { DESK_WALLPAPER_GENERATED_COUNT = 3, DESK_WALLPAPER_CUSTOM_FIRST = 100, DESK_WALLPAPER_CUSTOM_COUNT = 8 };
#define DESK_WALLPAPER_SYSTEM "/fat/share/wallpapers"
#define DESK_WALLPAPER_FOLDER ".wallpapers"
#define DESK_WALLPAPER_FILENAME 24

struct desk_wallpaper_image { const char *name, *filename; };

static inline const struct desk_wallpaper_image *desk_wallpaper_generated(unsigned id) {
    static const struct desk_wallpaper_image images[DESK_WALLPAPER_GENERATED_COUNT] = {
        {"Tideglass", "tideglass.png"}, {"Copper Dusk", "copper-dusk.png"}, {"Juniper", "juniper.png"}
    };
    return id && id <= DESK_WALLPAPER_GENERATED_COUNT ? &images[id - 1] : NULL;
}

static inline int desk_wallpaper_is_custom(unsigned id) {
    return id >= DESK_WALLPAPER_CUSTOM_FIRST && id < DESK_WALLPAPER_CUSTOM_FIRST + DESK_WALLPAPER_CUSTOM_COUNT;
}

static inline void desk_wallpaper_filename(char name[DESK_WALLPAPER_FILENAME], unsigned id) {
    snprintf(name, DESK_WALLPAPER_FILENAME, "%u.image", id);
}

static inline int desk_wallpaper_image_path(char *path, size_t size, const char *home, unsigned id) {
    const struct desk_wallpaper_image *generated = desk_wallpaper_generated(id);
    int n;
    if (generated) n = snprintf(path, size, "%s/%s", DESK_WALLPAPER_SYSTEM, generated->filename);
    else if (desk_wallpaper_is_custom(id) && home && home[0] == '/') {
        char name[DESK_WALLPAPER_FILENAME];
        desk_wallpaper_filename(name, id);
        n = snprintf(path, size, "%s/%s/%s", home, DESK_WALLPAPER_FOLDER, name);
    } else return -1;
    return n < 0 || (size_t)n >= size ? -1 : 0;
}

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
