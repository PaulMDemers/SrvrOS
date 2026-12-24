/* Optional system trust channel. Only the boot image selects its HTTPS
 * origin, minimum generation and TUF root. No application keys are used. */
#define _DEFAULT_SOURCE
#include "repository.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#define CA_RECORD (sizeof(CLOCK_MARKER) + 3 * (REPO_META + 1) + SYSTEM_CA_MAX + 1)
struct ca_state {
    char policy[REPO_ORIGIN + REPO_ROOT + 12];
    char previous[REPO_META + 1], record[CA_RECORD];
    struct repo_documents docs;
    struct ca_release active;
    uint32_t minimum;
    enum clock_action clock_action;
};

static char *field(char **cursor, size_t limit) {
    char *start = *cursor;
    char *end = strchr(start, '\n');
    if (!end || start == end || (size_t)(end - start) > limit) return NULL;
    *end = 0;
    *cursor = end + 1;
    return start;
}

static int configure(struct ca_state *s) {
    char *cursor = s->policy;
    const char *origin = field(&cursor, REPO_ORIGIN - 1);
    const char *floor = field(&cursor, 10);
    if (!origin || strncmp(origin, "https://", 8) || !repo_origin_valid(origin) ||
        !floor || *floor == '0' || !*cursor || strlen(cursor) > REPO_ROOT || strchr(cursor, '\n')) return 0;
    uint64_t value = 0;
    for (; *floor; floor++) {
        if (*floor < '0' || *floor > '9') return 0;
        value = value * 10 + (*floor - '0');
    }
    if (value > INT32_MAX) return 0;
    s->minimum = (uint32_t)value;
    s->docs.origin = origin;
    s->docs.root = cursor;
    return 1;
}

static int matches(const struct ca_release *release, const char *pem) {
    char hash[65];
    if (strlen(pem) != release->length || strstr(pem, "PRIVATE KEY")) return 0;
    package_digest((const unsigned char *)pem, release->length, hash);
    return !strcmp(release->hash, hash) && repo_ca_valid(pem);
}

/* A single replacement record holds the signed timestamp, snapshot, targets
 * and PEM. Verify the complete record against the boot policy on every read. */
static const char *load(int dir, struct ca_state *s, char *pem, int refresh) {
    struct stat st;
    if (fstatat(dir, "active", &st, AT_SYMLINK_NOFOLLOW))
        return errno == ENOENT ? NULL : "Cannot inspect system CA update.";
    if (!package_read_record(dir, "active", s->record, sizeof(s->record)))
        return "Cannot read system CA update.";
    char *cursor = s->record;
    s->docs.clock_required = !strncmp(cursor, CLOCK_MARKER, sizeof(CLOCK_MARKER) - 1);
    if (s->docs.clock_required) cursor += sizeof(CLOCK_MARKER) - 1;
    char now[21];
    const char *error = repo_clock_check(dir, "clock", s->docs.clock_required, s->clock_action, now, 0644);
    if (error) return error;
    s->docs.timestamp = field(&cursor, REPO_META);
    s->docs.snapshot = field(&cursor, REPO_META);
    s->docs.targets = field(&cursor, REPO_META);
    if (!s->docs.timestamp || !s->docs.snapshot || !s->docs.targets ||
        repo_verify_ca(&s->docs, &s->active, refresh ? "" : now) || !matches(&s->active, cursor))
        return "Invalid or expired stored CA update.";
    /* Readers need no write access. Avoid combining the previous bundle
     * with a corrected clock if a writer published during this read. */
    struct stat current;
    if (!refresh && (fstatat(dir, "active", &current, AT_SYMLINK_NOFOLLOW) ||
                     current.st_dev != st.st_dev || current.st_ino != st.st_ino))
        return "System CA update changed during verification.";
    if (s->active.version < s->minimum) {
        /* A newer image supersedes this old record. Bootstrap from the image. */
        s->active.version = 0;
        return NULL;
    }
    strcpy(s->previous, s->docs.timestamp);
    strcpy(pem, cursor);
    return NULL;
}

static size_t metadata(const struct repo_documents *docs, const char *path, char *out) {
    size_t n = repo_get(docs, path, (unsigned char *)out, REPO_META);
    if (!n || memchr(out, 0, n) || memchr(out, '\n', n)) return 0;
    out[n] = 0;
    return n;
}

static const char *verify_next(int dir, struct ca_state *s, int cached, struct ca_release *next, char now[21]) {
    if (cached) {
        const char *error = repo_clock_check(dir, "clock", 1, s->clock_action, now, 0644);
        if (error) return error;
    } else if (!repo_utc_now(now)) return "A working UTC clock is required.";
    return repo_verify_ca(&s->docs, next, now);
}

static const char *refresh_store(int dir, struct ca_state *s, char *pem) {
    struct repo_documents *docs = &s->docs;
    int cached = docs->timestamp != NULL;
    int recover = s->clock_action == CLOCK_RECOVER;
    if (recover && !cached) return "Clock recovery requires an installed CA update.";
    docs->ca = pem;
    memcpy(s->record, CLOCK_MARKER, sizeof(CLOCK_MARKER) - 1);
    char *cursor = s->record + sizeof(CLOCK_MARKER) - 1;
    const char *paths[] = {"trust/metadata/timestamp.json", "trust/metadata/snapshot.json",
                           "trust/metadata/targets.json"};
    const char **fields[] = {&docs->timestamp, &docs->snapshot, &docs->targets};
    for (unsigned i = 0; i < 3; i++) {
        size_t n = metadata(docs, paths[i], cursor);
        if (!n) return "CA update metadata download failed.";
        *fields[i] = cursor;
        cursor += n + 1;
    }
    struct ca_release next;
    char now[21];
    const char *error = verify_next(dir, s, cached, &next, now);
    if (error) return error;
    if (recover && next.version <= s->active.version)
        return "Clock recovery requires a newer CA generation.";
    if (next.version < s->minimum || next.version < s->active.version ||
        (next.version == s->active.version && strcmp(s->previous, docs->timestamp)))
        return "Refusing CA rollback or changed generation.";
    if (next.version == s->active.version && docs->clock_required) return NULL;
    if (s->active.version && !strcmp(next.hash, s->active.hash)) {
        strcpy(cursor, pem);
    } else {
        char path[96];
        snprintf(path, sizeof(path), "trust/pool/%s.pem", next.hash);
        if (repo_get(docs, path, (unsigned char *)cursor, next.length) != next.length)
            return "Incomplete CA bundle download.";
        cursor[next.length] = 0;
        if (!matches(&next, cursor)) return "Invalid CA bundle or digest.";
        /* Avoid installing a bundle that strands its own update transport. */
        docs->ca = cursor;
        if (!metadata(docs, paths[0], s->previous) || strcmp(s->previous, docs->timestamp))
            return "New CA bundle cannot confirm the update source.";
        error = verify_next(dir, s, cached, &next, now);
        if (error) return error;
    }
    for (char *p = s->record; p < cursor; p++) if (!*p) *p = '\n';
    /* All profiles can read the public CA record and its checkpoint.
     * Retire the previous bundle before lowering a mistaken checkpoint. */
    if (!cached && !repo_clock_write(dir, "clock", now, 0644)) return "Cannot save CA clock checkpoint.";
    if (!repo_save(dir, s->record, (size_t)(cursor - s->record) + next.length, 0644))
        return "Cannot activate the CA update.";
    if (recover && !repo_clock_write(dir, "clock", now, 0644))
        return "New CA update saved but clock recovery failed.";
    strcpy(pem, cursor);
    printf("Activated system CA generation %u.\n", next.version);
    return NULL;
}

const char *repo_system_ca(char *pem, enum ca_action action) {
    int refresh = action != CA_READ;
    int policy_required = action == CA_BACKGROUND || action == CA_RECOVER;
    const char *policy = "/etc/ssl/ca-update.conf", *store = "/fat/var/srvpkg-ca";
#ifdef SRVPKG_HOST
    /* Host tests must never modify the machine's trust store. */
    policy = getenv("SRVPKG_TEST_CA_POLICY");
    store = getenv("SRVPKG_TEST_CA_STORE");
    if (!policy) return policy_required ? "No CA update policy." : NULL;
    if (!store) return "Missing host CA test store.";
#else
    struct stat st;
    if (fstatat(AT_FDCWD, policy, &st, AT_SYMLINK_NOFOLLOW))
        return errno == ENOENT && !policy_required ? NULL : "Cannot inspect CA update policy.";
#endif
    struct ca_state *s = calloc(1, sizeof(*s));
    const char *error = "Invalid CA update policy.";
    int dir = -1, lock = -1;
    if (!s || !package_read_record(AT_FDCWD, policy, s->policy, sizeof(s->policy)) ||
        !configure(s)) goto done;
    error = "Cannot open system CA update store.";
    s->clock_action = action == CA_RECOVER ? CLOCK_RECOVER : refresh ? CLOCK_ADVANCE : CLOCK_CHECK;
    if (refresh && action != CA_RECOVER && mkdir(store, 0755) && errno != EEXIST) goto done;
    dir = open(store, O_RDONLY | O_NOFOLLOW | O_DIRECTORY);
    if (dir < 0) {
        if (!refresh && errno == ENOENT) error = "Run srvpkg update to initialize system CA trust.";
        goto done;
    }
    if (refresh) {
        lock = openat(dir, "lock", O_RDWR | O_CREAT | O_NOFOLLOW | O_NONBLOCK, 0600);
        struct flock writer = {.l_type = F_WRLCK, .l_whence = SEEK_SET};
        if (lock < 0) goto done;
        /* A scheduled refresh can yield to a foreground update. */
        error = "Cannot lock CA update store.";
        if (fcntl(lock, action == CA_BACKGROUND ? F_SETLK : F_SETLKW, &writer)) goto done;
    }
    error = load(dir, s, pem, refresh);
    if (!error && !refresh && !s->active.version) error = "Run srvpkg update to initialize system CA trust.";
    if (!error && refresh) error = refresh_store(dir, s, pem);
done:
    if (lock >= 0) close(lock);
    if (dir >= 0) close(dir);
    free(s);
    return error;
}
