#ifndef SRVPKG_PACKAGE_H
#define SRVPKG_PACKAGE_H

#include <srvros/app_store.h>
#include <srvros/package_history.h>

#define PACKAGE_FILES 258
#define PACKAGE_BYTES (32u << 20)
#define PACKAGE_BLOCK 512u
#define PACKAGE_LIMIT (36u << 20)

struct package_file {
    char path[256], hash[65];
    uint32_t size, mode;
    int directory;
    const unsigned char *data;
};

struct package_signature {
    char key[65], value[129];
};

struct package {
    struct srv_package_receipt receipt;
    /* Only the administrative installer supplies a boot-pinned public key. */
    const unsigned char *system_key;
    const char *system_policy;
    int revoked;
    char name[97], application[SRV_BUNDLE_ID], app_path[256], payload_hash[65], publisher[64];
    unsigned count, signatures;
    uint32_t compressed_size, unpacked_size;
    size_t tar_size;
    struct package_file files[PACKAGE_FILES];
    struct package_signature signatures_by_key[16];
    unsigned char *payload;
};

const char *package_policy(const char *home, const char *path, const char *expected);
const char *package_system(int argc, char **argv);
int package_unhex(const char *in, unsigned char *out, size_t length);
void package_digest(const unsigned char *data, size_t size, char hex[65]);
int package_write_all(int fd, const void *in, size_t length);
#define PACKAGE_REQUIREMENT_BYTES (SRV_BUNDLE_ID + 100)
void package_requirement(const struct srv_package_receipt *receipt, unsigned index,
                         char out[PACKAGE_REQUIREMENT_BYTES]);
int package_read_record(int directory, const char *name, char *out, size_t cap);
unsigned char *package_archive_buffer(size_t length);
const char *package_envelope(struct package *pkg, const unsigned char *snapshot, size_t length, const char *home);
const char *package_clean(const char *home, int preview, int automatic);
void package_clean_after_install(const char *home);
const char *package_diagnose(const char *home, const char *action, const char *id);
#define PACKAGE_SOURCE_LENGTH 32
#define PACKAGE_SOURCE_LIMIT 16
struct package_sources {
    char names[PACKAGE_SOURCE_LIMIT][PACKAGE_SOURCE_LENGTH];
    unsigned count;
};
const char *package_sources(const char *home, struct package_sources *list, int automatic);
const char *package_repository_for(const char *home, int argc, char **argv, const char *name);
const char *package_repository(const char *home, int argc, char **argv);

const char *package_manifest(struct package *pkg, const char *json);
int package_signatures(struct package *pkg, const char *json);
void package_release(struct package *pkg);
const char *package_read_fd(struct package *pkg, int fd, size_t expected, const char *home);
const char *package_read(struct package *pkg, const char *path, const char *home);
const char *package_trust(const char *home, const char *path, const char *publisher, char fingerprint[65]);
const char *package_ready(struct package *pkg, const char *home);
const char *package_install(struct package *pkg, const char *home, int dependency);
const char *package_upgrade(struct package *pkg, const char *home, struct srv_package_listing *expected);
const char *package_upgrade_set(const char *home, struct srv_package_change *changes, unsigned count, int preview);
int package_browser(const char *home);
int package_review(const char *path, const char *home);

#endif
