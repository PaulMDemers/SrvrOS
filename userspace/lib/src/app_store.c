#include <srvros/app_store.h>
#include <srvros/profile_paths.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define STORE_SUFFIX "/srvros/apps"
#define STORE_ENTRIES 256
#define STORE_DEPTH 8
#define STORE_BYTES (32u * 1024u * 1024u)
#define GENERATION_BYTES 40

struct copy_budget {
    unsigned count;
    uint64_t bytes;
    char paths[STORE_ENTRIES][SRV_BUNDLE_PATH];
};

static int joined(char *out, size_t capacity, const char *parent, const char *name) {
    int length = snprintf(out, capacity, "%s/%s", parent, name);
    return length >= 0 && (size_t)length < capacity;
}

static int profile_root(char *out, const char *home) {
    char data[SRV_BUNDLE_PATH];
    if (!srv_profile_path(data, sizeof(data), home, SRV_PROFILE_DATA)) return 0;
    int n = snprintf(out, SRV_BUNDLE_PATH, "%s%s", data, STORE_SUFFIX);
    return n >= 0 && n < SRV_BUNDLE_PATH;
}

static int allowed_id(const char *id) {
    return srv_bundle_id_valid(id) && strncmp(id, "srvros.", 7);
}

/* Walk only real directories. The descriptor anchors subsequent local names. */
static int store_directory(const char *path, int create) {
    char name[SRV_BUNDLE_PATH];
    int directory = open("/", O_RDONLY | O_DIRECTORY);
    if (directory < 0) return -1;
    for (const char *p = path + 1; *p; ) {
        const char *slash = strchr(p, '/');
        size_t length = slash ? (size_t)(slash - p) : strlen(p);
        memcpy(name, p, length);
        name[length] = 0;
        int next = openat(directory, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
        if (next < 0 && errno == ENOENT && create) {
            if (!mkdirat(directory, name, 0700) || errno == EEXIST)
                next = openat(directory, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
        }
        int error = errno;
        close(directory);
        if (next < 0) {
            errno = error;
            return -1;
        }
        directory = next;
        if (!slash) return directory;
        p = slash + 1;
    }
    return directory;
}

static ssize_t read_retry(int fd, void *data, size_t capacity) {
    ssize_t n;
    do { n = read(fd, data, capacity); } while (n < 0 && errno == EINTR);
    return n;
}

static int write_all(int fd, const void *data, size_t length) {
    const char *p = data;
    while (length) {
        ssize_t n = write(fd, p, length);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return 0;
        p += n;
        length -= (size_t)n;
    }
    return 1;
}

static int sync_file(int fd) {
    int result;
    do { result = fsync(fd); } while (result < 0 && errno == EINTR);
    return result == 0;
}

static int copy_file(int input, int directory, const char *name, const struct stat *st, struct copy_budget *budget) {
    if (st->st_size < 0 || (uint64_t)st->st_size > STORE_BYTES - budget->bytes) return 0;
    int output = openat(directory, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, st->st_mode & 0777);
    if (output < 0) return 0;
    unsigned char buffer[4096];
    uint64_t left = (uint64_t)st->st_size;
    int ok = 1;
    while (left) {
        size_t limit = left < sizeof(buffer) ? (size_t)left : sizeof(buffer);
        ssize_t n = read_retry(input, buffer, limit);
        if (n <= 0 || !write_all(output, buffer, (size_t)n)) {
            ok = 0;
            break;
        }
        left -= (size_t)n;
    }
    if (ok) ok = read_retry(input, buffer, 1) == 0 && sync_file(output);
    if (close(output)) ok = 0;
    if (ok) budget->bytes += (uint64_t)st->st_size;
    return ok;
}

static int record_path(struct copy_budget *budget, const char *prefix, const char *name, char *path) {
    if (!srv_bundle_relative(name) || budget->count == STORE_ENTRIES ||
        !joined(path, SRV_BUNDLE_PATH, prefix, name)) return 0;
    for (unsigned i = 0; i < budget->count; i++)
        if (!strcasecmp(budget->paths[i], path)) return 0;
    strcpy(budget->paths[budget->count++], path);
    return 1;
}

static int copy_tree(int source, int destination, const char *prefix, unsigned depth, struct copy_budget *budget) {
    DIR *dir = fdopendir(source);
    if (!dir) {
        close(source);
        return 0;
    }
    int ok = 1;
    while (ok) {
        errno = 0;
        struct dirent *item = readdir(dir);
        if (!item) {
            ok = !errno;
            break;
        }
        if (!strcmp(item->d_name, ".") || !strcmp(item->d_name, "..")) continue;
        char path[SRV_BUNDLE_PATH];
        if (!record_path(budget, prefix, item->d_name, path)) {
            ok = 0;
            break;
        }
        int input = openat(dirfd(dir), item->d_name, O_RDONLY | O_NONBLOCK | O_NOFOLLOW);
        struct stat st;
        if (input < 0) {
            ok = 0;
        } else if (fstat(input, &st)) {
            ok = 0;
        } else if (S_ISDIR(st.st_mode)) {
            int output = -1;
            if (depth < STORE_DEPTH && !mkdirat(destination, item->d_name, 0700))
                output = openat(destination, item->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
            ok = output >= 0 && copy_tree(input, output, path, depth + 1, budget);
            if (output >= 0) {
                if (close(output)) ok = 0;
                input = -1; /* The directory stream closed this descriptor. */
            }
        } else ok = S_ISREG(st.st_mode) && copy_file(input, destination, item->d_name, &st, budget);
        if (input >= 0 && close(input)) ok = 0;
    }
    if (closedir(dir)) ok = 0;
    return ok;
}

static int generation_valid(const char *name) {
    size_t length = strlen(name);
    if (length >= GENERATION_BYTES || strncmp(name, "g-", 2) || !srv_bundle_named(name)) return 0;
    for (size_t i = 2; i < length - 4; i++) {
        char c = name[i];
        if (c != '-' && !(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'f')) return 0;
    }
    return length > 6;
}

enum srv_bundle_result srv_bundle_find_profile(const char *home, const char *id, struct srv_bundle *out) {
    char store[SRV_BUNDLE_PATH], app[SRV_BUNDLE_PATH], marker[SRV_BUNDLE_PATH];
    if (!allowed_id(id) || !profile_root(store, home) || !joined(app, sizeof(app), store, id) ||
        !joined(marker, sizeof(marker), app, "active")) return SRV_BUNDLE_INVALID;
    int fd = open(marker, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return errno == ENOENT ? SRV_BUNDLE_MISSING : SRV_BUNDLE_IO;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode)) {
        close(fd);
        return SRV_BUNDLE_INVALID;
    }
    char generation[GENERATION_BYTES + 1] = {0};
    size_t used = 0;
    ssize_t got = -1;
    while (used < sizeof(generation) && (got = read_retry(fd, generation + used, sizeof(generation) - used)) > 0)
        used += (size_t)got;
    int ok = used > 0 && used < sizeof(generation) && got == 0 &&
        generation[used - 1] == '\n' && !memchr(generation, 0, used);
    if (close(fd)) ok = 0;
    if (!ok) return SRV_BUNDLE_INVALID;
    generation[used - 1] = 0;
    char root[SRV_BUNDLE_PATH];
    if (!generation_valid(generation) || !joined(root, sizeof(root), app, generation)) return SRV_BUNDLE_INVALID;
    struct srv_bundle bundle;
    if (srv_bundle_open(root, &bundle) != SRV_BUNDLE_OK || strcmp(id, bundle.id)) return SRV_BUNDLE_INVALID;
    *out = bundle;
    return SRV_BUNDLE_OK;
}

enum srv_bundle_result srv_bundle_catalog_documents(const char *home, const char *path,
                                                    struct srv_bundle_catalog *out) {
    char directory[SRV_BUNDLE_PATH];
    if (!profile_root(directory, home)) return SRV_BUNDLE_INVALID;
    struct srv_bundle_catalog catalog = {0};
    DIR *dir = opendir(directory);
    if (!dir) {
        if (errno != ENOENT) return SRV_BUNDLE_IO;
        *out = catalog;
        return SRV_BUNDLE_OK;
    }
    enum srv_bundle_result result = SRV_BUNDLE_OK;
    for (unsigned scanned = 0; ; scanned++) {
        errno = 0;
        struct dirent *item = readdir(dir);
        if (!item) {
            if (errno) result = SRV_BUNDLE_IO;
            break;
        }
        if (scanned == SRV_BUNDLE_LOOKUP_MAX) break;
        struct srv_bundle bundle;
        if (!allowed_id(item->d_name) || srv_bundle_find_profile(home, item->d_name, &bundle) != SRV_BUNDLE_OK) continue;
        if (path && !srv_bundle_accepts_document(&bundle, path)) continue;
        unsigned n = 0;
        while (n < catalog.count && strcmp(catalog.items[n].id, bundle.id) < 0) n++;
        if (n == SRV_BUNDLE_PROFILE_MAX) continue;
        if (catalog.count < SRV_BUNDLE_PROFILE_MAX) catalog.count++;
        memmove(catalog.items + n + 1, catalog.items + n,
            (catalog.count - n - 1) * sizeof(catalog.items[0]));
        strcpy(catalog.items[n].id, bundle.id);
        strcpy(catalog.items[n].name, bundle.name);
    }
    if (closedir(dir)) result = SRV_BUNDLE_IO;
    if (result == SRV_BUNDLE_OK) *out = catalog;
    return result;
}

enum srv_bundle_result srv_bundle_catalog_profile(const char *home, struct srv_bundle_catalog *out) {
    return srv_bundle_catalog_documents(home, NULL, out);
}

static int defaults_directory(const char *home, int create) {
    char config[SRV_BUNDLE_PATH], directory[SRV_BUNDLE_PATH];
    if (!home || !strcmp(home, "/") || !srv_profile_path(config, sizeof(config), home, SRV_PROFILE_CONFIG) ||
        !joined(directory, sizeof(directory), config, "srvros/handlers")) return -1;
    return store_directory(directory, create);
}

int srv_bundle_document_default(const char *home, const char *path, char id[SRV_BUNDLE_ID]) {
    char extension[SRV_BUNDLE_EXTENSION];
    if (!srv_bundle_document_extension(path, extension)) return 0;
    int directory = defaults_directory(home, 0);
    if (directory < 0) return 0;
    int fd = openat(directory, extension, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    close(directory);
    if (fd < 0) return 0;
    struct stat st;
    char record[SRV_BUNDLE_ID + 1];
    size_t used = 0;
    ssize_t got = -1;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode))
        while (used < sizeof(record) && (got = read_retry(fd, record + used, sizeof(record) - used)) > 0)
            used += (size_t)got;
    if (close(fd) || got || !used || record[used - 1] != '\n' || memchr(record, 0, used)) return 0;
    record[used - 1] = 0;
    if (!srv_bundle_id_valid(record)) return 0;
    memcpy(id, record, used);
    return 1;
}

int srv_bundle_set_document_default(const char *home, const char *path, const char *id) {
    char extension[SRV_BUNDLE_EXTENSION];
    if (!srv_bundle_document_extension(path, extension) || (*id && !srv_bundle_id_valid(id))) return 0;
    int directory = defaults_directory(home, 1);
    if (directory < 0) return 0;
    if (!*id) {
        int ok = !unlinkat(directory, extension, 0) || errno == ENOENT;
        close(directory);
        return ok;
    }
    struct timespec now;
    char temporary[64];
    int fd = -1;
    if (!clock_gettime(CLOCK_MONOTONIC, &now)) {
        for (unsigned attempt = 0; attempt < 32; attempt++) {
            snprintf(temporary, sizeof(temporary), ".default-%lx-%lx-%lx-%u", (unsigned long)getpid(),
                     (unsigned long)now.tv_sec, (unsigned long)now.tv_nsec, attempt);
            fd = openat(directory, temporary, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
            if (fd >= 0 || errno != EEXIST) break;
        }
    }
    int ok = 0;
    if (fd >= 0) {
        ok = write_all(fd, id, strlen(id)) && write_all(fd, "\n", 1) && sync_file(fd);
        if (close(fd)) ok = 0;
        if (ok) ok = !renameat(directory, temporary, directory, extension);
        if (!ok) unlinkat(directory, temporary, 0);
    }
    close(directory);
    return ok;
}

static int stage_directory(int app, char *generation) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now)) return -1;
    uint64_t stamp = (uint64_t)now.tv_sec * 1000000000 + (uint64_t)now.tv_nsec;
    for (unsigned attempt = 0; attempt < 32; attempt++) {
        snprintf(generation, GENERATION_BYTES, "g-%llx-%lx.app", (unsigned long long)(stamp + attempt),
                 (unsigned long)getpid());
        if (!mkdirat(app, generation, 0700))
            return openat(app, generation, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
        if (errno != EEXIST) break;
    }
    return -1;
}

static int publish(int app, const char *generation) {
    char pending[GENERATION_BYTES + 8], text[GENERATION_BYTES + 1];
    snprintf(pending, sizeof(pending), ".active-%s", generation);
    int length = snprintf(text, sizeof(text), "%s\n", generation);
    int fd = openat(app, pending, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    if (fd < 0) return 0;
    int ok = write_all(fd, text, (size_t)length) && sync_file(fd);
    if (close(fd)) ok = 0;
    /* A possibly published version is retained even when the backend refuses
       to confirm replacement. Readers only follow a complete active record. */
    return ok && !renameat(app, pending, app, "active");
}

enum srv_bundle_result srv_bundle_install(const char *home, const struct srv_bundle *source,
                                          struct srv_bundle *installed) {
    char store[SRV_BUNDLE_PATH], app_path[SRV_BUNDLE_PATH], root[SRV_BUNDLE_PATH], generation[GENERATION_BYTES];
    if (!allowed_id(source->id) || !profile_root(store, home) ||
        !joined(app_path, sizeof(app_path), store, source->id) || !strcmp(home, "/")) return SRV_BUNDLE_INVALID;
    struct stat st;
    if (lstat(home, &st) || !S_ISDIR(st.st_mode)) return SRV_BUNDLE_IO;
    int app = store_directory(app_path, 1);
    if (app < 0) return SRV_BUNDLE_IO;
    int destination = stage_directory(app, generation);
    struct copy_budget *budget = calloc(1, sizeof(*budget));
    int ok = destination >= 0 && budget && joined(root, sizeof(root), app_path, generation);
    if (ok) {
        int input = open(source->root, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
        ok = input >= 0 && copy_tree(input, destination, "", 0, budget);
    }
    free(budget);
    if (destination >= 0 && close(destination)) ok = 0;
    struct srv_bundle version;
    enum srv_bundle_result result = SRV_BUNDLE_IO;
    if (ok) {
        if (srv_bundle_open(root, &version) != SRV_BUNDLE_OK || strcmp(source->id, version.id))
            result = SRV_BUNDLE_INVALID;
        else if (!stat(version.executable, &st) &&
                 ((st.st_mode & 0111) || !chmod(version.executable, (st.st_mode & 0777) | 0111)) &&
                 publish(app, generation))
            result = SRV_BUNDLE_OK;
    }
    close(app);
    if (result == SRV_BUNDLE_OK) *installed = version;
    return result;
}
