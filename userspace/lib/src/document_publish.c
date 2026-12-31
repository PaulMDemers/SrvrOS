#include <srvros/document_selection.h>
#include <srvros/sys.h>

/* Keep the chooser snapshot through overwrite confirmation. A name that
 * appeared during the prompt must not be replaced, even on the same disk. */
int srv_document_publish(const struct srv_document_selection *selection, const char *path,
                         const void *data, size_t length) {
    if (!srv_document_matches(selection, SRV_DOCUMENT_SAVE_AS, 0, path) ||
        (length && !data)) return SRV_FILE_INVALID;
    const struct srv_document_snapshot *s = &selection->snapshots[0];
    struct srv_file_change change = {
        .abi_version = SRV_ABI_VERSION, .struct_size = sizeof(change),
        .operation = SRV_FILE_PUBLISH, .path = path, .data = data, .length = length,
        .expected_device = s->identity.device, .expected_inode = s->identity.inode,
        .expected_size = s->size, .expected_mtime = s->modified
    };
    return (int)srv_file_change(&change);
}
