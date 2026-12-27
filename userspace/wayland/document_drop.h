#pragma once
/* Private bridge-to-editor pipe. A message is one zero-padded local path,
 * independent of the Wayland clipboard and of the editor's stdin. */
#include <errno.h>
#include <stdlib.h>
#include <unistd.h>
#include <srvros/app_bundle.h>

#define EDITOR_DROP_ENV "SRVROS_DOCUMENT_FD"
struct editor_drop {
    char path[SRV_BUNDLE_PATH];
    size_t used;
};

static inline int editor_drop_fd(void) {
    const char *value = getenv(EDITOR_DROP_ENV);
    if (!value || !*value) return -1;
    char *end;
    long fd = strtol(value, &end, 10);
    return *end || fd < 3 || fd > 65535 ? -1 : (int)fd;
}

/* A read can split even an atomic pipe write. Keep partial records until
 * the next readiness notification and stop watching on EOF or bad data. */
static inline int editor_drop_read(struct editor_drop *drop, int fd) {
    ssize_t n = read(fd, drop->path + drop->used, sizeof(drop->path) - drop->used);
    if (n < 0 && (errno == EINTR || errno == EAGAIN)) return 0;
    if (n <= 0) return -1;
    drop->used += (size_t)n;
    if (drop->used < sizeof(drop->path)) return 0;
    drop->used = 0;
    return drop->path[0] == '/' && !drop->path[sizeof(drop->path)-1] ? 1 : -1;
}
