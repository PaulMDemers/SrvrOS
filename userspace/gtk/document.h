#pragma once

#include <glib.h>
#include "../../shared/include/srvros/document_identity.h"

#define DOCUMENT_LIMIT (1024 * 1024)

typedef struct {
    gboolean bom;
    gboolean crlf;
} TextFormat;

/* Only change the caller's format after a successful read. */
char *document_read_selected(const char *path, TextFormat *format, GError **error, struct desk_file_identity identity);
char *document_read(const char *path, TextFormat *format, GError **error);
struct srv_document_selection;
gboolean document_write_selected(const char *path, const char *text, TextFormat format,
                                 const struct srv_document_selection *selection, GError **error);
gboolean document_write(const char *path, const char *text, TextFormat format, GError **error);
