#ifndef SRVPKG_REPOSITORY_H
#define SRVPKG_REPOSITORY_H

#include "package.h"

#define REPO_ORIGIN 272
#define REPO_CA 8192
#define REPO_ROOT 4096
#define REPO_META 2048
#define REPO_INDEX 65536
#define REPO_ITEMS 128

struct repo_target {
    struct srv_package_identity package;
    char name[97], hash[65];
    uint32_t length;
};

struct repo_catalog {
    uint32_t version;
    unsigned count;
    struct repo_target items[REPO_ITEMS];
};

/* Each input is a separate, NUL-terminated compact TUF document. */
struct repo_documents {
    const char *origin, *root, *timestamp, *snapshot, *targets, *ca;
};

const char *repo_fetch(const struct repo_documents *source, const struct repo_target *target, const char *home,
                       struct package *pkg, const char *out);
const char *repo_install(const struct repo_documents *source, const struct repo_catalog *catalog,
                         const struct repo_target *target, const char *home, int preview);
int repo_origin_valid(const char *origin);
size_t repo_get(const struct repo_documents *source, const char *path, unsigned char *out, size_t limit);
const char *repo_verify(const struct repo_documents *docs, struct repo_catalog *catalog, int fresh);

#endif
