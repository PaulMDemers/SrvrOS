#include <srvros/app_bundle.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

static int bundle_path_valid(const char *root) {
    return root[0] == '/' && strlen(root) < SRV_BUNDLE_PATH &&
        srv_bundle_named(root) && srv_bundle_relative(root + 1);
}

int srv_bundle_id_valid(const char *id) {
    if (!id || strlen(id) >= SRV_BUNDLE_ID) return 0;
    unsigned labels = 0;
    for (const char *p = id; ; ) {
        if (*p < 'a' || *p > 'z') return 0;
        labels++;
        for (p++; *p && *p != '.'; p++) {
            if ((*p < 'a' || *p > 'z') && (*p < '0' || *p > '9') && *p != '-') return 0;
        }
        if (!*p) return labels >= 2;
        p++;
    }
}

static int extension_char(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
}

int srv_bundle_document_extension(const char *path, char extension[SRV_BUNDLE_EXTENSION]) {
    const char *leaf = strrchr(path, '/');
    leaf = leaf ? leaf + 1 : path;
    const char *dot = strrchr(leaf, '.');
    if (!dot || dot == leaf || !dot[1]) return 0;
    size_t length = strlen(++dot);
    if (length >= SRV_BUNDLE_EXTENSION) return 0;
    for (size_t i = 0; i < length; i++) {
        unsigned char c = (unsigned char)dot[i];
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (!extension_char(c)) return 0;
        extension[i] = (char)c;
    }
    extension[length] = 0;
    return 1;
}

int srv_bundle_accepts_document(const struct srv_bundle *bundle, const char *path) {
    char extension[SRV_BUNDLE_EXTENSION];
    if (!srv_bundle_document_extension(path, extension)) return 0;
    for (unsigned i = 0; i < SRV_BUNDLE_DOCUMENT_TYPES && bundle->documents[i][0]; i++)
        if (!strcmp(bundle->documents[i], extension)) return 1;
    return 0;
}

static int read_exact(int fd, void *out, size_t size) {
    size_t done = 0;
    while (done < size) {
        ssize_t got = read(fd, (char *)out + done, size - done);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) return 0;
        done += (size_t)got;
    }
    return 1;
}

static int open_below(int root, const char *path) {
    char name[SRV_BUNDLE_PATH];
    int current = root;
    while (1) {
        const char *slash = strchr(path, '/');
        size_t length = slash ? (size_t)(slash - path) : strlen(path);
        if (length >= sizeof(name)) break;
        memcpy(name, path, length);
        name[length] = 0;
        int next = openat(current, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | (slash ? O_DIRECTORY : 0));
        if (current != root) close(current);
        if (next < 0 || !slash) return next;
        current = next;
        path = slash + 1;
    }
    if (current != root) close(current);
    return -1;
}

static uint64_t read_le(const unsigned char *bytes, unsigned size) {
    uint64_t value = 0;
    for (unsigned n = 0; n < size; n++) value |= (uint64_t)bytes[n] << (n * 8);
    return value;
}

struct bundle_file {
    srv_bundle_reader read_file;
    void *context;
    const char *name;
};

static int bundle_elf(const struct bundle_file *file) {
    unsigned char header[64];
    size_t end;
    if (!file->read_file(file->context, file->name, 0, header, sizeof(header), &end) ||
        memcmp(header, "\177ELF\002\001\001", 7) ||
        read_le(header + 16, 2) != 2 || read_le(header + 18, 2) != 62 ||
        read_le(header + 20, 4) != 1 || read_le(header + 52, 2) != 64 ||
        read_le(header + 54, 2) != 56) return 0;
    uint64_t offset = read_le(header + 32, 8), pc = read_le(header + 24, 8);
    uint64_t count = read_le(header + 56, 2);
    if (offset < sizeof(header) || offset > end || !count || count > 1024 ||
        count * 56 > end - offset) return 0;
    int entry_found = 0;
    for (uint64_t i = 0; i < count; i++) {
        unsigned char segment[56];
        size_t size;
        if (!file->read_file(file->context, file->name, offset + i * sizeof(segment),
                             segment, sizeof(segment), &size) || size != end) return 0;
        uint64_t type = read_le(segment, 4), file_offset = read_le(segment + 8, 8);
        uint64_t address = read_le(segment + 16, 8), bytes = read_le(segment + 32, 8);
        uint64_t memory = read_le(segment + 40, 8);
        if (type == 3 || (bytes && (file_offset > end || bytes > end - file_offset)) ||
            (type == 1 && bytes > memory)) return 0;
        if (type == 1 && (segment[4] & 1) && pc >= address && pc - address < memory) entry_found = 1;
    }
    return entry_found;
}

static void skip_space(const char **cursor) {
    while (**cursor && strchr(" \t\r\n", **cursor)) (*cursor)++;
}

static int token(const char **cursor, char expected) {
    skip_space(cursor);
    if (**cursor != expected) return 0;
    (*cursor)++;
    return 1;
}

static int hex_digit(unsigned char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* Format 1 accepts printable ASCII values, including their JSON escapes. */
static int json_string(const char **cursor, char *out, size_t capacity) {
    if (!token(cursor, '"')) return 0;
    size_t count = 0;
    while (**cursor && **cursor != '"') {
        unsigned value = (unsigned char)*(*cursor)++;
        if (value == '\\') {
            value = (unsigned char)**cursor;
            if (!value) return 0;
            (*cursor)++;
            if (value == 'u') {
                value = 0;
                for (unsigned i = 0; i < 4; i++) {
                    int digit = hex_digit((unsigned char)**cursor);
                    if (digit < 0) return 0;
                    (*cursor)++;
                    value = value * 16 + (unsigned)digit;
                }
            } else if (value != '"' && value != '\\' && value != '/') return 0;
        }
        if (value < 32 || value > 126 || count + 1 >= capacity) return 0;
        out[count++] = (char)value;
    }
    if (!count || **cursor != '"') return 0;
    (*cursor)++;
    out[count] = 0;
    return 1;
}

static int full_path(char *out, size_t capacity, const char *root, const char *path) {
    int n = snprintf(out, capacity, "%s/Contents/%s", root, path);
    return n >= 0 && (size_t)n < capacity;
}

static int document_types(const char **cursor, struct srv_bundle *bundle) {
    if (!token(cursor, '[')) return 0;
    if (token(cursor, ']')) return 1;
    unsigned count = 0;
    do {
        if (count == SRV_BUNDLE_DOCUMENT_TYPES) return 0;
        char *extension = bundle->documents[count];
        if (!json_string(cursor, extension, SRV_BUNDLE_EXTENSION)) return 0;
        for (const char *p = extension; *p; p++) if (!extension_char((unsigned char)*p)) return 0;
        for (unsigned i = 0; i < count; i++) if (!strcmp(extension, bundle->documents[i])) return 0;
        count++;
    } while (token(cursor, ','));
    return token(cursor, ']');
}

static int manifest(const char *root, srv_bundle_reader read_file, void *context,
                    struct srv_bundle *bundle) {
    const char *name = "manifest.json";
    char text[SRV_BUNDLE_MANIFEST_MAX + 1];
    size_t length, size;
    if (!read_file(context, name, 0, NULL, 0, &length) || !length || length >= sizeof(text) ||
        !read_file(context, name, 0, text, length, &size) || size != length ||
        memchr(text, 0, length)) return 0;
    text[length] = 0;
    const char *cursor = text;
    enum { FIELD_ICON = 7, FIELD_DOCUMENTS };
    static const char *const keys[] = {"format","id","name","version","entry","platform","sdk","icon","documents"};
    char entry[SRV_BUNDLE_PATH], icon[SRV_BUNDLE_PATH], platform[32];
    char *const values[] = {NULL,bundle->id,bundle->name,bundle->version,entry,platform,NULL,icon};
    const size_t capacities[] = {0,sizeof(bundle->id),sizeof(bundle->name),sizeof(bundle->version),
        sizeof(entry),sizeof(platform),0,sizeof(icon)};
    if (!token(&cursor, '{')) return 0;
    unsigned present = 0;
    do {
        char key[16];
        if (!json_string(&cursor, key, sizeof(key)) || !token(&cursor, ':')) return 0;
        unsigned field = 0;
        while (field < sizeof(keys) / sizeof(*keys) && strcmp(key, keys[field])) field++;
        if (field == sizeof(keys) / sizeof(*keys) || (present & (1u << field))) return 0;
        present |= 1u << field;
        if (field == FIELD_DOCUMENTS) {
            if (!document_types(&cursor, bundle)) return 0;
        } else if (values[field]) {
            if (!json_string(&cursor, values[field], capacities[field])) return 0;
        } else if (!token(&cursor, '1')) return 0;
    } while (token(&cursor, ','));
    if (!token(&cursor, '}')) return 0;
    skip_space(&cursor);
    struct bundle_file executable = {read_file, context, entry};
    int valid = !*cursor && (present & 0x7f) == 0x7f && srv_bundle_id_valid(bundle->id) &&
        !strncmp(entry, "bin/", 4) && srv_bundle_relative(entry) &&
        !strcmp(platform, "x86_64-srvros") &&
        full_path(bundle->executable, sizeof(bundle->executable), root, entry) &&
        bundle_elf(&executable);
    if (valid && (present & (1u << FIELD_ICON))) {
        valid = !strncmp(icon, "resources/", 10) &&
            srv_bundle_relative(icon) && full_path(bundle->icon, sizeof(bundle->icon), root, icon);
        if (valid) valid = read_file(context, icon, 0, NULL, 0, &size);
    }
    return valid;
}

int srv_bundle_validate(const char *root, srv_bundle_reader read_file, void *context,
                        struct srv_bundle *out) {
    if (!root || !out || !bundle_path_valid(root)) return 0;
    struct srv_bundle bundle = {0};
    if (!manifest(root, read_file, context, &bundle)) return 0;
    strcpy(bundle.root, root);
    *out = bundle;
    return 1;
}

struct directory_reader {
    int directory, fd;
    char name[SRV_BUNDLE_PATH];
};

static int read_bundle_file(void *context, const char *name, size_t offset, void *data,
                            size_t length, size_t *size) {
    struct directory_reader *reader = context;
    if (strcmp(reader->name, name)) {
        if (reader->fd >= 0) close(reader->fd);
        reader->fd = open_below(reader->directory, name);
        strcpy(reader->name, name);
    }
    struct stat st;
    int fd = reader->fd;
    if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 0 ||
        offset > (uint64_t)st.st_size || length > (uint64_t)st.st_size - offset) return 0;
    *size = (size_t)st.st_size;
    return !length || (lseek(fd, (off_t)offset, SEEK_SET) >= 0 && read_exact(fd, data, length));
}

enum srv_bundle_result srv_bundle_open(const char *root, struct srv_bundle *out) {
    if (!root || !out || !bundle_path_valid(root)) return SRV_BUNDLE_INVALID;
    int fd = open(root, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (fd < 0) return errno == ENOENT ? SRV_BUNDLE_MISSING : SRV_BUNDLE_IO;
    int contents = open_below(fd, "Contents");
    close(fd);
    if (contents < 0) return SRV_BUNDLE_INVALID;
    struct stat st;
    struct directory_reader reader = {.directory = contents, .fd = -1};
    int valid = !fstat(contents, &st) && S_ISDIR(st.st_mode) &&
        srv_bundle_validate(root, read_bundle_file, &reader, out);
    if (reader.fd >= 0) close(reader.fd);
    close(contents);
    return valid ? SRV_BUNDLE_OK : SRV_BUNDLE_INVALID;
}

enum srv_bundle_result srv_bundle_find(const char *id, struct srv_bundle *out) {
    if (!out || !srv_bundle_id_valid(id)) return SRV_BUNDLE_INVALID;
    DIR *dir = opendir(SRV_BUNDLE_SYSTEM_ROOT);
    if (!dir) return errno == ENOENT ? SRV_BUNDLE_MISSING : SRV_BUNDLE_IO;
    enum srv_bundle_result result = SRV_BUNDLE_MISSING;
    struct srv_bundle selected;
    unsigned count = 0;
    while (1) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            if (errno) result = SRV_BUNDLE_IO;
            break;
        }
        if (!srv_bundle_named(entry->d_name)) continue;
        if (++count > SRV_BUNDLE_LOOKUP_MAX) {
            result = SRV_BUNDLE_INVALID;
            break;
        }
        char path[SRV_BUNDLE_PATH];
        int n = snprintf(path, sizeof(path), "%s/%s", SRV_BUNDLE_SYSTEM_ROOT, entry->d_name);
        struct srv_bundle candidate;
        if (n < 0 || (size_t)n >= sizeof(path) || srv_bundle_open(path, &candidate) ||
            strcmp(candidate.id, id)) continue;
        if (result == SRV_BUNDLE_OK) {
            result = SRV_BUNDLE_DUPLICATE;
            break;
        }
        result = SRV_BUNDLE_OK;
        selected = candidate;
    }
    if (closedir(dir)) return SRV_BUNDLE_IO;
    if (result == SRV_BUNDLE_OK) *out = selected;
    return result;
}

const char *srv_bundle_error(enum srv_bundle_result result) {
    switch (result) {
    case SRV_BUNDLE_OK: return "valid bundle";
    case SRV_BUNDLE_MISSING: return "bundle not found";
    case SRV_BUNDLE_INVALID: return "invalid or incompatible bundle";
    case SRV_BUNDLE_IO: return "could not read bundle";
    case SRV_BUNDLE_DUPLICATE: return "multiple bundles use this ID";
    }
    return "unknown bundle error";
}
