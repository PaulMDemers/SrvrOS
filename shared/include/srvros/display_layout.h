#ifndef SRVROS_DISPLAY_LAYOUT_H
#define SRVROS_DISPLAY_LAYOUT_H

#include <stdint.h>

/* Optional tail of SYS_GFX_INFO. Physical, half-open rectangles within the
 * staging image. Array indices are stable connector slots. Zero means absent. */
#define SRV_DISPLAY_SLOTS 16u
struct srv_display_rect { uint32_t x, y, width, height; };
struct srv_display_layout {
    struct srv_display_rect outputs[SRV_DISPLAY_SLOTS];
};

#endif
