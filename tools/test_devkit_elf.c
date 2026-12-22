/* Check the developer linker's append interface without executing target code. */
#include <stdio.h>
#include <string.h>
#include "devkit/elf-output.h"

static unsigned char payload[2*SRV_FILE_STREAM_CHUNK+17], buffer[SRV_FILE_STREAM_CHUNK];
static size_t offset;
static int invalid, short_write;
long srv_file_stream(const struct srv_file_stream_request *r) {
    if (r->version != SRV_FILE_STREAM_VERSION || r->size != sizeof *r ||
        r->operation != SRV_FILE_STREAM_APPEND || r->handle != 5 ||
        !r->length || r->length > sizeof buffer || r->length > sizeof payload - offset ||
        memcmp((void *)(uintptr_t)r->buffer, payload+offset, r->length)) {
        invalid = 1;
        return -1;
    }
    offset += r->length;
    return (long)r->length - short_write;
}
int main(void) {
    for (size_t i=0; i<sizeof payload; ++i) payload[i] = (unsigned char)(i*37);
    struct elf_output out = {.stream=5, .buffer=buffer};
    elf_bytes(&out, NULL, 0);
    elf_bytes(&out, payload, 9);
    elf_bytes(&out, payload+9, sizeof payload-9);
    if (offset != 2*sizeof buffer || out.length != 17) return 1;
    elf_flush_chunk(&out);
    if (out.failed || invalid || offset != sizeof payload) return 2;
    short_write = 1;
    offset = 0;
    elf_bytes(&out, payload, sizeof payload);
    elf_flush_chunk(&out);
    if (!out.failed || invalid || offset != sizeof buffer) return 3;
    return 0;
}
