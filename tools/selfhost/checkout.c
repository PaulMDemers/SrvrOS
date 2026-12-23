/* Apply the SDK's source adaptations to an actual Git checkout. Run in the
 * volatile /build/sdk workspace on a freshly booted self-hosting image. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/stat.h>
#include <zlib.h>

#define LIMIT (4u * 1024 * 1024)
static unsigned char before[LIMIT], after[LIMIT], edits[LIMIT + 1];
static char *next, *end, *source = "checkout plan";
static unsigned long count, bytes;

static void fail(const char *message)
{
    fprintf(stderr, "checkout: %s (%s)\n", message, source);
    exit(1);
}

static unsigned long load(const char *path, unsigned char *data)
{
    int fd = open(path, O_RDONLY);
    unsigned long n = 0;
    if (fd < 0) fail("open");
    while (n < LIMIT) {
        long r = read(fd, data+n, LIMIT-n > 65536 ? 65536 : LIMIT-n);
        if (r < 0) fail("read");
        if (!r) break;
        n += r;
    }
    if (close(fd) || n >= LIMIT) fail("input size");
    return n;
}

static char *field(char delimiter)
{
    char *p = next;
    while (next < end && *next != delimiter) ++next;
    if (next >= end || next == p) fail("truncated record");
    *next++ = 0;
    return p;
}

static unsigned long number(char delimiter)
{
    char *p = field(delimiter), *tail;
    unsigned long n = strtoul(p, &tail, 10);
    if (*tail || *p < '0' || *p > '9') fail("invalid integer");
    return n;
}

static int create_target(char *dst)
{
    int flags = O_WRONLY|O_TRUNC|O_CREAT;
    int fd = open(dst, flags, 0644);
    if (fd >= 0 || errno != ENOENT) return fd;
    /* Older seeds lack the trust, worker and TLS source directories. */
    for (char *p = dst; *p; p++) {
        if (*p != '/') continue;
        *p = 0;
        if (mkdir(dst, 0755) && errno != EEXIST) fail("cannot create SDK directory");
        *p = '/';
    }
    return open(dst, flags, 0644);
}

static void install(void)
{
    source = field(' ');
    char *dst = field(' ');
    unsigned long size = number(' ');
    unsigned long expected = number(' ');
    unsigned long checksum = number('\n');
    unsigned long used = 0;
    if ((strncmp(source, "/devkit/os/", 11) && strncmp(source, "/out/ports/", 11) &&
         strncmp(source, "/devkit/sdk/mbedtls/", sizeof("/devkit/sdk/mbedtls/")-1)) ||
        *dst == '/' || strstr(dst, "..") || strstr(source, "..") || expected > LIMIT)
        fail("invalid path or size");
    if (load(source, before) != size) fail("checkout size mismatch");
    for (;;) {
        if (end-next < 2) fail("missing edit");
        char op = *next++;
        if (op == 'E') {
            if (*next++ != '\n') fail("invalid end record");
            break;
        }
        if (*next++ != ' ') fail("invalid edit");
        unsigned long offset = op == 'C' ? number(' ') : 0;
        unsigned long n = number('\n');
        if (n > expected-used) fail("output overflow");
        if (op == 'C') {
            if (offset > size || n > size-offset) fail("invalid source span");
            memcpy(after+used, before+offset, n);
            bytes += n;
        } else if (op == 'I' && n <= (unsigned long)(end-next)) {
            memcpy(after+used, next, n);
            next += n;
        } else fail("bad insertion");
        used += n;
    }
    if (used != expected || crc32(0, after, used) != checksum) fail("source adaptation mismatch");
    int fd = create_target(dst);
    if (fd < 0) fail("cannot prepare SDK target");
    for (unsigned long i = 0; i < used;) {
        long n = write(fd, after+i, used-i > 65536 ? 65536 : used-i);
        if (n <= 0) fail("write");
        i += n;
    }
    if (close(fd)) fail("close");
    if (!(++count % 250)) printf("Checkout inputs %lu\n", count);
}

int main(int argc, char **argv)
{
    if (argc != 2 || chdir("/build/sdk")) return 2;
    next = (char *)edits;
    end = next + load(argv[1], edits);
    while (end-next >= 2 && !memcmp(next, "F ", 2)) {
        next += 2;
        install();
    }
    if (end-next < 2 || memcmp(next, "Z ", 2)) fail("missing footer");
    next += 2;
    if (!count || number('\n') != count || next != end) fail("incomplete checkout");
    printf("CHECKOUT_READY %lu files %lu source bytes\n", count, bytes);
    return 0;
}
