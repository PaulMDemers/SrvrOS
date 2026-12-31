#include "document.h"
#ifdef __SRVROS__
#include <srvros/document_selection.h>
#endif
#include <errno.h>
#include <fcntl.h>
#include <glib/gstdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void io_error(GError **error, int code) {
    g_set_error_literal(error, G_FILE_ERROR, g_file_error_from_errno(code), g_strerror(code));
}

char *document_read(const char *path, TextFormat *format, GError **error) {
    return document_read_selected(path, format, error, (struct desk_file_identity){0});
}

char *document_read_selected(const char *path, TextFormat *format, GError **error, struct desk_file_identity identity) {
    int fd = g_open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC, 0);
    if (fd < 0) {
        io_error(error, errno);
        return NULL;
    }
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode)) {
        close(fd);
        g_set_error_literal(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "Choose a regular file.");
        return NULL;
    }
    if ((identity.device || identity.inode) &&
        (identity.device != st.st_dev || identity.inode != st.st_ino)) {
        close(fd);
        g_set_error_literal(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "The selected file changed. Select it again.");
        return NULL;
    }
    g_autoptr(GString) data = g_string_new(NULL);
    char block[8192];
    while (data->len <= DOCUMENT_LIMIT) {
        ssize_t n = read(fd, block, sizeof(block));
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) {
            io_error(error, errno);
            close(fd);
            return NULL;
        }
        if (!n) break;
        g_string_append_len(data, block, n);
    }
    close(fd);
    if (data->len > DOCUMENT_LIMIT || !g_utf8_validate(data->str, data->len, NULL)) {
        g_set_error_literal(error, G_FILE_ERROR, G_FILE_ERROR_INVAL,
                            "Choose a UTF-8 text file up to 1 MiB without NUL bytes.");
        return NULL;
    }
    format->bom = g_str_has_prefix(data->str, "\xef\xbb\xbf");
    if (format->bom) g_string_erase(data, 0, 3);
    /* Keep mixed line endings intact. Only normalize uniformly CRLF files. */
    format->crlf = FALSE;
    for (const char *c = data->str; *c; c++) {
        if (*c == '\r' && c[1] == '\n') {
            format->crlf = TRUE;
            c++;
        } else if (*c == '\r' || *c == '\n') {
            format->crlf = FALSE;
            break;
        }
    }
    if (format->crlf) {
        char *out = data->str;
        for (const char *c = data->str; *c; c++)
            if (*c != '\r') *out++ = *c;
        g_string_truncate(data, out - data->str);
    }
    return g_string_free(g_steal_pointer(&data), FALSE);
}

gboolean document_write(const char *path, const char *text, TextFormat format, GError **error) {
    return document_write_selected(path, text, format, NULL, error);
}

gboolean document_write_selected(const char *path, const char *text, TextFormat format,
                                 const struct srv_document_selection *selection, GError **error) {
    g_autoptr(GString) data = g_string_new(format.bom ? "\xef\xbb\xbf" : "");
    for (const char *c = text; *c; c++) {
        if (format.crlf && *c == '\n' && (c == text || c[-1] != '\r'))
            g_string_append_c(data, '\r');
        g_string_append_c(data, *c);
        if (data->len > DOCUMENT_LIMIT) {
            g_set_error_literal(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "File exceeds 1 MiB.");
            return FALSE;
        }
    }
    if (selection) {
#ifdef __SRVROS__
        if (!srv_document_publish(selection, path, data->str, data->len)) return TRUE;
#endif
        g_set_error_literal(error, G_FILE_ERROR, G_FILE_ERROR_FAILED,
                            "The destination changed or could not be saved. Select it again.");
        return FALSE;
    }
    /* Write a sibling temporary file and rename only after the write succeeds. */
    return g_file_set_contents_full(path, data->str, data->len,
                                    G_FILE_SET_CONTENTS_CONSISTENT, 0600, error);
}
