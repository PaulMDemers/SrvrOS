#ifndef SRVROS_PRO81_DESKTOP_H
#define SRVROS_PRO81_DESKTOP_H
#include <stdbool.h>

/* Choose the GPU owner before storage discovery. The installed choice
 * still requires the authenticated mount and exact EHCI parent in main. */
enum pro81_desktop_kind {
    PRO81_DESKTOP_NONE, PRO81_DESKTOP_RAM, PRO81_DESKTOP_INSTALLED, PRO81_DESKTOP_CHECK
};

static inline bool pro81_consume(const char **line, const char *text) {
    while (*text) {
        if (**line != *text++) return false;
        ++*line;
    }
    return true;
}

static inline enum pro81_desktop_kind pro81_desktop_select(bool board, const char *line,
                                                           bool validated_lid_check) {
    if (!board || !line) return PRO81_DESKTOP_NONE;
    if (validated_lid_check) return PRO81_DESKTOP_CHECK;
    const char *ram = line;
    if (pro81_consume(&ram, "srvros.storage=ram") &&
        (!*ram || (pro81_consume(&ram, " srvros.ehci=trackpad") && !*ram)))
        return PRO81_DESKTOP_RAM;
    if (!pro81_consume(&line, "srvros.virtio=on srvros.root=")) return PRO81_DESKTOP_NONE;
    bool nonzero = false;
    for (unsigned i = 0; i < 36; i++) {
        char c = *line++;
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (c != '-') return PRO81_DESKTOP_NONE;
        } else {
            if (!(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'f')) return PRO81_DESKTOP_NONE;
            nonzero |= c != '0';
        }
    }
    if (!nonzero || !pro81_consume(&line, " srvros.root-format=exfat-v1 srvros.root-role=system"
            " srvros.auth=desktop srvros.ehci-root=trial") || *line) return PRO81_DESKTOP_NONE;
    return PRO81_DESKTOP_INSTALLED;
}
#endif
