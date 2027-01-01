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
    "type \"ALTGR\" { modifiers = Shift+Mod5;"
    " map[Shift] = Level2; map[Mod5] = Level3; map[Shift+Mod5] = Level4; };\n"
    "type \"ALTGR_ALPHA\" { modifiers = Shift+Lock+Mod5;"
    " map[Shift] = Level2; map[Lock] = Level2; map[Shift+Lock] = Level1;"
    " map[Mod5] = Level3; map[Shift+Mod5] = Level4;"
    " map[Lock+Mod5] = Level4; map[Shift+Lock+Mod5] = Level3; };\n"
    "};\n"
    "xkb_compatibility \"srvros\" {};\n"
    "xkb_symbols \"us\" { name[Group1] = \"English (US)\";\n"
#define KEY(hid, code, name, symbols) "key <" #name "> { [ " symbols " ] };\n"
#include "us-keys.inc"
#undef KEY
    "name[Group2] = \"US extended\";\n"
    "key <RALT> { symbols[Group2] = [ ISO_Level3_Shift ] };\n"
    "key <MENU> { symbols[Group2] = [ Multi_key ] };\n"
#define EXT(name, type, symbols) "key <" #name "> { type[Group2] = \"" type "\", symbols[Group2] = [ " symbols " ] };\n"
    EXT(AC01, "ALTGR_ALPHA", "a, A, aacute, Aacute")
    EXT(AD03, "ALTGR_ALPHA", "e, E, eacute, Eacute")
    EXT(AD08, "ALTGR_ALPHA", "i, I, iacute, Iacute")
    EXT(AD09, "ALTGR_ALPHA", "o, O, oacute, Oacute")
    EXT(AD07, "ALTGR_ALPHA", "u, U, uacute, Uacute")
    EXT(AB06, "ALTGR_ALPHA", "n, N, ntilde, Ntilde")
    EXT(AB03, "ALTGR_ALPHA", "c, C, ccedilla, Ccedilla")
    EXT(AC02, "ALTGR_ALPHA", "s, S, ssharp, U1E9E")
    EXT(AE05, "ALTGR", "5, percent, EuroSign, sterling")
    EXT(BKSL, "ALTGR", "backslash, bar, Multi_key, Multi_key")
    EXT(AC11, "ALTGR", "apostrophe, quotedbl, dead_acute, dead_diaeresis")
    EXT(TLDE, "ALTGR", "grave, asciitilde, dead_grave, dead_tilde")
#undef EXT
    "modifier_map Shift { <LFSH>, <RTSH> };\n"
    "modifier_map Lock { <CAPS> };\n"
    "modifier_map Control { <LCTL>, <RCTL> };\n"
    "modifier_map Mod1 { <LALT>, <RALT> };\n"
    "modifier_map Mod4 { <LWIN>, <RWIN> };\n"
    "};\n};\n";
