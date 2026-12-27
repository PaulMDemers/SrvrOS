#include "package.h"

#include <strings.h>

static void whitespace(const char **p) {
    while (**p && strchr(" \t\r\n", **p)) (*p)++;
}

static int token(const char **p, char c) {
    whitespace(p);
    if (**p != c) return 0;
    (*p)++;
    return 1;
}

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int string(const char **p, char *out, size_t capacity) {
    if (!token(p, '"')) return 0;
    size_t used = 0;
    while (**p && **p != '"') {
        unsigned value = (unsigned char)*(*p)++;
        if (value == '\\') {
            value = (unsigned char)**p;
            if (!value) return 0;
            (*p)++;
            if (value == 'u') {
                value = 0;
                for (unsigned n = 0; n < 4; n++) {
                    int digit = hex_digit(**p);
                    if (digit < 0) return 0;
                    (*p)++;
                    value = value * 16 + digit;
                }
            } else if (value != '"' && value != '\\' && value != '/') return 0;
        }
        if (value < 32 || value > 126 || used + 1 >= capacity) return 0;
        out[used++] = (char)value;
    }
    if (!used || **p != '"') return 0;
    (*p)++;
    out[used] = 0;
    return 1;
}

static int number(const char **p, uint32_t *out, uint32_t max) {
    whitespace(p);
    const char *start = *p;
    uint64_t value = 0;
    while (**p >= '0' && **p <= '9') {
        value = value * 10 + *(*p)++ - '0';
        if (value > max) return 0;
    }
    if (start == *p || (*p - start > 1 && *start == '0')) return 0;
    *out = (uint32_t)value;
    return 1;
}

static int field(const char **p, const char *const *names, unsigned count, unsigned *seen) {
    char name[32];
    if (!string(p, name, sizeof(name)) || !token(p, ':')) return -1;
    for (unsigned i = 0; i < count; i++) {
        if (strcmp(name, names[i])) continue;
        if (*seen & (1u << i)) return -1;
        *seen |= 1u << i;
        return (int)i;
    }
    return -1;
}

static int hex_string(const char **p, char *out, size_t size) {
    return string(p, out, size) && strspn(out, "0123456789abcdef") == size - 1;
}

static int expected(const char **p, const char *value) {
    char text[32];
    return string(p, text, sizeof(text)) && !strcmp(text, value);
}

static int id(const char **p, char out[SRV_BUNDLE_ID]) {
    return string(p, out, SRV_BUNDLE_ID) && srv_bundle_id_valid(out);
}

static int release(const char **p, char out[32]) {
    return string(p, out, 32) && srv_package_version_valid(out);
}

static int revision(const char **p, uint32_t *out) {
    return number(p, out, INT32_MAX) && *out > 0;
}

static int dependency(const char **p, struct srv_package_identity *item, struct srv_package_bound *before) {
    static const char *const names[] = {"id","version","revision","before_version","before_revision"};
    unsigned seen = 0;
    if (!token(p, '{')) return 0;
    do {
        switch (field(p, names, 5, &seen)) {
        case 0: if (!id(p, item->id)) return 0; break;
        case 1: if (!release(p, item->version)) return 0; break;
        case 2: if (!revision(p, &item->revision)) return 0; break;
        case 3: if (!release(p, before->version)) return 0; break;
        case 4: if (!revision(p, &before->revision)) return 0; break;
        default: return 0;
        }
    } while (token(p, ','));
    return (seen == 7 || seen == 31) && token(p, '}') && srv_package_range_valid(item, before);
}

static int dependencies(const char **p, struct srv_package_receipt *receipt) {
    if (!token(p, '[')) return 0;
    if (token(p, ']')) return 1;
    do {
        if (receipt->dependencies == SRV_PACKAGE_DEPENDENCIES ||
            !dependency(p, receipt->requires + receipt->dependencies, receipt->before + receipt->dependencies)) return 0;
        receipt->dependencies++;
    } while (token(p, ','));
    return token(p, ']');
}

static int application(const char **p, struct package *pkg) {
    static const char *const names[] = {"id","path"};
    unsigned seen = 0;
    if (!token(p, '[')) return 0;
    if (pkg->system_key && token(p, ']')) return 1;
    if (!token(p, '{')) return 0;
    do {
        switch (field(p, names, 2, &seen)) {
        case 0: if (!id(p, pkg->application)) return 0; break;
        case 1: if (!string(p, pkg->app_path, sizeof(pkg->app_path))) return 0; break;
        default: return 0;
        }
    } while (token(p, ','));
    return seen == 3 && token(p, '}') && token(p, ']');
}

static int inventory_entry(const char **p, struct package_file *item) {
    static const char *const names[] = {"path","type","mode","size","sha256"};
    unsigned seen = 0;
    if (!token(p, '{')) return 0;
    do {
        char type[16];
        switch (field(p, names, 5, &seen)) {
        case 0: if (!string(p, item->path, sizeof(item->path))) return 0; break;
        case 1:
            if (!string(p, type, sizeof(type))) return 0;
            item->directory = !strcmp(type, "directory");
            if (!item->directory && strcmp(type, "file")) return 0;
            break;
        case 2: if (!number(p, &item->mode, 0755)) return 0; break;
        case 3: if (!number(p, &item->size, PACKAGE_BYTES)) return 0; break;
        case 4: if (!hex_string(p, item->hash, sizeof(item->hash))) return 0; break;
        default: return 0;
        }
    } while (token(p, ','));
    return token(p, '}') && (item->directory
        ? seen == 7 && item->mode == 0755
        : seen == 31 && (item->mode == 0644 || item->mode == 0755));
}

static int inventory(const char **p, struct package *pkg) {
    if (!token(p, '[')) return 0;
    do {
        if (pkg->count == PACKAGE_FILES || !inventory_entry(p, pkg->files + pkg->count)) return 0;
        pkg->count++;
    } while (token(p, ','));
    return token(p, ']');
}

static int descriptor(const char **p, struct package *pkg) {
    static const char *const names[] = {"size","sha256","unpacked_size"};
    unsigned seen = 0;
    if (!token(p, '{')) return 0;
    do {
        switch (field(p, names, 3, &seen)) {
        case 0: if (!number(p, &pkg->compressed_size, PACKAGE_LIMIT) || !pkg->compressed_size) return 0; break;
        case 1: if (!hex_string(p, pkg->payload_hash, sizeof(pkg->payload_hash))) return 0; break;
        case 2: if (!number(p, &pkg->unpacked_size, PACKAGE_BYTES)) return 0; break;
        default: return 0;
        }
    } while (token(p, ','));
    return seen == 7 && token(p, '}');
}

/* Live packages use the same bounded envelope, with zero or one app and
 * signed files under explicit add-on roots. All parents must precede children. */
static int system_inventory(struct package *pkg) {
    size_t prefix = strlen(pkg->app_path);
    if (prefix && (strncmp(pkg->app_path, "apps/", 5) || !srv_bundle_relative(pkg->app_path) ||
                   strchr(pkg->app_path + 5, '/') || !srv_bundle_named(pkg->app_path + 5))) return 0;
    int manifest = 0, files = 0;
    size_t unpacked = 0;
    pkg->tar_size = 2 * PACKAGE_BLOCK;
    for (unsigned i = 0; i < pkg->count; ++i) {
        const struct package_file *item = pkg->files + i;
        const char *path = item->path, *leaf = strrchr(path, '/');
        if (!srv_bundle_relative(path) || (i && strcmp(pkg->files[i-1].path, path) >= 0) ||
            !strcasecmp(leaf ? leaf + 1 : path, ".srvpkg-live.tmp") || item->size > (16u << 20)) return 0;
        unsigned depth = 0;
        for (const char *c = path; *c; ++c) if (*c == '/') depth++;
        if (depth > 15) return 0;
        if (!leaf) {
            if (!item->directory || (strcmp(path, "apps") && strcmp(path, "bin") &&
                strcmp(path, "include") && strcmp(path, "lib") && strcmp(path, "share"))) return 0;
        } else if (!strncmp(path, "bin/", 4)) {
            if (depth != 1 || item->directory || !item->size || item->mode != 0755) return 0;
        } else if (!strncmp(path, "apps/", 5)) {
            if (!prefix || strncmp(path, pkg->app_path, prefix) ||
                (path[prefix] ? path[prefix] != '/' : !item->directory)) return 0;
            if (!item->directory && !strcmp(path + prefix, "/Contents/manifest.json")) manifest = 1;
        } else if (!strcasecmp(path, "share/srvpkg-system.json") || !strcasecmp(path, "share/help") ||
                   !strcasecmp(path, "share/examples") || !strcasecmp(path, "share/wallpapers")) return 0;
        int parent = !leaf;
        for (unsigned j = 0; j < i; ++j) {
            const struct package_file *prev = pkg->files + j;
            if (!strcasecmp(prev->path, path)) return 0;
            if (leaf && prev->directory && strlen(prev->path) == (size_t)(leaf - path) &&
                !memcmp(prev->path, path, (size_t)(leaf - path))) parent = 1;
        }
        if (!parent) return 0;
        if (!item->directory) files++;
        unpacked += item->size;
        pkg->tar_size += PACKAGE_BLOCK + ((item->size + PACKAGE_BLOCK - 1) / PACKAGE_BLOCK) * PACKAGE_BLOCK;
        if (unpacked > PACKAGE_BYTES) return 0;
    }
    return files && (!prefix || manifest) && unpacked == pkg->unpacked_size;
}

static int inventory_valid(struct package *pkg) {
    size_t prefix = strlen(pkg->app_path), unpacked = 0;
    pkg->tar_size = 2 * PACKAGE_BLOCK;
    if (strncmp(pkg->app_path, "apps/", 5) || !srv_bundle_relative(pkg->app_path) ||
        strchr(pkg->app_path + 5, '/') || !srv_bundle_named(pkg->app_path + 5)) return 0;
    if (pkg->count < 3 || strcmp(pkg->files[0].path, "apps") || !pkg->files[0].directory ||
        strcmp(pkg->files[1].path, pkg->app_path) || !pkg->files[1].directory) return 0;
    int manifest = 0;
    for (unsigned i = 0; i < pkg->count; i++) {
        struct package_file *item = pkg->files + i;
        if (i >= 2) {
            if (strncmp(item->path, pkg->app_path, prefix) || item->path[prefix] != '/' ||
                !srv_bundle_relative(item->path) || strcmp(pkg->files[i - 1].path, item->path) >= 0) return 0;
            const char *leaf = strrchr(item->path, '/');
            unsigned depth = 0;
            for (const char *p = item->path + prefix + 1; *p; p++) if (*p == '/') depth++;
            if (depth + item->directory > 8 || !strcasecmp(leaf + 1, SRV_PACKAGE_RECEIPT)) return 0;
            int parent = 0;
            for (unsigned j = 0; j < i; j++) {
                const struct package_file *other = pkg->files + j;
                if (!strcasecmp(other->path, item->path)) return 0;
                size_t length = (size_t)(leaf - item->path);
                if (other->directory && strlen(other->path) == length &&
                    !memcmp(other->path, item->path, length)) parent = 1;
            }
            if (!parent) return 0;
            if (!item->directory && !strcmp(item->path + prefix, "/Contents/manifest.json")) manifest = 1;
        }
        unpacked += item->size;
        pkg->tar_size += PACKAGE_BLOCK + ((item->size + PACKAGE_BLOCK - 1) / PACKAGE_BLOCK) * PACKAGE_BLOCK;
        if (unpacked > PACKAGE_BYTES) return 0;
    }
    return manifest && unpacked == pkg->unpacked_size;
}

const char *package_manifest(struct package *pkg, const char *p) {
    static const char *const names[] = {"id","name","version","revision","platform","abi",
        "scope","requires","applications","files","payload"};
    const char *invalid = "Invalid profile package manifest.";
    struct srv_package_identity *identity = &pkg->receipt.package;
    unsigned seen = 0;
    if (!token(&p, '{')) return invalid;
    do {
        switch (field(&p, names, 11, &seen)) {
        case 0: if (!id(&p, identity->id)) return invalid; break;
        case 1: if (!string(&p, pkg->name, sizeof(pkg->name))) return invalid; break;
        case 2: if (!release(&p, identity->version)) return invalid; break;
        case 3: if (!revision(&p, &identity->revision)) return invalid; break;
        case 4: if (!expected(&p, "x86_64-srvros")) return "Unsupported package platform."; break;
        case 5: if (!expected(&p, "srvros-static-1")) return "Unsupported package ABI."; break;
        case 6: {
            char scope[16];
            if (!string(&p, scope, sizeof(scope))) return invalid;
            if (pkg->system_key) {
                if (strcmp(scope, "system")) return "Expected a system package.";
            } else if (!strcmp(scope, "system")) return "System packages require a separate installer.";
            else if (strcmp(scope, "profile")) return invalid;
            break;
        }
        case 7: if (!dependencies(&p, &pkg->receipt)) return invalid; break;
        case 8: if (!application(&p, pkg)) return invalid; break;
        case 9: if (!inventory(&p, pkg)) return invalid; break;
        case 10: if (!descriptor(&p, pkg)) return invalid; break;
        default: return invalid;
        }
    } while (token(&p, ','));
    if (!token(&p, '}')) return invalid;
    whitespace(&p);
    if (*p || seen != 2047 || pkg->name[0] == ' ' || pkg->name[strlen(pkg->name) - 1] == ' ' ||
        (pkg->system_key ? !system_inventory(pkg) :
         (!strncmp(identity->id, "srvros.", 7) || !strncmp(pkg->application, "srvros.", 7) ||
          !inventory_valid(pkg)))) return invalid;
    for (unsigned i = 0; i < pkg->receipt.dependencies; i++) {
        const char *key = pkg->receipt.requires[i].id;
        if (!strcmp(key, identity->id)) return invalid;
        for (unsigned j = 0; j < i; j++)
            if (!strcmp(key, pkg->receipt.requires[j].id)) return invalid;
    }
    return NULL;
}

int package_signatures(struct package *pkg, const char *p) {
    static const char *const names[] = {"key_id","signature"};
    if (!token(&p, '[')) return 0;
    do {
        unsigned index = pkg->signatures++, seen = 0;
        if (index >= 16 || !token(&p, '{')) return 0;
        struct package_signature *item = pkg->signatures_by_key + index;
        do {
            switch (field(&p, names, 2, &seen)) {
            case 0: if (!hex_string(&p, item->key, sizeof(item->key))) return 0; break;
            case 1: if (!hex_string(&p, item->value, sizeof(item->value))) return 0; break;
            default: return 0;
            }
        } while (token(&p, ','));
        if (seen != 3 || !token(&p, '}') ||
            (index && strcmp(item[-1].key, item->key) >= 0)) return 0;
    } while (token(&p, ','));
    if (!token(&p, ']')) return 0;
    whitespace(&p);
    return !*p;
}
