#pragma once
/* Toolkit-local fallback for the Linux fixtures. Native clients use
 * the bridge's desktop dialog service. */
#include <dirent.h>
#include <errno.h>
#include <string.h>

#define PICKER_ROOT "/"
#define PICKER_START "."

static inline int picker_location(const char *path) {
    return path[0] == '/';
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
