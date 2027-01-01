#ifndef SRVROS_DOCUMENT_STATE_H
#define SRVROS_DOCUMENT_STATE_H
#include <srvros/document_selection.h>

/* One zero-initialized owner per editable document. Never copy a live state.
 * Save As passes a checked selection. An ordinary save must match the saved
 * path and snapshot. Failure leaves the previous state intact. */
struct srv_document_state {
    char path[SRV_DOCUMENT_PATH];
    struct srv_document_snapshot saved;
    unsigned char *original;
};

#ifdef __cplusplus
extern "C" {
#endif
void srv_document_reset(struct srv_document_state *state);
int srv_document_begin_read(int fd, struct desk_file_identity expected,
                            struct srv_document_snapshot *snapshot);
int srv_document_finish_read(struct srv_document_state *state, const char *path, int fd,
                             const struct srv_document_snapshot *before, const void *bytes, size_t length);
int srv_document_save(struct srv_document_state *state, const char *path,
                      const struct srv_document_selection *selection, const void *bytes, size_t length);
#ifdef __cplusplus
}
#endif
#endif
