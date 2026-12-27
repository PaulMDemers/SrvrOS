#pragma once

#include <srvros/app_bundle.h>
#include <stdio.h>
#include <unistd.h>

#define TOOLKIT_FONT_DIR "/fat/share/fonts"

/* Standalone bundles carry the same pair. Never mix faces from two sets. */
static inline int toolkit_shared_fonts(void) {
    return access(TOOLKIT_FONT_DIR "/DejaVuSans.ttf", R_OK) == 0 &&
           access(TOOLKIT_FONT_DIR "/DejaVuSansMono.ttf", R_OK) == 0;
}

static inline int toolkit_font_path(char *path, size_t capacity, const char *name) {
    if (!toolkit_shared_fonts()) return srv_bundle_resource_path(path, capacity, name);
    int n = snprintf(path, capacity, TOOLKIT_FONT_DIR "/%s", name);
    return n > 0 && (size_t)n < capacity;
}
