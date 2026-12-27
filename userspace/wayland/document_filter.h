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

static inline int document_visible(const struct srv_document_request *r, const char *name, int folder) {
    if (*name == '.') return 0;
    if (folder || !r->filters) return 1;
    const struct srv_document_filter *f = &r->filter[r->selected];
    for (unsigned i = 0; i < f->count; ++i) {
        const char *rule = f->patterns[i];
        if (strchr(rule, '/') ? srv_document_mime_match(rule, name) : document_match(rule, name)) return 1;
    }
    return 0;
}
