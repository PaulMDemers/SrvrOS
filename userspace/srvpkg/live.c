/* Administrative system add-ons. The boot image selects the publisher.
 * The two catalogs retain immutable, signed inputs for interruption recovery.
 * Only a complete file set can advance the active catalog. */
#define _DEFAULT_SOURCE
#include "repository.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define LIVE_ACTIVE 16
#define LIVE_HISTORY 64
#define LIVE_BYTES (64u << 20)
#define LIVE_FILE (16u << 20)
#define LIVE_LEGACY 0x53504b31u
#define LIVE_MAGIC 0x53504b32u
#define LIVE_TEMP ".srvpkg-live.tmp"

struct entry {
    struct srv_package_identity highest;
    char current[65], previous[65], floor[65];
};

struct catalog {
    uint32_t magic, generation, count;
    struct entry entries[LIVE_HISTORY];
};

struct selection {
    struct package *items[LIVE_ACTIVE], *order[LIVE_ACTIVE];
    unsigned count;
};

enum auto_mode { AUTO_OFF, AUTO_REFRESH, AUTO_INSTALLED, AUTO_DEPENDENCIES };

struct live {
    enum auto_mode mode;
    struct repo_browser *browser;
    unsigned selected;
    int volume, store, etc;
    struct live_source *source;
    unsigned char key[32];
    char pin[SRV_FEED_LIMIT + 1];
    int following;
    const char *policy;
    char path[512];
    struct catalog active, next, prior;
    struct selection before, after;
    struct package *packages[LIVE_ACTIVE * 2];
    struct {
        unsigned char *data;
        size_t size;
    } incoming[LIVE_ACTIVE * 2];
    unsigned count;
    size_t bytes, compressed;
};

static int read_bytes(int fd, void *buffer, size_t length) {
    while (length) {
        ssize_t n = read(fd, buffer, length > 65536 ? 65536 : length);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return 0;
        buffer = (char *)buffer + n;
        length -= n;
    }
    return 1;
}

static int trusted_dir(int fd) {
    struct stat st;
    if (fd < 0) return -1;
    if (!fstat(fd, &st) && S_ISDIR(st.st_mode) && st.st_uid == geteuid() && !(st.st_mode & 0022)) return fd;
    close(fd);
    errno = EACCES;
    return -1;
}

/* SrvrOS exFAT flushes metadata inside each successful mutation. On the
 * host the file fsync alone does not persist the directory entry. */
static int sync_directory(int dir) {
#ifdef SRVPKG_HOST
    int result;
    do { result = fsync(dir); } while (result < 0 && errno == EINTR);
    return !result;
#else
    (void)dir;
    return 1;
#endif
}

static void interrupt_at(const char *phase) {
#ifdef SRVPKG_HOST
    const char *stop = getenv("SRVPKG_TEST_INTERRUPT");
    if (stop && (!strcmp(stop, phase) || (!strcmp(stop, "1") && !strcmp(phase, "applied")))) _exit(86);
#else
    (void)phase;
#endif
}

static int directory(int parent, const char *name, int create, mode_t mode) {
    int flags = O_RDONLY | O_DIRECTORY | O_NOFOLLOW;
    int fd = openat(parent, name, flags);
    if (fd < 0 && errno == ENOENT && create) {
        if (mkdirat(parent, name, mode) && errno != EEXIST) return -1;
        if (!sync_directory(parent)) return -1;
        fd = openat(parent, name, flags);
    }
    return trusted_dir(fd);
}

/* Walk only administrator-owned real directories, including during recovery. */
static int parent_of(int volume, const char *path, int create) {
    char copy[256];
    strcpy(copy, path);
    int fd = dup(volume);
    char *p = copy, *end;
    while (fd >= 0 && (end = strchr(p, '/'))) {
        *end = 0;
        int child = directory(fd, p, create, 0755);
        int saved = errno;
        close(fd);
        errno = saved;
        fd = child;
        p = end + 1;
    }
    return fd;
}

static const char *leaf(const char *path) {
    const char *last = strrchr(path, '/');
    return last ? last + 1 : path;
}

static int write_record(int dir, const char *name, const void *data, size_t length, mode_t mode) {
    int fd = openat(dir, LIVE_TEMP, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, mode);
    if (fd < 0) return 0;
    int ok = !fchmod(fd, mode) && package_write_all(fd, data, length);
    if (close(fd)) ok = 0;
    if (ok && !renameat(dir, LIVE_TEMP, dir, name)) return sync_directory(dir);
    unlinkat(dir, LIVE_TEMP, 0);
    return 0;
}

static int digest_valid(const char hash[65]) {
    unsigned char bytes[32];
    return !hash[64] && package_unhex(hash, bytes, sizeof(bytes));
}

static int valid_catalog(const struct catalog *catalog) {
    if (catalog->magic != LIVE_MAGIC || catalog->count > LIVE_HISTORY) return 0;
    for (unsigned i = 0; i < catalog->count; ++i) {
        const struct entry *item = catalog->entries + i;
        const struct srv_package_identity *id = &item->highest;
        if (!memchr(id->id, 0, sizeof(id->id)) || !srv_bundle_id_valid(id->id) ||
            !memchr(id->version, 0, sizeof(id->version)) || !srv_package_version_valid(id->version) ||
            !id->revision || id->revision > INT32_MAX || !digest_valid(item->floor) ||
            (*item->current && !digest_valid(item->current)) ||
            (*item->previous && !digest_valid(item->previous))) return 0;
        for (unsigned j = 0; j < i; ++j)
            if (!strcmp(id->id, catalog->entries[j].highest.id)) return 0;
    }
    return 1;
}

/* The pending journal survives replacement of active. Both records cover
 * every byte of the catalog(s), including rollback targets and release floors.
 * Checksums detect incomplete writes. Archive signatures still authorize files. */
enum record_status { RECORD_IO, RECORD_BAD, RECORD_ABSENT, RECORD_LEGACY, RECORD_OK };

static int save_catalog(int store, const char *name, const struct catalog *target,
                        const struct catalog *prior) {
    size_t size = (prior ? 2 : 1) * sizeof(*target);
    unsigned char *bytes = malloc(size + 65);
    if (!bytes) return 0;
    memcpy(bytes, target, sizeof(*target));
    if (prior) memcpy(bytes + sizeof(*target), prior, sizeof(*prior));
    package_digest(bytes, size, (char *)bytes + size);
    int ok = write_record(store, name, bytes, size + 65, 0600);
    free(bytes);
    return ok;
}

static enum record_status load_catalog(int store, const char *name, struct catalog *target,
                                       struct catalog *prior) {
    int fd = openat(store, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return errno == ENOENT ? RECORD_ABSENT : RECORD_IO;
    struct stat st;
    enum record_status status = RECORD_IO;
    size_t size = (prior ? 2 : 1) * sizeof(*target);
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == geteuid() && !(st.st_mode & 0022)) {
        if (st.st_size == (off_t)sizeof(*target)) {
            if (read_bytes(fd, target, sizeof(*target))) {
                status = target->magic == LIVE_LEGACY ? RECORD_LEGACY : RECORD_BAD;
                target->magic = LIVE_MAGIC;
            }
        } else if (st.st_size == (off_t)(size + 65)) {
            unsigned char *bytes = malloc(size + 65);
            if (bytes && read_bytes(fd, bytes, size + 65)) {
                char digest[65];
                package_digest(bytes, size, digest);
                status = RECORD_BAD;
                if (!memcmp(digest, bytes + size, 65)) {
                    memcpy(target, bytes, sizeof(*target));
                    if (prior) memcpy(prior, bytes + sizeof(*target), sizeof(*prior));
                    status = RECORD_OK;
                }
            }
            free(bytes);
        } else status = RECORD_BAD;
    }
    close(fd);
    if ((status == RECORD_OK || status == RECORD_LEGACY) &&
        (!valid_catalog(target) || !target->generation)) return RECORD_BAD;
    return status;
}

enum recovery_action { NONE, RESTORE, REBUILD, FINISH };

static const char *load_transaction(struct live *live, enum recovery_action *action) {
    live->active.magic = LIVE_MAGIC;
    enum record_status active = load_catalog(live->store, "active", &live->active, NULL);
    enum record_status pending = load_catalog(live->store, "pending", &live->next, &live->prior);
    if (active == RECORD_IO || (active == RECORD_BAD && pending != RECORD_OK))
        return "Invalid active system catalog.";
    *action = NONE;
    if (pending == RECORD_ABSENT) return NULL;
    if (pending == RECORD_BAD || pending == RECORD_IO) return "Invalid pending system catalog.";
    *action = RESTORE;
    if (pending == RECORD_LEGACY) {
        if (active == RECORD_OK || live->next.generation != live->active.generation + 1)
            return "Invalid legacy pending system catalog.";
        return NULL;
    }

    const struct catalog *prior = &live->prior;
    if (!valid_catalog(prior) || (!prior->generation && prior->count) ||
        live->next.generation != prior->generation + 1) return "Invalid pending system generations.";
    if (active == RECORD_BAD || active == RECORD_ABSENT) {
        live->active = *prior;
        *action = REBUILD;
    } else if (!memcmp(&live->active, &live->next, sizeof(live->active))) {
        *action = FINISH;
    } else if (memcmp(&live->active, prior, sizeof(live->active))) {
        return "Active system catalog conflicts with pending journal.";
    }
    return NULL;
}

static struct entry *find_entry(struct catalog *catalog, const char *id) {
    for (unsigned i = 0; i < catalog->count; ++i)
        if (!strcmp(catalog->entries[i].highest.id, id)) return catalog->entries + i;
    return NULL;
}

static struct package *find_package(const struct selection *set, const char *id) {
    for (unsigned i = 0; i < set->count; ++i)
        if (!strcmp(set->items[i]->receipt.package.id, id)) return set->items[i];
    return NULL;
}

static const struct package_file *find_file(const struct package *pkg, const char *path) {
    if (pkg) for (unsigned i = 0; i < pkg->count; ++i)
        if (!strcmp(pkg->files[i].path, path)) return pkg->files + i;
    return NULL;
}

static const char *open_archive(struct live *live, int dir, const char *path, int cache,
                                struct package **out) {
    if (dir == live->store) for (unsigned i = 0; i < live->count; ++i) {
        if (!strcmp(path, live->packages[i]->receipt.archive)) {
            *out = live->packages[i];
            return NULL;
        }
    }
    if (live->count == LIVE_ACTIVE * 2) return "Too many system archives.";
    int fd = openat(dir, path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return "Cannot open system archive.";
    struct stat st;
    int valid = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size <= LIVE_FILE;
    unsigned char *data = valid ? package_archive_buffer(st.st_size) : NULL;
    int ok = data && read_bytes(fd, data, st.st_size);
    close(fd);
    const char *error = "Expected a regular system archive of at most 16 MiB.";
    if (ok) {
        struct package *pkg = calloc(1, sizeof(*pkg));
        if (pkg) {
            live->packages[live->count++] = pkg;
            pkg->system_key = live->key;
            pkg->system_policy = live->policy;
            error = package_envelope(pkg, data, st.st_size, NULL);
            if (!error && pkg->revoked && dir != live->store) error = "Revoked system package.";
            if (!error && dir == live->store && strcmp(path, pkg->receipt.archive))
                error = "Stored system archive digest mismatch.";
            if (!error && pkg->tar_size > LIVE_BYTES - live->bytes)
                error = "Live transaction exceeds 64 MiB expanded.";
            if (!error && cache) {
                if ((size_t)st.st_size > LIVE_BYTES - live->compressed)
                    error = "System archives exceed 64 MiB compressed.";
                else {
                    live->compressed += st.st_size;
                    live->incoming[live->count - 1].data = data;
                    live->incoming[live->count - 1].size = st.st_size;
                    data = NULL;
                }
            }
            if (!error) {
                live->bytes += pkg->tar_size;
                *out = pkg;
            }
        } else error = "Cannot allocate system package.";
    }
    if (data) munmap(data, st.st_size);
    return error;
}

static const char *select_packages(struct live *live, const struct catalog *catalog, struct selection *set) {
    for (unsigned i = 0; i < catalog->count; ++i) {
        const struct entry *entry = catalog->entries + i;
        if (!*entry->current) continue;
        if (set->count == LIVE_ACTIVE) return "At most 16 live system packages can be active.";
        struct package *pkg = NULL;
        const char *error = open_archive(live, live->store, entry->current, 0, &pkg);
        if (error) return error;
        int order = srv_package_compare_release(&pkg->receipt.package, &entry->highest);
        if (strcmp(entry->highest.id, pkg->receipt.package.id) || order > 0 ||
            (!order && strcmp(entry->floor, pkg->receipt.archive))) return "System archive differs from catalog.";
        for (unsigned j = 0; j < set->count; ++j) {
            const struct package *other = set->items[j];
            if (*pkg->application && !strcmp(pkg->application, other->application))
                return "Duplicate system application ID.";
            for (unsigned a = 0; a < pkg->count; ++a) {
                const struct package_file *left = pkg->files + a;
                for (unsigned b = 0; b < other->count; ++b) {
                    const struct package_file *right = other->files + b;
                    if (!strcasecmp(left->path, right->path) &&
                        (!left->directory || !right->directory || strcmp(left->path, right->path) ||
                         !strncmp(left->path, "apps/", 5))) return "System package ownership conflict.";
                }
            }
        }
        set->items[set->count++] = pkg;
    }
    unsigned done = 0, ordered = 0;
    for (unsigned round = 0; round < set->count; ++round) {
        unsigned start = done;
        for (unsigned i = 0; i < set->count; ++i) {
            if (done & (1u << i)) continue;
            const struct srv_package_receipt *receipt = &set->items[i]->receipt;
            unsigned required = 0;
            for (unsigned j = 0; j < receipt->dependencies; ++j) {
                unsigned k = 0;
                while (k < set->count && !srv_package_satisfies(receipt, j, &set->items[k]->receipt.package)) ++k;
                if (k == set->count) return "Unsatisfied live system dependency.";
                required |= 1u << k;
            }
            if ((required & done) == required) {
                set->order[ordered++] = set->items[i];
                done |= 1u << i;
            }
        }
        if (start == done) break;
    }
    return done == (1u << set->count) - 1 ? NULL : "Live system dependency cycle.";
}

/* In recovery every file must be absent or match one of the two inventories.
 * Outside recovery even identical bytes cannot transfer ownership. */
static int matches(int fd, const struct package_file *first, const struct package_file *second) {
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 0022) ||
        st.st_size < 0 || st.st_size > LIVE_FILE) return 0;
    size_t size = st.st_size;
    unsigned char *data = package_archive_buffer(size ? size : 1);
    if (!data) return 0;
    int ok = read_bytes(fd, data, size);
    char digest[65];
    if (ok) package_digest(data, size, digest);
    munmap(data, size ? size : 1);
    return ok && ((first && (st.st_mode & 07777) == first->mode && first->size == size && !strcmp(first->hash, digest)) ||
                  (second && (st.st_mode & 07777) == second->mode && second->size == size && !strcmp(second->hash, digest)));
}

enum inspection { STRICT_FILE, UNCHANGED_FILE, INTERRUPTED_FILE };

static int inspect_file(int volume, const struct package_file *file, const struct package_file *old,
                        int exclusive, enum inspection mode) {
    int recovery = mode == INTERRUPTED_FILE;
    int dir = parent_of(volume, file->path, 0);
    if (dir < 0) return errno == ENOENT && (!old || recovery);
    struct stat st;
    /* A sibling in a shared directory may be the interrupted writer. Only
     * the changed package can remove its staging file. Keep all ownership
     * checks on unchanged files strict, then check the entire restored set. */
    int ok = 1;
    if (mode != UNCHANGED_FILE)
        ok = fstatat(dir, LIVE_TEMP, &st, AT_SYMLINK_NOFOLLOW) < 0 ? errno == ENOENT :
            recovery && S_ISREG(st.st_mode) && st.st_uid == geteuid() &&
            !unlinkat(dir, LIVE_TEMP, 0) && sync_directory(dir);
    if (ok) {
        const char *name = leaf(file->path);
        int fd = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
        if (fd < 0) ok = errno == ENOENT && (!old || recovery);
        else if (file->directory) {
            ok = trusted_dir(fd) >= 0;
            if (ok) close(fd);
            if (exclusive && !old && !recovery) ok = 0;
        } else {
            ok = (old || recovery) && matches(fd, old, recovery ? file : NULL);
            close(fd);
        }
    }
    close(dir);
    return ok;
}

static int app_available(struct live *live, const struct package *pkg) {
    int fd = directory(live->volume, "apps", 0, 0);
    if (fd < 0) return errno == ENOENT;
    DIR *dir = fdopendir(fd);
    if (!dir) { close(fd); return 0; }
    int ok = 1;
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        if (!srv_bundle_named(entry->d_name)) continue;
        char path[SRV_BUNDLE_PATH];
        struct srv_bundle app;
        if (snprintf(path, sizeof(path), "%s/apps/%s", live->path, entry->d_name) >= (int)sizeof(path) ||
            (srv_bundle_open(path, &app) == SRV_BUNDLE_OK && !strcmp(app.id, pkg->application))) {
            ok = 0;
            break;
        }
    }
    closedir(dir);
    return ok;
}

static int busy(struct live *live, const struct package *pkg) {
    if (!*pkg->app_path) return 0;
    char path[SRV_BUNDLE_PATH];
    return snprintf(path, sizeof(path), "%s/%s", live->path, pkg->app_path) >= (int)sizeof(path) ||
        srv_package_generation_in_use(path);
}

static const char *preflight(struct live *live, const struct selection *from, const struct selection *to,
                             int recovery) {
    for (unsigned i = 0; i < from->count; ++i) {
        struct package *pkg = from->items[i];
        const struct package *next = find_package(to, pkg->receipt.package.id);
        if (next != pkg && busy(live, pkg)) return "Close running system applications first.";
        for (unsigned j = 0; j < pkg->count; ++j) {
            const struct package_file *file = pkg->files + j;
            const struct package_file *other = find_file(next, file->path);
            enum inspection mode = !recovery ? STRICT_FILE : next == pkg ? UNCHANGED_FILE : INTERRUPTED_FILE;
            if (!inspect_file(live->volume, file, recovery && other ? other : file, 0, mode))
                return "Live system file missing, modified or unsafe.";
        }
    }
    for (unsigned i = 0; i < to->count; ++i) {
        const struct package *pkg = to->items[i], *old = find_package(from, pkg->receipt.package.id);
        if (old == pkg) continue;
        if (old && (strcmp(old->application, pkg->application) || strcmp(old->app_path, pkg->app_path)))
            return "System upgrade changes application identity or location.";
        if (*pkg->application && !old && !recovery && !app_available(live, pkg))
            return "System application ID already present.";
        for (unsigned j = 0; j < pkg->count; ++j) {
            const struct package_file *file = pkg->files + j, *prior = find_file(old, file->path);
            if ((prior && file->directory != prior->directory) ||
                !inspect_file(live->volume, file, prior, !strcmp(file->path, pkg->app_path),
                              recovery ? INTERRUPTED_FILE : STRICT_FILE))
                return "Unowned, modified or unsafe system path.";
        }
    }
    return NULL;
}

static int manifest_file(const struct package *pkg, const struct package_file *file) {
    size_t n = strlen(pkg->app_path);
    return n && !strncmp(file->path, pkg->app_path, n) &&
        !strcmp(file->path + n, "/Contents/manifest.json");
}

static int withdraw(int volume, const struct package_file *file) {
    int dir = parent_of(volume, file->path, 0);
    if (dir < 0) return errno == ENOENT;
    int ok = !unlinkat(dir, leaf(file->path), file->directory ? AT_REMOVEDIR : 0) || errno == ENOENT;
    if (ok) ok = sync_directory(dir);
    close(dir);
    return ok;
}

/* Withdraw changed bundles from discovery before replacing their payloads.
 * Leave shared directories and all files outside the inventory alone. */
static int apply(struct live *live, const struct selection *from, const struct selection *to) {
    for (int pass = 0; pass < 2; ++pass) {
        for (unsigned i = 0; i < from->count; ++i) {
            struct package *pkg = from->items[i], *next = find_package(to, pkg->receipt.package.id);
            if (next == pkg) continue;
            for (unsigned j = pkg->count; j > 0; --j) {
                struct package_file *file = pkg->files + j - 1;
                if (manifest_file(pkg, file) != !pass) continue;
                if (pass && find_file(next, file->path)) continue;
                if (file->directory && strncmp(file->path, "apps/", 5)) continue;
                if (!withdraw(live->volume, file)) return 0;
            }
        }
    }
    interrupt_at("withdrawn");
    for (int pass = 0; pass < 2; ++pass) {
        if (pass) interrupt_at("payload");
        for (unsigned i = 0; i < to->count; ++i) {
            struct package *pkg = to->items[i];
            if (pkg == find_package(from, pkg->receipt.package.id)) continue;
            for (unsigned j = 0; j < pkg->count; ++j) {
                struct package_file *file = pkg->files + j;
                if (manifest_file(pkg, file) != pass) continue;
                int dir = parent_of(live->volume, file->path, 1);
                if (dir < 0) return 0;
                const char *name = leaf(file->path);
                int ok = 1;
                if (file->directory) {
                    int child = directory(dir, name, 1, 0755);
                    if (child < 0) ok = 0;
                    else close(child);
                } else ok = write_record(dir, name, file->data, file->size, file->mode);
                close(dir);
                if (!ok) return 0;
            }
        }
    }
    return 1;
}

static void describe(const char *action, const struct package *pkg) {
    const struct srv_package_identity *id = &pkg->receipt.package;
    printf("%s %s %s-%u\n", action, id->id, id->version, id->revision);
}

static int changes(struct live *live) {
    int changed = 0;
    for (unsigned i = 0; i < live->before.count; ++i) {
        struct package *old = live->before.items[i];
        if (!find_package(&live->after, old->receipt.package.id)) {
            describe("Remove", old);
            changed++;
        }
    }
    for (unsigned i = 0; i < live->after.count; ++i) {
        struct package *pkg = live->after.items[i];
        struct package *old = find_package(&live->before, pkg->receipt.package.id);
        if (pkg != old) {
            describe(old ? "Replace" : "Install", pkg);
            changed++;
        }
    }
    return changed;
}

static const char *choose(struct catalog *catalog, const struct package *pkg) {
    const struct srv_package_identity *id = &pkg->receipt.package;
    struct entry *entry = find_entry(catalog, id->id);
    if (!entry) {
        if (catalog->count == LIVE_HISTORY) return "System package history full.";
        entry = catalog->entries + catalog->count++;
    } else {
        int order = srv_package_compare_release(id, &entry->highest);
        if (order < 0 || (!order && strcmp(entry->floor, pkg->receipt.archive)))
            return "System release downgrade or changed release. Use rollback to restore a generation.";
    }
    entry->highest = *id;
    strcpy(entry->floor, pkg->receipt.archive);
    strcpy(entry->current, pkg->receipt.archive);
    return NULL;
}

static const char *finish_journal(struct live *live) {
    if (!sync_directory(live->store) || unlinkat(live->store, "pending", 0) ||
        !sync_directory(live->store)) return "Cannot finish transaction. Run srvpkg system recover.";
    return NULL;
}

static const char *restore(struct live *live, int repair) {
    const char *error = preflight(live, &live->after, &live->before, 1);
    if (error) return error;
    if (!apply(live, &live->after, &live->before) ||
        preflight(live, &live->before, &live->before, 0))
        return "Recovery incomplete. Retry srvpkg system recover.";
    if (repair) {
        if (live->active.generation) {
            if (!save_catalog(live->store, "active", &live->active, NULL))
                return "Cannot restore active system catalog.";
        } else if (unlinkat(live->store, "active", 0) && errno != ENOENT)
            return "Cannot clear incomplete initial system catalog.";
    }
    interrupt_at("restored");
    if ((error = finish_journal(live))) return error;
    puts("Previous live system selection restored.");
    return NULL;
}

/* Retain only inputs referenced by the active or rollback selection. Hashes
 * for newer rejected releases remain in the catalog after archive cleanup. */
static const char *clean_archives(struct live *live) {
    int fd = openat(live->store, ".", O_RDONLY | O_DIRECTORY);
    DIR *dir = fd < 0 ? NULL : fdopendir(fd);
    if (!dir) {
        if (fd >= 0) close(fd);
        return "Cannot enumerate live system archive cache.";
    }
    unsigned removed = 0;
    const char *error = NULL;
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        const char *name = entry->d_name;
        if (strlen(name) != 64 || !digest_valid(name)) continue;
        int keep = 0;
        for (unsigned i = 0; i < live->active.count; ++i) {
            struct entry *item = live->active.entries + i;
            if (!strcmp(item->current, name) || !strcmp(item->previous, name)) keep = 1;
        }
        if (keep) continue;
        if (unlinkat(live->store, name, 0)) {
            error = "Cannot remove unused live system archive.";
            break;
        }
        ++removed;
    }
    closedir(dir);
    printf("Removed %u unused system archives.\n", removed);
    return error;
}

static const char *commit(struct live *live) {
    for (unsigned i = 0; i < live->count; ++i) {
        if (live->incoming[i].data && !write_record(live->store, live->packages[i]->receipt.archive,
                live->incoming[i].data, live->incoming[i].size, 0600))
            return "Cannot retain signed system archive.";
    }
    if (!save_catalog(live->store, "pending", &live->next, &live->active))
        return "Cannot save live system transaction.";
    interrupt_at("pending");
    if (!apply(live, &live->before, &live->after) || preflight(live, &live->after, &live->after, 0))
        return restore(live, 0) ? "Interrupted system change. Run srvpkg system recover." :
            "Live system change failed. Previous selection restored.";
    interrupt_at("applied");
    /* A failed rename or directory sync can still have published active.
     * Leave both outcomes to the same restart path. */
    if (!save_catalog(live->store, "active", &live->next, NULL))
        return "Interrupted system change. Run srvpkg system recover.";
    interrupt_at("active");
    const char *error = finish_journal(live);
    if (error) return error;
    printf("Activated live system generation %u.\n", live->next.generation);
    return NULL;
}

static const struct repo_target *target_for(struct live *live, const char *id) {
    const struct repo_catalog *catalog = &live->source->catalog;
    for (unsigned i = 0; i < catalog->count; ++i)
        if (!strcmp(id, catalog->items[i].package.id)) return catalog->items + i;
    return NULL;
}

/* Fetch one current release per ID. Preserve the verified snapshot until the
 * whole graph passes preflight so a rejected plan cannot populate the store. */
static const char *request(struct live *live, const struct repo_target *target) {
    if (!target) return "Package unavailable from the system repository.";
    if (target->length > LIVE_FILE || target->length > LIVE_BYTES - live->compressed)
        return "System repository archive limit exceeded.";
    struct entry *entry = find_entry(&live->next, target->package.id);
    if (entry && !strcmp(entry->current, target->hash)) return NULL;
    if (live->mode == AUTO_INSTALLED && (!entry || !*entry->current))
        return "New system dependency requires auto-update enable --with-dependencies.";
    if (live->count - live->before.count >= LIVE_ACTIVE) return "Too many system downloads.";
    struct package *pkg = calloc(1, sizeof(*pkg));
    if (!pkg) return "Cannot allocate system download.";
    unsigned index = live->count++;
    live->packages[index] = pkg;
    pkg->system_key = live->key;
    pkg->system_policy = live->policy;
    live->incoming[index].size = target->length;
    const char *error = repo_download(&live->source->docs, target, NULL, pkg, &live->incoming[index].data);
    if (error) return error;
    if (pkg->revoked) return "Revoked system package.";
    if (pkg->tar_size > LIVE_BYTES - live->bytes) return "Live transaction exceeds 64 MiB expanded.";
    live->bytes += pkg->tar_size;
    live->compressed += target->length;
    describe("Downloaded", pkg);
    return choose(&live->next, pkg);
}

static const char *resolve(struct live *live, int upgrade, int count, char **ids) {
    const char *error;
    if (upgrade) {
        for (unsigned i = 0; i < live->before.count; ++i) {
            struct package *pkg = live->before.items[i];
            if (live->mode && srv_package_held(live->store, pkg->receipt.package.id)) {
                describe("Held", pkg);
                if (pkg->revoked) return "Revoked system package is held.";
                continue;
            }
            const struct repo_target *target = target_for(live, pkg->receipt.package.id);
            if (pkg->revoked) {
                describe("Revoked", pkg);
                if (!target || srv_package_compare_release(&target->package, &pkg->receipt.package) <= 0)
                    return "Revoked system package has no newer replacement.";
            }
            if (!target || srv_package_compare_release(&target->package, &pkg->receipt.package) < 0) continue;
            if ((error = request(live, target))) return error;
        }
    } else for (int i = 0; i < count; ++i) {
        for (int j = 0; j < i; ++j) if (!strcmp(ids[i], ids[j])) return "Duplicate system package request.";
        if ((error = request(live, target_for(live, ids[i])))) return error;
    }
    /* Newly fetched dependencies extend this bounded work list. Check all
     * reverse edges and cycles in select_packages before publishing. */
    for (unsigned i = live->before.count; i < live->count; ++i) {
        const struct srv_package_receipt *receipt = &live->packages[i]->receipt;
        for (unsigned j = 0; j < receipt->dependencies; ++j) {
            const char *id = receipt->requires[j].id;
            const struct entry *entry = find_entry(&live->next, id);
            if (entry && *entry->current) {
                struct package *current = NULL;
                error = open_archive(live, live->store, entry->current, 0, &current);
                if (error) return error;
                if (srv_package_satisfies(receipt, j, &current->receipt.package)) continue;
            }
            if ((live->mode || live->browser) && srv_package_held(live->store, id)) {
                printf("Held %s.\n", id);
                return "Required system dependency is held.";
            }
            const struct repo_target *target = target_for(live, id);
            if (!target || !srv_package_satisfies(receipt, j, &target->package))
                return "No compatible dependency in system repository.";
            if ((error = request(live, target))) return error;
        }
    }
    int dir = directory(live->store, "repository", 0, 0700);
    if (dir < 0) return "Cannot open system repository state.";
    error = live_source_recheck(live->source, dir);
    close(dir);
    return error;
}

static void source_close(struct live *live) {
    if (live->source) {
        free(live->source->ca);
        free(live->source);
        live->source = NULL;
    }
}

static const char *source_open(struct live *live, const char *action, const char *arg,
                               enum clock_action clock_action) {
    source_close(live);
    live->source = calloc(1, sizeof(*live->source));
    if (!live->source) return "Cannot allocate system source.";
    live->source->clock_action = clock_action;
    if (live->following) live->source->feed = live->pin;
    int dir = directory(live->store, "repository", 1, 0700);
    if (dir < 0) return "Cannot open system repository state.";
    const char *error = live_source_open(live->source, live->etc, dir, action, arg);
    close(dir);
    return error;
}

static int store_lock(int store, const char *name) {
    int fd = openat(store, name, O_RDWR | O_CREAT | O_NOFOLLOW, 0600);
    if (fd < 0) return -1;
    struct flock writer = {.l_type = F_WRLCK, .l_whence = SEEK_SET};
    if (!fcntl(fd, F_SETLKW, &writer)) return fd;
    close(fd);
    return -1;
}

/* A hold is restrictive, so even an incomplete marker counts. Create the
 * marker directly. The profile writer stages through "pending", which is
 * the system transaction journal in this directory. */
static const char *system_holds(struct live *live, int argc, char **argv) {
    int list = !strcmp(argv[0], "holds"), hold = !strcmp(argv[0], "hold");
    if (list ? argc != 1 : argc != 2 || !srv_bundle_id_valid(argv[1]))
        return "Expected system holds or system hold|unhold PACKAGE-ID.";
    int lock = store_lock(live->store, "auto-update.lock");
    if (lock < 0) return "Cannot lock automatic system update policy.";
    const char *error = NULL;
    if (list) error = repo_list_holds(live->store);
    else {
        char name[SRV_BUNDLE_ID + 5];
        snprintf(name, sizeof(name), "hold-%s", argv[1]);
        if (hold) {
            int fd = openat(live->store, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
            if (fd >= 0) {
                int ok = package_write_all(fd, "held\n", 5);
                if (close(fd) || !ok) error = "Cannot persist system package hold.";
            } else if (errno != EEXIST) error = "Cannot create system package hold.";
        } else if (unlinkat(live->store, name, 0) && errno != ENOENT)
            error = "Cannot clear system package hold.";
        if (!error && !sync_directory(live->store)) error = "Cannot sync system package hold.";
        if (!error) printf("%s %s.\n", hold ? "Held" : "Unheld", argv[1]);
    }
    close(lock);
    return error;
}

static void report_policy(enum auto_mode mode) {
    const char *names[] = {"disabled", "refresh only", "installed packages",
                           "installed packages and new dependencies"};
    printf("Automatic system updates: %s.\n", names[mode]);
}

/* A private record binds the selected scope to the boot policy, current
 * signed root and system publisher. Catalog generation can advance. */
static void policy_digest(struct live *live, enum auto_mode mode, char out[65]) {
    char root[65], publisher[65], input[256];
    package_digest((unsigned char *)live->source->root, strlen(live->source->root), root);
    package_digest(live->key, sizeof(live->key), publisher);
    snprintf(input, sizeof(input), "system-auto-v1 %u %s %s %s", (unsigned)mode,
             live->source->binding, root, publisher);
    package_digest((unsigned char *)input, strlen(input), out);
}

static enum auto_mode read_policy(struct live *live) {
    char saved[65], expected[65];
    struct stat st;
    if (fstatat(live->store, "auto-update", &st, AT_SYMLINK_NOFOLLOW) ||
        !S_ISREG(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 0022) ||
        !package_read_record(live->store, "auto-update", saved, sizeof(saved))) return AUTO_OFF;
    for (enum auto_mode mode = AUTO_REFRESH; mode <= AUTO_DEPENDENCIES; ++mode) {
        policy_digest(live, mode, expected);
        if (!strcmp(saved, expected)) return mode;
    }
    return AUTO_OFF;
}

/* Revocation can proceed during a network wait or pending recovery. The
 * store writer takes this second lock only to enroll or commit. */
static const char *set_policy(struct live *live, enum auto_mode mode, int explicit) {
    int lock = store_lock(live->store, "auto-update.lock");
    if (lock < 0) return "Cannot lock automatic system update policy.";
    const char *error = NULL;
    if (mode == AUTO_OFF) {
        if (!unlinkat(live->store, "auto-update", 0)) {
            explicit = 1;
            if (!sync_directory(live->store)) error = "Cannot sync automatic system update policy.";
        } else if (errno != ENOENT) error = "Cannot disable automatic system updates.";
    } else {
        char record[65];
        policy_digest(live, mode, record);
        if (!write_record(live->store, "auto-update", record, 64, 0600))
            error = "Cannot save automatic system update policy.";
    }
    close(lock);
    if (!error && explicit) report_policy(mode);
    return error;
}

static const char *automatic(struct live *live, int argc, char **argv, int *upgrade, int *plan) {
    int enable = argc >= 2 && !strcmp(argv[1], "enable");
    if (argc != 2 && !(enable && argc == 3 && !strcmp(argv[2], "--with-dependencies")))
        return "Expected system auto-update status|refresh-only|enable [--with-dependencies]|plan|check|disable.";
    int refresh = !strcmp(argv[1], "refresh-only");
    const char *error;
    if (enable || refresh) {
        /* Require a previously verified, fresh catalog for enrollment. */
        error = source_open(live, "upgrade", NULL, CLOCK_ADVANCE);
        if (error) return error;
        return set_policy(live, refresh ? AUTO_REFRESH :
                          argc == 3 ? AUTO_DEPENDENCIES : AUTO_INSTALLED, 1);
    }

    int status = !strcmp(argv[1], "status");
    *plan = !strcmp(argv[1], "plan");
    if (!status && !*plan && strcmp(argv[1], "check")) return "Invalid system auto-update command.";
    struct stat st;
    if (fstatat(live->store, "auto-update", &st, AT_SYMLINK_NOFOLLOW) && errno == ENOENT) {
        if (!status) return "Automatic system updates are disabled.";
        report_policy(AUTO_OFF);
        return NULL;
    }
    /* Expired metadata can identify an enrollment for refresh only. A plan
     * or install always reopens the saved catalog with freshness enforced. */
    if ((error = source_open(live, "auto-status", NULL, CLOCK_CHECK))) return error;
    live->mode = read_policy(live);
    if (!live->mode) return "Invalid or stale automatic system update policy. Disable and enroll again.";
    report_policy(live->mode);
    if (status) return NULL;
    if (!*plan && (error = source_open(live, "update", NULL, CLOCK_ADVANCE))) return error;
    if (read_policy(live) != live->mode) return "Automatic system update policy changed.";
    *upgrade = live->mode != AUTO_REFRESH;
    return NULL;
}

/* Bind the UI snapshot to the actual signed metadata, boot and publisher
 * pins, trusted root and the entire installed generation (including floors).
 * A signed timestamp authenticates the snapshot and its target index. */
static void browser_digest(struct live *live, char digest[65]) {
    char hashes[5][65];
    package_digest(live->key, sizeof(live->key), hashes[0]);
    package_digest((unsigned char *)live->source->root, strlen(live->source->root), hashes[1]);
    package_digest((unsigned char *)live->source->docs.timestamp, strlen(live->source->docs.timestamp), hashes[2]);
    package_digest((unsigned char *)&live->active, sizeof(live->active), hashes[3]);
    memcpy(hashes[4], live->source->binding, sizeof(hashes[4]));
    package_digest((unsigned char *)hashes, sizeof(hashes), digest);
}

static enum repo_availability browser_state(struct live *live, const struct repo_target *target,
                                            char installed[48]) {
    const struct srv_package_identity *release = &target->package;
    const struct package *current = find_package(&live->before, release->id);
    if (current) {
        const struct srv_package_identity *old = &current->receipt.package;
        snprintf(installed, 48, "%s-%u", old->version, old->revision);
        int order = srv_package_compare_release(release, old);
        if (order < 0) return NEWER_LOCAL;
        if (!order) return strcmp(target->hash, current->receipt.archive) ? SUSPENDED : CURRENT;
    }
    const struct entry *entry = find_entry(&live->active, release->id);
    if (entry) {
        int order = srv_package_compare_release(release, &entry->highest);
        if (order < 0 || (!order && strcmp(target->hash, entry->floor))) return SUSPENDED;
    }
    if (srv_package_held(live->store, release->id)) return HELD;
    return current ? CAN_UPDATE : CAN_INSTALL;
}

static const char *browser_load(struct live *live) {
    const char *error = source_open(live, "upgrade", NULL, CLOCK_CHECK);
    if (!error) error = preflight(live, &live->before, &live->before, 0);
    if (error) return error;
    struct repo_browser *view = live->browser;
    view->catalog = live->source->catalog;
    strcpy(view->origin, live->source->docs.origin);
    browser_digest(live, view->digest);
    for (unsigned i = 0; i < view->catalog.count; ++i) {
        view->availability[i] = browser_state(live, view->catalog.items + i, view->installed[i]);
        if (view->availability[i] == CAN_UPDATE) ++view->updates;
    }
    return NULL;
}

static const char *browser_recheck(struct live *live) {
    const struct repo_browser *view = live->browser;
    unsigned index = live->selected;
    char digest[65], installed[48] = {0};
    browser_digest(live, digest);
    if (memcmp(digest, view->digest, sizeof(digest)) || index >= live->source->catalog.count)
        return "System catalog or installed packages changed. Refresh and review again.";
    const struct repo_target *target = live->source->catalog.items + index;
    enum repo_availability state = browser_state(live, target, installed);
    if (state == HELD) return "System package is held.";
    const struct repo_target *shown = view->catalog.items + index;
    if (state != view->availability[index] || strncmp(installed, view->installed[index], sizeof(installed)) ||
        strncmp(target->package.id, shown->package.id, sizeof(target->package.id)) ||
        strncmp(target->hash, shown->hash, sizeof(target->hash)))
        return "System package changed. Refresh and review again.";
    return NULL;
}

static const char *finish_selection(struct live *live, int plan) {
    if (!changes(live)) { puts("No live system changes."); return NULL; }
    return plan ? NULL : commit(live);
}

static const char *guarded_finish(struct live *live, int plan) {
    int lock = store_lock(live->store, "auto-update.lock");
    if (lock < 0) return "Cannot lock automatic system update policy.";
    const char *error = NULL;
    if (live->mode && read_policy(live) != live->mode) error = "Automatic system update policy changed.";
    struct package *downloads[LIVE_ACTIVE];
    unsigned count = 0;
    /* Admins can add holds while the writer waits on the mirror. Check
     * every changed package, including newly resolved dependencies. */
    for (unsigned i = 0; !error && i < live->after.count; ++i) {
        struct package *pkg = live->after.order[i];
        const char *id = pkg->receipt.package.id;
        if (pkg == find_package(&live->before, id)) continue;
        if (srv_package_held(live->store, id)) error = "System package held during download.";
        downloads[count++] = pkg;
    }
    if (!error && live->browser)
        error = repo_review_packages(&live->browser->review, downloads, count, plan);
    if (!error) error = finish_selection(live, plan);
    close(lock);
    return error;
}

static const char *transaction(struct live *live, int argc, char **argv) {
    const char *action = argv[0];
    int verify = !strcmp(action, "verify"), plan = !strcmp(action, "plan");
    int remove = !strcmp(action, "remove"), install = !strcmp(action, "install");
    int recover = !strcmp(action, "recover"), rollback = !strcmp(action, "rollback");
    int list = !strcmp(action, "list"), check = !strcmp(action, "check"), clean = !strcmp(action, "clean");
    int correct_clock = ((!strcmp(action, "update") && argc == 2) ||
                         (!strcmp(action, "rotate-root") && argc == 3)) &&
                        !strcmp(argv[argc - 1], "--recover-clock");
    if (correct_clock) --argc;
    int metadata = (!strcmp(action, "update") && argc == 1) || (!strcmp(action, "search") && argc <= 2) ||
                   (!strcmp(action, "rotate-root") && argc == 2);
    int upgrade = !strcmp(action, "upgrade"), auto_update = !strcmp(action, "auto-update");
    int remote = (plan || install) && argc >= 2 && !strcmp(argv[1], "--repo");
    if (upgrade) {
        if (argc > 2 || (argc == 2 && strcmp(argv[1], "--plan"))) return "Expected system upgrade [--plan].";
        plan = argc == 2;
    } else if (remote) {
        if (argc < 3 || argc > LIVE_ACTIVE + 2) return "Expected 1 to 16 repository IDs.";
    } else if (verify || plan || install || remove) {
        if (argc < 2 || argc > LIVE_ACTIVE + 1) return "Expected 1 to 16 system packages.";
    } else if (!metadata && !auto_update && (argc != 1 || !(recover || rollback || list || check || clean))) return "Invalid system command.";

    enum recovery_action recovery;
    const char *error;
    if (rollback || (metadata && !strcmp(action, "rotate-root"))) {
        error = set_policy(live, AUTO_OFF, 0);
        if (error) return error;
    }
    error = load_transaction(live, &recovery);
    if (error) return error;
    if (recovery != NONE && !recover) return "Interrupted system change. Run srvpkg system recover.";
    if (auto_update) {
        error = automatic(live, argc, argv, &upgrade, &plan);
        if (error || !upgrade) return error;
    }
    if (metadata) {
        enum clock_action mode = correct_clock ? CLOCK_RECOVER : !strcmp(action, "search") ? CLOCK_CHECK : CLOCK_ADVANCE;
        return source_open(live, action, argc == 2 ? argv[1] : NULL, mode);
    }
    if (live->following && !(recover || remove || clean || list) && !repo_feed_valid(live->pin, 1, 1))
        return "Expired system publisher feed. Run srvpkg system update.";
    error = select_packages(live, &live->active, &live->before);
    if (error) return error;
    if (recovery == FINISH) {
        error = preflight(live, &live->before, &live->before, 0);
        if (error) return error;
        if ((error = finish_journal(live))) return error;
        puts("Verified committed live system selection.");
        return NULL;
    }
    if (recovery != NONE) {
        error = select_packages(live, &live->next, &live->after);
        return error ? error : restore(live, recovery == REBUILD);
    }
    if (recover) { puts("No pending system change."); return NULL; }
    if (clean) return clean_archives(live);
    if (list && live->browser) return browser_load(live);
    if (list || check) {
        if (check) for (unsigned i = 0; i < live->before.count; i++)
            if (live->before.items[i]->revoked) return "Revoked system package.";
        if (check && (error = preflight(live, &live->before, &live->before, 0))) return error;
        printf("Live system generation %u.\n", live->active.generation);
        for (unsigned i = 0; i < live->before.count; ++i)
            describe(live->before.items[i]->revoked ? "Revoked" : check ? "Checked" : "Installed", live->before.items[i]);
        return NULL;
    }
    live->next = live->active;
    if (!++live->next.generation) return "System generation counter exhausted.";
    if (rollback && !live->active.generation) return "No live system generation to roll back.";
    for (unsigned i = 0; i < live->active.count; ++i) {
        struct entry *entry = live->next.entries + i;
        if (rollback) strcpy(entry->current, live->active.entries[i].previous);
        strcpy(entry->previous, live->active.entries[i].current);
    }
    if (remote || upgrade) {
        error = source_open(live, upgrade ? "upgrade" : action, NULL, plan ? CLOCK_CHECK : CLOCK_ADVANCE);
        if (!error && live->browser) error = browser_recheck(live);
        if (!error) error = resolve(live, upgrade, upgrade ? 0 : argc - 2, upgrade ? NULL : argv + 2);
        if (error) return error;
    }
    const char *ids[LIVE_ACTIVE];
    for (int i = 1; !remote && !upgrade && i < argc; ++i) {
        if (remove) {
            struct entry *entry = find_entry(&live->next, argv[i]);
            if (!entry || !*entry->current) return "System package is not installed.";
            *entry->current = 0;
            continue;
        }
        struct package *pkg = NULL;
        error = open_archive(live, AT_FDCWD, argv[i], install, &pkg);
        if (error) return error;
        if (verify) { describe("Verified", pkg); continue; }
        for (int j = 1; j < i; ++j) if (!strcmp(ids[j - 1], pkg->receipt.package.id))
            return "Duplicate system package request.";
        ids[i - 1] = pkg->receipt.package.id;
        error = choose(&live->next, pkg);
        if (error) return error;
    }
    if (verify) return NULL;
    error = select_packages(live, &live->next, &live->after);
    if (!error) for (unsigned i = 0; i < live->after.count; i++)
        if (live->after.items[i]->revoked) return "Revoked system package.";
    if (!error) error = preflight(live, &live->before, &live->after, 0);
    if (error) return error;
    return auto_update || live->browser ? guarded_finish(live, plan) : finish_selection(live, plan);
}

/* A trusted boot pin starts enrollment. A reboot with an older image must
 * keep the most recent signed policy, including while offline. Only an
 * independently provisioned newer boot pin may change authority. */
static int load_feed(struct live *live) {
    int dir = directory(live->store, "repository", live->following, 0700);
    if (dir < 0) return !live->following && errno == ENOENT;
    struct stat st;
    const char *name = "publisher.feed";
    int saved = !fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW);
    int ok = saved ? live->following && S_ISREG(st.st_mode) && st.st_uid == geteuid() &&
                     !(st.st_mode & 0022) : errno == ENOENT;
    if (ok && saved) {
        char *text = malloc(sizeof(live->pin));
        ok = text && package_read_record(dir, name, text, sizeof(live->pin));
        if (ok && repo_feed_follows(live->pin, text, 1, 0, 0)) strcpy(live->pin, text);
        else if (ok) ok = repo_feed_follows(text, live->pin, 1, 1, 1) &&
            repo_save_record(dir, name, live->pin, strlen(live->pin), 0600) && sync_directory(dir);
        free(text);
    } else if (ok) {
        ok = fstatat(dir, "publisher-required", &st, AT_SYMLINK_NOFOLLOW) && errno == ENOENT;
        if (ok && live->following)
            ok = repo_save_record(dir, name, live->pin, strlen(live->pin), 0600) && sync_directory(dir);
    }
    if (ok && live->following && fstatat(dir, "publisher-required", &st, AT_SYMLINK_NOFOLLOW))
        ok = errno == ENOENT && repo_save_record(dir, "publisher-required", "1", 1, 0600) && sync_directory(dir);
    close(dir);
    return ok;
}

static const char *run_system(struct live *live, int argc, char **argv) {
#ifdef SRVPKG_HOST
    const char *root = getenv("SRVPKG_SYSTEM_ROOT");
    if (!root || root[0] != '/' || !root[1] ||
        snprintf(live->path, sizeof(live->path), "%s/fat", root) >= (int)sizeof(live->path))
        return "Set SRVPKG_SYSTEM_ROOT to a disposable host fixture.";
#else
    if (getuid() || geteuid()) return "Live system changes require an administrator.";
    const char *root = "/";
    strcpy(live->path, "/fat");
#endif
    char *key = live->pin;
    int base = trusted_dir(open(root, O_RDONLY | O_DIRECTORY | O_NOFOLLOW));
    if (base < 0) return "Cannot access trusted system root.";
    int etc = directory(base, "etc", 0, 0);
    struct stat st;
    int pinned = etc >= 0 && !fstatat(etc, "srvpkg-system.pub", &st, AT_SYMLINK_NOFOLLOW) &&
        S_ISREG(st.st_mode) && st.st_uid == geteuid() && !(st.st_mode & 0022) &&
        package_read_record(etc, "srvpkg-system.pub", key, sizeof(live->pin));
    live->following = pinned && !strncmp(key, SRV_FEED_PREFIX, sizeof(SRV_FEED_PREFIX) - 1);
    if (pinned && (live->following || !strncmp(key, "srvpkg-policy-v1 ", 17))) {
        struct srv_publisher_selection policy;
        pinned = repo_feed_valid(key, 1, 0) && srv_package_policy_select(key, 1, NULL, &policy) &&
            package_unhex(policy.owner, live->key, 32);
        live->policy = key;
    } else pinned = pinned && (strlen(key) == 64 || (strlen(key) == 65 && key[64] == '\n')) && package_unhex(key, live->key, 32);
    live->etc = etc;
    if (pinned) live->volume = directory(base, "fat", 0, 0);
    close(base);
    if (!pinned) return "Boot image has no valid system publisher key.";
    if (live->volume < 0) return "Cannot access trusted system volume.";
    int var = directory(live->volume, "var", 1, 0755);
    if (var < 0) return "Cannot access system state directory.";
    live->store = directory(var, "srvpkg", 1, 0700);
    close(var);
    if (live->store < 0) return "Cannot access system package store.";
    if (argc == 2 && !strcmp(argv[0], "auto-update") && !strcmp(argv[1], "disable"))
        return set_policy(live, AUTO_OFF, 1);
    if (!strcmp(argv[0], "holds") || !strcmp(argv[0], "hold") || !strcmp(argv[0], "unhold"))
        return system_holds(live, argc, argv);
    int lock = store_lock(live->store, "lock");
    const char *error = "Cannot lock live system store.";
    if (lock >= 0) {
        if (!load_feed(live)) error = "Missing or conflicting system publisher feed.";
        else if (!unlinkat(live->store, LIVE_TEMP, 0) || errno == ENOENT)
            error = transaction(live, argc, argv);
        else error = "Cannot clear system staging file.";
    }
    if (lock >= 0) close(lock);
    return error;
}

static const char *execute_system(int argc, char **argv, struct repo_browser *browser, unsigned index) {
    struct live *live = calloc(1, sizeof(*live));
    if (!live) return "Not enough memory for live system selection.";
    live->browser = browser;
    live->selected = index;
    live->etc = live->volume = live->store = -1;
    const char *error = run_system(live, argc, argv);
    for (unsigned i = 0; i < live->count; ++i) {
        if (live->incoming[i].data) munmap(live->incoming[i].data, live->incoming[i].size);
        package_release(live->packages[i]);
    }
    source_close(live);
    if (live->etc >= 0) close(live->etc);
    if (live->store >= 0) close(live->store);
    if (live->volume >= 0) close(live->volume);
    free(live);
    return error;
}

const char *package_system(int argc, char **argv) {
    return execute_system(argc, argv, NULL, 0);
}

const char *repo_system_browse(struct repo_browser *view) {
    memset(view, 0, sizeof(*view));
    char *args[] = {"list", NULL};
    return execute_system(1, args, view, 0);
}

const char *repo_system_apply(struct repo_browser *view, unsigned index, int preview) {
    if (preview) view->review.count = 0;
    else if (!view->review.count) return "Review the system installation first.";
    if (index >= REPO_ITEMS || index >= view->catalog.count ||
        (view->availability[index] != CAN_INSTALL && view->availability[index] != CAN_UPDATE)) {
        view->review.count = 0;
        return "Choose an available system package or update.";
    }
    char *args[] = {preview ? "plan" : "install", "--repo", view->catalog.items[index].package.id, NULL};
    const char *error = execute_system(3, args, view, index);
    if (error || !preview) view->review.count = 0;
    return error;
}
