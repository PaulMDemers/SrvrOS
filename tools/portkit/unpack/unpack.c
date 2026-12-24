/* Extract a previously verified source tarball to a fresh private directory. */
#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <bzlib.h>
#include <xz.h>
#include <zlib.h>

static const char *archive;
static int source;
static enum { TAR, GZIP, BZIP, XZ } format;
static z_stream gz;
static bz_stream bz;
static struct xz_dec *xz;
static unsigned char input[32768], output[32768];
static size_t in_pos, in_len, pos, len;
static int ended;

static void fail(const char *reason, const char *name)
{
    fprintf(stderr, "unpack: %s: %s\n", reason, name);
    exit(1);
}

/* The ordinary guest heap ends below the stack. GMP alone requests a
 * 64 MiB LZMA2 dictionary. Both decoders free by pointer without a size. */
struct mapping { size_t bytes, reserved; };

void *unpack_map(size_t size)
{
    if (!size || size > SIZE_MAX - sizeof(struct mapping)) return NULL;
    size_t bytes = sizeof(struct mapping) + size;
    struct mapping *m = mmap(NULL, bytes, PROT_READ | PROT_WRITE,
                             MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (m == MAP_FAILED) return NULL;
    m->bytes = bytes;
    return m + 1;
}

void unpack_unmap(void *ptr)
{
    if (!ptr) return;
    struct mapping *m = (struct mapping *)ptr - 1;
    if (munmap(m, m->bytes)) fail("cannot release decoder memory", archive);
}

static void *bz_alloc(void *opaque, int count, int size)
{
    (void)opaque;
    if (count <= 0 || size <= 0 || (size_t)count > SIZE_MAX / (size_t)size) return NULL;
    return unpack_map((size_t)count * size);
}

static void bz_free(void *opaque, void *ptr)
{
    (void)opaque;
    unpack_unmap(ptr);
}

static size_t read_input(void)
{
    in_pos = in_len = 0;
    /* Even a short first read must supply enough bytes for format detection. */
    while (in_len < 6) {
        ssize_t n = read(source, input + in_len, sizeof input - in_len);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) fail("read failed", archive);
        if (!n) break;
        in_len += n;
    }
    return in_len;
}

static void start(void)
{
    source = open(archive, O_RDONLY);
    if (source < 0) fail("cannot open", archive);
    if (read_input() < 6) fail("short archive", archive);
    if (!memcmp(input, "\xFD" "7zXZ\0", 6)) {
        format = XZ;
        xz_crc32_init();
        xz_crc64_init();
        xz = xz_dec_init(XZ_DYNALLOC, 64u * 1024 * 1024);
        if (!xz) fail("cannot initialize xz", archive);
    } else if (!memcmp(input, "BZh", 3)) {
        format = BZIP;
        bz.bzalloc = bz_alloc;
        bz.bzfree = bz_free;
        if (BZ2_bzDecompressInit(&bz, 0, 0) != BZ_OK) fail("cannot initialize bzip2", archive);
    } else if (!memcmp(input, "\x1F\x8B", 2)) {
        format = GZIP;
        if (inflateInit2(&gz, 31) != Z_OK) fail("cannot initialize gzip", archive);
    }
}

/* Never expose an unverified end of stream as a successful EOF. */
static int refill(void)
{
    pos = len = 0;
    while (!len && !ended) {
        if (in_pos == in_len) read_input();
        size_t before = in_pos;
        if (format == TAR) {
            if (!in_len) return 0;
            memcpy(output, input, in_len);
            in_pos = len = in_len;
        } else if (format == XZ) {
            struct xz_buf b = {input, in_pos, in_len, output, 0, sizeof output};
            enum xz_ret rc = xz_dec_run(xz, &b);
            if (rc == XZ_MEM_ERROR) fail("cannot allocate xz dictionary", archive);
            if (rc == XZ_MEMLIMIT_ERROR) fail("xz dictionary exceeds 64 MiB", archive);
            ended = rc == XZ_STREAM_END;
            if (!ended && rc != XZ_OK) fail("bad or unsupported xz stream", archive);
            in_pos = b.in_pos;
            len = b.out_pos;
        } else if (format == BZIP) {
            bz.next_in = (char *)input + in_pos;
            bz.avail_in = in_len - in_pos;
            bz.next_out = (char *)output;
            bz.avail_out = sizeof output;
            int rc = BZ2_bzDecompress(&bz);
            if (rc == BZ_MEM_ERROR) fail("cannot allocate bzip2 workspace", archive);
            ended = rc == BZ_STREAM_END;
            if (!ended && rc != BZ_OK) fail("bad bzip2 stream", archive);
            in_pos = in_len - bz.avail_in;
            len = sizeof output - bz.avail_out;
        } else {
            gz.next_in = input + in_pos;
            gz.avail_in = in_len - in_pos;
            gz.next_out = output;
            gz.avail_out = sizeof output;
            int rc = inflate(&gz, Z_NO_FLUSH);
            ended = rc == Z_STREAM_END;
            if (!ended && rc != Z_OK) fail("bad gzip stream", archive);
            in_pos = in_len - gz.avail_in;
            len = sizeof output - gz.avail_out;
        }
        if (!len && !ended && in_pos == before) fail("truncated stream", archive);
        if (ended && (in_pos != in_len || read_input())) fail("trailing compressed data", archive);
    }
    return len != 0;
}

/* Read metadata, copy directly to an output file, or skip padding. */
static void take(size_t size, char *dst, int fd)
{
    while (size) {
        if (pos == len && !refill()) fail("truncated tar", archive);
        size_t n = len - pos < size ? len - pos : size;
        if (dst) {
            memcpy(dst, output + pos, n);
            dst += n;
        } else if (fd >= 0) {
            ssize_t written = write(fd, output + pos, n);
            if (written < 0 && errno == EINTR) continue;
            if (written <= 0) fail("write failed extracting", archive);
            n = written;
        }
        pos += n;
        size -= n;
    }
}

static size_t octal(const char *s, size_t width)
{
    const char *end = s + width;
    while (s < end && *s == ' ') s++;
    if (s == end || *s < '0' || *s > '7') fail("bad tar number", archive);
    size_t value = 0; /* At most 12 octal digits on a 64-bit target. */
    while (s < end && *s >= '0' && *s <= '7') value = value * 8 + (*s++ - '0');
    while (s < end && (!*s || *s == ' ')) s++;
    if (s != end) fail("bad tar number", archive);
    return value;
}

static void header_name(char *name, const char *h)
{
    size_t prefix = 0;
    if (!memcmp(h + 257, "ustar\0", 6) && h[345]) {
        prefix = strnlen(h + 345, 155);
        memcpy(name, h + 345, prefix);
        name[prefix++] = '/';
    }
    size_t n = strnlen(h, 100);
    memcpy(name + prefix, h, n);
    name[prefix + n] = 0;
}

/* Only path can override tar fields. Reject size and sparse extensions, etc. */
static void extension(char type, size_t size, char *name)
{
    static char data[65536];
    if (!size || size > sizeof data) fail("bad tar extension size", archive);
    take(size, data, -1);
    if (type == 'L') {
        if (size > PATH_MAX || data[size-1] || memchr(data, 0, size-1) || !data[0])
            fail("bad GNU long name", archive);
        memcpy(name, data, size);
        return;
    }
    if (memchr(data, 0, size)) fail("NUL in pax extension", archive);
    char *p = data, *end = data + size;
    while (p < end) {
        char *start = p;
        size_t n = 0;
        while (p < end && *p >= '0' && *p <= '9') {
            n = n * 10 + (*p++ - '0');
            if (n > (size_t)(end - start)) fail("bad pax length", archive);
        }
        if (n < (size_t)(p - start) + 4 || *p++ != ' ' || start[n-1] != '\n')
            fail("bad pax record", archive);
        start[n-1] = 0;
        char *value = strchr(p, '=');
        if (!value) fail("bad pax key", archive);
        *value++ = 0;
        if (type == 'x' && !strcmp(p, "path")) {
            if (*name || !*value || strlen(value) >= PATH_MAX) fail("bad pax path", archive);
            strcpy(name, value);
        } else if (strcmp(p, "comment") && strcmp(p, "atime") && strcmp(p, "mtime") &&
                   strcmp(p, "ctime") && strcmp(p, "uid") && strcmp(p, "gid") &&
                   strcmp(p, "uname") && strcmp(p, "gname")) {
            fail("unsupported pax key", p);
        }
        p = start + n;
    }
}

static void directory(const char *name)
{
    if (!mkdir(name, 0755)) return;
    struct stat st;
    if (errno != EEXIST || lstat(name, &st) || !S_ISDIR(st.st_mode))
        fail("cannot create directory", name);
}

/* Select regular files by exact name after stripping. Keep validation of
 * the entire archive, including entries omitted by this filter. */
static char *selection[4096];
static size_t selected;

static int compare_name(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static void read_names(const char *path)
{
    static char text[256 * 1024 + 1];
    FILE *fp = fopen(path, "rb");
    if (!fp) fail("cannot open file list", path);
    size_t n = fread(text, 1, sizeof(text), fp);
    if (ferror(fp) || fclose(fp) || !n || n == sizeof(text) || memchr(text, 0, n))
        fail("invalid file list", path);
    text[n] = 0;
    char *p = text;
    while (*p) {
        char *end = strchr(p, '\n');
        if (end) *end = 0;
        if (!*p || *p == '/' || strlen(p) >= PATH_MAX || strchr(p, '\r') ||
            selected == sizeof(selection)/sizeof(selection[0]))
            fail("invalid file list", path);
        selection[selected++] = p;
        if (!end) break;
        p = end + 1;
    }
    qsort(selection, selected, sizeof(selection[0]), compare_name);
    for (size_t i = 1; i < selected; i++)
        if (!strcmp(selection[i], selection[i-1])) fail("duplicate in file list", selection[i]);
}

static int wanted(const char *name)
{
    size_t low = 0, high = selected;
    while (low < high) {
        size_t mid = low + (high-low)/2;
        int cmp = strcmp(name, selection[mid]);
        if (cmp < 0) high = mid;
        else if (cmp > 0) low = mid + 1;
        else return 1;
    }
    return 0;
}

static char *member_path(char *name, int dir, int strip, const char *subtree)
{
    size_t size = strlen(name);
    if (!size || *name == '/') fail("unsafe tar path", name);
    if (dir && name[size-1] == '/') name[--size] = 0;
    if (dir && !strcmp(name, ".")) return NULL;
    if (!strncmp(name, "./", 2) && !strip) name += 2;
    /* Validate even the component that will be discarded. */
    for (char *p = name; ; ) {
        size_t n = strcspn(p, "/");
        if (!n || n > NAME_MAX || (n == 2 && !memcmp(p, "..", 2)) ||
            (n == 1 && *p == '.' && !(p == name && strip)))
            fail("unsafe tar path", name);
        for (size_t i = 0; i < n; i++) {
            unsigned char c = p[i];
            if (c < 32 || c == 127 || c == '\\' || c == ':') fail("unsafe tar path", name);
        }
        if (!p[n]) break;
        p += n + 1;
    }
    if (strip) {
        char *slash = strchr(name, '/');
        if (!slash) return NULL;
        name = slash + 1;
    }
    if (selected && (dir || !wanted(name))) return NULL;
    if (subtree) {
        size_t n = strlen(subtree);
        if (strncmp(name, subtree, n) || name[n] != '/') return NULL;
    }
    for (char *p = name; *p; p++) {
        if (*p != '/') continue;
        *p = 0;
        directory(name);
        *p = '/';
    }
    return name;
}

static unsigned extract(int strip, const char *subtree)
{
    static const char zero[512];
    char h[512], name[PATH_MAX] = "";
    unsigned files = 0;
    int pending = 0;
    for (;;) {
        take(512, h, -1);
        if (!memcmp(h, zero, 512)) break;
        unsigned sum = 0;
        for (int i = 0; i < 512; i++)
            sum += i >= 148 && i < 156 ? ' ' : (unsigned char)h[i];
        if (sum != octal(h + 148, 8)) fail("bad tar checksum", archive);
        size_t size = octal(h + 124, 12);
        char type = h[156];
        if (type == 'x' || type == 'g' || type == 'L') {
            if (pending) fail("stacked tar extensions", archive);
            extension(type, size, name);
            pending = type != 'g';
        } else {
            if (!*name) header_name(name, h);
            int dir = type == '5';
            if (type && type != '0' && !dir) fail("unsupported tar member type", name);
            if (dir && size) fail("nonempty directory record", name);
            char *path = member_path(name, dir, strip, subtree);
            if (!path) {
                take(size, NULL, -1);
            } else if (dir) {
                directory(path);
            } else {
                int mode = (octal(h + 100, 8) & 0111) ? 0755 : 0644;
                int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, mode);
                if (fd < 0) fail("cannot create file", path);
                take(size, NULL, fd);
                if (close(fd)) fail("close failed", path);
                files++;
            }
            pending = 0;
            *name = 0;
        }
        take((512 - size % 512) % 512, NULL, -1);
    }
    if (pending) fail("missing member after tar extension", archive);
    /* Require a second zero block and force the decoder through its checksum. */
    do {
        take(512, h, -1);
        if (memcmp(h, zero, 512)) fail("data after tar end", archive);
    } while (pos != len || refill());
    if (selected && selected != files) fail("missing requested file", archive);
    if (!files) fail("no files extracted", archive);
    return files;
}

int main(int argc, char **argv)
{
    int strip = argc > 1 && !strcmp(argv[1], "--strip-components=1");
    int at = 1 + strip;
    const char *subtree = NULL;
    if (at < argc && !strncmp(argv[at], "--subtree=", 10)) subtree = argv[at++] + 10;
    const char *list = NULL;
    if (!subtree && at < argc && !strncmp(argv[at], "--files-from=", 13)) list = argv[at++] + 13;
    if (argc != at + 2 || argv[at][0] == '-' ||
        (subtree && (!*subtree || *subtree == '/' || subtree[strlen(subtree)-1] == '/'))) {
        fprintf(stderr, "usage: unpack [--strip-components=1] [--subtree=DIR|--files-from=PATH] ARCHIVE NEW_DIRECTORY\n");
        return 2;
    }
    if (list) read_names(list);
    archive = argv[at];
    const char *dst = argv[at + 1];
    start();
    if (mkdir(dst, 0700) || chdir(dst)) fail("cannot create new directory", dst);
    unsigned files = extract(strip, subtree);
    if (format == GZIP) inflateEnd(&gz);
    if (format == BZIP) BZ2_bzDecompressEnd(&bz);
    if (format == XZ) xz_dec_end(xz);
    if (close(source)) fail("close failed", archive);
    printf("unpack: extracted %u files to %s\n", files, dst);
    return 0;
}
