/* The regular descriptor path buffers up to 16 MiB. Link larger objects
 * through the same append-only stream API used by the OS image writer. */
#include <srvros/path_limits.h>
#include <srvros/sys.h>

struct elf_output {
    FILE *file;
    long stream;
    unsigned char *buffer;
    size_t length;
    int failed;
};

static long elf_stream_op(struct elf_output *out, unsigned op, const char *path)
{
    struct srv_file_stream_request request = {
        .size = sizeof(request), .version = SRV_FILE_STREAM_VERSION,
        .operation = op, .handle = out->stream, .path = (uintptr_t)path
    };
    if (op == SRV_FILE_STREAM_CREATE_APPEND)
        request.mode = 0600;
    if (op == SRV_FILE_STREAM_APPEND) {
        request.buffer = (uintptr_t)out->buffer;
        request.length = out->length;
    }
    long result = srv_file_stream(&request);
    if (result < 0 || (op == SRV_FILE_STREAM_APPEND && (size_t)result != out->length)) {
        fprintf(stderr, "cc: ELF stream op %u returned %ld\n", op, result);
        out->failed = 1;
    }
    return result;
}

static void elf_flush_chunk(struct elf_output *out)
{
    if (out->length && !out->failed)
        elf_stream_op(out, SRV_FILE_STREAM_APPEND, NULL);
    out->length = 0;
}

static void elf_bytes(struct elf_output *out, const void *data, size_t len)
{
    if (out->file) {
        if (len && fwrite(data, 1, len, out->file) != len) out->failed = 1;
        return;
    }
    while (len && !out->failed) {
        size_t n = SRV_FILE_STREAM_CHUNK - out->length;
        if (n > len) n = len;
        memcpy(out->buffer + out->length, data, n);
        out->length += n;
        if (out->length == SRV_FILE_STREAM_CHUNK) elf_flush_chunk(out);
        data = (const unsigned char *)data + n;
        len -= n;
    }
}
