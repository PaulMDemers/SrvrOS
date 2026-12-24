/* Run only in the smoke test's newly created workspace. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "probe line %d failed: %s (errno %d)\n", __LINE__, #expr, errno); return 1; \
} } while (0)

int main(int argc, char **argv) {
    const off_t offset = 24 * 1024 * 1024;
    const char *path = "/devkit/sdk/output.dat";
    struct stat st;
    char data[8];
    int fd;
    CHECK(argc == 2);
    CHECK(stat("/dev/null", &st) == 0 && S_ISCHR(st.st_mode));
    fd = open("/dev/null", O_RDWR);
    CHECK(fd >= 0 && fstat(fd, &st) == 0 && S_ISCHR(st.st_mode));
    CHECK(write(fd, "test", 4) == 4 && read(fd, data, sizeof(data)) == 0);
    CHECK(close(fd) == 0);
    CHECK(stat("/devkit/bulk/f11999", &st) == 0 && st.st_size == 0);
    if (!strcmp(argv[1], "create")) {
        fd = open(path, O_RDWR | O_CREAT | O_EXCL, 0644);
        CHECK(fd >= 0);
        CHECK(pwrite(fd, "tailxxx", 7, offset) == 7);
        CHECK(ftruncate(fd, offset + 4) == 0);
        CHECK(lseek(fd, 0, SEEK_END) == offset + 4);
        CHECK(write(fd, "!", 1) == 1);
        CHECK(fsync(fd) == 0);
        CHECK(close(fd) == 0);
    } else CHECK(!strcmp(argv[1], "reopen"));
    fd = open(path, O_RDONLY);
    CHECK(fd >= 0 && fstat(fd, &st) == 0 && st.st_size == offset + 5);
    CHECK(pread(fd, data, 8, offset - 3) == 8);
    CHECK(!memcmp(data, "\0\0\0tail!", 8));
    CHECK(close(fd) == 0);
    puts("PORTKIT_STORAGE_OK");
    return 0;
}
