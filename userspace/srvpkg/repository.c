#define _DEFAULT_SOURCE
#include "repository.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

/* Save origin, pinned root and all three signed documents as one transaction.
 * HTTPS records end in either the explicit PEM or a system trust marker.
 * Original HTTP-only records end immediately after the targets line. */
#define SYSTEM_CA_MARKER "system-ca\n"
#define CACHE_BYTES (REPO_ORIGIN + REPO_ROOT + 2 * REPO_META + REPO_INDEX + REPO_CA + 6)
struct state {
    char saved[CACHE_BYTES], next[CACHE_BYTES], ca[REPO_CA + 1];
    char *system_ca;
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
    docs->ca = *record ? record : NULL;
    if (!!docs->ca != !strncmp(docs->origin, "https://", 8) || strlen(record) > REPO_CA) return 0;
    return repo_origin_valid(docs->origin) && strlen(docs->root) <= REPO_ROOT &&
        strlen(docs->timestamp) <= REPO_META && strlen(docs->snapshot) <= REPO_META &&
        strlen(docs->targets) <= REPO_INDEX;
}

int repo_save(int dir, const char *data, size_t length, mode_t mode) {
    /* The caller holds the directory writer lock. Discard any interrupted staging file. */
    unlinkat(dir, "pending", 0);
    int fd = openat(dir, "pending", O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, mode);
    if (fd < 0) return 0;
    int ok = package_write_all(fd, data, length);
    if (close(fd)) ok = 0;
    if (ok && !renameat(dir, "pending", dir, "active")) return 1;
    unlinkat(dir, "pending", 0);
    return 0;
}

static const char *update(int dir, struct state *state, struct repo_documents *old, int argc, char **argv) {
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
    const char *trust = resolve_trust(state, &docs, CA_UPDATE);
    if (trust) return trust;
    const char *paths[] = {"metadata/timestamp.json", "metadata/snapshot.json", "metadata/targets.json"};
    for (unsigned i = 0; i < 3; ++i) {
        size_t n = repo_get(&docs, paths[i], (unsigned char *)cursor, i == 2 ? REPO_INDEX : REPO_META);
        if (!n || memchr(cursor, 0, n) || memchr(cursor, '\n', n)) return "Repository metadata download failed.";
        cursor[n] = 0;
        cursor += n + 1;
    }
    docs.snapshot = docs.timestamp + strlen(docs.timestamp) + 1;
    docs.targets = docs.snapshot + strlen(docs.snapshot) + 1;
    const char *error = repo_verify(&docs, &state->catalog, 1);
    if (error) return error;
    uint32_t version = state->catalog.version;
    if (version < floor || (version == floor && strcmp(docs.timestamp, old->timestamp)))
        return "Refusing a repository rollback or changed generation.";
    for (char *p = next; p < cursor; p++) if (!*p) *p = '\n';
    if (ca) {
        size_t size = strlen(ca);
        memcpy(cursor, ca, size);
        cursor += size;
    }
    if (!repo_save(dir, next, (size_t)(cursor - next), 0600)) return "Cannot save repository state.";
    printf("Repository generation %u: %u package(s).\n", version, state->catalog.count);
    return NULL;
}

static int contains(const char *value, const char *query) {
    size_t n = strlen(query);
    for (; *value; value++) if (!strncasecmp(value, query, n)) return 1;
    return 0;
}

const char *repo_fetch(const struct repo_documents *source, const struct repo_target *target, const char *home,
                       struct package *pkg, const char *out) {
    char path[96], digest[65];
    snprintf(path, sizeof(path), "pool/%s.srvpkg", target->hash);
    size_t length = target->length;
    unsigned char *data = package_archive_buffer(length);
    const char *error = "Incomplete package download.";
    if (data && repo_get(source, path, data, length) == length) {
        package_digest(data, length, digest);
        error = strcmp(digest, target->hash) ? "Repository archive hash mismatch." :
            package_envelope(pkg, data, length, home);
        const struct srv_package_identity *id = &pkg->receipt.package;
        if (!error && (strcmp(id->id, target->package.id) || strcmp(id->version, target->package.version) ||
                       id->revision != target->package.revision || strcmp(pkg->name, target->name)))
            error = "Package identity differs from repository metadata.";
        if (!error && out) {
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
    }
    if (data) munmap(data, length);
    return error;
}

static const char *command(int dir, struct state *state, const char *home, int argc, char **argv) {
    int refresh = !strcmp(argv[1], "update");
    struct repo_documents old = {0};
    struct stat st;
    if (!fstatat(dir, "active", &st, AT_SYMLINK_NOFOLLOW)) {
        if (!package_read_record(dir, "active", state->saved, sizeof(state->saved)) ||
            !split(state->saved, &old)) return "Cannot read the repository cache.";
        const char *error = repo_verify(&old, &state->catalog, !refresh);
        if (error) return error;
    } else if (errno != ENOENT || !refresh || argc < 4) {
        return "Initialize with srvpkg update https://HOST[:PORT] ROOT-FILE [CA.pem|--system-ca].";
    }
    if (refresh) return update(dir, state, &old, argc, argv);
    if (!strcmp(argv[1], "source")) {
        char hash[65];
        package_digest((const unsigned char *)old.root, strlen(old.root), hash);
        printf("Origin: %s\nRoot SHA-256: %s\nGeneration: %u\nPackages: %u\n",
               old.origin, hash, state->catalog.version, state->catalog.count);
        if (system_trust(old.ca)) {
            printf("System CA bundle: %s\n", system_ca_path());
        } else if (old.ca) {
            package_digest((const unsigned char *)old.ca, strlen(old.ca), hash);
            printf("CA file SHA-256: %s\n", hash);
        }
        return NULL;
    }
    int search = !strcmp(argv[1], "search"), download = !strcmp(argv[1], "download");
    int preview = !strcmp(argv[1], "plan");
    for (unsigned i = 0; i < state->catalog.count; i++) {
        const struct repo_target *item = state->catalog.items + i;
        const struct srv_package_identity *id = &item->package;
        if (search) {
            if (contains(id->id, argv[2]) || contains(item->name, argv[2]))
                printf("%s\t%s-%u\t%s\t%u bytes\n", id->id, id->version, id->revision, item->name, item->length);
        } else if (!strcmp(id->id, argv[download || preview ? 2 : 3])) {
            const char *trust = resolve_trust(state, &old, CA_READ);
            if (trust) return trust;
            if (!download) return repo_install(&old, &state->catalog, item, home, preview);
            struct package *pkg = calloc(1, sizeof(*pkg));
            if (!pkg) return "Cannot allocate package.";
            const char *error = repo_fetch(&old, item, home, pkg, argv[3]);
            package_release(pkg);
            return error;
        }
    }
    return search ? NULL : "Package ID not in repository.";
}

const char *package_repository(const char *home, int argc, char **argv) {
    int dir = srv_package_repository_directory(home, !strcmp(argv[1], "update"));
    if (dir < 0) return "Repository unavailable. Run srvpkg update first.";
    int fd = openat(dir, "lock", O_RDWR | O_CREAT | O_NOFOLLOW, 0600);
    struct flock lock = {.l_type = F_WRLCK, .l_whence = SEEK_SET};
    const char *error = "Could not lock repository.";
    if (fd >= 0 && !fcntl(fd, F_SETLKW, &lock)) {
        struct state *state = calloc(1, sizeof(*state));
        error = state ? command(dir, state, home, argc, argv) : "Cannot allocate repository cache.";
        if (state) free(state->system_ca);
        free(state);
    }
    if (fd >= 0) close(fd);
    close(dir);
    return error;
}
