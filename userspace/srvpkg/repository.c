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

/* Save origin, pinned root and all signed documents as one transaction.
 * HTTPS records end in either the explicit PEM or a system trust marker.
 * Original HTTP-only records end immediately after the targets line. */
#define SYSTEM_CA_MARKER "system-ca\n"
#define CACHE_BYTES (sizeof(CLOCK_MARKER) + REPO_ORIGIN + REPO_ROOT + 2 * REPO_META + 2 * REPO_INDEX + REPO_CA + 7)
/* The unnamed layout is the original profile repository. All sources share
 * the profile lock, installation records and one enrollment per package. */
struct channel {
    int dir;
    char name[PACKAGE_SOURCE_LENGTH];
    char active[PACKAGE_SOURCE_LENGTH + 8], refresh[PACKAGE_SOURCE_LENGTH + 14];
    char prefix[PACKAGE_SOURCE_LENGTH + 2], clock[PACKAGE_SOURCE_LENGTH + 7];
};

static int source_valid(const char *name) {
    if (*name < 'a' || *name > 'z' || strlen(name) >= PACKAGE_SOURCE_LENGTH) return 0;
    for (const char *p = name; *p; ++p)
        if ((*p < 'a' || *p > 'z') && (*p < '0' || *p > '9') && *p != '-') return 0;
    return 1;
}

static void select_channel(struct channel *ch, int dir, const char *name) {
    ch->dir = dir;
    strcpy(ch->name, name);
    if (!strcmp(name, "default")) {
        strcpy(ch->active, "active");
        strcpy(ch->refresh, "auto-refresh");
        strcpy(ch->clock, "clock");
        ch->prefix[0] = 0;
    } else {
        snprintf(ch->active, sizeof(ch->active), "active-%s", name);
        snprintf(ch->refresh, sizeof(ch->refresh), "auto-refresh-%s", name);
        snprintf(ch->clock, sizeof(ch->clock), "clock-%s", name);
        snprintf(ch->prefix, sizeof(ch->prefix), "@%s\n", name);
    }
}

static int compare_sources(const void *a, const void *b) {
    return strcmp(a, b);
}

static const char *scan_sources(int dir, struct package_sources *list, int automatic) {
    int fd = openat(dir, ".", O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    DIR *stream = fd >= 0 ? fdopendir(fd) : NULL;
    if (!stream) {
        if (fd >= 0) close(fd);
        return "Cannot list repositories.";
    }
    const char *error = NULL;
    for (;;) {
        errno = 0;
        struct dirent *item = readdir(stream);
        if (!item) {
            if (errno) error = "Cannot list repositories.";
            break;
        }
        const char *name = "default";
        if (strcmp(item->d_name, "active")) {
            if (strncmp(item->d_name, "active-", 7)) continue;
            name = item->d_name + 7;
            if (!source_valid(name) || !strcmp(name, "default")) continue;
        }
        if (automatic) {
            struct channel ch;
            struct stat st;
            select_channel(&ch, dir, name);
            if (fstatat(dir, ch.refresh, &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode)) continue;
        }
        if (list->count == PACKAGE_SOURCE_LIMIT) {
            error = "Too many repository sources.";
            break;
        }
        strcpy(list->names[list->count++], name);
    }
    if (closedir(stream)) error = "Cannot list repositories.";
    qsort(list->names, list->count, sizeof(list->names[0]), compare_sources);
    return error;
}

const char *package_sources(const char *home, struct package_sources *list, int automatic) {
    list->count = 0;
    int dir = srv_package_repository_directory(home, 0);
    if (dir < 0) return errno == ENOENT ? NULL : "Cannot open repositories.";
    const char *error = scan_sources(dir, list, automatic);
    close(dir);
    return error;
}

struct state {
    enum clock_action clock_action;
    struct repo_browser *browser;
    struct channel channel;
    char saved[CACHE_BYTES], next[CACHE_BYTES], ca[REPO_CA + 1];
    char *system_ca;
    char candidate[REPO_ROOT + 1];
    struct repo_catalog catalog;
};

static const char *system_ca_path(void) {
#ifdef SRVPKG_HOST
    /* Let host interoperability tests isolate their trust store. */
    const char *path = getenv("SSL_CERT_FILE");
    if (path && *path) return path;
#endif
    return "/etc/ssl/certs/ca-certificates.crt";
}

static int system_trust(const char *ca) {
    return ca && !strcmp(ca, SYSTEM_CA_MARKER);
}

/* Snapshot the bundle once per network command. Never copy it into a profile. */
const char *repo_load_ca(char **bundle, enum ca_action action) {
    char *pem = malloc(SYSTEM_CA_MAX + 1);
    *bundle = pem;
    if (!pem || !package_read_record(AT_FDCWD, system_ca_path(), pem, SYSTEM_CA_MAX + 1) ||
        !strstr(pem, "-----BEGIN CERTIFICATE-----") || strstr(pem, "PRIVATE KEY"))
        return "Cannot load system CA bundle.";
    return repo_system_ca(pem, action);
}

static const char *resolve_trust(struct state *state, struct repo_documents *docs, enum ca_action action) {
    if (!system_trust(docs->ca)) return NULL;
    const char *error = repo_load_ca(&state->system_ca, action);
    docs->ca = state->system_ca;
    return error;
}

static int split(char *record, struct repo_documents *docs) {
    const char **parts[] = {&docs->origin, &docs->root, &docs->timestamp, &docs->snapshot, &docs->targets};
    for (unsigned i = 0; i < 5; i++) {
        *parts[i] = record;
        char *end = strchr(record, '\n');
        if (!end || end == record) return 0;
        *end = 0;
        record = end + 1;
    }
    /* The optional compact child precedes the PEM or system CA marker.
     * Neither legacy trust suffix starts with a JSON object. */
    docs->extras = NULL;
    if (*record == '{') {
        char *end = strchr(record, '\n');
        if (!end || end - record > REPO_INDEX) return 0;
        *end = 0;
        docs->extras = record;
        record = end + 1;
    }
    /* Once a source is upgraded, losing its checkpoint must fail closed. */
    docs->clock_required = !strncmp(record, CLOCK_MARKER, sizeof(CLOCK_MARKER) - 1);
    if (docs->clock_required) record += sizeof(CLOCK_MARKER) - 1;
    docs->ca = *record ? record : NULL;
    if (!!docs->ca != !strncmp(docs->origin, "https://", 8) || strlen(record) > REPO_CA) return 0;
    return repo_origin_valid(docs->origin) && strlen(docs->root) <= REPO_ROOT &&
        strlen(docs->timestamp) <= REPO_META && strlen(docs->snapshot) <= REPO_META &&
        strlen(docs->targets) <= REPO_INDEX;
}

int repo_save_record(int dir, const char *name, const char *data, size_t length, mode_t mode) {
    /* The caller holds the directory writer lock. Discard any interrupted staging file. */
    unlinkat(dir, "pending", 0);
    int fd = openat(dir, "pending", O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, mode);
    if (fd < 0) return 0;
    int ok = package_write_all(fd, data, length);
    if (close(fd)) ok = 0;
    if (ok && !renameat(dir, "pending", dir, name)) return 1;
    unlinkat(dir, "pending", 0);
    return 0;
}

int repo_save(int dir, const char *data, size_t length, mode_t mode) {
    return repo_save_record(dir, "active", data, length, mode);
}

/* Separate from active so checking an unchanged catalog does not replace it.
 * The digest detects damage, not deliberate changes by the profile owner.
 * Callers hold the same writer lock used for the associated metadata. */
#define CLOCK_BYTES (20 + 1 + 64 + 1)
int repo_clock_write(int dir, const char *name, const char *now, mode_t mode) {
    char record[CLOCK_BYTES + 1], digest[65];
    package_digest((const unsigned char *)now, 20, digest);
    int n = snprintf(record, sizeof(record), "%s\n%s\n", now, digest);
    return n == CLOCK_BYTES && repo_save_record(dir, name, record, CLOCK_BYTES, mode);
}

const char *repo_clock_check(int dir, const char *name, int required, enum clock_action action,
                             char now[21], mode_t mode) {
    if (!repo_utc_now(now)) return "A working UTC clock is required.";
    /* Recovery only samples UTC here. It must not replace the checkpoint
     * until a strictly newer authenticated catalog has been published. */
    if (action == CLOCK_RECOVER) return NULL;
    struct stat st;
    if (fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW)) {
        if (required || errno != ENOENT) return "Missing or inaccessible repository clock checkpoint.";
    } else {
        char record[CLOCK_BYTES + 1], digest[65];
        if (!package_read_record(dir, name, record, sizeof(record)) ||
            strlen(record) != CLOCK_BYTES || record[20] != '\n' || record[CLOCK_BYTES - 1] != '\n')
            return "Invalid repository clock checkpoint.";
        package_digest((const unsigned char *)record, 20, digest);
        if (memcmp(record + 21, digest, 64)) return "Invalid repository clock checkpoint.";
        int order = memcmp(now, record, 20);
        if (order < 0) return "UTC clock moved backwards. Correct the clock before using this source.";
        if (!order) return NULL;
    }
    if (action == CLOCK_ADVANCE && !repo_clock_write(dir, name, now, mode)) return "Cannot save repository clock checkpoint.";
    return NULL;
}

/* Successful previews never change the profile. Remember authenticated
 * expiry even on a failed preview, so a later clock correction cannot
 * resurrect a catalog already seen to expire. */
static const char *verify_cached(struct state *state, const struct repo_documents *docs, const char *now) {
    const char *error = repo_verify(docs, &state->catalog, now);
    if (error && *now && state->clock_action == CLOCK_CHECK &&
        !repo_verify(docs, &state->catalog, "") &&
        !repo_clock_write(state->channel.dir, state->channel.clock, now, 0600))
        return "Cannot save repository clock checkpoint.";
    return error;
}

/* Consent covers one HTTPS origin, pinned root and TLS trust choice. */
#define POLICY_BYTES (REPO_ORIGIN + 134 + PACKAGE_SOURCE_LENGTH)
static int policy(const struct channel *ch, const struct repo_documents *old, int enable) {
    int dir = ch->dir;
    char root[65], ca[65], expected[POLICY_BYTES], saved[POLICY_BYTES];
    if (!old->ca) return 0;
    package_digest((const unsigned char *)old->root, strlen(old->root), root);
    package_digest((const unsigned char *)old->ca, strlen(old->ca), ca);
    int n = snprintf(expected, sizeof(expected), "%s%s\n%s\n%s\n", ch->prefix, old->origin, root, ca);
    if (n < 0 || (size_t)n >= sizeof(expected)) return 0;
    if (enable) return repo_save_record(dir, ch->refresh, expected, (size_t)n, 0600);
    return package_read_record(dir, ch->refresh, saved, sizeof(saved)) && !strcmp(expected, saved);
}

static int set_lock(int fd, int type) {
    struct flock lock = {.l_type = type, .l_whence = SEEK_SET};
    return !fcntl(fd, F_SETLK, &lock);
}

uint32_t repo_version_number(const char *value) {
    if (*value < '1' || *value > '9') return 0;
    uint64_t n = 0;
    while (*value >= '0' && *value <= '9') {
        n = n * 10 + (*value++ - '0');
        if (n > INT32_MAX) return 0;
    }
    return *value ? 0 : (uint32_t)n;
}

/* A verified change revokes the old catalog immediately. Retain the origin,
 * trust setting and generation floor in the same atomic cache record, even
 * when the next hop or the final metadata cannot yet be fetched. */
static const char *rotate(struct state *state, const struct repo_documents *docs, char *root,
                          const char *requested, const char *ca, int pending, int delegated) {
    uint32_t current = repo_root_version(root), target = repo_version_number(requested);
    if (!current || !target || target < current || (target == current && !pending) || target - current > 64)
        return "Expected a newer root version within 64 steps, or the pending version.";
    while (current < target) {
        char path[48];
        snprintf(path, sizeof(path), "metadata/%u.root.json", current + 1);
        char *candidate = state->candidate;
        size_t n = repo_get(docs, path, (unsigned char *)candidate, REPO_ROOT);
        if (!n || memchr(candidate, 0, n) || memchr(candidate, '\n', n)) return "Root download failed.";
        candidate[n] = 0;
        if (!repo_root_step(root, candidate)) return "Invalid repository root transition.";
        char now[21];
        const char *error = repo_clock_check(state->channel.dir, state->channel.clock, 1, state->clock_action, now, 0600);
        if (error) return error;
        strcpy(root, candidate);
        char *end = root + n;
        size_t left = sizeof(state->next) - (size_t)(end - state->next);
        int length = snprintf(end, left, "\nrotation\n%u\n%s\n" CLOCK_MARKER "%s", state->catalog.version,
                              delegated ? "pending-extras" : "pending", ca ? ca : "");
        if (length < 0 || (size_t)length >= left) return "Cannot stage repository root.";
        root[-1] = '\n';
        int ok = repo_save_record(state->channel.dir, state->channel.active, state->next,
                             (size_t)(end - state->next) + length, 0600);
        root[-1] = *end = 0;
        if (!ok) return "Cannot save repository root.";
        unlinkat(state->channel.dir, state->channel.refresh, 0);
        printf("Pinned repository root %u. Automatic refresh requires new consent.\n", ++current);
    }
    return NULL;
}

static const char *update(const char *home, int dir, struct state *state, struct repo_documents *old, int argc, char **argv,
                          int background_fd, const char *baseline) {
    const struct channel *ch = &state->channel;
    int automatic = background_fd >= 0;
    int recover = state->clock_action == CLOCK_RECOVER;
    if (automatic) {
        /* Do not hold the profile lock across a slow network request. */
        if (!set_lock(background_fd, F_UNLCK)) return "Could not release repository lock.";
    }
    uint32_t floor = state->catalog.version;
    const char *origin = argc >= 4 ? argv[2] : old->origin;
    if (!origin || !repo_origin_valid(origin))
        return "Use https://HOST[:PORT] or http://IPv4:PORT without a path.";
    int secure = !strncmp(origin, "https://", 8);
    if (old->ca && !secure) return "Refusing to downgrade this HTTPS repository to HTTP.";
    if (argc == 5 && !secure) return "Supply a CA certificate file only for HTTPS.";
    const char *ca = old->ca;
    if (argc == 4 && secure) {
        if (old->ca && !system_trust(old->ca))
            return "Supply a CA certificate file or explicitly switch with --system-ca.";
        ca = SYSTEM_CA_MARKER;
    } else if (argc == 5 && !strcmp(argv[4], "--system-ca")) {
        ca = SYSTEM_CA_MARKER;
    } else if (argc == 5) {
        if (!package_read_record(AT_FDCWD, argv[4], state->ca, sizeof(state->ca)) ||
            strncmp(state->ca, "-----BEGIN CERTIFICATE-----", 27) || strstr(state->ca, "PRIVATE KEY"))
            return "Expected a public PEM CA certificate up to 8 KiB.";
        ca = state->ca;
    }
    char *next = state->next;
    strcpy(next, origin);
    char *root = next + strlen(origin) + 1;
    if (argc >= 4) {
        if (!package_read_record(AT_FDCWD, argv[3], root, REPO_ROOT + 1) || strchr(root, '\n'))
            return "Cannot read the compact trusted root file.";
        if (floor && strcmp(root, old->root)) return "Repository root differs from the pinned root.";
    } else {
        strcpy(root, old->root);
    }
    char *cursor = root + strlen(root) + 1;
    struct repo_documents docs = {.origin = next, .root = root, .timestamp = cursor, .ca = ca};
    const char *trust = resolve_trust(state, &docs, automatic || recover ? CA_READ : CA_UPDATE);
    if (trust) return trust;
    const char *feed_error = repo_profile_feeds(home, &docs);
    if (feed_error) return feed_error;
    int rotation = !strcmp(argv[1], "rotate-root");
    int delegated = old->extras || (old->targets && !strcmp(old->targets, "pending-extras"));
    if (rotation) {
        const char *error = rotate(state, &docs, root, argv[2], ca, !strcmp(old->timestamp, "rotation"), delegated);
        if (error) return error;
        cursor = root + strlen(root) + 1;
        docs.timestamp = cursor;
    }
    const char *paths[] = {"metadata/timestamp.json", "metadata/snapshot.json", "metadata/targets.json"};
    for (unsigned i = 0; i < 3; ++i) {
        size_t n = repo_get(&docs, paths[i], (unsigned char *)cursor, i == 2 ? REPO_INDEX : REPO_META);
        if (!n || memchr(cursor, 0, n) || memchr(cursor, '\n', n)) return "Repository metadata download failed.";
        cursor[n] = 0;
        cursor += n + 1;
    }
    docs.snapshot = docs.timestamp + strlen(docs.timestamp) + 1;
    docs.targets = docs.snapshot + strlen(docs.snapshot) + 1;
    /* The hint can only request this fixed path on the configured origin.
     * Verification below binds the complete set before a cache is published. */
    if (strstr(docs.snapshot, "\"extras.json\":")) {
        size_t n = repo_get(&docs, "metadata/extras.json", (unsigned char *)cursor, REPO_INDEX);
        if (!n || memchr(cursor, 0, n) || memchr(cursor, '\n', n)) return "Delegated metadata download failed.";
        cursor[n] = 0;
        docs.extras = cursor;
        cursor += n + 1;
    } else if (delegated) return "Refusing removal of delegated snapshot metadata.";
    if (automatic) {
        /* The foreground may have updated or disabled this source meanwhile.
         * Restore the parsed fields after comparing the raw cache digest. */
        char current[65];
        if (!set_lock(background_fd, F_WRLCK) || !policy(ch, old, 0) ||
            !package_read_record(dir, ch->active, state->saved, sizeof(state->saved)))
            return "Catalog refresh canceled. Repository busy or settings changed.";
        package_digest((const unsigned char *)state->saved, strlen(state->saved), current);
        if (strcmp(current, baseline) || !split(state->saved, old)) return "Catalog changed during automatic refresh.";
        ca = old->ca;
    }
    /* Recheck the clock after any unlocked transfer. Use this same sample
     * for every signed role, including delegated metadata. */
    char now[21];
    if (floor) {
        const char *error = repo_clock_check(dir, ch->clock, 1, state->clock_action, now, 0600);
        if (error) return error;
    } else if (!repo_utc_now(now)) return "A working UTC clock is required.";
    const char *error = repo_verify(&docs, &state->catalog, now);
    if (error) return error;
    uint32_t version = state->catalog.version;
    if (recover && version <= floor) return "Clock recovery requires a newer repository generation.";
    if (version < floor || (version == floor && (rotation || strcmp(docs.timestamp, old->timestamp))))
        return "Refusing a repository rollback or changed generation.";
    /* Publish the floor first unless explicitly recovering. A failed recovery
     * must never lower the floor while the previous catalog is still active. */
    if (!floor && !repo_clock_write(dir, ch->clock, now, 0600)) return "Cannot save repository clock checkpoint.";
    if (automatic && version == floor && old->clock_required) return NULL;
    for (char *p = next; p < cursor; p++) if (!*p) *p = '\n';
    memcpy(cursor, CLOCK_MARKER, sizeof(CLOCK_MARKER) - 1);
    cursor += sizeof(CLOCK_MARKER) - 1;
    if (ca) {
        size_t size = strlen(ca);
        memcpy(cursor, ca, size);
        cursor += size;
    }
    if (!repo_save_record(dir, ch->active, next, (size_t)(cursor - next), 0600)) return "Cannot save repository state.";
    if (recover && !repo_clock_write(dir, ch->clock, now, 0600))
        return "New catalog saved but clock recovery failed. Check the repository directory.";
    printf("Repository generation %u: %u package(s).\n", version, state->catalog.count);
    return NULL;
}

static int contains(const char *value, const char *query) {
    size_t n = strlen(query);
    for (; *value; value++) if (!strncasecmp(value, query, n)) return 1;
    return 0;
}

const char *repo_target_matches(const struct repo_target *target, const struct package *pkg) {
    const struct srv_package_identity *id = &pkg->receipt.package;
    if (strcmp(pkg->receipt.archive, target->hash)) return "Repository archive hash mismatch.";
    if (strcmp(id->id, target->package.id) || strcmp(id->version, target->package.version) ||
        id->revision != target->package.revision || strcmp(pkg->name, target->name))
        return "Package identity differs from repository metadata.";
    return NULL;
}

const char *repo_download(const struct repo_documents *source, const struct repo_target *target, const char *home,
                       struct package *pkg, unsigned char **out) {
    char path[96], digest[65];
    snprintf(path, sizeof(path), "pool/%s.srvpkg", target->hash);
    size_t length = target->length;
    unsigned char *data = package_archive_buffer(length);
    const char *error = "Incomplete package download.";
    if (data && repo_get(source, path, data, length) == length) {
        package_digest(data, length, digest);
        error = strcmp(digest, target->hash) ? "Repository archive hash mismatch." :
            package_envelope(pkg, data, length, home);
        if (!error) error = repo_target_matches(target, pkg);
        if (!error) {
            *out = data;
            return NULL;
        }
    }
    if (data) munmap(data, length);
    return error;
}

const char *repo_fetch(const struct repo_documents *source, const struct repo_target *target, const char *home,
                       struct package *pkg, const char *out) {
    unsigned char *data = NULL;
    const char *error = repo_download(source, target, home, pkg, &data);
    if (error) return error;
    size_t length = target->length;
    const struct srv_package_identity *id = &pkg->receipt.package;
    if (out) {
        int fd = open(out, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
        if (fd < 0) error = "Cannot create a new output file.";
        else {
            int ok = package_write_all(fd, data, length);
            if (close(fd) || !ok) {
                unlink(out);
                error = "Cannot save package.";
            }
        }
        if (!error) printf("Downloaded %s %s-%u\n", id->id, id->version, id->revision);
    }
    if (data) munmap(data, length);
    return error;
}

/* A policy only follows upgrades made here. Manual changes to either side
 * of the activation record, including rollback, invalidate the opt-in. */
enum update_mode { UPDATES_OFF, UPDATES_ONLY, INSTALL_MISSING };
#define APP_POLICY_NAME (SRV_BUNDLE_ID + 8)
static void clear_rejection(int dir, const char *id) {
    char name[APP_POLICY_NAME];
    snprintf(name, sizeof(name), "resume-%s", id);
    unlinkat(dir, name, 0);
}

static int app_policy(const struct channel *ch, const struct srv_package_listing *item, int enable, int suspended) {
    int dir = ch->dir;
    char name[APP_POLICY_NAME], source[POLICY_BYTES], expected[1024], saved[1024];
    snprintf(name, sizeof(name), "update-%s", item->package.id);
    if (!package_read_record(dir, ch->refresh, source, sizeof(source))) return 0;
    int n = snprintf(expected, sizeof(expected), "%s%s\n%s\n%s\n%s\n%s\n", source,
        item->package.id, item->application, item->signer, item->current, item->previous);
    if (n < 0 || (size_t)n >= sizeof(expected)) return 0;
    static const char extra[] = "install-missing\n";
    /* Match the release as well as the activation so a damaged suspension
     * cannot lower the rejected version. Legacy records still update normally. */
    if (!enable) {
        if (!package_read_record(dir, name, saved, sizeof(saved)) || strncmp(saved, expected, n))
            return UPDATES_OFF;
        if (!suspended && !saved[n]) return UPDATES_ONLY;
        if (!suspended && !strcmp(saved + n, extra)) return INSTALL_MISSING;
    }
    int length = snprintf(expected + n, sizeof(expected) - n, "release %s-%u\n",
                          item->package.version, item->package.revision);
    if (length < 0 || (size_t)length >= sizeof(expected) - n) return UPDATES_OFF;
    n += length;
    if (enable) {
        if (enable == INSTALL_MISSING) {
            if ((size_t)n + sizeof(extra) > sizeof(expected)) return UPDATES_OFF;
            memcpy(expected + n, extra, sizeof(extra));
            n += sizeof(extra) - 1;
        }
        if (!repo_save_record(dir, name, expected, (size_t)n, 0600)) return UPDATES_OFF;
        clear_rejection(dir, item->package.id);
        return enable;
    }
    if (strncmp(saved, expected, n)) return UPDATES_OFF;
    if (!saved[n]) return UPDATES_ONLY;
    return !strcmp(saved + n, extra) ? INSTALL_MISSING : UPDATES_OFF;
}

static int suspended_policy(const struct channel *ch, const struct srv_package_listing *item,
                            struct srv_package_listing *rejected) {
    int dir = ch->dir;
    return srv_package_rejected_upgrade(dir, item, rejected) ?
        app_policy(ch, rejected, 0, 1) : UPDATES_OFF;
}

struct enrollment {
    int mode, held;
    struct srv_package_identity rejected;
};

static struct enrollment enrollment_for(const struct channel *ch, const struct srv_package_listing *item) {
    int dir = ch->dir;
    struct enrollment entry = {.mode = app_policy(ch, item, 0, 0),
                               .held = srv_package_held(dir, item->package.id)};
    if (!entry.mode) {
        struct srv_package_listing rejected;
        entry.mode = suspended_policy(ch, item, &rejected);
        if (entry.mode) entry.rejected = rejected.package;
    }
    return entry;
}

/* Keep the suspension until the new release actually activates. Recheck
 * the same rule after network waits and before committing deferred groups. */
static int candidate_mode(const struct enrollment *entry, const struct srv_package_identity *candidate) {
    if (entry->held) return UPDATES_OFF;
    if (*entry->rejected.id && srv_package_compare_release(candidate, &entry->rejected) <= 0)
        return UPDATES_OFF;
    return entry->mode;
}

static int update_mode_for(const struct channel *ch, const struct srv_package_listing *item,
                           const struct srv_package_identity *candidate) {
    struct enrollment entry = enrollment_for(ch, item);
    return candidate_mode(&entry, candidate);
}

static const struct repo_target *find_target(const struct repo_catalog *catalog, const char *id) {
    for (unsigned i = 0; i < catalog->count; ++i)
        if (!strcmp(catalog->items[i].package.id, id)) return catalog->items + i;
    return NULL;
}

/* Metadata only. The catalog has no publisher or dependency receipts.
 * Only an online check can decide whether a candidate can activate. */
static const char *update_plan(const struct channel *ch, const struct repo_documents *docs, const struct repo_catalog *catalog,
                               const struct srv_package_inventory *inventory, const char *id) {
    int dir = ch->dir;
    int allowed = policy(ch, docs, 0);
    unsigned shown = 0, candidates = 0;
    for (unsigned i = 0; i < inventory->count; i++) {
        const struct srv_package_listing *item = inventory->items + i;
        const struct srv_package_identity *active = &item->package;
        if (id && strcmp(active->id, id)) continue;
        const struct repo_target *target = find_target(catalog, active->id);
        struct enrollment entry = {0};
        if (allowed) entry = enrollment_for(ch, item);
        else entry.held = srv_package_held(dir, active->id);
        if (!shown++) {
            printf("Cached catalog generation %u. Archive and dependency checks pending.\n", catalog->version);
            puts("Package\tInstalled\tAvailable\tInstall missing\tDecision");
        }
        printf("%s\t%s-%u\t", active->id, active->version, active->revision);
        if (target) printf("%s-%u", target->package.version, target->package.revision);
        else printf("-");
        printf("\t%s\t", entry.mode == INSTALL_MISSING ? "yes" : "no");
        if (entry.held) puts("Held");
        else if (!allowed) puts("Paused (automatic refresh disabled for this source)");
        else if (!entry.mode) puts("Skipped (not enrolled)");
        else if (!target) puts("Skipped (absent from catalog)");
        else if (!candidate_mode(&entry, &target->package))
            printf("Suspended until newer than %s-%u\n", entry.rejected.version, entry.rejected.revision);
        else if (srv_package_compare_release(&target->package, active) <= 0) puts("Keep (no newer release)");
        else {
            puts(*entry.rejected.id ? "Resume" : "Update");
            candidates++;
        }
    }
    if (!shown && id) return "Package is not active in this profile.";
    if (!shown) puts("No installed profile packages.");
    else printf("%u candidate(s) in %u package(s).\n", candidates, shown);
    return NULL;
}

static const char *app_settings(const struct channel *ch, const struct repo_documents *docs, const struct repo_catalog *catalog,
                                struct srv_package_inventory *inventory, const char *action, const char *id,
                                int install_missing) {
    int enable = !strcmp(action, "enable") ? (install_missing ? INSTALL_MISSING : UPDATES_ONLY) : UPDATES_OFF;
    int allowed = policy(ch, docs, 0);
    if (enable && !allowed) return "Enable automatic catalog refresh for this HTTPS source first.";
    struct srv_package_listing *item = NULL;
    for (unsigned i = 0; i < inventory->count; ++i)
        if (!strcmp(inventory->items[i].package.id, id)) item = inventory->items + i;
    if (enable && !item) return "Package is not active in this profile.";
    if (enable && !find_target(catalog, id)) return "Package is not in this catalog.";
    int enabled = allowed && item ? app_policy(ch, item, enable, 0) : UPDATES_OFF;
    if (enable && !enabled) return "Cannot enable automatic app updates.";
    if (srv_package_held(ch->dir, id)) printf("Automatic changes for %s are held.\n", id);
    struct srv_package_listing rejected;
    if (!enabled && allowed && item && suspended_policy(ch, item, &rejected)) {
        printf("Automatic updates for %s suspended until a release newer than %s-%u.\n",
               id, rejected.package.version, rejected.package.revision);
        return NULL;
    }
    printf("Automatic updates for %s %s.\n", id, enabled ? "enabled" : "disabled");
    if (enabled) printf("Automatic installation of missing dependencies %s.\n",
                        enabled == INSTALL_MISSING ? "enabled" : "disabled");
    return NULL;
}

/* Keep only releases that could not activate on their own. The bounds
 * match the foreground planner and include expanded payloads. */
struct deferred {
    struct srv_package_change items[SRV_PACKAGE_GROUP_MAX];
    struct srv_package_listing additions[SRV_PACKAGE_GROUP_MAX];
    const struct srv_package_listing *authorizer[SRV_PACKAGE_GROUP_MAX];
    unsigned count;
    size_t bytes;
};

static int requires(const struct srv_package_receipt *a, const struct srv_package_receipt *b) {
    for (unsigned i = 0; i < a->dependencies; i++)
        if (!strcmp(a->requires[i].id, b->package.id)) return 1;
    return 0;
}

static const char *record_upgrade(const char *home, const struct channel *ch, const struct srv_package_listing *item,
                                  int mode, int independent, int resumed) {
    int dir = ch->dir;
    const char *action = !mode ? "install-dependency" : resumed ? "resume" : "auto-update";
    srv_package_log(home, action, NULL, &item->package, NULL, independent ? NULL : "group");
    if (!mode) {
        printf("Installed dependency %s %s-%u.\n", item->package.id, item->package.version, item->package.revision);
        return NULL;
    }
    printf("Updated %s %s-%u.\n", item->package.id, item->package.version, item->package.revision);
    if (!app_policy(ch, item, mode, 0)) return "Updated, but could not renew automatic updates.";
    /* Only independent upgrades get individual recovery records. The
     * caller records a coordinated set once all enrollments are saved. */
    if (independent) {
        char name[SRV_BUNDLE_ID + 10], record[SRV_PACKAGE_RECOVERY_BYTES];
        snprintf(name, sizeof(name), "rollback-%s", item->application);
        int n = snprintf(record, sizeof(record), SRV_PACKAGE_RECOVERY_FORMAT,
                         item->package.id, item->signer, item->current, item->previous);
        if (n < 0 || (size_t)n >= sizeof(record) || !repo_save_record(dir, name, record, (size_t)n, 0600))
            return "Updated, but could not record the rollback target.";
    }
    return NULL;
}

/* Keep first installations in the transaction. Their empty previous
 * generation tells recovery to verify them without rolling them back. */
static const char *record_recovery_group(int dir, const struct srv_package_change *group, unsigned count) {
    struct srv_package_recovery_group record = {.count = count};
    for (unsigned i = 0; i < count; i++) {
        const struct srv_package_listing *item = group[i].active;
        struct srv_package_listing *copy = record.members + i;
        strcpy(copy->application, item->application);
        strcpy(copy->package.id, item->package.id);
        strcpy(copy->package.version, item->package.version);
        copy->package.revision = item->package.revision;
        strcpy(copy->signer, item->signer);
        strcpy(copy->current, item->current);
        strcpy(copy->previous, item->previous);
    }
    for (unsigned i = 0; i < count; i++) {
        char name[SRV_BUNDLE_ID + 10];
        snprintf(name, sizeof(name), "rollback-%s", record.members[i].application);
        if (!repo_save_record(dir, name, (const char *)&record, sizeof(record), 0600))
            return "Updated, but could not record coordinated rollback targets.";
    }
    return NULL;
}

/* Group connected pins, including multiple apps sharing one dependency.
 * A broken group must not prevent unrelated groups from activating. */
static const char *apply_deferred(const struct channel *ch, const char *home, const struct deferred *pending) {
    int dir = ch->dir;
    unsigned used = 0;
    const char *failure = NULL;
    for (unsigned i = 0; i < pending->count; i++) {
        if (used & (1u << i)) continue;
        struct srv_package_change group[SRV_PACKAGE_GROUP_MAX] = {pending->items[i]};
        unsigned count = 1;
        used |= 1u << i;
        for (unsigned j = 0; j < count; j++) {
            for (unsigned k = 0; k < pending->count; k++) {
                if (used & (1u << k)) continue;
                const struct srv_package_receipt *other = pending->items[k].receipt;
                if (requires(group[j].receipt, other) || requires(other, group[j].receipt)) {
                    group[count++] = pending->items[k];
                    used |= 1u << k;
                }
            }
        }
        const char *error = NULL;
        int modes[SRV_PACKAGE_GROUP_MAX] = {0}, resumed[SRV_PACKAGE_GROUP_MAX] = {0};
        for (unsigned j = 0; j < count; j++) {
            if (!*group[j].active->current) {
                if (srv_package_held(dir, group[j].receipt->package.id))
                    error = "Missing dependency held during download.";
                continue;
            }
            struct enrollment entry = enrollment_for(ch, group[j].active);
            modes[j] = candidate_mode(&entry, &group[j].receipt->package);
            resumed[j] = *entry.rejected.id != 0;
            if (entry.held) error = "Package held during download.";
            else if (!modes[j]) error = "Automatic update disabled during download.";
            for (unsigned k = 0; k < count; k++)
                if (!*group[k].active->current && requires(group[j].receipt, group[k].receipt) &&
                    modes[j] != INSTALL_MISSING) error = "Missing dependency installation requires opt-in.";
        }
        if (!error) error = package_upgrade_set(home, group, count, 0);
        if (!error) for (unsigned j = 0; j < count; j++) {
            const char *warning = record_upgrade(home, ch, group[j].active, modes[j], count == 1, resumed[j]);
            if (warning) error = warning;
        }
        if (!error && count > 1) error = record_recovery_group(dir, group, count);
        if (error) {
            for (unsigned j = 0; j < count; j++)
                srv_package_log(home, "auto-update", NULL, &group[j].receipt->package, error, NULL);
            fprintf(stderr, "%s: %s\n", group[0].active->package.id, error);
            failure = "One or more automatic updates failed.";
        }
    }
    return failure;
}

struct update_source {
    int dir, fd;
    struct state *state;
    const struct repo_documents *docs;
    struct repo_documents source;
    const char *home, *baseline;
    int manual;
};

/* Report a transport or package failure separately from loss of the
 * repository lock or a changed catalog, which abort the whole pass. */
static const char *fetch_update(struct update_source *u, const struct repo_target *target,
                                struct package *pkg, const char **error) {
    if (!set_lock(u->fd, F_UNLCK)) return "Could not release repository lock.";
    *error = repo_fetch(&u->source, target, u->home, pkg, NULL);
    struct state *state = u->state;
    if (!set_lock(u->fd, F_WRLCK) || (!u->manual && !policy(&u->state->channel, u->docs, 0)) ||
        !package_read_record(u->dir, state->channel.active, state->next, sizeof(state->next)))
        return "App update canceled. Repository busy or settings changed.";
    char current[65];
    package_digest((const unsigned char *)state->next, strlen(state->next), current);
    char now[21];
    const char *clock_error = repo_clock_check(u->dir, state->channel.clock, u->docs->clock_required,
                                          state->clock_action, now, 0600);
    if (clock_error) return clock_error;
    if (strcmp(current, u->baseline) || verify_cached(state, u->docs, now))
        return u->manual ? "Catalog changed or expired during upgrade." :
            "Catalog changed or expired during automatic update.";
    return NULL;
}

/* Walk signed requirements breadth first. Only packages absent from the
 * starting inventory qualify. Installed versions still need their own
 * upgrade consent, even if they disappear during a network wait. */
static const char *collect_missing(struct deferred *plan, struct update_source *u,
                                   const struct srv_package_inventory *inventory) {
    unsigned attempts = plan->count;
    for (unsigned i = 0; i < plan->count; i++) {
        const struct srv_package_listing *root = plan->authorizer[i];
        const struct repo_target *release = find_target(&u->state->catalog, root->package.id);
        if (!release) return "Missing automatic update target.";
        const struct srv_package_receipt *parent = plan->items[i].receipt;
        for (unsigned j = 0; j < parent->dependencies; j++) {
            if (update_mode_for(&u->state->channel, root, &release->package) != INSTALL_MISSING) break;
            const struct srv_package_identity *pin = parent->requires + j;
            int known = 0;
            for (unsigned k = 0; k < inventory->count; k++)
                if (!strcmp(pin->id, inventory->items[k].package.id)) known = 1;
            for (unsigned k = 0; k < plan->count; k++)
                if (!strcmp(pin->id, plan->items[k].receipt->package.id)) known = 1;
            if (known) continue;
            if (srv_package_held(u->dir, pin->id)) {
                srv_package_log(u->home, "install-dependency", NULL, pin, "Dependency is held.", NULL);
                continue;
            }
            const struct repo_target *target = find_target(&u->state->catalog, pin->id);
            if (!target || !srv_package_satisfies(parent, j, &target->package)) continue;
            if (attempts++ >= SRV_PACKAGE_GROUP_MAX) return "Automatic dependency plan exceeds 16 packages.";
            struct package *pkg = calloc(1, sizeof(*pkg));
            if (!pkg) return "Cannot allocate dependency.";
            const char *error = NULL;
            const char *fatal = fetch_update(u, target, pkg, &error);
            if (fatal) {
                srv_package_log(u->home, "install-dependency", NULL, pin, fatal, NULL);
                package_release(pkg);
                return fatal;
            }
            if (update_mode_for(&u->state->channel, root, &release->package) != INSTALL_MISSING) error = "Dependency installation disabled during download.";
            if (!error && srv_package_held(u->dir, pin->id)) error = "Dependency held during download.";
            if (!error && strcmp(pkg->receipt.signer, parent->signer)) error = "Dependency publisher differs.";
            if (!error && pkg->tar_size > (64u << 20) - plan->bytes) error = "Dependency plan exceeds 64 MiB.";
            if (error) {
                srv_package_log(u->home, "install-dependency", NULL, pin, error, NULL);
                /* Leave the pin unsatisfied. The store rejects its group. */
                fprintf(stderr, "%s: %s\n", pin->id, error);
                package_release(pkg);
                continue;
            }
            unsigned slot = plan->count++;
            struct srv_package_listing *added = plan->additions + slot;
            added->package = pkg->receipt.package;
            strcpy(added->application, pkg->application);
            strcpy(added->signer, pkg->receipt.signer);
            plan->items[slot] = (struct srv_package_change){added, &pkg->receipt, pkg};
            plan->authorizer[slot] = root;
            plan->bytes += pkg->tar_size;
        }
    }
    return NULL;
}

static const char *collect_apps(struct deferred *pending, struct update_source *u,
                                struct srv_package_inventory *inventory) {
    const struct channel *ch = &u->state->channel;
    const char *home = u->home;
    if (!policy(ch, u->docs, 0)) return "Automatic catalog refresh is disabled for this source.";
    const char *failure = NULL;
    for (unsigned i = 0; i < inventory->count; ++i) {
        struct srv_package_listing *item = inventory->items + i;
        const struct repo_target *target = find_target(&u->state->catalog, item->package.id);
        int revoked = repo_revoked(home, item, u->docs->origin);
        if (revoked < 0) return "Cannot check installed publisher policy.";
        if (!target || srv_package_compare_release(&target->package, &item->package) <= 0 ||
            !update_mode_for(ch, item, &target->package)) {
            if (revoked) {
                failure = "Revoked package requires replacement or removal.";
                fprintf(stderr, "%s: %s\n", item->package.id, failure);
                srv_package_log(home, "remediate", NULL, &item->package, failure, NULL);
            }
            continue;
        }
        if (revoked) printf("Replacing revoked %s %s-%u.\n", item->package.id,
                            item->package.version, item->package.revision);
        if (!u->state->system_ca) {
            const char *error = resolve_trust(u->state, &u->source, CA_READ);
            if (error) return error;
        }
        struct package *pkg = calloc(1, sizeof(*pkg));
        if (!pkg) return "Cannot allocate package.";
        const char *error = NULL;
        const char *fatal = fetch_update(u, target, pkg, &error);
        if (fatal) {
            srv_package_log(home, "auto-update", NULL, &target->package, fatal, NULL);
            package_release(pkg);
            return fatal;
        }
        struct enrollment entry = enrollment_for(ch, item);
        int mode = candidate_mode(&entry, &target->package);
        int resumed = *entry.rejected.id != 0;
        if (entry.held) error = "Package held during download.";
        else if (!mode) error = "Automatic update disabled during download.";
        if (!error && strcmp(pkg->receipt.signer, item->signer)) error = "Package publisher changed.";
        if (!error && strcmp(pkg->application, item->application)) error = "Application ID changed.";
        if (!error && srv_package_check(home, pkg->application, &pkg->receipt) == SRV_PACKAGE_DEPENDENCY) {
            if (pending->count == SRV_PACKAGE_GROUP_MAX || pkg->tar_size > (64u << 20) - pending->bytes)
                error = "Automatic dependency plan exceeds 16 packages or 64 MiB.";
            else {
                pending->bytes += pkg->tar_size;
                pending->authorizer[pending->count] = item;
                pending->items[pending->count++] = (struct srv_package_change){item, &pkg->receipt, pkg};
                continue;
            }
        }
        if (!error) error = package_upgrade(pkg, home, item);
        package_release(pkg);
        if (!error) error = record_upgrade(home, ch, item, mode, 1, resumed);
        if (error) {
            srv_package_log(home, "auto-update", NULL, &target->package, error, NULL);
            fprintf(stderr, "%s: %s\n", item->package.id, error);
            failure = "One or more automatic updates failed.";
        }
    }
    const char *error = collect_missing(pending, u, inventory);
    if (!error) error = apply_deferred(ch, home, pending);
    return error ? error : failure;
}

static const char *upgrade_apps(int dir, int fd, struct state *state, const struct repo_documents *docs,
                                const char *home, struct srv_package_inventory *inventory, const char *baseline) {
    struct deferred pending = {0};
    struct update_source source = {dir, fd, state, docs, *docs, home, baseline, 0};
    const char *error = collect_apps(&pending, &source, inventory);
    for (unsigned i = 0; i < pending.count; i++) package_release(pending.items[i].context);
    return error;
}

static const char *upgrade_block(int dir, const struct srv_package_listing *item,
                                 const struct srv_package_identity *candidate) {
    if (srv_package_held(dir, item->package.id)) return "Package is held.";
    struct srv_package_listing rejected;
    if (srv_package_rejected_upgrade(dir, item, &rejected) &&
        srv_package_compare_release(candidate, &rejected.package) <= 0)
        return "Release is suspended after rollback.";
    return NULL;
}

static void list_upgradable(int dir, const struct repo_catalog *catalog,
                            const struct srv_package_inventory *inventory) {
    unsigned shown = 0;
    for (unsigned i = 0; i < inventory->count; i++) {
        const struct srv_package_listing *item = inventory->items + i;
        const struct repo_target *target = find_target(catalog, item->package.id);
        if (!target || srv_package_compare_release(&target->package, &item->package) <= 0) continue;
        const char *block = upgrade_block(dir, item, &target->package);
        if (!shown++) puts("Package\tInstalled\tAvailable\tStatus");
        printf("%s\t%s-%u\t%s-%u\t%s\n", item->package.id, item->package.version, item->package.revision,
               target->package.version, target->package.revision, block ? block : "Candidate");
    }
    if (!shown) puts("No newer releases in the cached catalog.");
}

/* One foreground request, one commit. Only the named active installations
 * may change. Never opt the new generations into background maintenance. */
static const char *manual_upgrade(struct update_source *u, struct srv_package_inventory *inventory,
                                  unsigned count, char **ids, int preview) {
    if (!count || count > SRV_PACKAGE_GROUP_MAX) return "Select 1 to 16 installed packages.";
    struct srv_package_change changes[SRV_PACKAGE_GROUP_MAX] = {0};
    const struct repo_target *targets[SRV_PACKAGE_GROUP_MAX];
    for (unsigned i = 0; i < count; i++) {
        if (!srv_bundle_id_valid(ids[i])) return "Invalid package ID.";
        for (unsigned j = 0; j < i; j++)
            if (!strcmp(ids[i], ids[j])) return "Duplicate package ID.";
        for (unsigned j = 0; j < inventory->count; j++)
            if (!strcmp(ids[i], inventory->items[j].package.id)) changes[i].active = inventory->items + j;
        const struct srv_package_listing *item = changes[i].active;
        if (!item) return "Package is not active in this profile.";
        targets[i] = find_target(&u->state->catalog, ids[i]);
        if (!targets[i]) return "Package is not in this catalog.";
        if (srv_package_compare_release(&targets[i]->package, &item->package) <= 0)
            return "Every selected package must have a newer release.";
        const char *block = upgrade_block(u->dir, item, &targets[i]->package);
        if (block) return block;
    }
    const char *error = resolve_trust(u->state, &u->source, CA_READ);
    size_t bytes = 0;
    for (unsigned i = 0; !error && i < count; i++) {
        struct package *pkg = calloc(1, sizeof(*pkg));
        if (!pkg) {
            error = "Cannot allocate package.";
            break;
        }
        changes[i].context = pkg;
        changes[i].receipt = &pkg->receipt;
        const char *fatal = fetch_update(u, targets[i], pkg, &error);
        if (fatal) error = fatal;
        if (error) break;
        if (strcmp(pkg->receipt.signer, changes[i].active->signer)) error = "Package publisher changed.";
        else if (strcmp(pkg->application, changes[i].active->application)) error = "Application ID changed.";
        else if (pkg->tar_size > (64u << 20) - bytes) error = "Upgrade exceeds 64 MiB of expanded archives.";
        else bytes += pkg->tar_size;
        /* The repository lock was released for I/O. Recheck the whole
         * request, including members downloaded earlier or still pending. */
        for (unsigned j = 0; !error && j < count; j++)
            error = upgrade_block(u->dir, changes[j].active, &targets[j]->package);
    }
    if (!error && u->state->browser) {
        struct package *downloads[SRV_PACKAGE_GROUP_MAX];
        for (unsigned i = 0; i < count; ++i) downloads[i] = changes[i].context;
        error = repo_review_packages(&u->state->browser->review, downloads, count, preview);
    }
    if (!error) error = package_upgrade_set(u->home, changes, count, preview);
    for (unsigned i = 0; i < count; i++) {
        const struct srv_package_identity *release = &targets[i]->package;
        if (!error) printf("%s %s %s-%u.\n", preview ? "Would upgrade" : "Upgraded",
                           release->id, release->version, release->revision);
        if (!preview) srv_package_log(u->home, "upgrade", NULL, release, error, count == 1 ? NULL : "group");
        if (changes[i].context) package_release(changes[i].context);
    }
    return error;
}

/* The catalog snapshot is read under the same lock as manual package
 * operations. Every review and confirmation checks it again. */
static const char *browse(int dir, const char *home, struct repo_browser *view,
                          const struct repo_catalog *catalog, const char *origin, const char *digest) {
    struct srv_package_inventory *inventory = malloc(sizeof(*inventory));
    if (!inventory) return "Cannot load installed applications.";
    const char *error = srv_package_store_error(srv_package_list(home, inventory));
    if (!error) {
        memset(view, 0, sizeof(*view));
        view->catalog = *catalog;
        strcpy(view->digest, digest);
        snprintf(view->origin, sizeof(view->origin), "%s", origin);
        for (unsigned i = 0; i < catalog->count; ++i) {
            const struct srv_package_identity *release = &catalog->items[i].package;
            for (unsigned j = 0; j < inventory->count; ++j) {
                const struct srv_package_listing *item = &inventory->items[j];
                if (strcmp(item->package.id, release->id)) continue;
                snprintf(view->installed[i], sizeof(view->installed[i]), "%s-%u",
                         item->package.version, item->package.revision);
                int order = srv_package_compare_release(release, &item->package);
                if (order <= 0) view->availability[i] = order < 0 ? NEWER_LOCAL : CURRENT;
                else if (srv_package_held(dir, release->id)) view->availability[i] = HELD;
                else if (upgrade_block(dir, item, release)) view->availability[i] = SUSPENDED;
                else {
                    view->availability[i] = CAN_UPDATE;
                    ++view->updates;
                }
                break;
            }
        }
    }
    free(inventory);
    return error;
}

static const char *command(int dir, int fd, struct state *state, const char *home, int argc, char **argv) {
    const struct channel *ch = &state->channel;
    int manual = !strcmp(argv[1], "upgrade");
    int upgradable = !strcmp(argv[1], "list");
    int apps = !strcmp(argv[1], "auto-update");
    int upgrade = apps && !strcmp(argv[2], "check");
    int plan = apps && !strcmp(argv[2], "plan");
    if (plan && argc == 4 && !srv_bundle_id_valid(argv[3])) return "Invalid package ID.";
    if (apps && !upgrade && !plan) {
        if (!srv_bundle_id_valid(argv[3])) return "Invalid package ID.";
        if (!strcmp(argv[2], "disable")) {
            char name[APP_POLICY_NAME];
            snprintf(name, sizeof(name), "update-%s", argv[3]);
            char saved[1024];
            if (package_read_record(dir, name, saved, sizeof(saved)) &&
                (*ch->prefix ? strncmp(saved, ch->prefix, strlen(ch->prefix)) != 0 : *saved == '@'))
                return "Automatic updates belong to another source.";
            if (unlinkat(dir, name, 0) && errno != ENOENT) return "Cannot disable automatic updates.";
            clear_rejection(dir, argv[3]);
            printf("Automatic updates for %s disabled.\n", argv[3]);
            return NULL;
        }
    }
    int settings = !strcmp(argv[1], "auto-refresh");
    int automatic = settings && !strcmp(argv[2], "check");
    int rotation = !strcmp(argv[1], "rotate-root");
    int refresh = rotation || !strcmp(argv[1], "update");
    int recover = refresh && argc == (rotation ? 4 : 3) && !strcmp(argv[argc - 1], "--recover-clock");
    if (recover) --argc;
    int fresh = !refresh && !settings && !(apps && !strcmp(argv[2], "status"));
    int read_only = plan || (manual && !strcmp(argv[2], "--plan")) || upgradable ||
        !strcmp(argv[1], "plan") || !strcmp(argv[1], "browse") ||
        !strcmp(argv[1], "search") || !strcmp(argv[1], "source");
    state->clock_action = recover ? CLOCK_RECOVER : read_only ? CLOCK_CHECK : CLOCK_ADVANCE;
    char baseline[65] = {0};
    if (settings && !strcmp(argv[2], "disable")) {
        if (unlinkat(dir, ch->refresh, 0) && errno != ENOENT)
            return "Cannot disable automatic catalog refresh.";
        puts("Automatic catalog refresh disabled.");
        return NULL;
    }
    struct repo_documents old = {0};
    struct stat st;
    if (!fstatat(dir, ch->active, &st, AT_SYMLINK_NOFOLLOW)) {
        if (!package_read_record(dir, ch->active, state->saved, sizeof(state->saved)))
            return "Cannot read the repository cache.";
        if (automatic || upgrade || manual || state->browser) package_digest((const unsigned char *)state->saved, strlen(state->saved), baseline);
        if (!split(state->saved, &old)) return "Cannot read the repository cache.";
        char now[21] = {0};
        if (automatic && !policy(ch, &old, 0)) return "Automatic catalog refresh is disabled for this source.";
        if (fresh || refresh || automatic) {
            const char *error = repo_clock_check(dir, ch->clock, old.clock_required, state->clock_action, now, 0600);
            if (error) return error;
            if (state->clock_action == CLOCK_ADVANCE) old.clock_required = 1;
        }
        if (!strcmp(old.timestamp, "rotation") && !old.extras &&
            (!strcmp(old.targets, "pending") || !strcmp(old.targets, "pending-extras"))) {
            uint32_t pinned = repo_root_version(old.root);
            state->catalog.version = repo_version_number(old.snapshot);
            if (!pinned || !state->catalog.version) return "Invalid pending root.";
            if (!rotation && !recover) {
                printf("Pending root version %u.\n", pinned);
                return "Catalog unavailable. Retry rotate-root VERSION.";
            }
        } else {
            const char *error = verify_cached(state, &old, fresh ? now : "");
            if (error) return error;
        }
    } else if (errno != ENOENT || !refresh || argc < 4) {
        return "Initialize with srvpkg update https://HOST[:PORT] ROOT-FILE [CA.pem|--system-ca].";
    } else {
        struct package_sources list = {0};
        const char *error = scan_sources(dir, &list, 0);
        if (error) return error;
        if (list.count >= PACKAGE_SOURCE_LIMIT) return "Too many repository sources.";
    }
    if (state->browser) {
        if (!strcmp(argv[1], "browse"))
            return browse(dir, home, state->browser, &state->catalog, old.origin, baseline);
        if (strcmp(baseline, state->browser->digest)) return "Catalog changed. Refresh and review again.";
    }
    if (apps || manual || upgradable) {
        struct srv_package_inventory *inventory = malloc(sizeof(*inventory));
        if (!inventory) return "Cannot allocate package inventory.";
        const char *error = srv_package_store_error(srv_package_list(home, inventory));
        if (!error) {
            if (upgradable) list_upgradable(dir, &state->catalog, inventory);
            else if (manual) {
                int start = argc == 3 ? 2 : 3;
                struct update_source source = {dir, fd, state, &old, old, home, baseline, 1};
                error = manual_upgrade(&source, inventory, argc - start, argv + start, read_only);
            } else if (plan) error = update_plan(ch, &old, &state->catalog, inventory, argc == 4 ? argv[3] : NULL);
            else if (upgrade) error = upgrade_apps(dir, fd, state, &old, home, inventory, baseline);
            else error = app_settings(ch, &old, &state->catalog, inventory, argv[2], argv[3], argc == 5);
        }
        free(inventory);
        return error;
    }
    if (refresh || automatic) return update(home, dir, state, &old, argc, argv, automatic ? fd : -1, baseline);
    if (settings) {
        int enable = !strcmp(argv[2], "enable");
        if (enable && !old.ca) return "Automatic catalog refresh requires HTTPS.";
        int enabled = policy(ch, &old, enable);
        if (enable && !enabled) return "Cannot enable automatic catalog refresh.";
        printf("Automatic catalog refresh %s.\n", enabled ? "enabled" : "disabled");
        return NULL;
    }
    if (!strcmp(argv[1], "source")) {
        char hash[65];
        package_digest((const unsigned char *)old.root, strlen(old.root), hash);
        printf("Origin: %s\nRoot SHA-256: %s\nGeneration: %u\nPackages: %u\n",
               old.origin, hash, state->catalog.version, state->catalog.count);
        printf("Root version: %u\n", repo_root_version(old.root));
        if (old.extras) puts("Delegated role: extras");
        if (system_trust(old.ca)) {
            printf("System CA bundle: %s\n", system_ca_path());
        } else if (old.ca) {
            package_digest((const unsigned char *)old.ca, strlen(old.ca), hash);
            printf("CA file SHA-256: %s\n", hash);
        }
        return NULL;
    }
    int search = !strcmp(argv[1], "search"), download = !strcmp(argv[1], "download");
    int cache = !strcmp(argv[1], "cache");
    int preview = cache || !strcmp(argv[1], "plan");
    int offline = !download && argc == 4 && !strcmp(argv[2], "--offline");
    for (unsigned i = 0; i < state->catalog.count; i++) {
        const struct repo_target *item = state->catalog.items + i;
        const struct srv_package_identity *id = &item->package;
        if (search) {
            if (contains(id->id, argv[2]) || contains(item->name, argv[2]))
                printf("%s\t%s-%u\t%s\t%u bytes\n", id->id, id->version, id->revision, item->name, item->length);
        } else if (!strcmp(id->id, argv[download || (preview && !offline) ? 2 : 3])) {
            if (!offline) {
                const char *trust = resolve_trust(state, &old, CA_READ);
                if (trust) return trust;
            }
            if (!download) {
                int archives = -1;
                if (cache || offline) {
                    archives = repo_cache_open(dir, ch->name, cache);
                    if (archives < 0) return "Archive cache unavailable for this source.";
                }
                const char *error = repo_install(&old, &state->catalog, item, home, preview, archives, offline,
                                                 state->browser ? &state->browser->review : NULL);
                if (archives >= 0) close(archives);
                return error;
            }
            struct package *pkg = calloc(1, sizeof(*pkg));
            if (!pkg) return "Cannot allocate package.";
            const char *error = repo_fetch(&old, item, home, pkg, argv[3]);
            package_release(pkg);
            return error;
        }
    }
    return search ? NULL : "Package ID not in repository.";
}

const char *package_clean(const char *home, int preview, int automatic) {
    struct srv_package_cleanup cleaned;
    enum srv_package_store_result result = preview ?
        srv_package_clean_plan(home, srv_package_generation_in_use, &cleaned) :
        srv_package_clean(home, srv_package_generation_in_use, &cleaned);
    if (!preview) srv_package_log_cleanup(home, &cleaned, srv_package_store_error(result));
    if (!automatic || cleaned.generations || cleaned.pending_markers || cleaned.in_use)
        printf("%s %u generation(s) and %u pending marker(s). Kept %u in use.\n",
               preview ? "Would remove" : "Removed",
               cleaned.generations, cleaned.pending_markers, cleaned.in_use);
    return srv_package_store_error(result);
}

/* Local maintenance is independent of catalog availability and trust. Each
 * policy has its own consent record, checked while holding the repo lock. */
static const char *maintenance_settings(int dir, const char *home, const char *name, const char *action,
                                        int on_crash, int coordinated) {
    static const char consent[] = "enabled\n";
    char record[sizeof(SRV_PACKAGE_GROUP_CRASH_POLICY)];
    int rollback = !strcmp(name, "auto-rollback");
    int cleanup = !strcmp(name, "auto-clean");
    const char *label = cleanup ? "package cleanup" :
        rollback ? "launch rollback" : "dependency removal";
    int saved = package_read_record(dir, name, record, sizeof(record));
    int both = rollback && saved && !strcmp(record, SRV_PACKAGE_GROUP_CRASH_POLICY);
    int groups = both || (rollback && saved && !strcmp(record, SRV_PACKAGE_GROUP_POLICY));
    int crashes = both || (rollback && saved && !strcmp(record, SRV_PACKAGE_CRASH_POLICY));
    int enabled = groups || crashes || (saved && !strcmp(record, consent));
    int preview = !strcmp(action, "plan"), sweep = !strcmp(action, "sweep");
    if (!strcmp(action, "enable")) {
        crashes = rollback && on_crash;
        groups = rollback && coordinated;
        const char *value = groups ? (crashes ? SRV_PACKAGE_GROUP_CRASH_POLICY : SRV_PACKAGE_GROUP_POLICY) :
            (crashes ? SRV_PACKAGE_CRASH_POLICY : consent);
        if (!repo_save_record(dir, name, value, strlen(value), 0600))
            return "Cannot enable automatic maintenance.";
        enabled = 1;
    } else if (!strcmp(action, "disable")) {
        if (unlinkat(dir, name, 0) && errno != ENOENT)
            return "Cannot disable automatic maintenance.";
        enabled = 0;
    } else if (preview || sweep || !strcmp(action, "check")) {
        if (!preview && !enabled) {
            if (sweep) return NULL;
            return cleanup ? "Automatic package cleanup disabled." : "Automatic dependency removal disabled.";
        }
        if (cleanup) return package_clean(home, preview, sweep);
        struct srv_package_inventory *removed = malloc(sizeof(*removed));
        if (!removed) return "Cannot allocate dependency inventory.";
        const char *error = srv_package_store_error(
            srv_package_autoremove(home, preview, srv_package_retain_dependency, &dir, removed));
        if (error && !preview) srv_package_log(home, "auto-remove", NULL, NULL, error, NULL);
        for (unsigned i = 0; i < removed->count; i++)
            printf("%s unused dependency %s.\n", preview ? "Would remove" : "Removed",
                   removed->items[i].package.id);
        if (!error && !removed->count && !sweep) puts("No unused dependencies.");
        free(removed);
        return error;
    }
    printf("Automatic %s %s.\n", label, enabled ? "enabled" : "disabled");
    if (rollback) printf("Coordinated rollback %s.\n", enabled && groups ? "enabled" : "disabled");
    if (rollback) printf("Rollback after a crash %s.\n", enabled && crashes ? "enabled" : "disabled");
    return NULL;
}

const char *repo_list_holds(int dir) {
    int fd = openat(dir, ".", O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    DIR *stream = fd >= 0 ? fdopendir(fd) : NULL;
    if (!stream) {
        if (fd >= 0) close(fd);
        return "Cannot list package holds.";
    }
    unsigned count = 0;
    for (;;) {
        errno = 0;
        struct dirent *item = readdir(stream);
        if (!item) break;
        if (strncmp(item->d_name, "hold-", 5) || !srv_bundle_id_valid(item->d_name + 5)) continue;
        puts(item->d_name + 5);
        count++;
    }
    int error = errno;
    if (closedir(stream) || error) return "Cannot list package holds.";
    if (!count) puts("No package holds.");
    return NULL;
}

static const char *change_hold(int dir, const char *home, const char *action, const char *id) {
    int hold = !strcmp(action, "hold");
    char name[SRV_BUNDLE_ID + 5];
    snprintf(name, sizeof(name), "hold-%s", id);
    const char *error = NULL;
    if (hold) {
        if (!repo_save_record(dir, name, "held\n", 5, 0600)) error = "Cannot save package hold.";
    } else if (unlinkat(dir, name, 0) && errno != ENOENT) error = "Cannot clear package hold.";
    srv_package_log(home, action, id, NULL, error, NULL);
    if (!error) printf("%s %s.\n", hold ? "Held" : "Unheld", id);
    return error;
}

/* Source preference is opt-in. A zero priority excludes only preferred
 * selection. The explicit source and enrolled workers keep their own pins. */
static int priority_value(const char *text) {
    if (!strcmp(text, "0")) return 0;
    uint32_t value = repo_version_number(text);
    return value && value <= 999 ? (int)value : -1;
}

static int source_priority(int dir, const char *name) {
    char path[PACKAGE_SOURCE_LENGTH + 10], value[4];
    snprintf(path, sizeof(path), "priority-%s", name);
    struct stat st;
    if (fstatat(dir, path, &st, AT_SYMLINK_NOFOLLOW)) return errno == ENOENT ? 500 : -1;
    if (!package_read_record(dir, path, value, sizeof(value))) return -1;
    return priority_value(value);
}

static const char *priority_command(int dir, const char *name, const char *value) {
    struct channel ch;
    struct stat st;
    select_channel(&ch, dir, name);
    if (fstatat(dir, ch.active, &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode))
        return "Configure this source before assigning a priority.";
    if (value) {
        if (priority_value(value) < 0) return "Expected a source priority from 0 to 999.";
        char path[PACKAGE_SOURCE_LENGTH + 10];
        snprintf(path, sizeof(path), "priority-%s", name);
        if (!repo_save_record(dir, path, value, strlen(value), 0600)) return "Cannot save source priority.";
    }
    int priority = source_priority(dir, name);
    if (priority < 0) return "Invalid stored source priority.";
    printf("[%s] Priority: %d\n", name, priority);
    return NULL;
}

/* Run under the same profile lock as the selected command. Never fetch a
 * fallback release when a candidate's catalog, trust or download fails. */
static const char *preferred_source(int dir, struct state *state, const char *id, int list) {
    if (!srv_bundle_id_valid(id)) return "Invalid package ID.";
    struct package_sources names = {0};
    const char *error = scan_sources(dir, &names, 0);
    if (error) return error;
    struct repo_target best = {0};
    const char *winner = NULL;
    int highest = 0, conflict = 0;
    for (unsigned i = 0; i < names.count; ++i) {
        const char *name = names.names[i];
        int priority = source_priority(dir, name);
        if (priority < 0) return "Invalid stored source priority.";
        if (!priority) continue;
        struct repo_documents docs = {0};
        char now[21];
        select_channel(&state->channel, dir, name);
        if (!package_read_record(dir, state->channel.active, state->saved, sizeof(state->saved)) ||
            !split(state->saved, &docs) ||
            (error = repo_clock_check(dir, state->channel.clock, docs.clock_required, CLOCK_CHECK, now, 0600)) ||
            (error = verify_cached(state, &docs, now))) {
            fprintf(stderr, "[%s] %s\n", name, error ? error : "Invalid catalog.");
            return "Cannot determine preferred source. Refresh catalogs or select a source explicitly.";
        }
        const struct repo_target *target = find_target(&state->catalog, id);
        if (!target) continue;
        if (list) printf("[%s] priority %d %s %s-%u\n", name, priority, id,
                         target->package.version, target->package.revision);
        int order = highest == priority ? srv_package_compare_release(&target->package, &best.package) :
                    priority - highest;
        if (order > 0) {
            best = *target;
            highest = priority;
            winner = name;
            conflict = 0;
        } else if (!order && strcmp(best.hash, target->hash)) conflict = 1;
    }
    if (!winner) return "Package ID not in any eligible repository.";
    if (conflict) return "Conflicting archives at the same priority and release. Select a source explicitly.";
    printf("Preferred source: %s (priority %d, %s-%u)\n", winner, highest,
           best.package.version, best.package.revision);
    select_channel(&state->channel, dir, winner);
    return NULL;
}

const char *package_repository(const char *home, int argc, char **argv) {
    return package_repository_for(home, argc, argv, "default");
}

static const char *execute_repository(const char *home, int argc, char **argv, const char *name,
                                      struct repo_browser *browser) {
    if (name && !source_valid(name)) return "Invalid repository source name.";
    int change = !strcmp(argv[1], "hold") || !strcmp(argv[1], "unhold");
    int holds = !strcmp(argv[1], "holds");
    if (change && !srv_bundle_id_valid(argv[2])) return "Invalid package ID.";
    int removal = !strcmp(argv[1], "auto-remove");
    int maintenance = removal || !strcmp(argv[1], "auto-clean") || !strcmp(argv[1], "auto-rollback");
    int sweep = maintenance && !strcmp(argv[2], "sweep");
    int create = change || !strcmp(argv[1], "update") || (maintenance && !sweep);
    int dir = srv_package_repository_directory(home, create);
    if (dir < 0 && holds && errno == ENOENT) {
        puts("No package holds.");
        return NULL;
    }
    if (dir < 0 && sweep && errno == ENOENT) return NULL;
    if (dir < 0) return "Repository unavailable. Run srvpkg update first.";
    int fd = openat(dir, "lock", O_RDWR | O_CREAT | O_NOFOLLOW, 0600);
    struct flock lock = {.l_type = F_WRLCK, .l_whence = SEEK_SET};
    const char *error = "Could not lock repository.";
    int automatic = (!strcmp(argv[1], "auto-refresh") || !strcmp(argv[1], "auto-update")) &&
        !strcmp(argv[2], "check");
    if (fd >= 0 && !fcntl(fd, automatic || sweep ? F_SETLK : F_SETLKW, &lock)) {
        if (name && !strcmp(argv[1], "priority")) error = priority_command(dir, name, argc == 3 ? argv[2] : NULL);
        else if (name && !strcmp(argv[1], "cache") &&
                 (!strcmp(argv[2], "--list") || !strcmp(argv[2], "--clean")))
            error = repo_cache_manage(dir, name, !strcmp(argv[2], "--clean"));
        else if (holds) error = repo_list_holds(dir);
        else if (change) error = change_hold(dir, home, argv[1], argv[2]);
        else if (maintenance) {
            int crashes = argc == 5 || (argc == 4 && !strcmp(argv[3], "--on-crash"));
            int groups = argc == 5 || (argc == 4 && !strcmp(argv[3], "--coordinated"));
            error = maintenance_settings(dir, home, argv[1], argv[2], crashes, groups);
            /* Deactivate first, then reclaim files even if removal was off.
             * A cleanup failure cannot undo an already completed removal. */
            if (!error && removal && (sweep || !strcmp(argv[2], "check"))) {
                const char *warning = maintenance_settings(dir, home, "auto-clean", "sweep", 0, 0);
                if (warning) fprintf(stderr, "Automatic package cleanup deferred. %s\n", warning);
            }
        } else {
            struct state *state = calloc(1, sizeof(*state));
            int candidates = !strcmp(argv[1], "candidates");
            error = state ? NULL : "Cannot allocate repository cache.";
            if (state) {
                state->browser = browser;
                if (name && !candidates) select_channel(&state->channel, dir, name);
                else {
                    int index = !strcmp(argv[1], "install") || (!strcmp(argv[1], "upgrade") && argc == 4) ? 3 : 2;
                    error = preferred_source(dir, state, argv[index], candidates);
                }
            }
            if (!error && !candidates) error = command(dir, fd, state, home, argc, argv);
            if (state) free(state->system_ca);
            free(state);
        }
    }
    if (fd >= 0) close(fd);
    close(dir);
    return error;
}

void package_clean_after_install(const char *home) {
    char *args[] = {"srvpkg", "auto-clean", "sweep", NULL};
    const char *error = package_repository(home, 3, args);
    if (error) fprintf(stderr, "Automatic package cleanup deferred. %s\n", error);
}

const char *package_repository_for(const char *home, int argc, char **argv, const char *name) {
    return execute_repository(home, argc, argv, name, NULL);
}

const char *repo_browse(const char *home, const char *source, struct repo_browser *view) {
    char *args[] = {"srvpkg", "browse", NULL};
    return execute_repository(home, 2, args, source, view);
}

const char *repo_browser_apply(const char *home, const char *source, struct repo_browser *view,
                               unsigned index, int preview) {
    if (index >= view->catalog.count || (view->availability[index] != CAN_INSTALL &&
        view->availability[index] != CAN_UPDATE)) return "Choose an available app or update.";
    int update = view->availability[index] == CAN_UPDATE;
    char *id = view->catalog.items[index].package.id;
    char *args[] = {"srvpkg", update ? "upgrade" : preview ? "plan" : "install",
                    update ? "--plan" : "--repo", id, NULL};
    int argc = 4;
    if (preview != update) {
        args[2] = id;
        args[3] = NULL;
        argc = 3;
    }
    if (preview) view->review.count = 0;
    else if (!view->review.count) return "Review the installation first.";
    const char *error = execute_repository(home, argc, args, source, view);
    if (!preview) {
        view->review.count = 0;
        if (error && !update) srv_package_log(home, "install", id, NULL, error, NULL);
        if (!error) package_clean_after_install(home);
    }
    return error;
}
