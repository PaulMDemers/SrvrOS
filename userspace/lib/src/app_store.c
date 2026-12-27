#include <srvros/app_store.h>
#include <srvros/package_history.h>
#include <srvros/profile_paths.h>
#if !__STDC_HOSTED__
#include <srvros/sys.h>
#endif

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>

#define STORE_SUFFIX "/srvros/apps"
#define STORE_ENTRIES 256
#define STORE_DEPTH 8
#define STORE_BYTES (32u * 1024u * 1024u)
#define GENERATION_BYTES SRV_PACKAGE_GENERATION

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

static int finish_group(int store);

static int package_lock(int store, short type) {
    int fd = openat(store, ".install-lock", O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return -1;
    struct flock lock = {.l_type = type, .l_whence = SEEK_SET};
    int result;
    do { result = fcntl(fd, F_SETLKW, &lock); } while (result < 0 && errno == EINTR);
    if (result < 0 || (type == F_WRLCK && !finish_group(store))) {
        close(fd);
        return -1;
    }
    return fd;
}

static int record_path(struct copy_budget *budget, const char *prefix, const char *name, char *path) {
    if (!srv_bundle_relative(name) || !strcasecmp(name, SRV_PACKAGE_RECEIPT) || budget->count == STORE_ENTRIES ||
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

struct activation {
    char current[GENERATION_BYTES], previous[GENERATION_BYTES];
    int legacy;
};

static int generation_valid(const char *name) {
    size_t length = strlen(name);
    if (length >= GENERATION_BYTES || (strncmp(name, "g-", 2) && strncmp(name, "p-", 2)) ||
        !srv_bundle_named(name)) return 0;
    const char *p = name + 2;
    size_t n = strspn(p, "0123456789abcdef");
    if (!n || p[n] != '-') return 0;
    p += n + 1;
    n = strspn(p, "0123456789abcdef");
    return n && !strcmp(p + n, ".app");
}

/* One rename publishes the complete set. Until all per-app markers are
 * materialized, this record takes precedence, including after interruption. */
#define GROUP_RECORD ".package-group"
/* On automatic recovery, previous identifies the expected failed release
 * for replay only. Readers and final activation markers expose no fallback. */
#define GROUP_RESTORE (UINT32_C(1) << 31)
struct group_entry {
    char application[SRV_BUNDLE_ID], current[GENERATION_BYTES], previous[GENERATION_BYTES];
};
struct group_record {
    uint32_t count;
    struct group_entry entries[SRV_PACKAGE_GROUP_MAX];
};

static int read_group(int store, struct group_record *record, int *restoring) {
    if (restoring) *restoring = 0;
    record->count = 0;
    int fd = openat(store, GROUP_RECORD, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return errno == ENOENT;
    struct stat st;
    int ok = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size == sizeof(*record) &&
        read_retry(fd, record, sizeof(*record)) == sizeof(*record);
    if (close(fd) || !ok) return 0;
    int restore = !!(record->count & GROUP_RESTORE);
    if (restoring) *restoring = restore;
    record->count &= ~GROUP_RESTORE;
    /* A mixed update may restore one app and leave new packages active. */
    if (record->count < (restore ? 1u : 2u) || record->count > SRV_PACKAGE_GROUP_MAX) return 0;
    for (unsigned i = 0; i < record->count; i++) {
        const struct group_entry *entry = record->entries + i;
        if (entry->application[SRV_BUNDLE_ID-1] || !allowed_id(entry->application) ||
            entry->current[GENERATION_BYTES-1] || entry->previous[GENERATION_BYTES-1] ||
            !generation_valid(entry->current) || ((restore || *entry->previous) && !generation_valid(entry->previous)) ||
            !strcmp(entry->current, entry->previous)) return 0;
        for (unsigned j = 0; j < i; j++)
            if (!strcmp(entry->application, record->entries[j].application)) return 0;
    }
    return 1;
}

static enum srv_bundle_result read_activation(int app, struct activation *state) {
    *state = (struct activation){0};
    int fd = openat(app, "active", O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return errno == ENOENT ? SRV_BUNDLE_MISSING : SRV_BUNDLE_IO;
    struct stat st;
    char text[2 * GENERATION_BYTES + 1];
    size_t length = 0;
    ssize_t n = -1;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode))
        while (length < sizeof(text) && (n = read_retry(fd, text + length, sizeof(text) - length)) > 0)
            length += (size_t)n;
    if (close(fd) || n || !length || text[length - 1] != '\n' || memchr(text, 0, length))
        return SRV_BUNDLE_INVALID;
    text[--length] = 0;
    char *previous = strchr(text, '\n');
    if (previous) *previous++ = 0;
    if (!generation_valid(text) || (previous && *previous &&
        (!generation_valid(previous) || !strcmp(text, previous)))) return SRV_BUNDLE_INVALID;
    strcpy(state->current, text);
    if (previous) strcpy(state->previous, previous);
    state->legacy = !previous;
    return SRV_BUNDLE_OK;
}

static enum srv_bundle_result open_generation(const char *app, const char *id,
    const char *generation, struct srv_bundle *out) {
    char root[SRV_BUNDLE_PATH];
    if (!joined(root, sizeof(root), app, generation)) return SRV_BUNDLE_INVALID;
    return srv_bundle_open(root, out) == SRV_BUNDLE_OK && !strcmp(id, out->id)
        ? SRV_BUNDLE_OK : SRV_BUNDLE_INVALID;
}

int srv_bundle_launch_lock(const char *home, const char *selector) {
    char store[SRV_BUNDLE_PATH];
    if (!home || !strcmp(home, "/") || !profile_root(store, home)) return SRV_BUNDLE_NO_LOCK;
    if (*selector == '/') {
        size_t length = strlen(store);
        if (strncasecmp(store, selector, length) || selector[length] != '/') return SRV_BUNDLE_NO_LOCK;
    } else if (!allowed_id(selector)) return SRV_BUNDLE_NO_LOCK;
    int directory = store_directory(store, 0);
    if (directory < 0) return errno == ENOENT ? SRV_BUNDLE_NO_LOCK : SRV_BUNDLE_LOCK_ERROR;
    int lock = package_lock(directory, F_RDLCK);
    close(directory);
    return lock < 0 ? SRV_BUNDLE_LOCK_ERROR : lock;
}

static enum srv_bundle_result find_profile(const char *home, const char *id, struct srv_bundle *out,
    struct activation *state) {
    char store[SRV_BUNDLE_PATH], app[SRV_BUNDLE_PATH];
    if (!allowed_id(id) || !profile_root(store, home) || !joined(app, sizeof(app), store, id))
        return SRV_BUNDLE_INVALID;
    int dir = store_directory(store, 0);
    if (dir < 0) return errno == ENOENT ? SRV_BUNDLE_MISSING : SRV_BUNDLE_IO;
    struct group_record record;
    int restoring;
    int ok = read_group(dir, &record, &restoring);
    close(dir);
    if (!ok) return SRV_BUNDLE_IO;
    for (unsigned i = 0; i < record.count; i++) {
        const struct group_entry *entry = record.entries + i;
        if (!strcmp(entry->application, id)) {
            strcpy(state->current, entry->current);
            strcpy(state->previous, restoring ? "" : entry->previous);
            state->legacy = 0;
            return open_generation(app, id, state->current, out);
        }
    }
    int fd = store_directory(app, 0);
    if (fd < 0) return errno == ENOENT ? SRV_BUNDLE_MISSING : SRV_BUNDLE_IO;
    enum srv_bundle_result result = read_activation(fd, state);
    close(fd);
    if (result != SRV_BUNDLE_OK) return result;
    return open_generation(app, id, state->current, out);
}

/* The policy is a local trust pin. A keep line binds precisely one archive
 * to the signer that was current immediately before a rotation. */
/* Only srvpkg writes enrolled pins. Keep enforced revocations on launch
 * even if a signed feed has since expired or the host is offline. */
const char *srv_package_policy_body(const char *text) {
    if (!strncmp(text, SRV_FEED_PREFIX, sizeof(SRV_FEED_PREFIX) - 1)) {
        const char *sig = strchr(text, '\n');
        const char *header = sig ? strchr(sig + 1, '\n') : NULL;
        if (!header || header - text >= 640) return NULL;
        text = header + 1;
    }
    return strlen(text) <= SRV_PUBLISHER_LIMIT ? text : NULL;
}

int srv_package_policy_select(const char *text, int system, const struct srv_package_receipt *receipt,
                              struct srv_publisher_selection *out) {
    text = srv_package_policy_body(text);
    if (!text) return 0;
    const char *prefix = system ? "srvpkg-policy-v1 system " : "srvpkg-policy-v1 profile ";
    size_t length = strlen(prefix);
    if (strncmp(text, prefix, length)) return 0;
    const char *first = text + length;
    if (strspn(first, "0123456789abcdef") != 64 || first[64] != '\n') return 0;
    memset(out, 0, sizeof(*out));
    memcpy(out->owner, first, 64);
    const char *active = first, *chosen = NULL;
    int pending = 0;
    for (const char *p = first + 65; *p; ) {
        const char *end = strchr(p, '\n');
        if (!end) return 0;
        if (!strncmp(p, "revoke ", 7)) {
            char fields[112];
            if (pending || end - p <= 7 || (size_t)(end - p - 7) >= sizeof(fields)) return 0;
            memcpy(fields, p + 7, end - p - 7);
            fields[end - p - 7] = 0;
            char *version = strchr(fields, ' ');
            if (!version) return 0;
            *version++ = 0;
            char *revision = strchr(version, ' ');
            if (!revision) return 0;
            *revision++ = 0;
            if (!srv_bundle_id_valid(fields) || !srv_package_version_valid(version) ||
                !*revision || *revision == '0' || strlen(revision) > 10 ||
                revision[strspn(revision, "0123456789")]) return 0;
            unsigned long number = strtoul(revision, NULL, 10);
            if (number > INT32_MAX) return 0;
            if (receipt && !strcmp(fields, receipt->package.id) &&
                !strcmp(version, receipt->package.version) && number == receipt->package.revision)
                out->revoked = 1;
        } else {
            int keep = !strncmp(p, "keep ", 5);
            if (!keep && strncmp(p, "rotate ", 7)) return 0;
            const char *key = p + (keep ? 5 : 7);
            if (end - key != 64 || strspn(key, "0123456789abcdef") != 64) return 0;
            if (!keep && !memcmp(first, key, 64)) return 0;
            for (const char *q = first + 65; q < p; q = strchr(q, '\n') + 1)
                if (!strncmp(q, p, end - p) && q[end - p] == '\n') return 0;
            if (keep) {
                if (receipt && !memcmp(key, receipt->archive, 64)) chosen = active;
            } else active = key;
            pending = keep;
        }
        p = end + 1;
    }
    memcpy(out->key, chosen ? chosen : active, 64);
    return !pending;
}

/* Losing the signed record must never silently re-enable a raw key. */
int srv_package_feed_required(int keys, const char *owner) {
    char marker[80];
    struct stat st;
    snprintf(marker, sizeof(marker), "%.64s.signed", owner);
    return !fstatat(keys, marker, &st, AT_SYMLINK_NOFOLLOW) || errno != ENOENT;
}

static int policy_allowed(const char *home, const struct srv_package_receipt *receipt) {
    int keys = srv_package_key_directory(home, 0);
    if (keys < 0) return errno == ENOENT;
    char name[80];
    snprintf(name, sizeof(name), "%s.policy", receipt->signer);
    int fd = openat(keys, name, O_RDONLY | O_NONBLOCK | O_NOFOLLOW);
    int missing = fd < 0 && errno == ENOENT;
    int required = srv_package_feed_required(keys, receipt->signer);
    close(keys);
    if (fd < 0) return missing && !required;
    struct stat st;
    int ok = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 &&
        st.st_size <= SRV_FEED_LIMIT;
    char *text = ok ? malloc(st.st_size + 1) : NULL;
    size_t used = 0;
    while (text && used < (size_t)st.st_size) {
        ssize_t n = read_retry(fd, text + used, st.st_size - used);
        if (n <= 0) break;
        used += n;
    }
    close(fd);
    struct srv_publisher_selection selection;
    if (text) text[used] = 0;
    ok = text && used == (size_t)st.st_size && !memchr(text, 0, used) &&
        (!required || !strncmp(text, SRV_FEED_PREFIX, sizeof(SRV_FEED_PREFIX) - 1)) &&
        srv_package_policy_select(text, 0, receipt, &selection) && !selection.revoked;
    free(text);
    return ok;
}

static int read_receipt(const char *bundle, struct srv_package_receipt *receipt);

enum srv_bundle_result srv_bundle_find_profile(const char *home, const char *id, struct srv_bundle *out) {
    struct activation state;
    enum srv_bundle_result result = find_profile(home, id, out, &state);
    if (result != SRV_BUNDLE_OK) return result;
    struct srv_package_receipt receipt;
    int owned = read_receipt(out->root, &receipt);
    return owned < 0 || (owned && !policy_allowed(home, &receipt)) ? SRV_BUNDLE_INVALID : result;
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

static int stage_directory(int app, char prefix, char *generation) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now)) return -1;
    uint64_t stamp = (uint64_t)now.tv_sec * 1000000000 + (uint64_t)now.tv_nsec;
    for (unsigned attempt = 0; attempt < 32; attempt++) {
        snprintf(generation, GENERATION_BYTES, "%c-%llx-%lx.app", prefix, (unsigned long long)(stamp + attempt),
                 (unsigned long)getpid());
        if (!mkdirat(app, generation, 0700))
            return openat(app, generation, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
        if (errno != EEXIST) break;
    }
    return -1;
}

static int publish(int app, const char *generation, const char *previous) {
    char pending[GENERATION_BYTES + 8], text[2 * GENERATION_BYTES + 1];
    snprintf(pending, sizeof(pending), ".active-%s", generation);
    int length = previous ? snprintf(text, sizeof(text), "%s\n%s\n", generation, previous)
        : snprintf(text, sizeof(text), "%s\n", generation);
    struct stat st;
    if (!fstatat(app, pending, &st, AT_SYMLINK_NOFOLLOW) &&
        (!S_ISREG(st.st_mode) || unlinkat(app, pending, 0))) return 0;
    int fd = openat(app, pending, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    if (fd < 0) return 0;
    int ok = write_all(fd, text, (size_t)length) && sync_file(fd);
    if (close(fd)) ok = 0;
    /* A possibly published version is retained even when the backend refuses
       to confirm replacement. Readers only follow a complete active record. */
    return ok && !renameat(app, pending, app, "active");
}

/* Called with the store writer lock. An incomplete flush is retryable. */
static int finish_group(int store) {
    struct group_record record;
    int restoring;
    if (!read_group(store, &record, &restoring)) return 0;
    if (!record.count) return 1;
    for (unsigned i = 0; i < record.count; i++) {
        const struct group_entry *entry = record.entries + i;
        int app = openat(store, entry->application, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
        if (app < 0) return 0;
        struct activation state;
        enum srv_bundle_result found = read_activation(app, &state);
        const char *previous = restoring ? "" : entry->previous;
        int ok = found == SRV_BUNDLE_OK && !strcmp(state.current, entry->current) &&
            !strcmp(state.previous, previous);
        /* An empty previous generation means this was a first installation. */
        if (!ok && ((found == SRV_BUNDLE_MISSING && !*entry->previous) ||
                    (found == SRV_BUNDLE_OK && !strcmp(state.current, entry->previous) &&
                     (!restoring || !strcmp(state.previous, entry->current)))))
            ok = publish(app, entry->current, previous);
        close(app);
        if (!ok) return 0;
    }
    return !unlinkat(store, GROUP_RECORD, 0);
}

static int commit_group(int store, const struct group_record *record) {
    const char *pending = GROUP_RECORD ".pending";
    if (unlinkat(store, pending, 0) && errno != ENOENT) return 0;
    int fd = openat(store, pending, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    if (fd < 0) return 0;
    int ok = write_all(fd, record, sizeof(*record)) && sync_file(fd);
    if (close(fd) || !ok || renameat(store, pending, store, GROUP_RECORD)) return 0;
    /* Readers already see the full set. A later writer can finish this. */
    (void)finish_group(store);
    return 1;
}


enum srv_bundle_result srv_bundle_install(const char *home, const struct srv_bundle *source,
                                          struct srv_bundle *installed) {
    char store[SRV_BUNDLE_PATH], app_path[SRV_BUNDLE_PATH], root[SRV_BUNDLE_PATH], generation[GENERATION_BYTES];
    if (!allowed_id(source->id) || !profile_root(store, home) ||
        !joined(app_path, sizeof(app_path), store, source->id) || !strcmp(home, "/")) return SRV_BUNDLE_INVALID;
    struct stat st;
    if (lstat(home, &st) || !S_ISDIR(st.st_mode)) return SRV_BUNDLE_IO;
    int directory = store_directory(store, 1);
    if (directory < 0) return SRV_BUNDLE_IO;
    int lock = package_lock(directory, F_WRLCK);
    close(directory);
    if (lock < 0) return SRV_BUNDLE_IO;
    struct srv_bundle active;
    enum srv_bundle_result active_result = srv_bundle_find_profile(home, source->id, &active);
    if (active_result != SRV_BUNDLE_MISSING) {
        struct srv_package_receipt receipt;
        if (active_result != SRV_BUNDLE_OK || read_receipt(active.root, &receipt) != 0) {
            close(lock);
            return SRV_BUNDLE_DUPLICATE;
        }
    }
    int app = store_directory(app_path, 1);
    if (app < 0) {
        close(lock);
        return SRV_BUNDLE_IO;
    }
    int destination = stage_directory(app, 'g', generation);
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
                 publish(app, generation, NULL))
            result = SRV_BUNDLE_OK;
    }
    close(app);
    close(lock);
    if (result == SRV_BUNDLE_OK) *installed = version;
    return result;
}

int srv_package_version_valid(const char *version) {
    const char *p = version;
    for (unsigned part = 0; part < 3; part++) {
        const char *start = p;
        while (*p >= '0' && *p <= '9') p++;
        if (p == start || p - start > 9 || (p - start > 1 && *start == '0')) return 0;
        if (part == 2) return !*p;
        if (*p++ != '.') return 0;
    }
    return 0;
}

static int identity_valid(const struct srv_package_identity *item) {
    return memchr(item->id, 0, sizeof(item->id)) && memchr(item->version, 0, sizeof(item->version)) &&
        srv_bundle_id_valid(item->id) && srv_package_version_valid(item->version) &&
        item->revision && item->revision <= INT32_MAX;
}

static int digest_valid(const char *hex) {
    return !hex[64] && strspn(hex, "0123456789abcdef") == 64;
}

static int receipt_valid(const struct srv_package_receipt *receipt) {
    if (!identity_valid(&receipt->package) || !allowed_id(receipt->package.id) || !digest_valid(receipt->archive) ||
        !digest_valid(receipt->signer) || receipt->dependencies > SRV_PACKAGE_DEPENDENCIES) return 0;
    for (unsigned i = 0; i < receipt->dependencies; i++) {
        const struct srv_package_identity *dependency = receipt->requires + i;
        if (!identity_valid(dependency) || !strcmp(dependency->id, receipt->package.id) ||
            !srv_package_range_valid(dependency, receipt->before + i)) return 0;
        for (unsigned j = 0; j < i; j++)
            if (!strcmp(dependency->id, receipt->requires[j].id)) return 0;
    }
    return 1;
}

static const char receipt_format[] = "SRVPKG-RECEIPT-1\n";
static const char range_format[] = "SRVPKG-RECEIPT-2\n";
#define EXACT_RECEIPT_BYTES offsetof(struct srv_package_receipt, before)

static int read_receipt(const char *bundle, struct srv_package_receipt *receipt) {
    int root = store_directory(bundle, 0);
    if (root < 0) return -1;
    int fd = openat(root, SRV_PACKAGE_RECEIPT, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    int error = errno;
    close(root);
    if (fd < 0) return error == ENOENT ? 0 : -1;
    char format[sizeof(receipt_format)];
    struct stat st;
    int ok = !fstat(fd, &st) && S_ISREG(st.st_mode) &&
        read_retry(fd, format, sizeof(format)) == (ssize_t)sizeof(format);
    size_t bytes = sizeof(*receipt);
    if (ok && !memcmp(format, receipt_format, sizeof(format))) {
        bytes = EXACT_RECEIPT_BYTES;
        memset(receipt->before, 0, sizeof(receipt->before));
    } else if (ok && memcmp(format, range_format, sizeof(format))) ok = 0;
    if (ok && st.st_size != (off_t)(sizeof(format) + bytes)) ok = 0;
    size_t used = 0;
    while (ok && used < bytes) {
        ssize_t n = read_retry(fd, (char *)receipt + used, bytes - used);
        if (n <= 0) ok = 0;
        else used += (size_t)n;
    }
    if (close(fd)) ok = 0;
    return ok && receipt_valid(receipt) ? 1 : -1;
}

static int compare_versions(const char *left, uint32_t a, const char *right, uint32_t b) {
    for (unsigned i = 0; i < 3; i++) {
        char *end_left, *end_right;
        unsigned long x = strtoul(left, &end_left, 10);
        unsigned long y = strtoul(right, &end_right, 10);
        if (x != y) return x < y ? -1 : 1;
        if (i < 2) {
            left = end_left + 1;
            right = end_right + 1;
        }
    }
    return (a > b) - (a < b);
}

int srv_package_compare_release(const struct srv_package_identity *a, const struct srv_package_identity *b) {
    return compare_versions(a->version, a->revision, b->version, b->revision);
}

int srv_package_range_valid(const struct srv_package_identity *from, const struct srv_package_bound *before) {
    if (!before->revision) return !*before->version;
    return before->revision <= INT32_MAX && memchr(before->version, 0, sizeof(before->version)) &&
        srv_package_version_valid(before->version) &&
        compare_versions(from->version, from->revision, before->version, before->revision) < 0;
}

int srv_package_satisfies(const struct srv_package_receipt *parent, unsigned index,
                          const struct srv_package_identity *release) {
    if (index >= parent->dependencies) return 0;
    const struct srv_package_identity *from = parent->requires + index;
    const struct srv_package_bound *before = parent->before + index;
    if (strcmp(from->id, release->id)) return 0;
    int order = srv_package_compare_release(from, release);
    if (!before->revision) return !order;
    return order <= 0 && compare_versions(release->version, release->revision, before->version, before->revision) < 0;
}

static enum srv_package_store_result package_scan(const char *home, const char *store,
    const char *application, const char *id, const struct srv_package_receipt *candidate,
    char owner[SRV_BUNDLE_ID], int *unchanged, int rollback,
    const struct srv_package_change *group, unsigned count, const struct srv_bundle *failed) {
    int fd = store_directory(store, 0);
    if (fd < 0) {
        if (errno != ENOENT) return SRV_PACKAGE_STORAGE;
        if (!candidate) return SRV_PACKAGE_MISSING;
        return candidate->dependencies ? SRV_PACKAGE_DEPENDENCY : SRV_PACKAGE_STORED;
    }
    DIR *dir = fdopendir(fd);
    if (!dir) {
        close(fd);
        return SRV_PACKAGE_STORAGE;
    }
    enum srv_package_store_result result = SRV_PACKAGE_STORED;
    uint64_t matched = 0;
    int breaks_dependency = 0, target_seen = 0;
    unsigned scanned = 0;
    while (result == SRV_PACKAGE_STORED) {
        errno = 0;
        struct dirent *item = readdir(dir);
        if (!item) {
            if (errno) result = SRV_PACKAGE_STORAGE;
            break;
        }
        if (!allowed_id(item->d_name)) continue;
        if (scanned++ == SRV_BUNDLE_LOOKUP_MAX) {
            result = SRV_PACKAGE_STORAGE;
            break;
        }
        int target = application && !strcmp(application, item->d_name);
        target_seen |= target;
        struct srv_bundle bundle;
        /* A failed launch can leave the manifest or entry unreadable. Only
         * its already authenticated receipt may stand in for that bundle. */
        enum srv_bundle_result found = SRV_BUNDLE_OK;
        if (failed && !strcmp(item->d_name, failed->id)) bundle = *failed;
        else found = find_profile(home, item->d_name, &bundle, &(struct activation){0});
        if (found == SRV_BUNDLE_MISSING) continue;
        if (found != SRV_BUNDLE_OK) {
            result = SRV_PACKAGE_STORAGE;
            break;
        }
        struct srv_package_receipt installed;
        int owned = read_receipt(bundle.root, &installed);
        if (owned < 0) {
            result = SRV_PACKAGE_STORAGE;
            break;
        }
        int same = owned && !strcmp(installed.package.id, id);
        if ((target && !same) || (same && (*owner || (application && !target)))) {
            result = SRV_PACKAGE_CONFLICT;
            break;
        }
        if (!owned) continue;
        if (same) {
            strcpy(owner, bundle.id);
            if (candidate) {
                int order = srv_package_compare_release(&candidate->package, &installed.package);
                if ((!rollback && order < 0) || (!order && strcmp(candidate->archive, installed.archive))) {
                    result = SRV_PACKAGE_CONFLICT;
                    break;
                }
                *unchanged = !order;
            }
        }
        /* Check both forward and reverse pins against the proposed set.
         * Ownership and version checks above always use the real receipt. */
        if (!same) for (unsigned i = 0; i < count; i++) {
            if (!strcmp(group[i].receipt->package.id, installed.package.id)) {
                installed = *group[i].receipt;
                break;
            }
        }
        for (unsigned i = 0; candidate && i < candidate->dependencies; i++) {
            if (srv_package_satisfies(candidate, i, &installed.package))
                matched |= UINT64_C(1) << i;
        }
        for (unsigned i = 0; i < installed.dependencies; i++) {
            const struct srv_package_identity *req = installed.requires + i;
            if (!strcmp(req->id, id) && (!candidate || !srv_package_satisfies(&installed, i, &candidate->package)))
                breaks_dependency = 1;
        }
    }
    if (closedir(dir)) result = SRV_PACKAGE_STORAGE;
    if (result != SRV_PACKAGE_STORED) return result;
    if (!candidate && !*owner) return SRV_PACKAGE_MISSING;
    if (candidate && !target_seen && scanned == SRV_BUNDLE_LOOKUP_MAX) return SRV_PACKAGE_STORAGE;
    /* New dependencies have no active receipt for the directory scan.
     * Include their exact releases only for this proposed group. */
    for (unsigned i = 0; candidate && i < count; i++) {
        if (*group[i].active->current) continue;
        const struct srv_package_identity *added = &group[i].receipt->package;
        for (unsigned j = 0; j < candidate->dependencies; j++) {
            if (srv_package_satisfies(candidate, j, added))
                matched |= UINT64_C(1) << j;
        }
    }
    if (breaks_dependency && (candidate || !rollback)) return SRV_PACKAGE_DEPENDENCY;
    if (candidate && candidate->dependencies) {
        uint64_t required = UINT64_MAX >> (64 - candidate->dependencies);
        if (matched != required) return SRV_PACKAGE_DEPENDENCY;
    }
    return result;
}

static int package_paths(const char *home, const char *application, const struct srv_package_receipt *receipt,
    char store[SRV_BUNDLE_PATH]) {
    return home && strcmp(home, "/") && allowed_id(application) && receipt_valid(receipt) &&
        policy_allowed(home, receipt) && profile_root(store, home);
}

enum srv_package_store_result srv_package_check(const char *home, const char *application,
    const struct srv_package_receipt *receipt) {
    char store[SRV_BUNDLE_PATH], owner[SRV_BUNDLE_ID] = {0};
    int unchanged = 0;
    if (!package_paths(home, application, receipt, store)) return SRV_PACKAGE_INVALID;
    if (srv_bundle_find(application, &(struct srv_bundle){0}) != SRV_BUNDLE_MISSING)
        return SRV_PACKAGE_CONFLICT;
    return package_scan(home, store, application, receipt->package.id, receipt, owner, &unchanged, 0, NULL, 0, NULL);
}

/* Clean up an unsuccessful stage while it is still private. A stage left by
 * process termination has no active marker and cannot be discovered. */
static int discard_stage(int parent, const char *name, unsigned depth) {
    if (depth > STORE_DEPTH + 1) return 0;
    int fd = openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (fd < 0) return 0;
    DIR *dir = fdopendir(fd);
    if (!dir) {
        close(fd);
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
        ok = !unlinkat(fd, item->d_name, 0) || discard_stage(fd, item->d_name, depth + 1);
        /* SrvrOS can renumber directory entries after a successful deletion. */
        if (ok) rewinddir(dir);
    }
    if (closedir(dir)) ok = 0;
    return ok && !unlinkat(parent, name, AT_REMOVEDIR);
}

static enum srv_package_store_result stage_package(int app, const char *app_path, const char *application,
    const struct srv_package_receipt *receipt, srv_package_populate populate, void *context, char *generation) {
    char root[SRV_BUNDLE_PATH];
    struct stat st;
    int stage = stage_directory(app, 'p', generation);
    int ok = stage >= 0 && joined(root, sizeof(root), app_path, generation) && populate(context, root);
    enum srv_package_store_result result = SRV_PACKAGE_STORAGE;
    if (ok) {
        struct srv_bundle bundle;
        if (srv_bundle_open(root, &bundle) != SRV_BUNDLE_OK || strcmp(bundle.id, application) ||
            stat(bundle.executable, &st) || !(st.st_mode & 0111)) {
            ok = 0;
            result = SRV_PACKAGE_INVALID;
        }
    }
    if (ok) {
        int fd = openat(stage, SRV_PACKAGE_RECEIPT, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
        int ranges = 0;
        for (unsigned i = 0; i < receipt->dependencies; i++)
            if (receipt->before[i].revision) ranges = 1;
        ok = fd >= 0 && write_all(fd, ranges ? range_format : receipt_format, sizeof(receipt_format)) &&
            write_all(fd, receipt, ranges ? sizeof(*receipt) : EXACT_RECEIPT_BYTES) && sync_file(fd);
        if (fd >= 0 && close(fd)) ok = 0;
    }
    if (stage >= 0 && close(stage)) ok = 0;
    if (!ok && stage >= 0) discard_stage(app, generation, 0);
    return ok ? SRV_PACKAGE_STORED : result;
}

/* Outside the payload and bound to a specific first activation. An
 * interrupted stage, older installation or unreadable mark grants nothing. */
static int forget_dependency(int app) {
    return !unlinkat(app, ".dependency", 0) || errno == ENOENT;
}

static int dependency_mark(int app, const char *generation, const struct srv_package_receipt *receipt,
                           int create) {
    char record[GENERATION_BYTES + SRV_BUNDLE_ID + 140], saved[sizeof(record)];
    int n = snprintf(record, sizeof(record), "%s\n%s\n%s\n%s\n", generation,
                     receipt->package.id, receipt->signer, receipt->archive);
    if (n < 0 || (size_t)n >= sizeof(record)) return 0;
    if (create && !forget_dependency(app)) return 0;
    int flags = create ? O_WRONLY | O_CREAT | O_EXCL : O_RDONLY | O_NONBLOCK;
    int fd = openat(app, ".dependency", flags | O_NOFOLLOW, 0600);
    if (fd < 0) return 0;
    struct stat st;
    int ok = create ? write_all(fd, record, n) && sync_file(fd) :
        !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size == n &&
        read_retry(fd, saved, sizeof(saved)) == n && !memcmp(record, saved, n);
    return !close(fd) && ok;
}

static enum srv_package_store_result install_package(const char *home, const char *application,
    const struct srv_package_receipt *receipt, srv_package_populate populate, void *context,
    struct srv_package_listing *expected, int dependency) {
    char store[SRV_BUNDLE_PATH], app_path[SRV_BUNDLE_PATH], owner[SRV_BUNDLE_ID] = {0};
    if (!package_paths(home, application, receipt, store) ||
        !joined(app_path, sizeof(app_path), store, application)) return SRV_PACKAGE_INVALID;
    struct stat st;
    if (lstat(home, &st) || !S_ISDIR(st.st_mode)) return SRV_PACKAGE_STORAGE;
    int directory = store_directory(store, 1);
    if (directory < 0) return SRV_PACKAGE_STORAGE;
    int lock = package_lock(directory, F_WRLCK);
    close(directory);
    if (lock < 0) return SRV_PACKAGE_STORAGE;
    int unchanged = 0;
    enum srv_package_store_result result = srv_bundle_find(application, &(struct srv_bundle){0}) == SRV_BUNDLE_MISSING
        ? package_scan(home, store, application, receipt->package.id, receipt, owner, &unchanged, 0, NULL, 0, NULL)
        : SRV_PACKAGE_CONFLICT;
    if (expected && result == SRV_PACKAGE_STORED && (unchanged || !*owner ||
        strcmp(expected->application, application) || strcmp(expected->package.id, receipt->package.id) ||
        strcmp(expected->signer, receipt->signer) ||
        srv_package_compare_release(&receipt->package, &expected->package) <= 0))
        result = SRV_PACKAGE_CONFLICT;
    /* An explicit reinstall also promotes an identical dependency. */
    if (result == SRV_PACKAGE_STORED && unchanged && !dependency) {
        int app = store_directory(app_path, 0);
        if (app < 0 || !forget_dependency(app)) result = SRV_PACKAGE_STORAGE;
        if (app >= 0) close(app);
    }
    if (result != SRV_PACKAGE_STORED || unchanged) {
        close(lock);
        return result;
    }

    char generation[GENERATION_BYTES];
    int app = store_directory(app_path, 1);
    struct activation active = {0};
    int can_stage = app >= 0 && (!*owner || read_activation(app, &active) == SRV_BUNDLE_OK);
    /* A manual replacement, rollback or removal during the download wins. */
    if (expected && (!can_stage || strcmp(active.current, expected->current) ||
                     strcmp(active.previous, expected->previous))) {
        if (app >= 0) close(app);
        close(lock);
        return SRV_PACKAGE_CONFLICT;
    }
    result = can_stage ? stage_package(app, app_path, application, receipt, populate, context, generation)
                       : SRV_PACKAGE_STORAGE;
    if (result == SRV_PACKAGE_STORED) {
        result = SRV_PACKAGE_STORAGE;
        int marked = dependency && !*owner ? dependency_mark(app, generation, receipt, 1)
                                            : forget_dependency(app);
        if (marked && publish(app, generation, active.current)) {
            result = SRV_PACKAGE_STORED;
            if (expected) {
                expected->package = receipt->package;
                strcpy(expected->previous, active.current);
                strcpy(expected->current, generation);
            } else {
                const char *action = *owner ? "upgrade" : dependency ? "install-dependency" : "install";
                srv_package_log(home, action, NULL, &receipt->package, NULL, NULL);
            }
        }
    }
    if (app >= 0) close(app);
    close(lock);
    return result;
}

enum srv_package_store_result srv_package_install(const char *home, const char *application,
    const struct srv_package_receipt *receipt, srv_package_populate populate, void *context) {
    return install_package(home, application, receipt, populate, context, NULL, 0);
}

enum srv_package_store_result srv_package_install_dependency(const char *home, const char *application,
    const struct srv_package_receipt *receipt, srv_package_populate populate, void *context) {
    return install_package(home, application, receipt, populate, context, NULL, 1);
}

enum srv_package_store_result srv_package_upgrade(const char *home, const char *application,
    const struct srv_package_receipt *receipt, srv_package_populate populate, void *context,
    struct srv_package_listing *expected) {
    if (!expected) return SRV_PACKAGE_INVALID;
    return install_package(home, application, receipt, populate, context, expected, 0);
}

enum srv_package_store_result srv_package_remove(const char *home, const char *id) {
    char store[SRV_BUNDLE_PATH], owner[SRV_BUNDLE_ID] = {0}, app_path[SRV_BUNDLE_PATH];
    if (!allowed_id(id) || !home || !strcmp(home, "/") || !profile_root(store, home))
        return SRV_PACKAGE_INVALID;
    int directory = store_directory(store, 0);
    if (directory < 0) return errno == ENOENT ? SRV_PACKAGE_MISSING : SRV_PACKAGE_STORAGE;
    int lock = package_lock(directory, F_WRLCK);
    close(directory);
    if (lock < 0) return SRV_PACKAGE_STORAGE;
    int unchanged = 0;
    enum srv_package_store_result result = package_scan(home, store, NULL, id, NULL, owner, &unchanged, 0, NULL, 0, NULL);
    if (result == SRV_PACKAGE_STORED) {
        int app = joined(app_path, sizeof(app_path), store, owner) ? store_directory(app_path, 0) : -1;
        if (app < 0 || unlinkat(app, "active", 0)) result = SRV_PACKAGE_STORAGE;
        else forget_dependency(app);
        if (app >= 0) close(app);
    }
    close(lock);
    return result;
}

static int listing_order(const void *left, const void *right) {
    const struct srv_package_listing *a = left, *b = right;
    return strcmp(a->package.id, b->package.id);
}

static enum srv_package_store_result list_locked(const char *home, DIR *dir, struct srv_package_inventory *out) {
    out->count = 0;
    enum srv_package_store_result result = SRV_PACKAGE_STORED;
    unsigned scanned = 0;
    while (result == SRV_PACKAGE_STORED) {
        errno = 0;
        struct dirent *item = readdir(dir);
        if (!item) {
            if (errno) result = SRV_PACKAGE_STORAGE;
            break;
        }
        if (!allowed_id(item->d_name)) continue;
        if (scanned++ == SRV_BUNDLE_LOOKUP_MAX) {
            result = SRV_PACKAGE_STORAGE;
            break;
        }
        struct srv_bundle bundle;
        struct activation active;
        enum srv_bundle_result found = find_profile(home, item->d_name, &bundle, &active);
        if (found == SRV_BUNDLE_MISSING) continue;
        struct srv_package_receipt receipt;
        int owned = found == SRV_BUNDLE_OK ? read_receipt(bundle.root, &receipt) : -1;
        if (owned < 0 || (!owned && !strncmp(active.current, "p-", 2))) result = SRV_PACKAGE_STORAGE;
        if (owned > 0) {
            struct srv_package_listing *entry = out->items + out->count++;
            entry->package = receipt.package;
            strcpy(entry->application, bundle.id);
            strcpy(entry->signer, receipt.signer);
            strcpy(entry->current, active.current);
            strcpy(entry->previous, active.previous);
        }
    }
    if (result != SRV_PACKAGE_STORED) return result;
    qsort(out->items, out->count, sizeof(out->items[0]), listing_order);
    for (unsigned i = 1; i < out->count; i++)
        if (!listing_order(out->items + i - 1, out->items + i)) return SRV_PACKAGE_CONFLICT;
    return result;
}

static int read_detail(const char *store, const struct srv_package_listing *item,
                       struct srv_package_detail *detail, char *root);

static enum srv_package_store_result read_inventory(const char *home, struct srv_package_inventory *out,
                                                     struct srv_package_detail *details) {
    char store[SRV_BUNDLE_PATH];
    out->count = 0;
    if (!home || !strcmp(home, "/") || !profile_root(store, home)) return SRV_PACKAGE_INVALID;
    int fd = store_directory(store, 0);
    if (fd < 0) return errno == ENOENT ? SRV_PACKAGE_STORED : SRV_PACKAGE_STORAGE;
    int lock = package_lock(fd, F_RDLCK);
    DIR *dir = lock < 0 ? NULL : fdopendir(fd);
    if (!dir) {
        close(fd);
        if (lock >= 0) close(lock);
        return SRV_PACKAGE_STORAGE;
    }
    enum srv_package_store_result result = list_locked(home, dir, out);
    if (closedir(dir)) result = SRV_PACKAGE_STORAGE;
    if (details && result == SRV_PACKAGE_STORED) {
        char root[SRV_BUNDLE_PATH];
        for (unsigned i = 0; i < out->count; i++) {
            if (!read_detail(store, out->items + i, details + i, root)) {
                result = SRV_PACKAGE_INVALID;
                break;
            }
        }
    }
    close(lock);
    return result;
}

enum srv_package_store_result srv_package_list(const char *home, struct srv_package_inventory *out) {
    return read_inventory(home, out, NULL);
}

enum srv_package_store_result srv_package_snapshot(const char *home, struct srv_package_snapshot *out) {
    return read_inventory(home, &out->inventory, out->details);
}

static int generation_receipt(const char *app, const char *id, const char *generation,
                              struct srv_package_receipt *receipt) {
    struct srv_bundle bundle;
    struct stat st;
    return open_generation(app, id, generation, &bundle) == SRV_BUNDLE_OK &&
        !stat(bundle.executable, &st) && (st.st_mode & 0111) && read_receipt(bundle.root, receipt) == 1;
}

/* Only edges within the changed set can introduce a new cycle. An unchanged
 * dependent would still pin the old release and fail the reverse check. */
static int group_acyclic(const struct srv_package_change *changes, unsigned count) {
    unsigned done = 0;
    for (unsigned pass = 0; pass < count; pass++) {
        unsigned before = done;
        for (unsigned i = 0; i < count; i++) {
            if (done & (1u << i)) continue;
            const struct srv_package_receipt *r = changes[i].receipt;
            int ready = 1;
            for (unsigned j = 0; j < r->dependencies; j++)
                for (unsigned k = 0; k < count; k++)
                    if (!(done & (1u << k)) && !strcmp(r->requires[j].id, changes[k].receipt->package.id))
                        ready = 0;
            if (ready) done |= 1u << i;
        }
        if (done == before) break;
    }
    return done == (1u << count) - 1;
}

static enum srv_package_store_result change_group(const char *home, const char *store, int directory,
    struct srv_package_change *changes, unsigned count, srv_package_populate populate,
    struct srv_package_receipt *previous, const struct srv_bundle *failed, int preview) {
    struct group_record record = {.count = count};
    for (unsigned i = 0; i < count; i++) {
        struct srv_package_listing *item = changes[i].active;
        struct group_entry *entry = record.entries + i;
        char path[SRV_BUNDLE_PATH];
        if (!item || !allowed_id(item->application) || !joined(path, sizeof(path), store, item->application))
            return SRV_PACKAGE_INVALID;
        for (unsigned j = 0; j < i; j++)
            if (!strcmp(changes[j].active->package.id, item->package.id) ||
                !strcmp(changes[j].active->application, item->application)) return SRV_PACKAGE_CONFLICT;
        struct srv_bundle bundle;
        struct activation active;
        struct srv_package_receipt installed;
        if (srv_bundle_find(item->application, &bundle) != SRV_BUNDLE_MISSING)
            return SRV_PACKAGE_CONFLICT;
        strcpy(entry->application, item->application);
        enum srv_bundle_result found;
        if (failed && !strcmp(item->application, failed->id)) {
            int app = store_directory(path, 0);
            if (app < 0) return SRV_PACKAGE_STORAGE;
            found = read_activation(app, &active);
            close(app);
            bundle = *failed;
        } else found = find_profile(home, item->application, &bundle, &active);
        if (!*item->current) {
            /* Never replace a package or independently installed app that
             * appeared while the updater was downloading a missing pin. */
            const struct srv_package_receipt *added = changes[i].receipt;
            if (preview || previous || *item->previous || found != SRV_BUNDLE_MISSING ||
                !added || !receipt_valid(added) || !policy_allowed(home, added) || strcmp(added->package.id, item->package.id) ||
                strcmp(added->signer, item->signer)) return SRV_PACKAGE_CONFLICT;
            continue;
        }
        if (found != SRV_BUNDLE_OK ||
            strcmp(active.current, item->current) || strcmp(active.previous, item->previous) ||
            read_receipt(bundle.root, &installed) != 1 || strcmp(installed.signer, item->signer) ||
            strcmp(installed.package.id, item->package.id) ||
            srv_package_compare_release(&installed.package, &item->package)) return SRV_PACKAGE_CONFLICT;
        /* A first installation stays active. Validate its exact activation
         * above, then let the dependency scan see its real requirements. */
        if (failed && !*active.previous) continue;
        strcpy(entry->previous, active.current);
        if (previous) {
            if (!*active.previous) return SRV_PACKAGE_NO_ROLLBACK;
            if (!generation_receipt(path, item->application, active.previous, previous + i))
                return SRV_PACKAGE_INVALID;
            changes[i].receipt = previous + i;
            strcpy(entry->current, active.previous);
        }
        const struct srv_package_receipt *r = changes[i].receipt;
        if (!r || !receipt_valid(r) || !policy_allowed(home, r) || strcmp(r->package.id, item->package.id) ||
            strcmp(r->signer, item->signer) ||
            (failed && srv_package_compare_release(&r->package, &item->package) >= 0) ||
            (!previous && srv_package_compare_release(&r->package, &item->package) <= 0))
            return SRV_PACKAGE_CONFLICT;
    }
    if (failed) {
        /* Only restored releases belong in the proposed graph and journal.
         * Leave dependency ownership and removal to the auto-remove policy. */
        unsigned restored = 0;
        for (unsigned i = 0; i < count; i++) {
            if (!*changes[i].active->previous) continue;
            changes[restored] = changes[i];
            record.entries[restored++] = record.entries[i];
        }
        if (!restored) return SRV_PACKAGE_NO_ROLLBACK;
        memset(record.entries + restored, 0, (count - restored) * sizeof(record.entries[0]));
        record.count = count = restored;
    }
    if (!group_acyclic(changes, count)) return SRV_PACKAGE_DEPENDENCY;
    for (unsigned i = 0; i < count; i++) {
        if (*changes[i].active->current) continue;
        const struct srv_package_receipt *added = changes[i].receipt;
        int needed = 0;
        for (unsigned j = 0; j < count; j++) {
            const struct srv_package_receipt *parent = changes[j].receipt;
            for (unsigned k = 0; k < parent->dependencies; k++) {
                const struct srv_package_identity *pin = parent->requires + k;
                if (strcmp(pin->id, added->package.id)) continue;
                if (!srv_package_satisfies(parent, k, &added->package) || strcmp(parent->signer, added->signer))
                    return SRV_PACKAGE_DEPENDENCY;
                needed = 1;
            }
        }
        if (!needed) return SRV_PACKAGE_DEPENDENCY;
        /* Reserve all new app directories before enforcing the store limit.
         * A directory without an active marker does not expose an app. */
        const char *app = changes[i].active->application;
        if (mkdirat(directory, app, 0700) && errno != EEXIST) return SRV_PACKAGE_STORAGE;
    }
    for (unsigned i = 0; i < count; i++) {
        char owner[SRV_BUNDLE_ID] = {0};
        int unchanged = 0;
        struct srv_package_listing *item = changes[i].active;
        enum srv_package_store_result result = package_scan(home, store, item->application, item->package.id,
            changes[i].receipt, owner, &unchanged, previous != NULL, changes, count, failed);
        if (result != SRV_PACKAGE_STORED) return result;
        if (unchanged || (*item->current ? strcmp(owner, item->application) : *owner))
            return SRV_PACKAGE_CONFLICT;
    }
    if (preview) return SRV_PACKAGE_STORED;
    /* Failed or interrupted private stages are unreachable and eligible
     * for srvpkg clean. Never remove a stage after an uncertain rename. */
    for (unsigned i = 0; !previous && i < count; i++) {
        struct group_entry *entry = record.entries + i;
        char path[SRV_BUNDLE_PATH];
        if (!joined(path, sizeof(path), store, entry->application)) return SRV_PACKAGE_INVALID;
        int app = store_directory(path, 0);
        if (app < 0) return SRV_PACKAGE_STORAGE;
        enum srv_package_store_result result = stage_package(app, path, entry->application,
            changes[i].receipt, populate, changes[i].context, entry->current);
        if (result == SRV_PACKAGE_STORED && !*entry->previous &&
            !dependency_mark(app, entry->current, changes[i].receipt, 1)) result = SRV_PACKAGE_STORAGE;
        close(app);
        if (result != SRV_PACKAGE_STORED) return result;
    }
    if (failed) record.count |= GROUP_RESTORE;
    if (!commit_group(directory, &record)) return SRV_PACKAGE_STORAGE;
    /* Recovery needs the original failed releases to record suspensions. */
    if (failed) return SRV_PACKAGE_STORED;
    for (unsigned i = 0; i < count; i++) {
        struct srv_package_listing *item = changes[i].active;
        item->package = changes[i].receipt->package;
        strcpy(item->previous, record.entries[i].previous);
        strcpy(item->current, record.entries[i].current);
    }
    return SRV_PACKAGE_STORED;
}

static enum srv_package_store_result locked_group(const char *home, struct srv_package_change *changes,
    unsigned count, srv_package_populate populate, struct srv_package_receipt *previous, int preview) {
    char store[SRV_BUNDLE_PATH];
    if (!home || !strcmp(home, "/") || !profile_root(store, home) || !changes ||
        !count || count > SRV_PACKAGE_GROUP_MAX ||
        (!preview && (count < 2 || (!populate && !previous)))) return SRV_PACKAGE_INVALID;
    int directory = store_directory(store, 0);
    if (directory < 0) return SRV_PACKAGE_STORAGE;
    int lock = package_lock(directory, preview ? F_RDLCK : F_WRLCK);
    enum srv_package_store_result result = lock < 0 ? SRV_PACKAGE_STORAGE :
        change_group(home, store, directory, changes, count, populate, previous, NULL, preview);
    if (lock >= 0) close(lock);
    close(directory);
    return result;
}

enum srv_package_store_result srv_package_upgrade_plan(const char *home, struct srv_package_change *changes,
    unsigned count) {
    return locked_group(home, changes, count, NULL, NULL, 1);
}

enum srv_package_store_result srv_package_upgrade_group(const char *home, struct srv_package_change *changes,
    unsigned count, srv_package_populate populate) {
    return locked_group(home, changes, count, populate, NULL, 0);
}

enum srv_package_store_result srv_package_rollback_group(const char *home, struct srv_package_listing **items,
    unsigned count) {
    if (!items || count < 2 || count > SRV_PACKAGE_GROUP_MAX) return SRV_PACKAGE_INVALID;
    struct srv_package_change changes[SRV_PACKAGE_GROUP_MAX] = {0};
    for (unsigned i = 0; i < count; i++) changes[i].active = items[i];
    struct srv_package_receipt *previous = calloc(count, sizeof(*previous));
    if (!previous) return SRV_PACKAGE_STORAGE;
    enum srv_package_store_result result = locked_group(home, changes, count, NULL, previous, 0);
    free(previous);
    return result;
}

/* Format 1 initially stored only the active name. Completed older releases
 * with receipts supply one rollback candidate for these existing installs. */
static int legacy_previous(int app, const char *app_path, const char *application,
                           const struct srv_package_identity *active, struct activation *state) {
    int fd = openat(app, ".", O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (fd < 0) return 0;
    DIR *dir = fdopendir(fd);
    if (!dir) {
        close(fd);
        return 0;
    }
    struct srv_package_identity best = {0};
    int ok = 1;
    for (;;) {
        errno = 0;
        struct dirent *item = readdir(dir);
        if (!item) {
            ok = !errno;
            break;
        }
        const char *name = item->d_name;
        if (strncmp(name, "g-", 2) || !generation_valid(name) || !strcmp(name, state->current)) continue;
        char pending[GENERATION_BYTES + 8];
        snprintf(pending, sizeof(pending), ".active-%.*s", GENERATION_BYTES - 1, name);
        struct stat st;
        if (!fstatat(app, pending, &st, AT_SYMLINK_NOFOLLOW)) continue;
        if (errno != ENOENT) {
            ok = 0;
            break;
        }
        struct srv_package_receipt candidate;
        if (!generation_receipt(app_path, application, name, &candidate) ||
            strcmp(active->id, candidate.package.id) || srv_package_compare_release(&candidate.package, active) >= 0) continue;
        int order = *state->previous ? srv_package_compare_release(&candidate.package, &best) : 1;
        if (order > 0 || (!order && strcmp(name, state->previous) > 0)) {
            strcpy(state->previous, name);
            best = candidate.package;
        }
    }
    if (closedir(dir)) ok = 0;
    return ok;
}

int srv_package_generation_in_use(const char *root) {
#if !__STDC_HOSTED__
    long result = srv_proc_control(SRV_PROC_EXEC_TREE_BUSY, (uintptr_t)root, 0);
    return result < 0 ? -1 : result != 0;
#else
    /* Host contract tests operate on disposable profiles under Linux. */
    DIR *processes = opendir("/proc");
    if (!processes) return -1;
    size_t length = strlen(root);
    struct dirent *entry;
    int busy = 0;
    while (!busy && (entry = readdir(processes))) {
        if (!entry->d_name[0] || entry->d_name[strspn(entry->d_name, "0123456789")]) continue;
        char link[64], path[1024];
        int n = snprintf(link, sizeof(link), "/proc/%s/exe", entry->d_name);
        if (n < 0 || (size_t)n >= sizeof(link)) continue;
        ssize_t size = readlink(link, path, sizeof(path));
        busy = size > (ssize_t)length && path[length] == '/' && !memcmp(path, root, length);
    }
    closedir(processes);
    return busy;
#endif
}

/* Presence is enough. An unreadable hold must never grant permission. */
int srv_package_held(int repo, const char *id) {
    char name[SRV_BUNDLE_ID + 5];
    snprintf(name, sizeof(name), "hold-%s", id);
    struct stat st;
    return !fstatat(repo, name, &st, AT_SYMLINK_NOFOLLOW) || errno != ENOENT;
}

/* Any update enrollment (even a stale one) is evidence of user intent.
 * The repository lock also excludes a half-applied foreground install plan. */
int srv_package_retain_dependency(void *context, const char *id, const char *root) {
    char name[SRV_BUNDLE_ID + 8];
    snprintf(name, sizeof(name), "update-%s", id);
    struct stat st;
    return srv_package_held(*(int *)context, id) ||
        !fstatat(*(int *)context, name, &st, AT_SYMLINK_NOFOLLOW) || errno != ENOENT ||
        srv_package_generation_in_use(root);
}

struct removal_node {
    unsigned pins;
    int eligible;
    unsigned char requires[SRV_BUNDLE_LOOKUP_MAX];
};

/* Count each dependent once, even when both releases reference the same ID.
 * A rollback pin protects the ID even if its exact version is not active. */
static void add_pins(const struct srv_package_inventory *inventory, struct removal_node *nodes,
                     unsigned from, const struct srv_package_receipt *receipt) {
    for (unsigned i = 0; i < receipt->dependencies; i++) {
        for (unsigned j = 0; j < inventory->count; j++) {
            if (!strcmp(receipt->requires[i].id, inventory->items[j].package.id) &&
                !nodes[from].requires[j]) {
                nodes[from].requires[j] = 1;
                nodes[j].pins++;
            }
        }
    }
}

/* Diagnostics and automatic removal must agree on the current dependency
 * mark and on pins in a retained release, including legacy activations. */
static int read_detail(const char *store, const struct srv_package_listing *item,
                       struct srv_package_detail *detail, char *root) {
    char path[SRV_BUNDLE_PATH];
    if (!joined(path, sizeof(path), store, item->application) ||
        !joined(root, SRV_BUNDLE_PATH, path, item->current)) return 0;
    int app = store_directory(path, 0);
    if (app < 0) return 0;
    struct activation state;
    struct srv_package_receipt *active = &detail->active;
    int ok = read_activation(app, &state) == SRV_BUNDLE_OK && !strcmp(state.current, item->current) &&
        generation_receipt(path, item->application, state.current, active) &&
        !strcmp(active->package.id, item->package.id) &&
        (!state.legacy || legacy_previous(app, path, item->application, &active->package, &state));
    detail->dependency = 0;
    detail->rollback.package.id[0] = 0;
    if (ok && *state.previous) {
        ok = generation_receipt(path, item->application, state.previous, &detail->rollback) &&
            !strcmp(detail->rollback.package.id, item->package.id);
    } else if (ok && !state.legacy) {
        detail->dependency = dependency_mark(app, item->current, active, 0);
    }
    close(app);
    return ok;
}

/* Do not convert an independent installation into a removal candidate.
 * A new mark requires an active exact pin, and no retained release. */
static enum srv_package_store_result mark_locked(const char *store, const struct srv_package_inventory *inventory,
                                                const char *id, int automatic, struct srv_package_identity *release) {
    const struct srv_package_listing *item = NULL;
    for (unsigned i = 0; i < inventory->count; i++)
        if (!strcmp(inventory->items[i].package.id, id)) item = inventory->items + i;
    if (!item) return SRV_PACKAGE_MISSING;
    struct srv_package_detail detail;
    char root[SRV_BUNDLE_PATH], path[SRV_BUNDLE_PATH];
    if (automatic) {
        int pinned = 0;
        for (unsigned i = 0; i < inventory->count && !pinned; i++) {
            if (!read_detail(store, inventory->items + i, &detail, root)) return SRV_PACKAGE_STORAGE;
            for (unsigned j = 0; j < detail.active.dependencies; j++) {
                if (srv_package_satisfies(&detail.active, j, &item->package)) pinned = 1;
            }
        }
        if (!pinned) return SRV_PACKAGE_DEPENDENCY;
    }
    if (!joined(path, sizeof(path), store, item->application) ||
        !read_detail(store, item, &detail, root)) return SRV_PACKAGE_STORAGE;
    int app = store_directory(path, 0);
    if (app < 0) return SRV_PACKAGE_STORAGE;
    struct activation state;
    enum srv_package_store_result result = SRV_PACKAGE_STORAGE;
    if (!automatic) {
        if (forget_dependency(app)) result = SRV_PACKAGE_STORED;
    } else if (read_activation(app, &state) == SRV_BUNDLE_OK && !strcmp(state.current, item->current)) {
        if (state.legacy || *state.previous) result = SRV_PACKAGE_CONFLICT;
        else if (detail.dependency || dependency_mark(app, item->current, &detail.active, 1))
            result = SRV_PACKAGE_STORED;
    }
    close(app);
    if (result == SRV_PACKAGE_STORED) *release = item->package;
    return result;
}

enum srv_package_store_result srv_package_mark(const char *home, const char *id, int automatic,
                                               struct srv_package_identity *release) {
    char store[SRV_BUNDLE_PATH];
    if (!home || !strcmp(home, "/") || !allowed_id(id) || !profile_root(store, home)) return SRV_PACKAGE_INVALID;
    int fd = store_directory(store, 0);
    if (fd < 0) return errno == ENOENT ? SRV_PACKAGE_MISSING : SRV_PACKAGE_STORAGE;
    int lock = package_lock(fd, F_WRLCK);
    DIR *dir = lock < 0 ? NULL : fdopendir(fd);
    struct srv_package_inventory *inventory = malloc(sizeof(*inventory));
    enum srv_package_store_result result = dir && inventory ? list_locked(home, dir, inventory) : SRV_PACKAGE_STORAGE;
    if (result == SRV_PACKAGE_STORED) result = mark_locked(store, inventory, id, automatic, release);
    free(inventory);
    if (dir) closedir(dir);
    else close(fd);
    if (lock >= 0) close(lock);
    return result;
}

static int removal_graph(const char *store, const struct srv_package_inventory *inventory,
                         struct removal_node *nodes, srv_package_retain retain, void *context) {
    for (unsigned i = 0; i < inventory->count; i++) {
        const struct srv_package_listing *item = inventory->items + i;
        char root[SRV_BUNDLE_PATH];
        struct srv_package_detail detail;
        if (!read_detail(store, item, &detail, root)) return 0;
        add_pins(inventory, nodes, i, &detail.active);
        if (*detail.rollback.package.id) add_pins(inventory, nodes, i, &detail.rollback);
        if (detail.dependency) nodes[i].eligible = !retain(context, item->package.id, root);
    }
    return 1;
}

/* Consume fd under the caller's store lock. Validate the whole graph
 * before mutation. Each committed prefix is safe after interruption. */
static enum srv_package_store_result autoremove_locked(const char *home, const char *store, int fd,
    int preview, srv_package_retain retain, void *context, struct srv_package_inventory *out) {
    DIR *dir = fdopendir(fd);
    struct srv_package_inventory *inventory = malloc(sizeof(*inventory));
    struct removal_node *nodes = calloc(SRV_BUNDLE_LOOKUP_MAX, sizeof(*nodes));
    enum srv_package_store_result result = dir && inventory && nodes ?
        list_locked(home, dir, inventory) : SRV_PACKAGE_STORAGE;
    if (result == SRV_PACKAGE_STORED && !removal_graph(store, inventory, nodes, retain, context))
        result = SRV_PACKAGE_STORAGE;
    while (result == SRV_PACKAGE_STORED) {
        unsigned i = 0;
        while (i < inventory->count && (!nodes[i].eligible || nodes[i].pins)) i++;
        if (i == inventory->count) break;
        const struct srv_package_listing *item = inventory->items + i;
        if (!preview) {
            int app = openat(fd, item->application, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
            if (app < 0 || unlinkat(app, "active", 0)) result = SRV_PACKAGE_STORAGE;
            else forget_dependency(app);
            if (app >= 0) close(app);
            if (result != SRV_PACKAGE_STORED) break;
            srv_package_log(home, "auto-remove", NULL, &item->package, NULL, NULL);
        }
        if (out) out->items[out->count++] = *item;
        nodes[i].eligible = 0;
        for (unsigned j = 0; j < inventory->count; j++)
            if (nodes[i].requires[j]) nodes[j].pins--;
    }
    free(nodes);
    free(inventory);
    if (dir) closedir(dir);
    else close(fd);
    return result;
}

enum srv_package_store_result srv_package_autoremove(const char *home, int preview,
    srv_package_retain retain, void *context, struct srv_package_inventory *out) {
    char store[SRV_BUNDLE_PATH];
    out->count = 0;
    if (!retain || !home || !strcmp(home, "/") || !profile_root(store, home)) return SRV_PACKAGE_INVALID;
    int fd = store_directory(store, 0);
    if (fd < 0) return errno == ENOENT ? SRV_PACKAGE_STORED : SRV_PACKAGE_STORAGE;
    int lock = package_lock(fd, preview ? F_RDLCK : F_WRLCK);
    if (lock < 0) {
        close(fd);
        return SRV_PACKAGE_STORAGE;
    }
    enum srv_package_store_result result = autoremove_locked(home, store, fd, preview, retain, context, out);
    close(lock);
    return result;
}

enum srv_package_store_result srv_package_rollback(const char *home, const char *id,
    struct srv_package_identity *release) {
    char store[SRV_BUNDLE_PATH], owner[SRV_BUNDLE_ID] = {0}, app_path[SRV_BUNDLE_PATH];
    if (!allowed_id(id) || !home || !strcmp(home, "/") || !profile_root(store, home))
        return SRV_PACKAGE_INVALID;
    int fd = store_directory(store, 0);
    if (fd < 0) return errno == ENOENT ? SRV_PACKAGE_MISSING : SRV_PACKAGE_STORAGE;
    int lock = package_lock(fd, F_WRLCK);
    close(fd);
    if (lock < 0) return SRV_PACKAGE_STORAGE;
    int unchanged = 0;
    enum srv_package_store_result result = package_scan(home, store, NULL, id, NULL, owner, &unchanged, 1, NULL, 0, NULL);
    if (result == SRV_PACKAGE_STORED) {
        int app = joined(app_path, sizeof(app_path), store, owner) ? store_directory(app_path, 0) : -1;
        struct activation state;
        struct srv_package_receipt receipt;
        if (app < 0 || read_activation(app, &state) != SRV_BUNDLE_OK ||
            !generation_receipt(app_path, owner, state.current, &receipt) ||
            (state.legacy && !legacy_previous(app, app_path, owner, &receipt.package, &state))) {
            result = SRV_PACKAGE_STORAGE;
        } else if (!*state.previous) {
            result = SRV_PACKAGE_NO_ROLLBACK;
        } else if (!generation_receipt(app_path, owner, state.previous, &receipt) ||
                   !policy_allowed(home, &receipt) || strcmp(id, receipt.package.id)) {
            result = SRV_PACKAGE_INVALID;
        } else {
            char confirmed_owner[SRV_BUNDLE_ID] = {0};
            result = package_scan(home, store, owner, id, &receipt, confirmed_owner, &unchanged, 1, NULL, 0, NULL);
            if (result == SRV_PACKAGE_STORED) {
                if (strcmp(owner, confirmed_owner) || unchanged ||
                    !publish(app, state.previous, state.current)) result = SRV_PACKAGE_STORAGE;
                else *release = receipt.package;
            }
        }
        if (app >= 0) close(app);
    }
    close(lock);
    return result;
}

static int record_matches(int dir, const char *name, const char *expected) {
    int fd = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return 0;
    struct stat st;
    char data[SRV_PACKAGE_RECOVERY_BYTES];
    size_t n = strlen(expected);
    int ok = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size == (off_t)n &&
        n < sizeof(data) && read_retry(fd, data, sizeof(data)) == (ssize_t)n && !memcmp(data, expected, n);
    return !close(fd) && ok;
}

static int recovery_record(int repo, const char *application, const struct activation *state,
                           const struct srv_package_receipt *receipt, char *name) {
    char record[SRV_PACKAGE_RECOVERY_BYTES];
    snprintf(name, SRV_BUNDLE_ID + 10, "rollback-%s", application);
    int n = snprintf(record, sizeof(record), SRV_PACKAGE_RECOVERY_FORMAT,
                     receipt->package.id, receipt->signer, state->current, state->previous);
    return n > 0 && (size_t)n < sizeof(record) && record_matches(repo, name, record);
}

static int read_fixed_record(int repo, const char *name, void *record, size_t size) {
    int fd = openat(repo, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return 0;
    struct stat st;
    int ok = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size == (off_t)size;
    size_t used = 0;
    while (ok && used < size) {
        ssize_t n = read_retry(fd, (char *)record + used, size - used);
        if (n <= 0) ok = 0;
        else used += (size_t)n;
    }
    return !close(fd) && ok;
}

static int read_recovery_group(int repo, const char *application, struct srv_package_recovery_group *record) {
    char name[SRV_BUNDLE_ID + 10];
    snprintf(name, sizeof(name), "rollback-%s", application);
    return read_fixed_record(repo, name, record, sizeof(*record));
}

static int valid_recovery_member(const struct srv_package_listing *item) {
    return !item->application[SRV_BUNDLE_ID - 1] && allowed_id(item->application) &&
        identity_valid(&item->package) && digest_valid(item->signer) &&
        !item->current[GENERATION_BYTES - 1] && !item->previous[GENERATION_BYTES - 1] &&
        generation_valid(item->current) && (!*item->previous || generation_valid(item->previous));
}

/* Preserve the release boundary before cleanup can reclaim the rejected
 * generation. A missing or incomplete record leaves updates disabled. */
static int remember_rejection(int repo, const struct srv_package_listing *item) {
    if (!*item->previous) return 0;
    char name[SRV_BUNDLE_ID + 8];
    snprintf(name, sizeof(name), "resume-%s", item->package.id);
    const char *pending = ".resume-pending";
    if (unlinkat(repo, pending, 0) && errno != ENOENT) return 0;
    int fd = openat(repo, pending, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    if (fd < 0) return 0;
    int ok = write_all(fd, item, sizeof(*item)) && sync_file(fd);
    if (close(fd) || !ok || renameat(repo, pending, repo, name)) {
        unlinkat(repo, pending, 0);
        return 0;
    }
    return 1;
}

static void record_restore(const char *home, int repo, const struct srv_package_listing *item,
                           const struct srv_package_identity *restored, int crash) {
    int saved = remember_rejection(repo, item);
    srv_package_log(home, "auto-rollback", NULL, restored, NULL, crash ? "Crash." : "Launch failure.");
    srv_package_log(home, "suspend", NULL, &item->package,
        saved ? NULL : "Could not record the rejected release.", "Rejected release.");
}

int srv_package_rejected_upgrade(int repo, const struct srv_package_listing *restored,
                                 struct srv_package_listing *rejected) {
    if (*restored->previous || !allowed_id(restored->package.id)) return 0;
    char name[SRV_BUNDLE_ID + 8];
    snprintf(name, sizeof(name), "resume-%s", restored->package.id);
    return read_fixed_record(repo, name, rejected, sizeof(*rejected)) && valid_recovery_member(rejected) &&
        !strcmp(rejected->previous, restored->current) && strcmp(rejected->current, restored->current) &&
        !strcmp(rejected->package.id, restored->package.id) && !strcmp(rejected->signer, restored->signer) &&
        !strcmp(rejected->application, restored->application) &&
        srv_package_compare_release(&rejected->package, &restored->package) > 0;
}

/* An interrupted enrollment must never authorize recovery of a subset. */
static int group_matches(int repo, const char *application, const struct activation *state,
                         const struct srv_package_receipt *receipt, struct srv_package_recovery_group *record) {
    if (!read_recovery_group(repo, application, record) || record->count < 2 ||
        record->count > SRV_PACKAGE_GROUP_MAX) return 0;
    int found = 0;
    for (unsigned i = 0; i < record->count; i++) {
        const struct srv_package_listing *item = record->members + i;
        if (!valid_recovery_member(item)) return 0;
        if (!strcmp(item->application, application)) {
            if (found || !*item->previous || strcmp(item->current, state->current) ||
                strcmp(item->previous, state->previous) ||
                strcmp(item->package.id, receipt->package.id) || strcmp(item->signer, receipt->signer) ||
                srv_package_compare_release(&item->package, &receipt->package)) return 0;
            found = 1;
        } else {
            struct srv_package_recovery_group other;
            if (!read_recovery_group(repo, item->application, &other) ||
                memcmp(record, &other, sizeof(other))) return 0;
        }
    }
    return found;
}

static int recover_group(const char *home, const char *store, int directory, int repo,
                         const struct srv_bundle *failed, struct srv_package_recovery_group *record, int crash) {
    struct srv_package_change changes[SRV_PACKAGE_GROUP_MAX] = {0};
    for (unsigned i = 0; i < record->count; i++) changes[i].active = record->members + i;
    struct srv_package_receipt *previous = calloc(record->count, sizeof(*previous));
    if (!previous) return 0;
    enum srv_package_store_result result = change_group(home, store, directory, changes,
        record->count, NULL, previous, failed, 0);
    if (result != SRV_PACKAGE_STORED) {
        free(previous);
        return 0;
    }
    for (unsigned i = 0; i < record->count; i++) {
        if (!strcmp(record->members[i].application, failed->id))
            srv_package_log(home, "launch", NULL, &record->members[i].package,
                            crash ? "Crash." : "Launch failure.", NULL);
        char name[SRV_BUNDLE_ID + 10];
        snprintf(name, sizeof(name), "rollback-%s", record->members[i].application);
        if (*record->members[i].previous)
            record_restore(home, repo, record->members + i, &previous[i].package, crash);
        unlinkat(repo, name, 0);
    }
    free(previous);
    return 1;
}

int srv_package_watch_start(const char *home, const char *root, struct srv_package_watch *watch) {
    char store[SRV_BUNDLE_PATH], path[SRV_BUNDLE_PATH], id[SRV_BUNDLE_ID];
    *watch = (struct srv_package_watch){0};
    if (!home || !*root || strlen(home) >= sizeof(watch->home) || !profile_root(store, home)) return 0;
    size_t length = strlen(store);
    if (strncmp(root, store, length) || root[length] != '/') return 0;
    const char *start = root + length + 1, *slash = strchr(start, '/');
    if (!slash || (size_t)(slash - start) >= sizeof(id)) return 0;
    memcpy(id, start, slash - start);
    id[slash - start] = 0;
    if (!allowed_id(id) || !joined(path, sizeof(path), store, id)) return 0;
    int repo = srv_package_repository_directory(home, 0);
    if (repo < 0) return 0;
    int groups = record_matches(repo, "auto-rollback", SRV_PACKAGE_GROUP_CRASH_POLICY);
    int app = (groups || record_matches(repo, "auto-rollback", SRV_PACKAGE_CRASH_POLICY)) ?
        store_directory(path, 0) : -1;
    struct activation state;
    struct srv_package_receipt receipt;
    char name[SRV_BUNDLE_ID + 10];
    struct srv_package_recovery_group record;
    int armed = app >= 0 && read_activation(app, &state) == SRV_BUNDLE_OK && *state.previous &&
        !strcmp(slash + 1, state.current) && read_receipt(root, &receipt) == 1 &&
        (recovery_record(repo, id, &state, &receipt, name) ||
         (groups && group_matches(repo, id, &state, &receipt, &record)));
    if (app >= 0) close(app);
    close(repo);
    if (!armed) return 0;
    strcpy(watch->home, home);
    strcpy(watch->application, id);
    strcpy(watch->current, state.current);
    strcpy(watch->previous, state.previous);
    return 1;
}

static int recover_locked(const char *home, const char *store, int directory, int repo, int app, int groups,
                          const char *path, const char *application, const struct srv_package_watch *watch) {
    struct activation state;
    struct srv_package_receipt failed, retained;
    struct srv_bundle rejected = {0};
    strcpy(rejected.id, application);
    char name[SRV_BUNDLE_ID + 10];
    if (read_activation(app, &state) != SRV_BUNDLE_OK || !*state.previous ||
        (watch && (strcmp(watch->current, state.current) || strcmp(watch->previous, state.previous))) ||
        !joined(rejected.root, sizeof(rejected.root), path, state.current) ||
        read_receipt(rejected.root, &failed) != 1) return 0;
    if (!recovery_record(repo, application, &state, &failed, name)) {
        struct srv_package_recovery_group record;
        return groups && group_matches(repo, application, &state, &failed, &record) &&
            recover_group(home, store, directory, repo, &rejected, &record, watch != NULL);
    }
    if (!generation_receipt(path, application, state.previous, &retained) ||
        !policy_allowed(home, &retained) || strcmp(failed.package.id, retained.package.id) || strcmp(failed.signer, retained.signer) ||
        srv_package_compare_release(&failed.package, &retained.package) <= 0) return 0;
    char owner[SRV_BUNDLE_ID] = {0};
    int unchanged = 0;
    if (package_scan(home, store, application, failed.package.id, &retained, owner, &unchanged,
                     1, NULL, 0, &rejected) != SRV_PACKAGE_STORED || strcmp(owner, application)) return 0;
    /* Keep the failed release out of rollback history. */
    if (!publish(app, state.previous, "")) return 0;
    struct srv_package_listing item = {.package = failed.package};
    strcpy(item.application, application);
    strcpy(item.signer, failed.signer);
    strcpy(item.current, state.current);
    strcpy(item.previous, state.previous);
    srv_package_log(home, "launch", NULL, &item.package, watch ? "Crash." : "Launch failure.", NULL);
    record_restore(home, repo, &item, &retained.package, watch != NULL);
    unlinkat(repo, name, 0);
    return 1;
}

static void maintain_recovery(const char *home, const char *store, int directory, int repo);

static int recover_launch(const char *home, const char *application, int lock,
                          const struct srv_package_watch *watch) {
    char store[SRV_BUNDLE_PATH], path[SRV_BUNDLE_PATH];
    if (lock < 0 || !home || !allowed_id(application) || !profile_root(store, home) ||
        !joined(path, sizeof(path), store, application) ||
        srv_bundle_find(application, &(struct srv_bundle){0}) != SRV_BUNDLE_MISSING) return 0;
    int repo = srv_package_repository_directory(home, 0);
    if (repo < 0) return 0;
    /* Never block reaping on another transaction. Launch rejection upgrades
     * its reader in place. Crash recovery reacquires the lock and compares
     * both observed generations before switching. */
    int policy = openat(repo, "lock", O_RDWR | O_NOFOLLOW);
    struct flock writer = {.l_type = F_WRLCK, .l_whence = SEEK_SET};
    int restored = 0;
    int locked = policy >= 0 && !fcntl(policy, F_SETLK, &writer);
    int groups = locked && (record_matches(repo, "auto-rollback", SRV_PACKAGE_GROUP_CRASH_POLICY) ||
        (!watch && record_matches(repo, "auto-rollback", SRV_PACKAGE_GROUP_POLICY)));
    if (locked && (groups || record_matches(repo, "auto-rollback", SRV_PACKAGE_CRASH_POLICY) ||
         (!watch && record_matches(repo, "auto-rollback", "enabled\n"))) &&
        !fcntl(lock, F_SETLK, &writer)) {
        int directory = store_directory(store, 0);
        struct group_record group;
        if (directory >= 0 && read_group(directory, &group, NULL) && !group.count) {
            int app = openat(directory, application, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
            if (app >= 0) {
                restored = recover_locked(home, store, directory, repo, app, groups, path, application, watch);
                close(app);
                /* A committed group can still have pending activation markers.
                 * Never reclaim or deactivate anything until they agree. */
                if (restored && read_group(directory, &group, NULL) && !group.count)
                    maintain_recovery(home, store, directory, repo);
            }
        }
        if (directory >= 0) close(directory);
    }
    if (policy >= 0) close(policy);
    close(repo);
    return restored;
}

int srv_package_recover_launch(const char *home, const char *application, int lock) {
    return recover_launch(home, application, lock, NULL);
}

int srv_package_watch_finish(const struct srv_package_watch *watch, int status) {
    if (!*watch->current || !WIFSIGNALED(status)) return 0;
    int sig = WTERMSIG(status);
    if (sig != SIGSEGV && sig != SIGABRT && sig != SIGILL && sig != SIGFPE) return 0;
    char store[SRV_BUNDLE_PATH];
    if (!profile_root(store, watch->home)) return 0;
    int directory = store_directory(store, 0);
    if (directory < 0) return 0;
    int lock = openat(directory, ".install-lock", O_RDWR | O_NOFOLLOW | O_CLOEXEC);
    close(directory);
    if (lock < 0) return 0;
    int restored = recover_launch(watch->home, watch->application, lock, watch);
    close(lock);
    return restored;
}

/* Return zero on error, one for a retained app directory, or two when empty. */
static int clean_app(DIR *dir, const char *app_path, const char *id, int preview,
                     srv_package_generation_busy busy, struct srv_package_cleanup *out) {
    int app = dirfd(dir);
    struct activation state;
    enum srv_bundle_result result = read_activation(app, &state);
    if (result == SRV_BUNDLE_OK) {
        struct srv_bundle bundle;
        struct srv_package_receipt receipt;
        if (open_generation(app_path, id, state.current, &bundle) != SRV_BUNDLE_OK) return 0;
        int owned = read_receipt(bundle.root, &receipt);
        if (owned < 0 || (!owned && !strncmp(state.current, "p-", 2)) || (owned && state.legacy &&
            !legacy_previous(app, app_path, id, &receipt.package, &state))) return 0;
    } else if (result != SRV_BUNDLE_MISSING) return 0;

    if (!preview && result == SRV_BUNDLE_MISSING && !forget_dependency(app)) return 0;
    unsigned starting_in_use = out->in_use;
    int occupied = 0;
    for (;;) {
        errno = 0;
        struct dirent *item = readdir(dir);
        if (!item) return errno ? 0 : occupied ? 1 : 2;
        const char *name = item->d_name;
        if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
        occupied = 1;
        int pending = !strncmp(name, ".active-", 8);
        if (!generation_valid(name + (pending ? 8 : 0)) ||
            !strcmp(name, state.current) || !strcmp(name, state.previous)) continue;
        struct stat st;
        if (fstatat(app, name, &st, AT_SYMLINK_NOFOLLOW)) return 0;
        if (pending && S_ISREG(st.st_mode)) {
            /* A pending marker excludes its generation from legacy rollback.
             * Preserve that evidence until the uncommitted generation is gone. */
            if (state.legacy) {
                if (!fstatat(app, name + 8, &st, AT_SYMLINK_NOFOLLOW)) continue;
                if (errno != ENOENT) return 0;
            }
            if (!preview && unlinkat(app, name, 0)) return 0;
            out->pending_markers++;
        } else if (!pending && S_ISDIR(st.st_mode)) {
            char root[SRV_BUNDLE_PATH];
            if (!joined(root, sizeof(root), app_path, name)) return 0;
            int owned = !strncmp(name, "p-", 2);
            if (!owned) {
                struct srv_package_receipt receipt;
                owned = read_receipt(root, &receipt);
                if (owned < 0) return 0;
                /* Keep complete legacy raw bundles. Incomplete copies sit
                 * in the same private namespace and may be reclaimed. */
                struct srv_bundle bundle;
                if (!owned && open_generation(app_path, id, name, &bundle) == SRV_BUNDLE_OK) continue;
            }
            int live = busy(root);
            if (live < 0) return 0;
            if (live) {
                out->in_use++;
                continue;
            }
            if (preview && state.legacy) {
                /* A real pass revisits this marker once its directory is gone. */
                char marker[GENERATION_BYTES + 8];
                snprintf(marker, sizeof(marker), ".active-%.*s", GENERATION_BYTES - 1, name);
                if (!fstatat(app, marker, &st, AT_SYMLINK_NOFOLLOW)) {
                    if (S_ISREG(st.st_mode)) out->pending_markers++;
                } else if (errno != ENOENT) return 0;
            }
            if (!preview && !discard_stage(app, name, 0)) return 0;
            out->generations++;
        } else continue;

        if (preview) continue;
        /* SrvrOS can renumber directory entries after a successful deletion. */
        occupied = 0;
        out->in_use = starting_in_use;
        rewinddir(dir);
    }
}

/* Consume the directory fd while the caller holds the store lock. */
static enum srv_package_store_result clean_locked(const char *store, int fd, int preview,
    srv_package_generation_busy busy, struct srv_package_cleanup *out) {
    DIR *dir = fdopendir(fd);
    if (!dir) {
        close(fd);
        return SRV_PACKAGE_STORAGE;
    }
    enum srv_package_store_result result = SRV_PACKAGE_STORED;
    for (;;) {
        errno = 0;
        struct dirent *item = readdir(dir);
        if (!item) {
            if (errno) result = SRV_PACKAGE_STORAGE;
            break;
        }
        if (!allowed_id(item->d_name)) continue;
        char app_path[SRV_BUNDLE_PATH];
        if (!joined(app_path, sizeof(app_path), store, item->d_name)) {
            result = SRV_PACKAGE_STORAGE;
            break;
        }
        int app = openat(fd, item->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
        if (app < 0) {
            result = SRV_PACKAGE_STORAGE;
            break;
        }
        DIR *entries = fdopendir(app);
        if (!entries) {
            close(app);
            result = SRV_PACKAGE_STORAGE;
            break;
        }
        int cleaned = clean_app(entries, app_path, item->d_name, preview, busy, out);
        if (closedir(entries) || !cleaned) {
            result = SRV_PACKAGE_STORAGE;
            break;
        }
        if (!preview && cleaned == 2) {
            if (unlinkat(fd, item->d_name, AT_REMOVEDIR)) {
                result = SRV_PACKAGE_STORAGE;
                break;
            }
            out->in_use = 0; /* Recount retained generations on the next scan. */
            rewinddir(dir);
        }
    }
    if (closedir(dir)) result = SRV_PACKAGE_STORAGE;
    return result;
}

/* Recovery already owns both writer locks. Each pass gets a fresh directory
 * stream. Maintenance errors cannot reverse a successful activation. */
static void maintain_recovery(const char *home, const char *store, int directory, int repo) {
    if (record_matches(repo, "auto-remove", "enabled\n")) {
        int fd = openat(directory, ".", O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
        enum srv_package_store_result result = fd < 0 ? SRV_PACKAGE_STORAGE :
            autoremove_locked(home, store, fd, 0, srv_package_retain_dependency, &repo, NULL);
        if (result != SRV_PACKAGE_STORED) {
            srv_package_log(home, "auto-remove", NULL, NULL, srv_package_store_error(result), NULL);
            return;
        }
    }
    if (record_matches(repo, "auto-clean", "enabled\n")) {
        struct srv_package_cleanup cleaned = {0};
        int fd = openat(directory, ".", O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
        enum srv_package_store_result result = fd < 0 ? SRV_PACKAGE_STORAGE :
            clean_locked(store, fd, 0, srv_package_generation_in_use, &cleaned);
        srv_package_log_cleanup(home, &cleaned, srv_package_store_error(result));
    }
}

static enum srv_package_store_result clean_store(const char *home, int preview, srv_package_generation_busy busy,
    struct srv_package_cleanup *out) {
    char store[SRV_BUNDLE_PATH];
    *out = (struct srv_package_cleanup){0};
    if (!busy || !home || !strcmp(home, "/") || !profile_root(store, home)) return SRV_PACKAGE_INVALID;
    int fd = store_directory(store, 0);
    if (fd < 0) return errno == ENOENT ? SRV_PACKAGE_STORED : SRV_PACKAGE_STORAGE;
    int lock = package_lock(fd, preview ? F_RDLCK : F_WRLCK);
    /* The writer recovers interrupted activation before scanning. A preview
     * must never mistake a journaled generation for abandoned staging. */
    if (preview && lock >= 0) {
        struct group_record record;
        if (!read_group(fd, &record, NULL) || record.count) {
            close(lock);
            close(fd);
            return SRV_PACKAGE_STORAGE;
        }
    }
    if (lock < 0) {
        close(fd);
        return SRV_PACKAGE_STORAGE;
    }
    enum srv_package_store_result result = clean_locked(store, fd, preview, busy, out);
    close(lock);
    return result;
}

enum srv_package_store_result srv_package_clean_plan(const char *home, srv_package_generation_busy busy,
    struct srv_package_cleanup *out) {
    return clean_store(home, 1, busy, out);
}

enum srv_package_store_result srv_package_clean(const char *home, srv_package_generation_busy busy,
    struct srv_package_cleanup *out) {
    return clean_store(home, 0, busy, out);
}

static int package_directory(const char *home, const char *suffix, int create) {
    char config[SRV_BUNDLE_PATH], directory[SRV_BUNDLE_PATH];
    if (!home || !strcmp(home, "/") || !srv_profile_path(config, sizeof(config), home, SRV_PROFILE_CONFIG) ||
        !joined(directory, sizeof(directory), config, suffix)) return -1;
    return store_directory(directory, create);
}

int srv_package_key_directory(const char *home, int create) {
    return package_directory(home, "srvros/package-keys", create);
}

int srv_package_repository_directory(const char *home, int create) {
    return package_directory(home, "srvros/repository", create);
}

const char *srv_package_store_error(enum srv_package_store_result result) {
    switch (result) {
    case SRV_PACKAGE_STORED: return NULL;
    case SRV_PACKAGE_MISSING: return "Package is not active in this profile.";
    case SRV_PACKAGE_CONFLICT: return "Package conflicts with an active application or release.";
    case SRV_PACKAGE_DEPENDENCY: return "An exact package dependency or version range would be unsatisfied.";
    case SRV_PACKAGE_INVALID: return "Invalid application or installation path.";
    case SRV_PACKAGE_NO_ROLLBACK: return "No rollback release is recorded for this package.";
    default: return "Package storage is unavailable or full.";
    }
}
