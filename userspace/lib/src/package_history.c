#include <srvros/package_history.h>

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define HISTORY_FILE "history.tsv"
#define HISTORY_PENDING ".history-pending"
#define HISTORY_LIMIT 128
#define LINE_BYTES 384

/* Newest first. Atomic replacement lets a reader use one stable snapshot
 * without acquiring any package, repository or history writer locks. */
struct history {
    char data[HISTORY_LIMIT * LINE_BYTES + 1];
    size_t keep;
};

static int load_history(int dir, struct history *log) {
    int fd = openat(dir, HISTORY_FILE, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return errno == ENOENT;
    struct stat st;
    int ok = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size >= 0 &&
        st.st_size < (off_t)sizeof(log->data);
    size_t used = 0;
    while (ok && used < (size_t)st.st_size) {
        ssize_t n = read(fd, log->data + used, (size_t)st.st_size - used);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) ok = 0;
        else used += (size_t)n;
    }
    if (close(fd) || !ok) return 0;
    log->data[used] = 0;
    /* Validate before displaying any part of a damaged or truncated file. */
    unsigned rows = 0, tabs = 0;
    size_t start = 0;
    for (size_t i = 0; i < used; i++) {
        unsigned char c = log->data[i];
        if (c == '\n') {
            if (tabs != 5 || i - start + 1 >= LINE_BYTES || ++rows > HISTORY_LIMIT) return 0;
            start = i + 1;
            if (rows < HISTORY_LIMIT) log->keep = start;
            tabs = 0;
        } else if (c == '\t') {
            if (++tabs > 5) return 0;
        } else if (c < 32 || c > 126) return 0;
    }
    return start == used;
}

static int write_bytes(int fd, const char *data, size_t length) {
    while (length) {
        ssize_t n = write(fd, data, length);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return 0;
        data += n;
        length -= (size_t)n;
    }
    return 1;
}

static void prepend(int dir, const char *line, size_t length) {
    struct history *log = calloc(1, sizeof(*log));
    if (log && load_history(dir, log)) {
        unlinkat(dir, HISTORY_PENDING, 0);
        int fd = openat(dir, HISTORY_PENDING, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
        if (fd >= 0) {
            int ok = write_bytes(fd, line, length) && write_bytes(fd, log->data, log->keep) && !fsync(fd);
            if (close(fd) || !ok || renameat(dir, HISTORY_PENDING, dir, HISTORY_FILE))
                unlinkat(dir, HISTORY_PENDING, 0);
        }
    }
    free(log);
}

void srv_package_log(const char *home, const char *action, const char *id,
                     const struct srv_package_identity *release, const char *error, const char *detail) {
    int saved = errno;
    char line[LINE_BYTES], stamp[32], version[48] = "-", message[192];
    if (release) {
        id = release->id;
        snprintf(version, sizeof(version), "%s-%u", release->version, release->revision);
    }
    if (!id || !srv_bundle_id_valid(id)) id = "-";
    time_t now = time(NULL);
    struct tm utc;
    if (!gmtime_r(&now, &utc) || !strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%SZ", &utc))
        strcpy(stamp, "-");
    snprintf(message, sizeof(message), "%s", error ? error : detail ? detail : "-");
    for (char *p = message; *p; p++) if (*p < 32 || *p > 126) *p = ' ';
    int n = snprintf(line, sizeof(line), "%s\t%s\t%s\t%s\t%s\t%s\n",
                     stamp, error ? "failed" : "ok", action, id, version, message);
    int dir = n > 0 && (size_t)n < sizeof(line) ? srv_package_repository_directory(home, 1) : -1;
    if (dir >= 0) {
        int lock = openat(dir, ".history-lock", O_RDWR | O_CREAT | O_NOFOLLOW | O_NONBLOCK, 0600);
        if (lock >= 0) {
            struct flock writer = {.l_type = F_WRLCK, .l_whence = SEEK_SET};
            if (!fcntl(lock, F_SETLK, &writer)) prepend(dir, line, (size_t)n);
            close(lock);
        }
        close(dir);
    }
    errno = saved;
}

void srv_package_log_cleanup(const char *home, const struct srv_package_cleanup *cleaned, const char *error) {
    if (!error && !cleaned->generations && !cleaned->pending_markers) return;
    char detail[100];
    snprintf(detail, sizeof(detail), "Removed %u generation(s), %u pending marker(s). Kept %u in use.",
             cleaned->generations, cleaned->pending_markers, cleaned->in_use);
    srv_package_log(home, "clean", NULL, NULL, error, detail);
}

const char *srv_package_history(const char *home, const char *id, int failed) {
    int dir = srv_package_repository_directory(home, 0);
    if (dir < 0 && errno != ENOENT) return "Cannot open package history.";
    struct history *log = calloc(1, sizeof(*log));
    int ok = log && (dir < 0 || load_history(dir, log));
    if (dir >= 0) close(dir);
    if (!ok) {
        free(log);
        return "Cannot read package history.";
    }
    unsigned shown = 0;
    for (char *row = log->data; *row;) {
        char *end = strchr(row, '\n');
        *end = 0;
        char *status = strchr(row, '\t') + 1;
        char *action = strchr(status, '\t') + 1;
        char *package = strchr(action, '\t') + 1;
        size_t length = (size_t)(strchr(package, '\t') - package);
        if ((!failed || !strncmp(status, "failed\t", 7)) &&
            (!id || (strlen(id) == length && !memcmp(package, id, length)))) {
            if (!shown++) puts("Time (UTC)\tResult\tAction\tPackage\tRelease\tDetail");
            puts(row);
        }
        row = end + 1;
    }
    if (!shown) puts("No matching package history.");
    free(log);
    return NULL;
}
