#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __SRVROS__
#include <srvros/sys.h>
#endif
#include "runtime.h"

#define LEASE ".srvros-wayland"
#define PREFIX "wl-run-"
#define RECORD_SIZE 80

static int private_entry(int parent, const char *name, int fd, mode_t mode) {
    struct stat held, named;
    return !fstat(fd, &held) && !fstatat(parent, name, &named, AT_SYMLINK_NOFOLLOW) &&
           held.st_dev == named.st_dev && held.st_ino == named.st_ino &&
           (named.st_mode & (S_IFMT | 07777)) == mode && named.st_uid == geteuid() &&
           (!S_ISREG(mode) || named.st_nlink == 1);
}

static int acquire(int fd) {
    struct flock lock = {.l_type = F_WRLCK, .l_whence = SEEK_SET};
    return fcntl(fd, F_SETLK, &lock);
}

static int record(char *buf, const char *name, long pid) {
    return snprintf(buf, RECORD_SIZE, "SrvrOS Wayland v1 %s %ld\n", name, pid);
}

/* Leave the lease invalid until spawn succeeds. A crash during setup must
 * never let another launcher collect a directory with an unknown child. */
int runtime_record(struct runtime *runtime, pid_t child) {
    char buf[RECORD_SIZE];
    int n = record(buf, strrchr(runtime->path, '/') + 1, child);
    return n > 0 && n < RECORD_SIZE && write(runtime->lease, buf, n) == n ? 0 : -1;
}

static int abandoned(int fd, const char *name) {
    char buf[RECORD_SIZE], expected[RECORD_SIZE];
    struct stat st;
    if (fstat(fd, &st) || st.st_size <= 0 || st.st_size >= RECORD_SIZE) return 0;
    ssize_t n = read(fd, buf, sizeof(buf));
    if (n != st.st_size) return 0;
    buf[n] = 0;
    const char *space = strrchr(buf, ' ');
    if (!space) return 0;
    errno = 0;
    long pid = strtol(space + 1, NULL, 10);
    if (errno || pid <= 0 || (pid_t)pid != pid ||
        record(expected, name, pid) != n || memcmp(buf, expected, n)) return 0;
    /* The bridge may have died while its client was still using the path.
     * An inaccessible process or a reused PID is grounds to defer cleanup. */
#ifdef __SRVROS__
    struct srv_process_info info;
    return srv_proc_list(SRV_PROC_LIST_BY_PID | (uint64_t)pid, &info) == 0;
#else
    return kill((pid_t)pid, 0) == -1 && errno == ESRCH;
#endif
}

static int only_lease(DIR *dir) {
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) return errno == 0;
        const char *name = entry->d_name;
        if (strcmp(name, ".") && strcmp(name, "..") && strcmp(name, LEASE)) return 0;
    }
}

static void collect_one(int parent, const char *name) {
    int fd = openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return;
    DIR *dir = fdopendir(fd);
    if (!dir) {
        close(fd);
        return;
    }
    struct stat st;
    if (!private_entry(parent, name, fd, S_IFDIR | 0700) ||
        fstatat(fd, LEASE, &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode) ||
        st.st_uid != geteuid() || st.st_nlink != 1 || (st.st_mode & 07777) != 0600) goto done;

    int lease = openat(fd, LEASE, O_RDWR | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (lease < 0) goto done;
    if (!acquire(lease) && abandoned(lease, name) && only_lease(dir) &&
        private_entry(parent, name, fd, S_IFDIR | 0700) &&
        private_entry(fd, LEASE, lease, S_IFREG | 0600)) {
        if (!unlinkat(fd, LEASE, 0) && private_entry(parent, name, fd, S_IFDIR | 0700))
            unlinkat(parent, name, AT_REMOVEDIR);
    }
    close(lease);
done:
    closedir(dir);
}

static void collect(const char *parent) {
    DIR *dir = opendir(parent);
    if (!dir) return;
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        const char *name = entry->d_name;
        if (strncmp(name, PREFIX, sizeof(PREFIX) - 1)) continue;
        const char *suffix = name + sizeof(PREFIX) - 1;
        if (strlen(suffix) == 6 && strspn(suffix,
                "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") == 6)
            collect_one(dirfd(dir), name);
    }
    closedir(dir);
}

int runtime_create(struct runtime *runtime) {
#ifdef __SRVROS__
    const char *parent = "/fat/tmp";
#else
    const char *parent = getenv("TMPDIR");
    if (!parent) parent = "/tmp";
#endif
    int n = snprintf(runtime->path, sizeof(runtime->path), "%s/" PREFIX "XXXXXX", parent);
    if (*parent != '/' || n < 0 || (size_t)n >= sizeof(runtime->path)) return -1;
    collect(parent);
    if (!mkdtemp(runtime->path)) return -1;
    int fd = open(runtime->path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0 || !private_entry(AT_FDCWD, runtime->path, fd, S_IFDIR | 0700)) {
        if (fd >= 0) close(fd);
        return -1;
    }
    runtime->directory = fd;
    runtime->lease = openat(fd, LEASE, O_CREAT | O_EXCL | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (runtime->lease < 0 || acquire(runtime->lease) ||
        !private_entry(fd, LEASE, runtime->lease, S_IFREG | 0600)) {
        runtime_remove(runtime);
        return -1;
    }
    return 0;
}

int runtime_remove(struct runtime *runtime) {
    int fd = runtime->directory;
    int result = -1;
    if (runtime->lease >= 0) {
        if (private_entry(fd, LEASE, runtime->lease, S_IFREG | 0600))
            unlinkat(fd, LEASE, 0);
        close(runtime->lease);
    }
    if (private_entry(AT_FDCWD, runtime->path, fd, S_IFDIR | 0700))
        result = rmdir(runtime->path);
    close(fd);
    return result;
}
