#ifndef SRVROS_DOCUMENT_COMMIT_H
#define SRVROS_DOCUMENT_COMMIT_H
#include <srvros/document_identity.h>
#include <srvros/syscall_numbers.h>

#define SRV_DOCUMENT_MAX_BYTES (1024u * 1024u)

/* Optional extended SRV_FILE_PUBLISH. Set change.struct_size to the
 * size of this whole request. Ordinary saves supply expected_size bytes
 * from the last read or save. Save As supplies only the chooser snapshot.
 * The kernel returns the committed snapshot before releasing the gate. */
struct srv_document_commit {
    struct srv_file_change change;
    const void *original;
    struct srv_document_snapshot *receipt;
};
#endif
