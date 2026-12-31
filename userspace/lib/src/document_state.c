#include <srvros/document_state.h>
#include <srvros/document_commit.h>
#include <srvros/sys.h>
#include <sys/stat.h>

void srv_document_reset(struct srv_document_state *state) {
    free(state->original);
    *state = (struct srv_document_state){0};
}

int srv_document_begin_read(int fd, struct desk_file_identity expected,
                            struct srv_document_snapshot *snapshot) {
    struct stat st;
    if (!snapshot || !desk_identity_valid(expected) || fstat(fd, &st) || !S_ISREG(st.st_mode) ||
        !st.st_dev || !st.st_ino || st.st_size < 0 || (uint64_t)st.st_size > SRV_DOCUMENT_MAX_BYTES)
        return -1;
    struct desk_file_identity opened = {st.st_dev, st.st_ino};
    if (expected.device && !desk_identity_equal(expected, opened)) return -1;
    *snapshot = (struct srv_document_snapshot){opened, st.st_size, st.st_mtime};
    return 0;
}

static int stage(struct srv_document_state *next, const char *path, const void *bytes, size_t length) {
    if (!path || path[0] != '/' || strlen(path) >= sizeof(next->path) ||
        (length && !bytes) || length > SRV_DOCUMENT_MAX_BYTES) return -1;
    if (length) {
        next->original = malloc(length);
        if (!next->original) return -1;
        memcpy(next->original, bytes, length);
    }
    strcpy(next->path, path);
    return 0;
}

int srv_document_finish_read(struct srv_document_state *state, const char *path, int fd,
                             const struct srv_document_snapshot *before, const void *bytes, size_t length) {
    struct srv_document_state next = {0};
    if (!state || !before || !before->identity.device || before->size != length ||
        srv_document_begin_read(fd, before->identity, &next.saved) || next.saved.size != length ||
        next.saved.modified != before->modified || stage(&next, path, bytes, length)) return -1;
    srv_document_reset(state);
    *state = next;
    return 0;
}

int srv_document_save(struct srv_document_state *state, const char *path,
                      const struct srv_document_selection *selection, const void *bytes, size_t length) {
    if (!state || !path) return -1;
    const struct srv_document_snapshot *expected = &state->saved;
    if (selection) {
        if (!srv_document_matches(selection, SRV_DOCUMENT_SAVE_AS, 0, path)) return -1;
        expected = &selection->snapshots[0];
    } else if (!expected->identity.device || !expected->identity.inode ||
               (expected->size && !state->original) || strcmp(path, state->path)) return -1;

    /* Allocate before publication. Do not re-resolve the name to learn
     * what to protect on the next save. */
    struct srv_document_state next = {0};
    if (stage(&next, path, bytes, length)) return -1;
    struct srv_document_commit request = {
        .change = {
            .abi_version = SRV_ABI_VERSION, .struct_size = sizeof(request),
            .operation = SRV_FILE_PUBLISH, .path = next.path, .data = next.original, .length = length,
            .expected_device = expected->identity.device, .expected_inode = expected->identity.inode,
            .expected_size = expected->size, .expected_mtime = expected->modified
        },
        .original = selection ? NULL : state->original,
        .receipt = &next.saved
    };
    if (srv_file_change(&request.change) || !next.saved.identity.device ||
        !next.saved.identity.inode || next.saved.size != length) {
        srv_document_reset(&next);
        return -1;
    }
    srv_document_reset(state);
    *state = next;
    return 0;
}
