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
struct srv_package_receipt {
    struct srv_package_identity package;
    char archive[65], signer[65];
    unsigned dependencies;
    struct srv_package_identity requires[SRV_PACKAGE_DEPENDENCIES];
};
enum srv_package_store_result {
    SRV_PACKAGE_STORED, SRV_PACKAGE_MISSING, SRV_PACKAGE_CONFLICT,
    SRV_PACKAGE_DEPENDENCY, SRV_PACKAGE_INVALID, SRV_PACKAGE_STORAGE,
};
int srv_package_version_valid(const char *version);
typedef int (*srv_package_populate)(void *context, const char *root);
enum srv_package_store_result srv_package_install(const char *home, const char *application,
    const struct srv_package_receipt *receipt, srv_package_populate populate, void *context);
enum srv_package_store_result srv_package_remove(const char *home, const char *id);
enum srv_package_store_result srv_package_check(const char *home, const char *application,
    const struct srv_package_receipt *receipt);
int srv_package_key_directory(const char *home, int create);
const char *srv_package_store_error(enum srv_package_store_result result);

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
