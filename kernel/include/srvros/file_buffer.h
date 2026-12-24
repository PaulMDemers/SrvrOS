#ifndef SRVROS_FILE_BUFFER_H
#define SRVROS_FILE_BUFFER_H

/* The ordinary writable descriptor owns a contiguous, dirty file image.
 * Bound the memory request even for sparse offsets. Streaming APIs do not
 * use this buffer. Keep the host sync observation decoders in step. */
#define PROCESS_WRITE_BUFFER_MAX (128u * 1024u * 1024u)

#endif
