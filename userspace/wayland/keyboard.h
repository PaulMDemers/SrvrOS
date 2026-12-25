#ifndef SRVROS_WAYLAND_KEYBOARD_H
#define SRVROS_WAYLAND_KEYBOARD_H

#include <srvros/key_event.h>
#include <string.h>

/* The client receives a complete map and needs no X11 config files.
 * Key types select the levels. The native seat owns the modifier state. */
static const char us_keymap[] =
    "xkb_keymap {\n"
    "xkb_keycodes \"srvros\" { minimum = 8; maximum = 255;\n"
#define KEY(hid, code, name, symbols) "<" #name "> = " #code ";\n"
#include "us-keys.inc"
#undef KEY
    "};\n"
    "xkb_types \"srvros\" {\n"
    "type \"ONE_LEVEL\" { modifiers = None; };\n"
    "type \"TWO_LEVEL\" { modifiers = Shift; map[Shift] = Level2; };\n"
    "type \"ALPHABETIC\" { modifiers = Shift+Lock; map[Shift] = Level2;"
    " map[Lock] = Level2; map[Shift+Lock] = Level1; };\n"
    "};\n"
    "xkb_compatibility \"srvros\" {};\n"
    "xkb_symbols \"us\" { name[Group1] = \"English (US)\";\n"
#define KEY(hid, code, name, symbols) "key <" #name "> { [ " symbols " ] };\n"
#include "us-keys.inc"
#undef KEY
    "modifier_map Shift { <LFSH>, <RTSH> };\n"
    "modifier_map Lock { <CAPS> };\n"
    "modifier_map Control { <LCTL>, <RCTL> };\n"
    "modifier_map Mod1 { <LALT>, <RALT> };\n"
    "modifier_map Mod4 { <LWIN>, <RWIN> };\n"
    "};\n};\n";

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
