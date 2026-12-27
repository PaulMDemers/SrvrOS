#pragma once

#include <glib.h>

#define DOCUMENT_LIMIT (1024 * 1024)

typedef struct {
    gboolean bom;
    gboolean crlf;
} TextFormat;

/* Only change the caller's format after a successful read. */
char *document_read(const char *path, TextFormat *format, GError **error);
gboolean document_write(const char *path, const char *text, TextFormat format, GError **error);
