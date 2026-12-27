#pragma once
#include <srvros/document_selection.h>

/* UTF-8 basenames. '*' spans zero or more characters, '?' spans one.
 * Retry only the last star to avoid recursive wildcard expansion. */
static inline const char *document_next_character(const char *p) {
    do ++p; while (((unsigned char)*p & 0xc0) == 0x80);
    return p;
}

static inline int document_match(const char *pattern, const char *name) {
    const char *star = NULL, *retry = NULL;
    while (*name) {
        if (*pattern == '*') {
            star = ++pattern;
            retry = name;
        } else if (*pattern == '?') {
            ++pattern;
            name = document_next_character(name);
        } else if (*pattern == *name) {
            ++pattern;
            ++name;
        } else if (star) {
            pattern = star;
            name = retry = document_next_character(retry);
        } else return 0;
    }
    while (*pattern == '*') ++pattern;
    return !*pattern;
}

static inline int document_visible(const struct srv_document_request *r, const char *name, int folder) {
    if (*name == '.') return 0;
    if (folder || !r->filters) return 1;
    const struct srv_document_filter *f = &r->filter[r->selected];
    for (unsigned i = 0; i < f->count; ++i)
        if (document_match(f->patterns[i], name)) return 1;
    return 0;
}
