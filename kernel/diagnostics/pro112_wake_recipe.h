#pragma once
#include <stdbool.h>
/* This private writer accepts only the canonical automatic capture command. */
static inline bool pro112_wake_recipe(const char *text) {
    static const char pattern[]="srvros.storage=ram srvros.workspace-volume=######## "
        "srvros.trackpad=gestures srvros.desktop=retina-trial srvros.desktop-release=################ "
#ifdef SRVROS_PRO112_INTERACTIVE
        "srvros.vtd-window=pro112-read-only srvros.pro112-interactive=once";
#elif defined(SRVROS_PRO112_APPS)
        "srvros.vtd-window=pro112-read-only srvros.pro112-apps=once";
#elif defined(SRVROS_PRO112_FORCED)
        "srvros.vtd-window=pro112-read-only srvros.pro112-forced=once";
#elif defined(SRVROS_PRO112_LIVE)
        "srvros.vtd-window=pro112-read-only srvros.pro112-live=once";
#elif defined(SRVROS_PRO112_PRESENT)
        "srvros.vtd-window=pro112-read-only srvros.pro112-present=once";
#elif defined(SRVROS_PRO112_BROKER)
        "srvros.pro112-broker=ram";
#elif defined(SRVROS_PRO112_COMPOSITE)
        "srvros.vtd-window=pro112-read-only srvros.pro112-composite=once";
#elif defined(SRVROS_PRO112_IMMEDIATE)
        "srvros.vtd-window=pro112-read-only srvros.pro112-immediate=once";
#elif defined(SRVROS_PRO112_STARTUP)
        "srvros.vtd-window=pro112-read-only srvros.pro112-startup=once";
#elif defined(SRVROS_PRO112_MOTION)
        "srvros.vtd-window=pro112-read-only srvros.pro112-motion=once";
#elif defined(SRVROS_PRO112_DUAL)
        "srvros.vtd-window=pro112-read-only srvros.pro112-dual=once";
#elif defined(SRVROS_PRO112_PAIR)
        "srvros.vtd-window=pro112-read-only srvros.pro112-pair=once";
#elif defined(SRVROS_PRO112_FLIP)
        "srvros.vtd-window=pro112-read-only srvros.pro112-flip=once";
#elif defined(SRVROS_PRO112_REHEARSE)
        "srvros.vtd-window=pro112-read-only srvros.pro112-rehearse=once";
#elif defined(SRVROS_PRO112_PARK_ONCE)
        "srvros.vtd-window=pro112-no-read srvros.pro112-park=once";
#else
        "srvros.vtd-window=pro112-no-read srvros.pro112-wake=once";
#endif
    if (!text) return false;
    for (unsigned i=0;i<sizeof(pattern);i++) {
#ifdef SRVROS_PRO112_INTERACTIVE
        /* The alternate final value is exactly four bytes plus NUL.
         * All preceding fields have already matched the private recipe. */
        if (i==sizeof(pattern)-5 && text[i]=='f')
            return text[i+1]=='u' && text[i+2]=='l' && text[i+3]=='l' && !text[i+4];
        if (i==sizeof(pattern)-5 && text[i]=='h')
            return text[i+1]=='o' && text[i+2]=='m' && text[i+3]=='e' && !text[i+4];
#endif
        char c=text[i];
        if (pattern[i]=='#') {
            if (!(c>='0' && c<='9') && !(c>='a' && c<='f')) return false;
        } else if (c!=pattern[i]) return false;
    }
    return true;
}
