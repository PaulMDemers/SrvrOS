#ifndef SRVROS_DOCUMENT_SELECTION_H
#define SRVROS_DOCUMENT_SELECTION_H
#include <srvros/document_dialog.h>
#include <srvros/document_identity.h>
#include <srvros/document_rules.h>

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

/* V3 appends one stat snapshot per path. An absent Save As destination
 * is create-only. In all other cases a complete identity is required. */
#define SRV_DOCUMENT_BOUND 3
#define SRV_DOCUMENT_SELECTION_KEY "srvros-document-selection-v3"
struct srv_document_snapshot {
    struct desk_file_identity identity;
    uint64_t size, modified;
};
struct srv_document_selection {
    struct srv_document_result result;
    struct srv_document_snapshot snapshots[SRV_DOCUMENT_FILES];
};

static inline int srv_document_snapshot_valid(const struct srv_document_snapshot *s, unsigned mode) {
    return desk_identity_valid(s->identity) &&
        (s->identity.device || (mode == SRV_DOCUMENT_SAVE_AS && !s->size && !s->modified));
}

static inline int srv_document_matches(const struct srv_document_selection *s, unsigned mode,
                                       unsigned index, const char *path) {
    return s && path && s->result.version == SRV_DOCUMENT_BOUND && s->result.mode == mode &&
        s->result.count <= (mode == SRV_DOCUMENT_OPEN_MANY ? SRV_DOCUMENT_FILES : 1) &&
        index < s->result.count && !s->result.paths[index][SRV_DOCUMENT_PATH-1] &&
        !strcmp(s->result.paths[index], path) && srv_document_snapshot_valid(&s->snapshots[index], mode);
}

#ifdef __cplusplus
extern "C"
#endif
int srv_document_publish(const struct srv_document_selection *selection, const char *path,
                         const void *data, size_t length);

static inline int srv_document_pattern(struct srv_document_filter *group, const char *pattern) {
    if (!group || group->count >= SRV_DOCUMENT_PATTERNS || !pattern ||
        strlen(pattern) >= sizeof(group->patterns[0]) || !srv_document_glob_valid(pattern)) return -1;
    strcpy(group->patterns[group->count++], pattern);
    return 0;
}

/* MIME and glob rules in one group are alternatives. */
static inline int srv_document_mime(struct srv_document_filter *group, const char *type) {
    if (!group || group->count >= SRV_DOCUMENT_PATTERNS || !type ||
        strlen(type) >= sizeof(group->patterns[0])) return -1;
    char canonical[sizeof(group->patterns[0])];
    size_t length = strlen(type);
    for (size_t i = 0; i < length; ++i) canonical[i] = (char)srv_document_lower(type[i]);
    canonical[length] = 0;
    if (!srv_document_mime_match(canonical, NULL)) return -1;
    strcpy(group->patterns[group->count++], canonical);
    return 0;
}

static inline int srv_document_request_valid(const struct srv_document_request *r) {
    if (!r || (r->version != 2 && r->version != SRV_DOCUMENT_BOUND) || !r->mode || r->mode > SRV_DOCUMENT_OPEN_MANY ||
        r->path[SRV_DOCUMENT_PATH-1] || (r->mode == SRV_DOCUMENT_FOLDER && r->filters) ||
        r->filters > SRV_DOCUMENT_FILTERS || r->selected >= (r->filters ? r->filters : 1)) return 0;
    for (unsigned i = 0; i < r->filters; ++i) {
        const struct srv_document_filter *f = &r->filter[i];
        if (!f->count || f->count > SRV_DOCUMENT_PATTERNS || !f->label[0] ||
            f->label[sizeof(f->label)-1]) return 0;
        for (unsigned j = 0; j < f->count; ++j) {
            const char *p = f->patterns[j];
            if (p[sizeof(f->patterns[j])-1]) return 0;
            if (strchr(p, '/') ? !srv_document_mime_match(p, NULL) : !srv_document_glob_valid(p)) return 0;
        }
    }
    return 1;
}

/* Synchronous UI-thread exchange. A failed or canceled request never
 * modifies the caller's selection. Read one extra byte to reject excess. */
static inline int srv_document_exchange(const struct srv_document_request *r,
                                        struct srv_document_selection *out) {
    const char *value = getenv(SRV_DOCUMENT_DIALOG_ENV);
    if (!value || !*value || !out || !srv_document_request_valid(r)) return -1;
    char *end;
    long fd = strtol(value, &end, 10);
    if (*end || fd < 3 || fd > 65535) return -1;
    struct srv_document_selection reply;
    size_t size = r->version == 2 ? sizeof(reply.result) : sizeof(reply);
    unsigned char bytes[sizeof(reply) + 1];
    ssize_t n;
    do n = write((int)fd, r, sizeof(*r)); while (n < 0 && errno == EINTR);
    if (n != sizeof(*r)) return -1;
    do n = read((int)fd, bytes, sizeof(bytes)); while (n < 0 && errno == EINTR);
    if (n != (ssize_t)size) return -1;
    memset(&reply, 0, sizeof(reply));
    memcpy(&reply, bytes, size);
    const struct srv_document_result *result = &reply.result;
    if (result->version != r->version || result->mode != r->mode ||
        result->count > (r->mode == SRV_DOCUMENT_OPEN_MANY ? SRV_DOCUMENT_FILES : 1) ||
        result->selected >= (r->filters ? r->filters : 1)) return -1;
    if (!result->count) return 0;
    for (unsigned i = 0; i < result->count; ++i) {
        const char *path = result->paths[i];
        if (r->version == SRV_DOCUMENT_BOUND &&
            !srv_document_snapshot_valid(&reply.snapshots[i], r->mode)) return -1;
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
            if (!strcmp(path, result->paths[j])) return -1;
    }
    *out = reply;
    return result->count;
}

static inline int srv_document_select(const struct srv_document_request *r,
                                      struct srv_document_result *out) {
    if (!r || r->version != 2 || !out) return -1;
    struct srv_document_selection selection;
    int count = srv_document_exchange(r, &selection);
    if (count > 0) *out = selection.result;
    return count;
}

static inline int srv_document_select_bound(const struct srv_document_request *r,
                                            struct srv_document_selection *out) {
    if (!r || r->version != SRV_DOCUMENT_BOUND) return -1;
    return srv_document_exchange(r, out);
}
#endif
