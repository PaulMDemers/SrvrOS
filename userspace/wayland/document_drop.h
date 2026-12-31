#pragma once
/* Private bridge-to-editor pipe. V2 pairs a zero-padded local path with
 * its selection. A distinct environment key avoids old path-only readers. */
#include <srvros/document_identity.h>
#include <errno.h>
#include <stdlib.h>
#include <unistd.h>
#include <srvros/app_bundle.h>

/* Separate channel so a blocked file drop or an older editor cannot
 * confuse a settings event with a path. Each update is a logical px size. */
#define EDITOR_SIZE_ENV "SRVROS_TEXT_SIZE_FD"
#define EDITOR_DROP_ENV "SRVROS_DOCUMENT_V2_FD"
struct editor_document {
    char path[SRV_BUNDLE_PATH];
    struct desk_file_identity identity;
};
struct editor_drop {
    struct editor_document document;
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
    ssize_t n = read(fd, (char *)&drop->document + drop->used, sizeof(drop->document) - drop->used);
    if (n < 0 && (errno == EINTR || errno == EAGAIN)) return 0;
    if (n <= 0) return -1;
    drop->used += (size_t)n;
    if (drop->used < sizeof(drop->document)) return 0;
    drop->used = 0;
    return drop->document.path[0] == '/' && !drop->document.path[sizeof(drop->document.path)-1] &&
           desk_identity_valid(drop->document.identity) ? 1 : -1;
}
