#pragma once
/* Both bundled editors browse the same volume and interpret names relative
 * to the displayed folder. Callers clean dot components before this check.
 * This is a picker policy, not a filesystem access-control boundary. */
#include <dirent.h>
#include <errno.h>
#include <string.h>

#ifdef __SRVROS__
#define PICKER_ROOT "/fat"
#define PICKER_START "/fat/tmp"
#else
#define PICKER_ROOT "/"
#define PICKER_START "."
#endif

static inline int picker_location(const char *path) {
#ifdef __SRVROS__
    return !strcmp(path, PICKER_ROOT) || !strncmp(path, PICKER_ROOT "/", sizeof(PICKER_ROOT));
#else
    return path[0] == '/';
#endif
}

/* Preserve the old listing if the requested directory cannot be opened.
 * UTF-8 validation and model ownership stay with each toolkit. */
static inline int picker_list(const char *path, void *model, void (*append)(void *, const char *)) {
    if (!picker_location(path)) return EINVAL;
    DIR *dir = opendir(path);
    if (!dir) return errno ? errno : EIO;
    struct dirent *entry;
    while ((errno = 0, entry = readdir(dir))) {
        if (entry->d_name[0] != '.') append(model, entry->d_name);
    }
    int error = errno;
    closedir(dir);
    return error;
}
