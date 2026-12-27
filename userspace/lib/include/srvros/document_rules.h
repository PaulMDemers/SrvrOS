#ifndef SRVROS_DOCUMENT_RULES_H
#define SRVROS_DOCUMENT_RULES_H
#include <string.h>

/* The SDK and the bridge must agree on which rules are representable.
 * A slash distinguishes MIME types from basename globs on the v2 wire.
 * This table is also the fallback when no content hint is available. */
static inline unsigned char srv_document_lower(unsigned char c) {
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

/* Pass a null basename to check support before choosing the native UI. */
static inline int srv_document_mime_match(const char *mime, const char *name) {
    static const struct { const char *type, *extensions; } types[] = {
        {"text/plain", "txt text log ini conf cfg"},
        {"text/markdown", "md markdown mdown"}, {"text/csv", "csv"},
        {"text/tab-separated-values", "tsv"}, {"text/html", "html htm"},
        {"text/css", "css"}, {"text/javascript", "js mjs cjs"},
        {"text/xml", "xml"}, {"text/x-python", "py pyw"},
        {"text/x-c", "c h"}, {"text/x-c++", "cpp cxx cc hpp hxx"},
        {"application/json", "json"}, {"application/xml", "xml"},
        {"application/javascript", "js mjs cjs"}, {"application/pdf", "pdf"},
        {"application/rtf", "rtf"}, {"application/zip", "zip"},
        {"application/gzip", "gz tgz"}, {"application/x-tar", "tar"},
        {"application/x-xz", "xz txz"}, {"application/x-7z-compressed", "7z"},
        {"application/msword", "doc"}, {"application/ogg", "ogg ogx"},
        {"image/png", "png"}, {"image/jpeg", "jpg jpeg jpe jfif"},
        {"image/gif", "gif"}, {"image/webp", "webp"}, {"image/bmp", "bmp"},
        {"image/tiff", "tif tiff"}, {"image/svg+xml", "svg svgz"},
        {"image/avif", "avif"}, {"image/heic", "heic"}, {"image/x-icon", "ico"},
        {"audio/mpeg", "mp3 mp2"}, {"audio/ogg", "ogg oga opus"},
        {"audio/wav", "wav"}, {"audio/x-wav", "wav"}, {"audio/flac", "flac"},
        {"audio/mp4", "m4a"}, {"video/mp4", "mp4 m4v"}, {"video/webm", "webm"},
        {"video/ogg", "ogv"}, {"video/x-matroska", "mkv"}, {"video/quicktime", "mov"},
        {"font/ttf", "ttf"}, {"font/otf", "otf"}, {"font/woff", "woff"}, {"font/woff2", "woff2"}
    };
    if (!strcmp(mime, "*/*") || !strcmp(mime, "application/octet-stream")) return 1;
    const char *slash = strchr(mime, '/');
    if (!slash) return 0;
    size_t family = !strcmp(slash, "/*") ? (size_t)(slash - mime + 1) : 0;
    const char *dot = name ? strrchr(name, '.') : NULL;
    if (name && (!dot || !dot[1])) return 0;
    for (size_t i = 0; i < sizeof(types)/sizeof(types[0]); ++i) {
        if (family ? strncmp(mime, types[i].type, family) : strcmp(mime, types[i].type)) continue;
        if (!name) return 1;
        for (const char *p = types[i].extensions; *p;) {
            const char *ext = dot + 1;
            while (*p && *p != ' ' && *p == srv_document_lower(*ext)) { ++p; ++ext; }
            if (!*ext && (!*p || *p == ' ')) return 1;
            while (*p && *p != ' ') ++p;
            if (*p) ++p;
        }
    }
    return 0;
}

/* Read one Unicode scalar. Reject overlong encodings, lone continuation
 * bytes, truncated sequences and surrogate code points. */
static inline int srv_document_scalar(const char **cursor) {
    const unsigned char *s = (const unsigned char *)*cursor;
    unsigned c = *s++;
    if (!c) return -1;
    if (c >= 128) {
        if (c < 0xc2 || c > 0xf4) return -1;
        int n = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
        unsigned minimum = n == 1 ? 128 : n == 2 ? 2048 : 65536;
        c &= 0x7f >> (n + 1);
        while (n--) {
            if ((*s & 0xc0) != 0x80) return -1;
            c = (c << 6) | (*s++ & 63);
        }
        if (c < minimum || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff)) return -1;
    }
    *cursor = (const char *)s;
    return (int)c;
}

static inline int srv_document_literal(const char **p) {
    if (**p == '\\') ++*p;
    int c = srv_document_scalar(p);
    return c < 32 || c == 127 || c == '/' ? -1 : c;
}

/* Consume one non-star glob token. Return -1 for invalid syntax. Validation
 * and matching share this parser so malformed rules never broaden a filter. */
static inline int srv_document_token(const char **cursor, int value) {
    const char *p = *cursor;
    if (*p == '?') { ++*cursor; return 1; }
    if (*p != '[') {
        int c = srv_document_literal(cursor);
        return c < 0 ? -1 : c == value;
    }
    ++p;
    int invert = *p == '!' || *p == '^';
    if (invert) ++p;
    int hit = 0;
    do {
        /* Named POSIX classes and collating symbols need toolkit handling. */
        if (*p == '[' && (p[1] == ':' || p[1] == '.' || p[1] == '=')) return -1;
        int low = srv_document_literal(&p), high = low;
        if (low < 0) return -1;
        if (*p == '-' && p[1] != ']') {
            ++p;
            high = srv_document_literal(&p);
            if (high < low) return -1;
        }
        if (value >= low && value <= high) hit = 1;
    } while (*p != ']');
    *cursor = p + 1;
    return hit != invert;
}

static inline int srv_document_glob_valid(const char *pattern) {
    if (!pattern || !*pattern) return 0;
    while (*pattern) {
        if (*pattern == '*') ++pattern;
        else if (srv_document_token(&pattern, 0) < 0) return 0;
    }
    return 1;
}
#endif
