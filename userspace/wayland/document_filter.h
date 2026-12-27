#pragma once
#include <srvros/document_selection.h>

/* Advance by Unicode scalars. Retry only the last star, without recursion. */
static inline int document_match(const char *pattern, const char *name) {
    const char *star = NULL, *retry = NULL;
    while (*name) {
        if (*pattern == '*') {
            star = ++pattern;
            retry = name;
            continue;
        }
        const char *next = name;
        int c = srv_document_scalar(&next);
        if (c < 0) return 0;
        int match = *pattern ? srv_document_token(&pattern, c) : 0;
        if (match < 0) return 0;
        if (match) name = next;
        else if (star) {
            if (srv_document_scalar(&retry) < 0) return 0;
            name = retry;
            pattern = star;
        } else return 0;
    }
    while (*pattern == '*') ++pattern;
    return !*pattern;
}

static inline int document_all_types(const char *rule) {
    return !strcmp(rule, "*/*") || !strcmp(rule, "application/octet-stream");
}

static inline int document_needs_content(const struct srv_document_request *r) {
    if (!r->filters) return 0;
    const struct srv_document_filter *f = &r->filter[r->selected];
    int needed = 0;
    for (unsigned i = 0; i < f->count; ++i) {
        const char *rule = f->patterns[i];
        if (!strcmp(rule, "*") || document_all_types(rule)) return 0;
        if (strchr(rule, '/')) needed = 1;
    }
    return needed;
}

static inline int document_type_matches(const char *rule, const char *name, const char *hint) {
    if (document_all_types(rule)) return 1;
    if (!hint || !*hint) return srv_document_mime_match(rule, name);
    /* Printable bytes cannot distinguish Markdown, source and structured
     * text. Preserve more specific text extensions in that case. */
    if (!strcmp(hint, "text/plain") && (srv_document_mime_match("text/*", name) ||
        srv_document_mime_match("application/json", name))) return srv_document_mime_match(rule, name);
    if (!strcmp(hint, "application/xml") && (!strcmp(rule, "text/xml") || !strcmp(rule, "text/*"))) return 1;
    if (!strcmp(hint, "audio/wav") && !strcmp(rule, "audio/x-wav")) return 1;
    const char *slash = strchr(rule, '/');
    if (slash && !strcmp(slash, "/*")) return !strncmp(rule, hint, (size_t)(slash - rule + 1));
    return !strcmp(rule, hint);
}

static inline int document_visible(const struct srv_document_request *r, const char *name,
                                   int folder, const char *hint) {
    if (*name == '.') return 0;
    if (folder || !r->filters) return 1;
    const struct srv_document_filter *f = &r->filter[r->selected];
    for (unsigned i = 0; i < f->count; ++i) {
        const char *rule = f->patterns[i];
        if (strchr(rule, '/') ? document_type_matches(rule, name, hint) : document_match(rule, name)) return 1;
    }
    return 0;
}
