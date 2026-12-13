#ifndef SRVROS_APP_BUNDLE_H
#define SRVROS_APP_BUNDLE_H

#include <stddef.h>
#include <string.h>

#define SRV_BUNDLE_PATH 160
#define SRV_BUNDLE_ID 64
#define SRV_BUNDLE_MANIFEST_MAX 4096
#define SRV_BUNDLE_LOOKUP_MAX 128
#define SRV_BUNDLE_DOCUMENT_TYPES 8
#define SRV_BUNDLE_EXTENSION 16
#define SRV_BUNDLE_ROOT_ENV "SRVROS_BUNDLE_ROOT"
#define SRV_BUNDLE_SYSTEM_ROOT "/fat/apps"
#define SRV_BUNDLE_SKETCH SRV_BUNDLE_SYSTEM_ROOT "/Sketch.app"
#define SRV_BUNDLE_SKETCH_CANONICAL "/usr/apps/Sketch.app"

struct srv_bundle {
    char root[SRV_BUNDLE_PATH], executable[SRV_BUNDLE_PATH], icon[SRV_BUNDLE_PATH];
    char id[SRV_BUNDLE_ID], name[64], version[32];
    char documents[SRV_BUNDLE_DOCUMENT_TYPES][SRV_BUNDLE_EXTENSION];
};

enum srv_bundle_result {
    SRV_BUNDLE_OK, SRV_BUNDLE_MISSING, SRV_BUNDLE_INVALID, SRV_BUNDLE_IO, SRV_BUNDLE_DUPLICATE,
};

/* Bundle entries use argv[1] directly. Legacy desktop commands reserve
 * argv[1] for their role. Match the entry basename for direct execution too. */
static inline const char *srv_bundle_entry_name(const char *program) {
    const char *slash = strrchr(program, '/');
    return slash ? slash + 1 : program;
}
static inline const char *srv_bundle_launch_argument(int argc, char **argv, const char *entry) {
    if (!argc) return NULL;
    int index = !strcmp(srv_bundle_entry_name(argv[0]), entry) ? 1 : 2;
    return argc > index ? argv[index] : NULL;
}

static inline int srv_bundle_named(const char *name) {
    size_t length = strlen(name);
    return length > 4 && !strcmp(name + length - 4, ".app");
}

/* Validate an ASCII relative component sequence without normalizing it. */
static inline int srv_bundle_relative(const char *path) {
    size_t length = 0;
    for (const char *p = path; ; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '/' || !c) {
            if (!length || (length == 1 && p[-1] == '.') ||
                (length == 2 && p[-1] == '.' && p[-2] == '.') || p[-1] == '.' || p[-1] == ' ')
                return 0;
            if (!c) return 1;
            length = 0;
        } else {
            if (c < 32 || c > 126 || strchr("\"*:<>?\\|", c) || ++length >= SRV_BUNDLE_PATH)
                return 0;
        }
    }
}

int srv_bundle_id_valid(const char *id);
int srv_bundle_document_extension(const char *path, char extension[SRV_BUNDLE_EXTENSION]);
int srv_bundle_accepts_document(const struct srv_bundle *bundle, const char *path);
/* Read from one immutable Contents tree. A zero-length read tests that a
 * member is a regular file and returns its size through the last argument. */
typedef int (*srv_bundle_reader)(void *context, const char *path, size_t offset,
                                void *data, size_t length, size_t *size);
int srv_bundle_validate(const char *root, srv_bundle_reader read_file, void *context,
                        struct srv_bundle *out);
enum srv_bundle_result srv_bundle_open(const char *root, struct srv_bundle *out);
enum srv_bundle_result srv_bundle_find(const char *id, struct srv_bundle *out);
const char *srv_bundle_error(enum srv_bundle_result result);

/* Resource path for a bundle-aware app. The root comes from its launcher. */
int srv_bundle_resource_path(char *out, size_t capacity, const char *resource);

#endif
