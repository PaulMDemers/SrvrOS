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
    const char *origin, *root, *timestamp, *snapshot, *targets, *ca, *extras;
    int clock_required;
};

int repo_revoked(const char *home, const struct srv_package_listing *item, const char *origin);
int repo_feed_valid(const char *text, int system, int fresh);
int repo_feed_follows(const char *old, const char *next, int system, int manual, int fresh);
const char *repo_profile_feeds(const char *home, const struct repo_documents *docs);
const char *repo_system_feed(int dir, const struct repo_documents *docs, char *pin);
uint32_t repo_version_number(const char *value);
uint32_t repo_root_version(const char *document);
int repo_root_step(const char *trusted, const char *candidate);
const char *repo_list_holds(int dir);
int repo_save_record(int dir, const char *name, const char *data, size_t length, mode_t mode);
int repo_save(int dir, const char *data, size_t length, mode_t mode);
enum ca_action { CA_READ, CA_UPDATE, CA_BACKGROUND, CA_RECOVER };
const char *repo_load_ca(char **bundle, enum ca_action action);
const char *repo_system_ca(char *pem, enum ca_action action);
int repo_ca_valid(const char *pem);
const char *repo_verify_ca(const struct repo_documents *docs, struct ca_release *release, const char *now);
const char *repo_download(const struct repo_documents *source, const struct repo_target *target, const char *home,
                          struct package *pkg, unsigned char **out);
const char *repo_fetch(const struct repo_documents *source, const struct repo_target *target, const char *home,
                       struct package *pkg, const char *out);
struct repo_review_item {
    struct srv_package_identity release;
    char publisher[64], signer[65], hash[65];
    uint32_t size;
};

struct repo_review {
    unsigned count;
    struct repo_review_item items[SRV_PACKAGE_GROUP_MAX];
};

enum repo_availability { CAN_INSTALL, CURRENT, CAN_UPDATE, NEWER_LOCAL, HELD, SUSPENDED };
struct repo_browser {
    char digest[65], origin[REPO_ORIGIN];
    struct repo_catalog catalog;
    struct repo_review review;
    enum repo_availability availability[REPO_ITEMS];
    char installed[REPO_ITEMS][48];
    unsigned updates;
};
const char *repo_system_browse(struct repo_browser *view);
const char *repo_system_apply(struct repo_browser *view, unsigned index, int preview);
const char *repo_browse(const char *home, const char *source, struct repo_browser *view);
const char *repo_browser_apply(const char *home, const char *source, struct repo_browser *view,
                               unsigned index, int preview);
const char *repo_review_packages(struct repo_review *review, struct package **packages,
                                 unsigned count, int preview);

int repo_cache_open(int dir, const char *name, int create);
const char *repo_cache_manage(int dir, const char *name, int clean);
const char *repo_cache_fetch(int fd, int offline, const struct repo_documents *source,
                            const struct repo_target *target, const char *home, struct package *pkg);
const char *repo_target_matches(const struct repo_target *target, const struct package *pkg);
const char *repo_install(const struct repo_documents *source, const struct repo_catalog *catalog,
                         const struct repo_target *target, const char *home, int preview, int cache, int offline,
                         struct repo_review *review);
int repo_origin_valid(const char *origin);
size_t repo_get(const struct repo_documents *source, const char *path, unsigned char *out, size_t limit);
#define CLOCK_MARKER "clock-v1\n"
enum clock_action { CLOCK_CHECK, CLOCK_ADVANCE, CLOCK_RECOVER };
int repo_utc_now(char now[21]);
int repo_clock_write(int dir, const char *name, const char *now, mode_t mode);
const char *repo_clock_check(int dir, const char *name, int required, enum clock_action action,
                             char now[21], mode_t mode);
/* Pass an empty string only when authenticating the previous generation as a floor. */
const char *repo_verify(const struct repo_documents *docs, struct repo_catalog *catalog, const char *now);

const char *repo_verify_system(const struct repo_documents *docs, struct repo_catalog *catalog, const char *now);

struct live_source {
    char *feed;
    enum clock_action clock_action;
    struct repo_documents docs;
    struct repo_catalog catalog;
    char *ca;
    char root[REPO_ROOT + 1];
    char binding[65];
    char policy[REPO_ORIGIN + REPO_ROOT + 16];
    char cached[REPO_ROOT + 2 * REPO_META + REPO_INDEX + 80];
};
const char *live_source_recheck(struct live_source *source, int directory);
const char *live_source_open(struct live_source *source, int etc, int directory, const char *action, const char *arg);

#endif
