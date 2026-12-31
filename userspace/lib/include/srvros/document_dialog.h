#ifndef SRVROS_DOCUMENT_DIALOG_H
#define SRVROS_DOCUMENT_DIALOG_H
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Private SOCK_SEQPACKET endpoint supplied to each native Wayland client.
 * One synchronous request at a time on the application's UI thread. */
#define SRV_DOCUMENT_DIALOG_ENV "SRVROS_DIALOG_FD"
#define SRV_DOCUMENT_PATH 160
enum srv_document_mode { SRV_DOCUMENT_OPEN = 1, SRV_DOCUMENT_SAVE_AS = 2 };
struct srv_document_message {
    unsigned char version, mode;
    char path[SRV_DOCUMENT_PATH];
};

/* current is an optional absolute document path or a starting directory
 * ending in a slash. A selection transfers only a path. The caller still
 * owns overwrite confirmation and file I/O.
 * Returns 1 on selection, 0 on cancellation, -1 on service failure. */
static inline int srv_document_dialog(enum srv_document_mode mode, const char *current,
                                      char result[SRV_DOCUMENT_PATH]) {
    const char *value = getenv(SRV_DOCUMENT_DIALOG_ENV);
    if (!value || !*value || !result ||
        (mode != SRV_DOCUMENT_OPEN && mode != SRV_DOCUMENT_SAVE_AS)) return -1;
    char *end;
    long fd = strtol(value, &end, 10);
    if (*end || fd < 3 || fd > 65535) return -1;
    struct srv_document_message m = {1, (unsigned char)mode, {0}};
    if (current && strlen(current) < sizeof(m.path)) strcpy(m.path, current);
    ssize_t n;
    do n = write((int)fd, &m, sizeof(m)); while (n < 0 && errno == EINTR);
    if (n != sizeof(m)) return -1;
    do n = read((int)fd, &m, sizeof(m)); while (n < 0 && errno == EINTR);
    if (n != sizeof(m) || m.version != 1 || m.mode != mode || m.path[sizeof(m.path)-1]) return -1;
    if (!m.path[0]) return 0;
    if (strncmp(m.path, "/fat/", 5)) return -1;
    strcpy(result, m.path);
    return 1;
}
#endif
