#ifndef SRVROS_DOCUMENT_SELECTION_H
#define SRVROS_DOCUMENT_SELECTION_H
#include <srvros/document_dialog.h>

/* Version 2 keeps one request and one reply per modal, each within a
 * single SrvrOS sequenced packet. The original v1 API remains available. */
#define SRV_DOCUMENT_FOLDER 3
#define SRV_DOCUMENT_OPEN_MANY 4
#define SRV_DOCUMENT_FILES 16
#define SRV_DOCUMENT_FILTERS 8
#define SRV_DOCUMENT_PATTERNS 6
struct srv_document_filter {
    char label[56];
    unsigned char count;
    char patterns[SRV_DOCUMENT_PATTERNS][64];
};
struct srv_document_request {
    unsigned char version, mode, filters, selected;
    char path[SRV_DOCUMENT_PATH];
    struct srv_document_filter filter[SRV_DOCUMENT_FILTERS];
};
struct srv_document_result {
    unsigned char version, mode, count, selected;
    char paths[SRV_DOCUMENT_FILES][SRV_DOCUMENT_PATH];
};

static inline int srv_document_pattern(struct srv_document_filter *group, const char *pattern) {
    if (!pattern || !*pattern || group->count >= SRV_DOCUMENT_PATTERNS ||
        strlen(pattern) >= sizeof(group->patterns[0])) return -1;
    for (const unsigned char *s = (const unsigned char *)pattern; *s; ++s)
        if (*s < 32 || *s == 127 || *s == '/' || *s == '[' || *s == ']' || *s == '\\') return -1;
    strcpy(group->patterns[group->count++], pattern);
    return 0;
}

static inline int srv_document_request_valid(const struct srv_document_request *r) {
    if (!r || r->version != 2 || !r->mode || r->mode > SRV_DOCUMENT_OPEN_MANY ||
        r->path[SRV_DOCUMENT_PATH-1] || (r->mode == SRV_DOCUMENT_FOLDER && r->filters) ||
        r->filters > SRV_DOCUMENT_FILTERS || r->selected >= (r->filters ? r->filters : 1)) return 0;
    for (unsigned i = 0; i < r->filters; ++i) {
        const struct srv_document_filter *f = &r->filter[i];
        if (!f->count || f->count > SRV_DOCUMENT_PATTERNS || !f->label[0] ||
            f->label[sizeof(f->label)-1]) return 0;
        for (unsigned j = 0; j < f->count; ++j) {
            const char *p = f->patterns[j];
            if (!*p || p[sizeof(f->patterns[j])-1]) return 0;
        }
    }
    return 1;
}

/* Initialize a zeroed request with version 2 and the desired mode.
 * The count is positive on success, zero on cancel, negative on error.
 * Only success replaces the caller's result. */
static inline int srv_document_select(const struct srv_document_request *r,
                                      struct srv_document_result *out) {
    const char *value = getenv(SRV_DOCUMENT_DIALOG_ENV);
    if (!value || !*value || !out || !srv_document_request_valid(r)) return -1;
    char *end;
    long fd = strtol(value, &end, 10);
    if (*end || fd < 3 || fd > 65535) return -1;
    struct srv_document_result result;
    ssize_t n;
    do n = write((int)fd, r, sizeof(*r)); while (n < 0 && errno == EINTR);
    if (n != sizeof(*r)) return -1;
    do n = read((int)fd, &result, sizeof(result)); while (n < 0 && errno == EINTR);
    if (n != sizeof(result) || result.version != 2 || result.mode != r->mode ||
        result.count > (r->mode == SRV_DOCUMENT_OPEN_MANY ? SRV_DOCUMENT_FILES : 1) ||
        result.selected >= (r->filters ? r->filters : 1)) return -1;
    if (!result.count) return 0;
    for (unsigned i = 0; i < result.count; ++i) {
        const char *path = result.paths[i];
        if (path[SRV_DOCUMENT_PATH-1]) return -1;
        if (r->mode == SRV_DOCUMENT_FOLDER && !strcmp(path, "/fat")) continue;
        if (strncmp(path, "/fat/", 5)) return -1;
        const char *part = path + 5;
        for (;;) {
            const char *slash = strchr(part, '/');
            size_t len = slash ? (size_t)(slash - part) : strlen(part);
            if (!len || (len == 1 && *part == '.') || (len == 2 && !strncmp(part, "..", 2))) return -1;
            if (!slash) break;
            part = slash + 1;
        }
        for (unsigned j = 0; j < i; ++j)
            if (!strcmp(path, result.paths[j])) return -1;
    }
    *out = result;
    return result.count;
}
#endif
