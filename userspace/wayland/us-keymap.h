#pragma once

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
