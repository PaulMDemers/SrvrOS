#ifndef SRVROS_WAYLAND_KEYBOARD_H
#define SRVROS_WAYLAND_KEYBOARD_H

#include <srvros/key_event.h>
#include <string.h>

#include "us-keymap.h"

static const uint8_t evdev_code[256] = {
#define KEY(hid, code, name, symbols) [hid] = (code) - 8,
#include "us-keys.inc"
#undef KEY
};

struct keyboard_state {
    uint8_t down[256];
    uint32_t depressed, locked;
    int focused;
};

/* These are the core XKB indices in the map above, not the USB bit order. */
static inline uint32_t xkb_depressed(uint32_t native) {
    return ((native & SRV_KEY_SHIFT) ? 1u << 0 : 0) |
           ((native & SRV_KEY_CTRL)  ? 1u << 2 : 0) |
           ((native & SRV_KEY_ALT)   ? 1u << 3 : 0) |
           ((native & SRV_KEY_META)  ? 1u << 6 : 0);
}

/* Focus loss drops the logical keys. Caps Lock survives a focus change. */
static inline void keyboard_reset(struct keyboard_state *s) {
    memset(s->down, 0, sizeof(s->down));
    s->depressed = 0;
    s->focused = 0;
}

/* Seat v1 has no repeat event. Clients own repeat, and must never see
 * duplicate downs or an up for a key pressed in another window. */
static inline unsigned keyboard_transition(struct keyboard_state *s, const struct srv_key_event *key) {
    if (!s->focused || key->usage >= sizeof(evdev_code) ||
        (key->flags & (SRV_KEY_CANCEL | SRV_KEY_REPEAT))) return 0;
    unsigned code = evdev_code[key->usage];
    int down = !!(key->flags & SRV_KEY_DOWN_EVENT);
    if (!code || s->down[code] == down) return 0;
    s->down[code] = down;
    return code;
}

#endif
