/* Compile with SrvrOS headers, -ffreestanding and -fvisibility=hidden so the
 * host runtime keeps its own stdio. Count caller lookups instead of timing. */
#define pthread_self test_self
#define read test_read
#include "../userspace/lib/src/posix_stdio.c"
#include <assert.h>

static FILE input;
static unsigned char buffer[64];
static const unsigned char *source;
static size_t left, reads, lookups;
static int fail_read;

pthread_t test_self(void) {
    ++lookups;
    return &input;
}

long srv_futex_wait(uint32_t *address, uint32_t expected, uint64_t timeout) {
    (void)address; (void)expected; (void)timeout;
    abort();
}

long srv_futex_wake(uint32_t *address, uint64_t count) {
    assert(address == (uint32_t *)&input.lock && count == 1 && !input.lock);
    return 0;
}

ssize_t test_read(int fd, void *dst, size_t n) {
    assert(fd == input.fd && input.lock && input.lock_owner == &input);
    ++reads;
    if (!left && fail_read) {
        errno = EIO;
        return -1;
    }
    if (n > left) n = left;
    memcpy(dst, source, n);
    source += n;
    left -= n;
    return (ssize_t)n;
}

static void reset(const void *data, size_t length, size_t capacity) {
    assert(capacity <= sizeof(buffer));
    input = (FILE){.fd = 7, .readable = 1, .buffer = buffer, .buffer_size = capacity,
                   .buffer_mode = capacity ? _IOFBF : _IONBF};
    source = data;
    left = length;
    reads = lookups = fail_read = 0;
}

int main(void) {
    char line[1025];
    static const char bytes[] = "a\0b\n\ncde\nz";
    for (size_t n = 0; n <= 12; ++n) {
        reset(bytes, sizeof(bytes) - 1, n);
        assert(fgets(line, sizeof(line), &input) == line && !memcmp(line, "a\0b\n\0", 5));
        assert(ftell(&input) == 4 && !feof(&input) && !ferror(&input));
        assert(getc(&input) == '\n' && ungetc('\n', &input) == '\n');
        assert(fgets(line, sizeof(line), &input) == line && !strcmp(line, "\n"));
        assert(ungetc(255, &input) == 255);
        assert(fgets(line, 4, &input) == line && !memcmp(line, "\xff" "cd\0", 4));
        assert(ftell(&input) == 7 && getc(&input) == 'e');
        assert(fgets(line, 2, &input) == line && !strcmp(line, "\n"));
        assert(fgets(line, sizeof(line), &input) == line && !strcmp(line, "z"));
        assert(feof(&input) && !ferror(&input) && ftell(&input) == 10);
        assert(!fgets(line, sizeof(line), &input) && line[0] == 'z');
        assert(ungetc('x', &input) == 'x' && !feof(&input) && getc(&input) == 'x');
        assert(!input.lock && !input.lock_depth);
    }

    reset("abc", 3, 2);
    fail_read = 1;
    line[0] = '!';
    assert(!fgets(line, 1, &input) && !reads && line[0] == '!');
    assert(!fgets(line, 0, &input) && errno == EINVAL);
    assert(!fgets(line, 2, NULL) && errno == EBADF);
    assert(fgets(line, sizeof(line), &input) == line && !strcmp(line, "abc"));
    assert(ferror(&input) && !feof(&input) && errno == EIO);
    clearerr(&input);
    assert(!fgets(line, sizeof(line), &input) && ferror(&input) && !feof(&input));
    reset("abc", 3, 3);
    input.readable = 0;
    assert(!fgets(line, 2, &input) && errno == EBADF && ferror(&input) && !reads);

    char long_line[1024];
    memset(long_line, 'q', sizeof(long_line));
    long_line[sizeof(long_line) - 1] = '\n';
    reset(long_line, sizeof(long_line), sizeof(buffer));
    flockfile(&input);
    lookups = 0;
    assert(fgets(line, sizeof(line), &input) == line && line[1024] == 0);
    assert(!memcmp(line, long_line, sizeof(long_line)) && reads == 16 && !input.eof);
    assert(input.lock && input.lock_depth == 1 && lookups == 2);
    funlockfile(&input);
    assert(!input.lock && !input.lock_depth && input.position == 1024);
    return 0;
}
