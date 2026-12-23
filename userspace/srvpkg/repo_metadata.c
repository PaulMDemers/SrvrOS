/* Reference repository profile of TUF. Only accept the compact canonical
 * serialization, one Ed25519 key per role, and a single generation number.
 * Bootstrap out of band. Root transitions require both signing authorities. */
#include "repository.h"
#include "vendor/monocypher-ed25519.h"

#include <stdio.h>
#include <time.h>

struct key {
    char id[65];
    unsigned char public[32];
};

struct signature {
    char id[65];
    unsigned char bytes[64];
    const char *body;
};

static int take(const char **p, const char *literal) {
    size_t n = strlen(literal);
    if (strncmp(*p, literal, n)) return 0;
    *p += n;
    return 1;
}

static int hex(const char **p, char *out, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        char c = **p;
        if (!c || !strchr("0123456789abcdef", c)) return 0;
        out[i] = c;
        (*p)++;
    }
    out[n] = 0;
    return 1;
}

static int text(const char **p, char *out, size_t capacity) {
    if (!take(p, "\"")) return 0;
    size_t n = 0;
    while (**p != '"') {
        unsigned char c = **p;
        if (c < 32 || c > 126 || n + 1 >= capacity) return 0;
        (*p)++;
        if (c == '\\') {
            if (**p != '"' && **p != '\\') return 0;
            c = *(*p)++;
        }
        out[n++] = c;
    }
    (*p)++;
    out[n] = 0;
    return n != 0;
}

static int positive(const char **p, uint32_t *out) {
    if (**p < '1' || **p > '9') return 0;
    uint64_t n = 0;
    while (**p >= '0' && **p <= '9') {
        n = n * 10 + (*(*p)++ - '0');
        if (n > INT32_MAX) return 0;
    }
    *out = (uint32_t)n;
    return 1;
}

static int expires(const char **p, const char *now) {
    char date[21];
    if (!take(p, ",\"expires\":") || !text(p, date, sizeof(date)) || strlen(date) != 20) return 0;
    const char *pattern = "0000-00-00T00:00:00Z";
    for (unsigned i = 0; i < 20; i++) {
        if (pattern[i] == '0' ? date[i] < '0' || date[i] > '9' : date[i] != pattern[i]) return 0;
    }
    return strcmp(date, now) > 0;
}

static int read_signature(const char **p, struct signature *sig) {
    char raw[129];
    return take(p, "{\"keyid\":\"") && hex(p, sig->id, 64) && take(p, "\",\"sig\":\"") &&
        hex(p, raw, 128) && package_unhex(raw, sig->bytes, 64) && take(p, "\"}");
}

static int start_signed(const char **p, struct signature *sig, struct signature *prior, const char *role) {
    if (!take(p, "{\"signatures\":[") || !read_signature(p, sig)) return 0;
    if (prior && take(p, ",")) {
        if (!read_signature(p, prior) || !strcmp(sig->id, prior->id)) return 0;
    }
    if (!take(p, "],\"signed\":")) return 0;
    sig->body = *p;
    if (prior) prior->body = *p;
    return take(p, "{\"_type\":\"") && take(p, role) && take(p, "\"");
}

static int start(const char **p, struct signature *sig, const char *role) {
    return start_signed(p, sig, NULL, role);
}

static int finish(const char *p, const struct signature *sig, const struct key *key, uint32_t *version) {
    if (!take(&p, ",\"version\":") || !positive(&p, version) || !take(&p, "}") || strcmp(p, "}")) return 0;
    return !strcmp(sig->id, key->id) && !crypto_ed25519_check(sig->bytes, key->public,
        (const unsigned char *)sig->body, (size_t)(p - sig->body));
}

enum { ROOT, SNAPSHOT, TARGETS, TIMESTAMP, ROLES };
static const char *const names[] = {"root", "snapshot", "targets", "timestamp"};
#define SPEC ",\"spec_version\":\"1.0.31\""

static int read_key(const char **p, struct key *key) {
    char raw[65];
    return hex(p, key->id, 64) &&
        take(p, "\":{\"keytype\":\"ed25519\",\"keyval\":{\"public\":\"") &&
        hex(p, raw, 64) && package_unhex(raw, key->public, 32) &&
        take(p, "\"},\"scheme\":\"ed25519\"}");
}

static uint32_t root(const char *p, const char *now, struct key roles[ROLES], const struct key *previous) {
    struct signature sig, prior = {0};
    struct key keys[ROLES];
    if (!start_signed(&p, &sig, &prior, "root") || !take(&p, ",\"consistent_snapshot\":false") ||
        !expires(&p, now) || !take(&p, ",\"keys\":{")) return 0;
    for (unsigned i = 0; i < ROLES; i++) {
        if (!take(&p, i ? ",\"" : "\"") || !read_key(&p, &keys[i]) ||
            (i && strcmp(keys[i - 1].id, keys[i].id) >= 0)) return 0;
    }
    if (!take(&p, "},\"roles\":{")) return 0;
    unsigned used = 0;
    for (unsigned i = 0; i < ROLES; i++) {
        char id[65];
        if (!take(&p, i ? ",\"" : "\"") || !take(&p, names[i]) ||
            !take(&p, "\":{\"keyids\":[\"") || !hex(&p, id, 64) ||
            !take(&p, "\"],\"threshold\":1}")) return 0;
        unsigned k = 0;
        while (k < ROLES && strcmp(keys[k].id, id)) k++;
        if (k == ROLES || (used & (1u << k))) return 0;
        used |= 1u << k;
        roles[i] = keys[k];
    }
    uint32_t version;
    if (!take(&p, "}" SPEC)) return 0;
    const struct signature *current = &sig, *old = &prior;
    if (*prior.id && !strcmp(prior.id, roles[ROOT].id)) {
        current = &prior;
        old = &sig;
    }
    if (!finish(p, current, &roles[ROOT], &version) || (version == 1) != !*prior.id) return 0;
    if (previous && (!*prior.id || !finish(p, old, previous, &version))) return 0;
    return version;
}

uint32_t repo_root_version(const char *document) {
    struct key keys[ROLES];
    return root(document, "", keys, NULL);
}

int repo_root_step(const char *trusted, const char *candidate) {
    struct key before[ROLES], after[ROLES];
    uint32_t version = root(trusted, "", before, NULL);
    return version && root(candidate, "", after, before + ROOT) == version + 1;
}

#define HASH "\"hashes\":{\"sha256\":\""
#define LENGTH "\"},\"length\":"

static int child_link(const char **p, const char *name, const char *child, uint32_t *linked) {
    char hash[65], actual[65];
    uint32_t length;
    if (!take(p, "\"") || !take(p, name) || !take(p, ".json\":{" HASH) ||
        !hex(p, hash, 64) || !take(p, LENGTH) || !positive(p, &length) ||
        length != strlen(child) || !take(p, ",\"version\":") || !positive(p, linked) ||
        !take(p, "}")) return 0;
    package_digest((const unsigned char *)child, length, actual);
    return !strcmp(hash, actual);
}

static int link_metadata(const char *p, const char *now, unsigned role, const struct key *key,
                         const char *child, const char *extras, uint32_t *version) {
    struct signature sig;
    uint32_t linked, delegated = 0;
    if (!start(&p, &sig, names[role]) || !expires(&p, now) || !take(&p, ",\"meta\":{")) return 0;
    if (extras && (!child_link(&p, "extras", extras, &delegated) || !take(&p, ","))) return 0;
    return child_link(&p, role == TIMESTAMP ? "snapshot" : "targets", child, &linked) &&
        take(&p, "}" SPEC) && finish(p, &sig, key, version) && linked == *version &&
        (!extras || delegated == *version);
}

static int target(const char **p, struct repo_target *item, int system) {
    char hash[65];
    struct srv_package_identity *pkg = &item->package;
    return take(p, "\"pool/") && hex(p, item->hash, 64) && take(p, ".srvpkg\":{\"custom\":{\"id\":") &&
        text(p, pkg->id, sizeof(pkg->id)) && srv_bundle_id_valid(pkg->id) && (system || strncmp(pkg->id, "srvros.", 7)) &&
        take(p, ",\"name\":") && text(p, item->name, sizeof(item->name)) &&
        take(p, ",\"revision\":") && positive(p, &pkg->revision) &&
        (!system || take(p, ",\"scope\":\"system\"")) &&
        take(p, ",\"version\":") && text(p, pkg->version, sizeof(pkg->version)) &&
        srv_package_version_valid(pkg->version) && take(p, "}," HASH) &&
        hex(p, hash, 64) && !strcmp(hash, item->hash) && take(p, LENGTH) &&
        positive(p, &item->length) && item->length <= PACKAGE_LIMIT && take(p, "}");
}

/* One profile-only role, with exact sorted archive paths. Keep a cursor
 * into the signed parent so each child entry must consume one authorization. */
struct delegation {
    struct key key;
    const char *paths;
};

static int read_delegation(const char **p, const struct key keys[ROLES], struct delegation *role) {
    char id[65];
    if (!take(p, ",\"delegations\":{\"keys\":{\"") || !read_key(p, &role->key) ||
        !take(p, "},\"roles\":[{\"keyids\":[\"") || !hex(p, id, 64) || strcmp(id, role->key.id) ||
        !take(p, "\"],\"name\":\"extras\",\"paths\":[")) return 0;
    for (unsigned i = 0; i < ROLES; ++i)
        if (!strcmp(id, keys[i].id) || !memcmp(role->key.public, keys[i].public, 32)) return 0;
    role->paths = *p;
    const char *end = strchr(*p, ']');
    if (!end) return 0;
    *p = end;
    return take(p, "],\"terminating\":true,\"threshold\":1}]}");
}

static int target_list(const char **p, const char *now, struct repo_catalog *catalog, int system,
                       const char *paths) {
    if (!expires(p, now) || !take(p, SPEC ",\"targets\":{")) return 0;
    unsigned first = catalog->count;
    if (**p != '}') do {
        unsigned n = catalog->count;
        if (n == REPO_ITEMS || !target(p, &catalog->items[n], system)) return 0;
        const struct repo_target *item = catalog->items + n;
        if (n > first && strcmp(catalog->items[n - 1].hash, item->hash) >= 0) return 0;
        if (paths && (!take(&paths, n == first ? "\"pool/" : ",\"pool/") ||
                      !take(&paths, item->hash) || !take(&paths, ".srvpkg\""))) return 0;
        for (unsigned i = 0; i < n; i++)
            if (!strcmp(catalog->items[i].package.id, item->package.id) ||
                !strcmp(catalog->items[i].hash, item->hash)) return 0;
        catalog->count++;
    } while (take(p, ","));
    return (!paths || *paths == ']') && take(p, "}");
}

static const char *verify_links(const struct repo_documents *docs, int fresh, struct key keys[ROLES],
                                char now[21], uint32_t *version, int ca) {
    now[0] = 0;
    /* Expired cached metadata is useful only as a rollback floor on update. */
    if (fresh) {
        time_t seconds = time(NULL);
        struct tm utc;
        if (seconds <= 0 || !gmtime_r(&seconds, &utc) ||
            snprintf(now, 21, "%04d-%02d-%02dT%02d:%02d:%02dZ", utc.tm_year + 1900,
                     utc.tm_mon + 1, utc.tm_mday, utc.tm_hour, utc.tm_min, utc.tm_sec) != 20)
            return "A working UTC clock is required.";
    }
    uint32_t timestamp, snapshot;
    uint32_t pinned = root(docs->root, now, keys, NULL);
    if (!pinned || (ca && pinned != 1)) return "Invalid or expired repository root.";
    if (!link_metadata(docs->timestamp, now, TIMESTAMP, &keys[TIMESTAMP], docs->snapshot, NULL, &timestamp))
        return "Invalid or expired timestamp or snapshot mismatch.";
    if (!link_metadata(docs->snapshot, now, SNAPSHOT, &keys[SNAPSHOT], docs->targets, docs->extras, &snapshot) ||
        snapshot != timestamp) return "Invalid or expired snapshot or targets mismatch.";
    *version = snapshot;
    return NULL;
}

/* CA metadata has a separate root and exactly one content-addressed PEM.
 * Never interpret application targets as changes to system trust. */
const char *repo_verify_ca(const struct repo_documents *docs, struct ca_release *release, int fresh) {
    struct key keys[ROLES];
    uint32_t version;
    char now[21], hash[65];
    if (docs->extras) return "Unexpected CA delegation.";
    const char *error = verify_links(docs, fresh, keys, now, &version, 1);
    if (error) return error;
    struct signature sig;
    const char *p = docs->targets;
    if (!start(&p, &sig, "targets") || !expires(&p, now) ||
        !take(&p, SPEC ",\"targets\":{\"pool/") || !hex(&p, release->hash, 64) ||
        !take(&p, ".pem\":{" HASH) || !hex(&p, hash, 64) || strcmp(hash, release->hash) ||
        !take(&p, LENGTH) || !positive(&p, &release->length) || release->length > SYSTEM_CA_MAX ||
        !take(&p, "}}") || !finish(p, &sig, &keys[TARGETS], &release->version) || release->version != version)
        return "Invalid or expired CA target.";
    return NULL;
}

static const char *verify_catalog(const struct repo_documents *docs, struct repo_catalog *catalog, int fresh, int system) {
    struct key keys[ROLES];
    uint32_t version;
    char now[21];
    if (system && docs->extras) return "Unexpected system delegation.";
    const char *error = verify_links(docs, fresh, keys, now, &version, 0);
    if (error) return error;
    struct signature sig;
    struct delegation role;
    const char *p = docs->targets;
    catalog->count = 0;
    if (!start(&p, &sig, "targets") || (docs->extras && !read_delegation(&p, keys, &role)) ||
        !target_list(&p, now, catalog, system, NULL) ||
        !finish(p, &sig, &keys[TARGETS], &catalog->version) || catalog->version != version)
        return "Invalid or expired targets.";
    if (docs->extras) {
        p = docs->extras;
        uint32_t child;
        if (!start(&p, &sig, "targets") || !target_list(&p, now, catalog, 0, role.paths) ||
            !finish(p, &sig, &role.key, &child) || child != version)
            return "Invalid or expired delegated targets.";
    }
    return catalog->count ? NULL : "Empty repository catalog.";
}

const char *repo_verify(const struct repo_documents *docs, struct repo_catalog *catalog, int fresh) {
    return verify_catalog(docs, catalog, fresh, 0);
}

const char *repo_verify_system(const struct repo_documents *docs, struct repo_catalog *catalog, int fresh) {
    return verify_catalog(docs, catalog, fresh, 1);
}
