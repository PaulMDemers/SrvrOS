#include <srvros/app_bundle.h>

#include <stdio.h>
#include <stdlib.h>

int srv_bundle_resource_path(char *out, size_t capacity, const char *resource) {
    const char *root = getenv(SRV_BUNDLE_ROOT_ENV);
    if (!root || root[0] != '/' || !srv_bundle_named(root) || !srv_bundle_relative(root + 1) ||
        !resource || !srv_bundle_relative(resource) || !out || !capacity) return 0;
    int size = snprintf(out, capacity, "%s/Contents/resources/%s", root, resource);
    return size >= 0 && (size_t)size < capacity;
}
