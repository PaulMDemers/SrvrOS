#ifndef SRVROS_APP_STORE_H
#define SRVROS_APP_STORE_H

#include <stdint.h>
#include <srvros/app_bundle.h>

#define SRV_BUNDLE_PROFILE_MAX 16
struct srv_bundle_listing {
    char id[SRV_BUNDLE_ID], name[64];
};
struct srv_bundle_catalog {
    unsigned count;
    struct srv_bundle_listing items[SRV_BUNDLE_PROFILE_MAX];
};

#define SRV_PACKAGE_DEPENDENCIES 64
#define SRV_PACKAGE_RECEIPT ".srvpkg-receipt"
struct srv_package_identity {
    char id[SRV_BUNDLE_ID], version[32];
    uint32_t revision;
};
struct srv_package_bound {
    char version[32];
    uint32_t revision;
};
struct srv_package_receipt {
    struct srv_package_identity package;
    char archive[65], signer[65];
    unsigned dependencies;
    struct srv_package_identity requires[SRV_PACKAGE_DEPENDENCIES];
    /* Empty for an exact pin. Otherwise requires is inclusive, before exclusive. */
    struct srv_package_bound before[SRV_PACKAGE_DEPENDENCIES];
};
enum srv_package_store_result {
    SRV_PACKAGE_STORED, SRV_PACKAGE_MISSING, SRV_PACKAGE_CONFLICT,
    SRV_PACKAGE_DEPENDENCY, SRV_PACKAGE_INVALID, SRV_PACKAGE_STORAGE,
    SRV_PACKAGE_NO_ROLLBACK,
};
#define SRV_PUBLISHER_LIMIT 65536
#define SRV_FEED_LIMIT (SRV_PUBLISHER_LIMIT + 640)
#define SRV_FEED_PREFIX "srvpkg-feed-v1 "
const char *srv_package_policy_body(const char *text);
struct srv_publisher_selection {
    char owner[65], key[65];
    int revoked;
};
int srv_package_policy_select(const char *text, int system, const struct srv_package_receipt *receipt,
                              struct srv_publisher_selection *out);
int srv_package_version_valid(const char *version);
typedef int (*srv_package_populate)(void *context, const char *root);
enum srv_package_store_result srv_package_install(const char *home, const char *application,
    const struct srv_package_receipt *receipt, srv_package_populate populate, void *context);
/* Record only a first installation made on behalf of another package. */
enum srv_package_store_result srv_package_install_dependency(const char *home, const char *application,
    const struct srv_package_receipt *receipt, srv_package_populate populate, void *context);
enum srv_package_store_result srv_package_remove(const char *home, const char *id);
enum srv_package_store_result srv_package_check(const char *home, const char *application,
    const struct srv_package_receipt *receipt);
#define SRV_PACKAGE_GENERATION 40
struct srv_package_listing {
    struct srv_package_identity package;
    char application[SRV_BUNDLE_ID], signer[65];
    char current[SRV_PACKAGE_GENERATION], previous[SRV_PACKAGE_GENERATION];
};
int srv_package_range_valid(const struct srv_package_identity *from, const struct srv_package_bound *before);
int srv_package_satisfies(const struct srv_package_receipt *parent, unsigned index,
                          const struct srv_package_identity *release);
int srv_package_compare_release(const struct srv_package_identity *a, const struct srv_package_identity *b);
/* Upgrade only the observed installation. On success return its new activation. */
enum srv_package_store_result srv_package_upgrade(const char *home, const char *application,
    const struct srv_package_receipt *receipt, srv_package_populate populate, void *context,
    struct srv_package_listing *expected);
#define SRV_PACKAGE_GROUP_MAX 16
struct srv_package_change {
    struct srv_package_listing *active;
    const struct srv_package_receipt *receipt;
    void *context;
};
/* Validate installed members and the proposed dependency graph under a read lock. */
enum srv_package_store_result srv_package_upgrade_plan(const char *home, struct srv_package_change *changes,
    unsigned count);
enum srv_package_store_result srv_package_upgrade_group(const char *home, struct srv_package_change *changes,
    unsigned count, srv_package_populate populate);
enum srv_package_store_result srv_package_rollback_group(const char *home, struct srv_package_listing **items,
    unsigned count);

struct srv_package_inventory {
    unsigned count;
    struct srv_package_listing items[SRV_BUNDLE_LOOKUP_MAX];
};
/* Aligned with inventory.items. An empty rollback ID means no retained release.
 * Keep this out of srv_package_listing, which is also an on-disk policy record. */
struct srv_package_detail {
    struct srv_package_receipt active, rollback;
    int dependency;
};
struct srv_package_snapshot {
    struct srv_package_inventory inventory;
    struct srv_package_detail details[SRV_BUNDLE_LOOKUP_MAX];
};
enum srv_package_store_result srv_package_snapshot(const char *home, struct srv_package_snapshot *out);
struct srv_package_cleanup {
    unsigned generations, pending_markers, in_use;
};
/* Shared maintenance checks for srvpkg and managed launch recovery.
 * The retention context points to the locked profile repository fd. */
int srv_package_generation_in_use(const char *root);
/* A profile hold covers automated changes to the package ID only. */
int srv_package_held(int repo, const char *id);
enum srv_package_store_result srv_package_mark(const char *home, const char *id, int automatic,
                                                struct srv_package_identity *release);
int srv_package_retain_dependency(void *context, const char *id, const char *root);
typedef int (*srv_package_generation_busy)(const char *root);
enum srv_package_store_result srv_package_list(const char *home, struct srv_package_inventory *out);
enum srv_package_store_result srv_package_rollback(const char *home, const char *id,
    struct srv_package_identity *release);
/* The retention callback runs under the store lock. Nonzero protects the
 * package and its dependencies. Output is in safe deactivation order. */
typedef int (*srv_package_retain)(void *context, const char *id, const char *root);
enum srv_package_store_result srv_package_autoremove(const char *home, int preview,
    srv_package_retain retain, void *context, struct srv_package_inventory *out);
/* Count eligible generations without deleting files or completing a group. */
enum srv_package_store_result srv_package_clean_plan(const char *home, srv_package_generation_busy busy,
    struct srv_package_cleanup *out);
enum srv_package_store_result srv_package_clean(const char *home, srv_package_generation_busy busy,
    struct srv_package_cleanup *out);
int srv_package_repository_directory(const char *home, int create);
int srv_package_key_directory(const char *home, int create);
int srv_package_feed_required(int keys, const char *owner);
const char *srv_package_store_error(enum srv_package_store_result result);

/* Hold across resolution and execution of a managed profile bundle. */
#define SRV_BUNDLE_NO_LOCK (-1)
#define SRV_BUNDLE_LOCK_ERROR (-2)
int srv_bundle_launch_lock(const char *home, const char *selector);
/* Only after bundle validation or the executable loader rejects a profile
 * app by ID. Caller still holds and must close the launch lock. */
int srv_package_recover_launch(const char *home, const char *application, int lock);
/* Capture the exact profile generation under the launch lock. Finish only
 * after reaping this child, with a POSIX wait status, never a shell code. */
#define SRV_PACKAGE_CRASH_POLICY "enabled\non-crash\n"
#define SRV_PACKAGE_GROUP_POLICY "enabled\ncoordinated\n"
#define SRV_PACKAGE_GROUP_CRASH_POLICY "enabled\non-crash\ncoordinated\n"
/* Every member must have the same complete automatic upgrade record. */
struct srv_package_recovery_group {
    uint32_t count;
    struct srv_package_listing members[SRV_PACKAGE_GROUP_MAX];
};
/* Under the repository lock, find the rejected upgrade corresponding to
 * this automatic restore. This record alone never authorizes updates. */
int srv_package_rejected_upgrade(int repo, const struct srv_package_listing *restored,
                                 struct srv_package_listing *rejected);
struct srv_package_watch {
    char home[SRV_BUNDLE_PATH], application[SRV_BUNDLE_ID];
    char current[SRV_PACKAGE_GENERATION], previous[SRV_PACKAGE_GENERATION];
};
int srv_package_watch_start(const char *home, const char *root, struct srv_package_watch *watch);
int srv_package_watch_finish(const struct srv_package_watch *watch, int status);
#define SRV_PACKAGE_RECOVERY_FORMAT "%s\n%s\n%s\n%s\n" /* package, signer, current, previous */
#define SRV_PACKAGE_RECOVERY_BYTES (SRV_BUNDLE_ID + 70 + 2 * SRV_PACKAGE_GENERATION)
enum srv_bundle_result srv_bundle_find_profile(const char *home, const char *id, struct srv_bundle *out);
enum srv_bundle_result srv_bundle_catalog_profile(const char *home, struct srv_bundle_catalog *catalog);
enum srv_bundle_result srv_bundle_catalog_documents(const char *home, const char *path,
                                                    struct srv_bundle_catalog *catalog);
/* Defaults are stored by normalized extension using the stable application ID.
 * An empty ID restores system routing. Readers return no default for bad records. */
int srv_bundle_document_default(const char *home, const char *path, char id[SRV_BUNDLE_ID]);
int srv_bundle_set_document_default(const char *home, const char *path, const char *id);
enum srv_bundle_result srv_bundle_install(const char *home, const struct srv_bundle *source,
                                          struct srv_bundle *installed);

#endif
