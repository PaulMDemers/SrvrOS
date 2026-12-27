#ifndef SRVROS_DESKTOP_POINTER_H
#define SRVROS_DESKTOP_POINTER_H

#include <srvros/desktop_protocol.h>

/* DESK_WINDOW_REQUEST.width selects the pointer upload. The serial
 * identifies one image, height is a pixel offset, x/y are logical offsets
 * from the pointer and value selects a cursor or drag overlay. The last
 * packet is implicitly clipped to the image length. */
#define DESK_WINDOW_BITMAP 32u
#define DESK_SHAPE_BITMAP 32u
#define DESK_SHAPE_HIDDEN 33u
#define DESK_BITMAP_LIMIT 64
#define DESK_BITMAP_CHUNK 20
struct desk_pointer_chunk {
    uint32_t width, height, pixels[DESK_BITMAP_CHUNK]; /* premultiplied ARGB */
};
_Static_assert(sizeof(struct desk_pointer_chunk) == sizeof(((struct desk_packet *)0)->text),
               "pointer chunk fits desktop packet");
#endif
