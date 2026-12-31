#pragma once
#include <srvros/document_rules.h>

/* The VFS may snapshot a whole file on open. Limit both the advertised
 * sizes admitted to a batch and the prefix actually read from each fd. */
#define CONTENT_SAMPLE 512u
#define CONTENT_FILES 64u
#define CONTENT_FILE_LIMIT (2u * 1024u * 1024u)
#define CONTENT_BATCH_LIMIT (8u * 1024u * 1024u)

static int content_tag(const char *s, const char *tag) {
    for (; *tag; ++tag, ++s)
        if (srv_document_lower(*s) != *tag) return 0;
    return !*s || *s == '>' || *s == '/' || *s == ' ' || *s == '\t' || *s == '\r' || *s == '\n';
}

/* A hint for presentation only. The caller appends a sentinel after the
 * sampled bytes. Do not infer a type from a partial binary signature. */
static const char *content_type(const unsigned char *bytes, size_t size, int complete) {
#define STARTS(literal) (size >= sizeof(literal)-1 && !memcmp(bytes, literal, sizeof(literal)-1))
    if (STARTS("\x89PNG\r\n\x1a\n")) return "image/png";
    if (STARTS("\xff\xd8\xff")) return "image/jpeg";
    if (STARTS("GIF87a") || STARTS("GIF89a")) return "image/gif";
    if (STARTS("II*\0") || STARTS("MM\0*")) return "image/tiff";
    if (STARTS("RIFF") && size >= 12) {
        if (!memcmp(bytes + 8, "WEBP", 4)) return "image/webp";
        if (!memcmp(bytes + 8, "WAVE", 4)) return "audio/wav";
    }
    if (STARTS("%PDF-")) return "application/pdf";
    if (STARTS("{\\rtf")) return "application/rtf";
    if (STARTS("PK\003\004") || STARTS("PK\005\006")) return "application/zip";
    if (STARTS("\x1f\x8b\x08")) return "application/gzip";
    if (STARTS("\xfd" "7zXZ\0")) return "application/x-xz";
    if (STARTS("7z\xbc\xaf\x27\x1c")) return "application/x-7z-compressed";
    if (size >= 263 && !memcmp(bytes + 257, "ustar", 5) && (bytes[262] == 0 || bytes[262] == ' '))
        return "application/x-tar";
    if (STARTS("fLaC")) return "audio/flac";
    if (STARTS("ID3") && size >= 10 && bytes[3] >= 2 && bytes[3] <= 4) return "audio/mpeg";
    if (size >= 12 && !memcmp(bytes + 4, "ftyp", 4)) {
        const unsigned char *brand = bytes + 8;
        if (!memcmp(brand, "avif", 4) || !memcmp(brand, "avis", 4)) return "image/avif";
        if (!memcmp(brand, "heic", 4) || !memcmp(brand, "heix", 4)) return "image/heic";
        if (!memcmp(brand, "M4A ", 4)) return "audio/mp4";
        if (!memcmp(brand, "mp41", 4) || !memcmp(brand, "mp42", 4)) return "video/mp4";
        if (!memcmp(brand, "qt  ", 4)) return "video/quicktime";
    }
    if (!size || memchr(bytes, 0, size)) return NULL;
    const char *s = (const char *)bytes;
    if (STARTS("\xef\xbb\xbf")) s += 3;
#undef STARTS
    int whitespace = 0;
    for (const char *p = s; *p;) {
        int c = srv_document_scalar(&p);
        if (c == ' ' || c == '\n' || c == '\t') ++whitespace;
        if (c < 0 || (c < 32 && c != '\t' && c != '\r' && c != '\n') ||
            (c >= 127 && c < 160)) return NULL;
    }
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') ++s;
    if (!*s) return NULL;
    if (content_tag(s, "<html") || content_tag(s, "<!doctype html")) return "text/html";
    if (content_tag(s, "<svg")) return "image/svg+xml";
    if (content_tag(s, "<?xml")) {
        const char *end = strstr(s, "?>");
        if (end) {
            s = end + 2;
            while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') ++s;
            if (content_tag(s, "<svg")) return "image/svg+xml";
        }
        return "application/xml";
    }
    /* Require word or line separators when the sample is only a prefix. */
    return complete || (size == CONTENT_SAMPLE && whitespace >= 2) ? "text/plain" : NULL;
}
