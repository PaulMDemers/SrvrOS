#pragma once
#include <srvros/desktop_protocol.h>
#include <string.h>

/* Payloads in enum order, followed by their byte counts. Text is first
 * so the legacy clipboard can serve just that prefix without decoding. */
enum desk_clip_format {
    DESK_CLIP_TEXT, DESK_CLIP_HTML, DESK_CLIP_RTF, DESK_CLIP_URI,
    DESK_CLIP_PNG, DESK_CLIP_JPEG, DESK_CLIP_COUNT
};
struct desk_clip_formats { uint32_t size[DESK_CLIP_COUNT]; };
#define DESK_CLIP_PAYLOAD (256u * 1024u)
#define DESK_CLIP_WIRE (DESK_CLIP_PAYLOAD + sizeof(struct desk_clip_formats))

static inline int desk_clip_unpack(struct desk_clip_formats *formats,
                                   const unsigned char *bytes, size_t length) {
    if (length <= sizeof(*formats) || length > DESK_CLIP_WIRE) return -1;
    length -= sizeof(*formats);
    memcpy(formats, bytes + length, sizeof(*formats));
    if (formats->size[DESK_CLIP_TEXT] > DESK_CLIPBOARD_BYTES) return -1;
    for (unsigned i = 0; i < DESK_CLIP_COUNT; ++i) {
        if (formats->size[i] > length) return -1;
        length -= formats->size[i];
    }
    return length ? -1 : 0;
}
