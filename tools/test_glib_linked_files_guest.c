#include <gio/gio.h>
#include <stdio.h>
#include <string.h>

static const char text[] = "SrvrOS \xe2\x9c\x93\n";

typedef struct {
    GFile *file;
    GError *error;
    gboolean complete;
    gboolean matched;
} Document;

static void loaded(GObject *source, GAsyncResult *result, gpointer data) {
    Document *doc = data;
    char *contents = NULL;
    gsize length = 0;
    if (g_file_load_contents_finish(G_FILE(source), result, &contents, &length, NULL, &doc->error)) {
        doc->matched = length == sizeof(text) - 1 && memcmp(contents, text, length) == 0;
        g_free(contents);
    }
    doc->complete = TRUE;
}

static void open_document(GSimpleAction *action, GVariant *parameter, gpointer data) {
    (void)parameter;
    Document *doc = data;
    g_simple_action_set_enabled(action, FALSE);
    g_file_load_contents_async(doc->file, NULL, loaded, doc);
}

/* The harness supplies a fresh exFAT volume. Exclusive creation also
 * checks that the previous run removed its document. */
int main(void) {
    static const char draft[] = "Longer document before editing\n";
    g_autoptr(GFile) file = g_file_new_for_path("/fat/gio-document.txt");
    Document doc = {.file = file};
    const char *phase = "create";
    g_autoptr(GFileOutputStream) output = g_file_create(file, G_FILE_CREATE_NONE, NULL, &doc.error);
    g_autoptr(GSimpleAction) action = g_simple_action_new("open", NULL);
    g_autoptr(GCancellable) cancel = g_cancellable_new();
    g_autoptr(GFileInputStream) stream = NULL;
    if (!output ||
        !g_output_stream_write_all(G_OUTPUT_STREAM(output), draft, sizeof(draft) - 1,
                                   NULL, NULL, &doc.error) ||
        !g_output_stream_close(G_OUTPUT_STREAM(output), NULL, &doc.error))
        goto failure;
    phase = "replace";
    if (!g_file_replace_contents(file, text, sizeof(text) - 1, NULL, FALSE,
                                 G_FILE_CREATE_NONE, NULL, NULL, &doc.error))
        goto failure;

    phase = "dispatch";
    g_signal_connect(action, "activate", G_CALLBACK(open_document), &doc);
    g_action_activate(G_ACTION(action), NULL);
    if (g_action_get_enabled(G_ACTION(action)) || doc.complete)
        goto failure;
    phase = "async read";
    while (!doc.complete)
        g_main_context_iteration(NULL, TRUE);
    if (!doc.matched)
        goto failure;

    phase = "cancel";
    g_cancellable_cancel(cancel);
    stream = g_file_read(file, cancel, &doc.error);
    if (stream || !g_error_matches(doc.error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
        goto failure;
    g_clear_error(&doc.error);
    phase = "delete";
    if (!g_file_delete(file, NULL, &doc.error))
        goto failure;
    puts("gio-files: ok");
    return 0;

failure:
    fprintf(stderr, "gio-files: %s failed: %s\n", phase,
            doc.error ? doc.error->message : "unexpected result");
    g_clear_error(&doc.error);
    return 1;
}
