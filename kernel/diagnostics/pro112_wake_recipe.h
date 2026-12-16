#pragma once
#include <stdbool.h>
/* This private writer accepts only the canonical automatic capture command. */
static inline bool pro112_wake_recipe(const char *text) {
    static const char pattern[]="srvros.storage=ram srvros.workspace-volume=######## "
        "srvros.trackpad=gestures srvros.desktop=retina-trial srvros.desktop-release=################ "
        "srvros.vtd-window=pro112-no-read srvros.pro112-wake=once";
    if (!text) return false;
    for (unsigned i=0;i<sizeof(pattern);i++) {
        char c=text[i];
        if (pattern[i]=='#') {
            if (!(c>='0' && c<='9') && !(c>='a' && c<='f')) return false;
        } else if (c!=pattern[i]) return false;
    }
    return true;
}
