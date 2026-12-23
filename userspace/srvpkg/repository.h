#ifndef SRVPKG_REPOSITORY_H
#define SRVPKG_REPOSITORY_H

#include "package.h"
#include <sys/types.h>

#define REPO_ORIGIN 272
#define REPO_CA 8192
#define SYSTEM_CA_MAX (512 * 1024)
#define REPO_ROOT 4096
#define REPO_META 2048
#define REPO_INDEX 65536
#define REPO_ITEMS 128

struct ca_release {
    char hash[65];
    uint32_t version, length;
};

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

uint32_t repo_root_version(const char *document);
int repo_root_step(const char *trusted, const char *candidate);
int repo_save(int dir, const char *data, size_t length, mode_t mode);
enum ca_action { CA_READ, CA_UPDATE, CA_BACKGROUND };
const char *repo_load_ca(char **bundle, enum ca_action action);
const char *repo_system_ca(char *pem, enum ca_action action);
int repo_ca_valid(const char *pem);
const char *repo_verify_ca(const struct repo_documents *docs, struct ca_release *release, int fresh);
const char *repo_fetch(const struct repo_documents *source, const struct repo_target *target, const char *home,
                       struct package *pkg, const char *out);
const char *repo_install(const struct repo_documents *source, const struct repo_catalog *catalog,
                         const struct repo_target *target, const char *home, int preview);
int repo_origin_valid(const char *origin);
size_t repo_get(const struct repo_documents *source, const char *path, unsigned char *out, size_t limit);
const char *repo_verify(const struct repo_documents *docs, struct repo_catalog *catalog, int fresh);

#endif
