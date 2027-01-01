/* Exercise the same US keymap and event translation on the host or in SrvrOS. */
#include <stdio.h>
#include <string.h>
#include <xkbcommon/xkbcommon.h>
#if defined(__SRVROS__) || defined(TEST_SRVROS_COMPOSE)
#include <xkbcommon/srvros-compose.h>
#endif
#include "../userspace/wayland/keyboard.h"

#define CHECK(test) do { if (!(test)) { \
    fprintf(stderr, "wlkeys: FAIL line %d %s\n", __LINE__, #test); return 1; \
} } while (0)

static uint32_t symbol(struct xkb_state *state, unsigned hid) {
    return xkb_state_key_get_one_sym(state, evdev_code[hid] + 8);
}

int main(void) {
    struct xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_DEFAULT_INCLUDES |
                                              XKB_CONTEXT_NO_ENVIRONMENT_NAMES);
    CHECK(ctx);
    struct xkb_keymap *map = xkb_keymap_new_from_string(ctx, us_keymap, XKB_KEYMAP_FORMAT_TEXT_V1,
                                                       XKB_KEYMAP_COMPILE_NO_FLAGS);
    CHECK(map);
    struct xkb_state *xkb = xkb_state_new(map);
    CHECK(xkb);
    unsigned count = 0;
    uint8_t seen[256] = {0};
    for (unsigned hid = 0; hid < 256; hid++) {
        unsigned code = evdev_code[hid];
        if (!code) continue;
        CHECK(!seen[code] && symbol(xkb, hid) != XKB_KEY_NoSymbol);
        seen[code] = 1;
        count++;
    }
    CHECK(count == 101 && evdev_code[SRV_KEY_ESCAPE] == 1 && evdev_code[0x04] == 30);
    CHECK(symbol(xkb, SRV_KEY_LEFT) == XKB_KEY_Left && symbol(xkb, SRV_KEY_F12) == XKB_KEY_F12);
    CHECK(symbol(xkb, 0x1e) == XKB_KEY_1 && symbol(xkb, 0x34) == XKB_KEY_apostrophe);
    const char *mods[] = {XKB_MOD_NAME_CTRL, XKB_MOD_NAME_SHIFT, XKB_MOD_NAME_ALT, XKB_MOD_NAME_LOGO};
    for (unsigned bit = 0; bit < 8; bit++) {
        uint32_t mask = xkb_depressed(1u << bit);
        CHECK(mask == (1u << xkb_keymap_mod_get_index(map, mods[bit % 4])));
    }
    CHECK(xkb_depressed(0xff) == (1 | 4 | 8 | 64));
    CHECK(xkb_keymap_mod_get_index(map, XKB_MOD_NAME_CAPS) == 1);
    for (unsigned shift = 0; shift <= 1; shift++) {
        for (unsigned caps = 0; caps <= 1; caps++) {
            xkb_state_update_mask(xkb, shift, 0, caps << 1, 0, 0, 0);
            for (unsigned i = 0; i < 26; i++)
                CHECK(symbol(xkb, 4 + i) == ((shift ^ caps) ? 'A' : 'a') + i);
            CHECK(symbol(xkb, 0x1e) == (shift ? XKB_KEY_exclam : XKB_KEY_1));
            CHECK(symbol(xkb, 0x34) == (shift ? XKB_KEY_quotedbl : XKB_KEY_apostrophe));
        }
    }
    struct keyboard_state layout = {.focused=1};
    struct srv_key_event toggle = {.usage=0x2c, .modifiers=SRV_KEY_CTRL|SRV_KEY_SHIFT, .flags=SRV_KEY_DOWN_EVENT};
    CHECK(!keyboard_transition(&layout,&toggle) && layout.extended);
    CHECK(!keyboard_transition(&layout,&toggle) && layout.extended);
    toggle.flags=0; toggle.modifiers=0;
    CHECK(!keyboard_transition(&layout,&toggle) && layout.extended && !layout.switching);
    CHECK(keyboard_mask(&layout,SRV_KEY_ALT)==(128|8));
    xkb_state_update_mask(xkb,keyboard_mask(&layout,0x40),0,0,0,0,layout.extended);
    CHECK(symbol(xkb,0x08)==XKB_KEY_eacute && symbol(xkb,0x22)==XKB_KEY_EuroSign);
    CHECK(symbol(xkb,0x34)==XKB_KEY_dead_acute && symbol(xkb,0x65)==XKB_KEY_Multi_key);
    CHECK(symbol(xkb,0x31)==XKB_KEY_Multi_key);
    CHECK(symbol(xkb,0x59)==XKB_KEY_KP_1 && symbol(xkb,0x54)==XKB_KEY_KP_Divide);
    xkb_state_update_mask(xkb,129,0,0,0,0,1);
    CHECK(symbol(xkb,0x11)==XKB_KEY_Ntilde && symbol(xkb,0x08)==XKB_KEY_Eacute);
#if defined(__SRVROS__) || defined(TEST_SRVROS_COMPOSE)
    struct xkb_compose_table *table = srvros_compose_table(ctx);
    CHECK(table);
    struct xkb_compose_state *compose = xkb_compose_state_new(table, XKB_COMPOSE_STATE_NO_FLAGS);
    CHECK(compose);
    char result[8];
    xkb_compose_state_feed(compose, XKB_KEY_dead_acute);
    CHECK(xkb_compose_state_get_status(compose) == XKB_COMPOSE_COMPOSING);
    xkb_compose_state_feed(compose, XKB_KEY_e);
    CHECK(xkb_compose_state_get_utf8(compose, result, sizeof(result)) == 2 && !strcmp(result, "é"));
    xkb_compose_state_reset(compose);
    xkb_compose_state_feed(compose, XKB_KEY_Multi_key);
    xkb_compose_state_feed(compose, XKB_KEY_o);
    xkb_compose_state_feed(compose, XKB_KEY_c);
    CHECK(xkb_compose_state_get_utf8(compose, result, sizeof(result)) == 2 && !strcmp(result, "©"));
    xkb_compose_state_reset(compose);
    xkb_compose_state_feed(compose, XKB_KEY_dead_tilde);
    xkb_compose_state_feed(compose, XKB_KEY_Escape);
    CHECK(xkb_compose_state_get_status(compose) == XKB_COMPOSE_CANCELLED);
    xkb_compose_state_unref(compose);
    xkb_compose_table_unref(table);
#endif
    keyboard_reset(&layout);
    CHECK(layout.extended && keyboard_mask(&layout,0x40)==128);
    xkb_state_unref(xkb);
    xkb_keymap_unref(map);
    xkb_context_unref(ctx);

    struct keyboard_state state = {0};
    struct srv_key_event event = {.usage = 4, .flags = SRV_KEY_DOWN_EVENT};
    CHECK(!keyboard_transition(&state, &event));
    state.focused = 1;
    CHECK(keyboard_transition(&state, &event) == 30);
    CHECK(!keyboard_transition(&state, &event));
    event.flags |= SRV_KEY_REPEAT;
    CHECK(!keyboard_transition(&state, &event));
    event.flags = 0;
    CHECK(keyboard_transition(&state, &event) == 30);
    CHECK(!keyboard_transition(&state, &event));
    event.flags = SRV_KEY_DOWN_EVENT;
    CHECK(keyboard_transition(&state, &event) == 30);
    state.depressed = 1;
    state.locked = 2;
    keyboard_reset(&state);
    CHECK(!state.focused && !state.depressed && state.locked == 2 && !state.down[30]);
    state.focused = 1;
    event.flags = 0;
    CHECK(!keyboard_transition(&state, &event));
    event.flags = SRV_KEY_DOWN_EVENT;
    event.usage = 256;
    CHECK(!keyboard_transition(&state, &event));
    fprintf(stderr, "wlkeys: PASS %u keys, modifiers and focus reset\n", count);
    return 0;
}
