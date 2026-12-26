/* Exercise sparse anonymous pages above 4 GiB and an ordinary exFAT file
 * larger than 128 MiB. Run from a writable directory with the GCC kernel. */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

static uint32_t data[16384];
static int large_file(int fd) {
    for (unsigned i = 0; i < 2049; i++) {
        data[0] = i;
        data[16383] = ~i;
        if (write(fd, data, sizeof data) != sizeof data) return 1;
    }
    return 0;
}

int main(void) {
    size_t bytes = (size_t)4 << 30;
    volatile unsigned char *p = mmap(NULL, bytes, PROT_READ | PROT_WRITE,
                                     MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
    if (p == MAP_FAILED) return 1;
    for (size_t i = 0; i < bytes; i += 1 << 21) p[i] = (i >> 21) % 251;
    p[bytes-1] = 77;
    for (size_t i = 0; i < bytes; i += 1 << 21)
        if (p[i] != (i >> 21) % 251) return 2;
    if (p[bytes-1] != 77 || munmap((void *)p, bytes)) return 3;
    puts("GCC_MMAP_4G_OK");

    char path[] = "large.XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0) return 4;
    int failed = large_file(fd);
    if (close(fd)) failed = 1;
    if (!failed) {
        fd = open(path, O_RDONLY);
        if (fd < 0) failed = 1;
        else {
            for (unsigned i = 0; i < 2049; i++) {
                if (read(fd, data, sizeof data) != sizeof data ||
                    data[0] != i || data[16383] != ~i) {
                    failed = 1;
                    break;
                }
            }
            if (read(fd, data, 1) != 0) failed = 1;
            if (close(fd)) failed = 1;
        }
    }
    if (unlink(path) || failed) return 5;
    puts("GCC_FILE_128M_PLUS_OK");
    return 0;
}
