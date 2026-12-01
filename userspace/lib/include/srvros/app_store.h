#ifndef SRVROS_APP_STORE_H
#define SRVROS_APP_STORE_H

#include <srvros/app_bundle.h>

#define SRV_BUNDLE_PROFILE_MAX 16
struct srv_bundle_listing {
    char id[SRV_BUNDLE_ID], name[64];
};
struct srv_bundle_catalog {
    unsigned count;
    struct srv_bundle_listing items[SRV_BUNDLE_PROFILE_MAX];
};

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
