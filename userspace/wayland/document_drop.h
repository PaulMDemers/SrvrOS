#pragma once
/* Private bridge-to-editor pipe. A message is one zero-padded local path,
 * independent of the Wayland clipboard and of the editor's stdin. */
#include <errno.h>
#include <stdlib.h>
#include <unistd.h>
#include <srvros/app_bundle.h>

/* Separate channel so a blocked file drop or an older editor cannot
 * confuse a settings event with a path. Each update is a logical px size. */
#define EDITOR_SIZE_ENV "SRVROS_TEXT_SIZE_FD"
#define EDITOR_DROP_ENV "SRVROS_DOCUMENT_FD"
struct editor_drop {
    char path[SRV_BUNDLE_PATH];
    size_t used;
};

static inline int editor_channel_fd(const char *name) {
    const char *value = getenv(name);
    if (!value || !*value) return -1;
    char *end;
    long fd = strtol(value, &end, 10);
    return *end || fd < 3 || fd > 65535 ? -1 : (int)fd;
}

static inline int editor_drop_fd(void) { return editor_channel_fd(EDITOR_DROP_ENV); }

/* Consume a burst as one update. Zero means the nonblocking pipe is idle. */
static inline int editor_text_size(int fd) {
    unsigned char sizes[32];
    ssize_t n = read(fd, sizes, sizeof(sizes));
    if (n < 0 && (errno == EINTR || errno == EAGAIN)) return 0;
    if (n <= 0) return -1;
    int size = sizes[n-1];
    return size == 16 || size == 20 ? size : -1;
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
