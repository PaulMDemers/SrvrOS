/* Compare Linux's public DMI identity with the boot catalog. No device probes. */
#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <srvros/machine_profile.h>

enum { FIELD_SIZE = 128 };

static const char *read_field(int dir, const char *name, char value[FIELD_SIZE]) {
    int fd = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return "missing";
    size_t used = 0;
    ssize_t n;
    do {
        n = read(fd, value + used, FIELD_SIZE - used);
        if (n <= 0) break;
        used += (size_t)n;
    } while (used < FIELD_SIZE);
    close(fd);
    if (n < 0) return "missing";
    if (used == FIELD_SIZE) return "malformed";
    if (used && value[used - 1] == '\n') --used;
    if (!used) return "missing";
    for (size_t i = 0; i < used; ++i)
        if (value[i] < ' ' || value[i] > '~') return "malformed";
    value[used] = '\0';
    return NULL;
}

int main(int argc, char **argv) {
    const char *root = NULL, *expect = NULL;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--expect") && !expect && i + 1 < argc &&
            argv[i + 1][0] && argv[i + 1][0] != '-') {
            expect = argv[++i];
        } else if (!root && argv[i][0] && argv[i][0] != '-') {
            root = argv[i];
        } else {
            fputs("Usage: machine_inventory [--expect MODEL] [DMI_DIRECTORY]\n", stderr);
            return 2;
        }
    }

    static const char *const names[] = {"sys_vendor", "product_name", "board_vendor", "board_name"};
    char fields[4][FIELD_SIZE];
    int dir = open(root ? root : "/sys/class/dmi/id", O_RDONLY | O_DIRECTORY);
    const char *error = dir < 0 ? "missing" : NULL;
    for (size_t i = 0; !error && i < 4; ++i)
        error = read_field(dir, names[i], fields[i]);
    if (dir >= 0) close(dir);
    if (error) {
        printf("source=linux-dmi status=%s mode=observation-only\n", error);
        return 1;
    }

    struct machine_detection result = machine_match(fields[0], fields[1], fields[2], fields[3]);
    const char *status = machine_status_name(result.status);
    if (!result.profile) {
        printf("source=linux-dmi status=%s mode=observation-only\n", status);
        return 1;
    }
    int mismatch = expect && strcmp(expect, result.profile->model);
    printf("source=linux-dmi status=%s model=%s input=%s topcase=05ac:%04x "
           "scale_hint=%u mode=observation-only\n",
           mismatch ? "unexpected-model" : status, result.profile->model,
           machine_input_name(result.profile->input),
           (unsigned)result.profile->topcase, (unsigned)result.profile->scale);
    return mismatch;
}
