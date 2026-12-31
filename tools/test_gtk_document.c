/* Run in the GTK smoke test's disposable working directory. */
#include "document.h"
#include <sys/stat.h>
#include <unistd.h>

static void round_trip(const char *disk, const char *editor, gboolean bom, gboolean crlf) {
    TextFormat format = {0};
    g_assert_true(g_file_set_contents("note", disk, -1, NULL));
    struct stat st;g_assert_cmpint(stat("note", &st), ==, 0);
    struct desk_file_identity identity = {st.st_dev + 1, st.st_ino};
    g_assert_null(document_read_selected("note", &format, NULL, identity, NULL));
    identity.device = st.st_dev;
    g_autofree char *text = document_read_selected("note", &format, NULL, identity, NULL);
    g_assert_cmpstr(text, ==, editor);
    g_assert_cmpint(format.bom, ==, bom);
    g_assert_cmpint(format.crlf, ==, crlf);
    g_assert_true(document_write("note", text, format, NULL));
    g_autofree char *saved = NULL;
    g_assert_true(g_file_get_contents("note", &saved, NULL, NULL));
    g_assert_cmpstr(saved, ==, disk);
}

static void rejected(const char *path) {
    TextFormat format = {TRUE, TRUE};
    g_autoptr(GError) error = NULL;
    g_assert_null(document_read(path, &format, &error));
    g_assert_nonnull(error);
    g_assert_true(format.bom && format.crlf);
}

int main(void) {
    char dir[] = "documents-XXXXXX";
    g_assert_nonnull(g_mkdtemp(dir));
    g_assert_cmpint(chdir(dir), ==, 0);
    rejected("nonexistent");
    rejected(".");
    g_assert_cmpint(mkfifo("pipe", 0600), ==, 0);
    rejected("pipe");
    round_trip("a\r\r\n", "a\r\r\n", FALSE, FALSE);
    round_trip("", "", FALSE, FALSE);
    round_trip("é\n文", "é\n文", FALSE, FALSE);
    round_trip("\xef\xbb\xbf" "a\r\nb\r\n", "a\nb\n", TRUE, TRUE);
    round_trip("a\r\nb\n", "a\r\nb\n", FALSE, FALSE);
    g_assert_true(g_file_set_contents("note", "a\0b", 3, NULL));
    rejected("note");
    g_assert_true(g_file_set_contents("note", "\xff", 1, NULL));
    rejected("note");

    g_autofree char *large = g_strnfill(DOCUMENT_LIMIT + 1, 'x');
    g_assert_true(g_file_set_contents("note", large, -1, NULL));
    rejected("note");
    g_assert_true(document_write("note", "old", (TextFormat){0}, NULL));
    g_autoptr(GError) error = NULL;
    g_assert_false(document_write("note", large, (TextFormat){0}, &error));
    g_assert_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL);
    large[DOCUMENT_LIMIT] = 0;
    g_assert_false(document_write("note", large, (TextFormat){.bom = TRUE}, NULL));
    TextFormat format;
    g_autofree char *original = document_read("note", &format, NULL);
    g_assert_cmpstr(original, ==, "old");
    round_trip(large, large, FALSE, FALSE);
    g_assert_cmpint(unlink("note"), ==, 0);
    g_assert_cmpint(unlink("pipe"), ==, 0);
    g_assert_cmpint(chdir(".."), ==, 0);
    g_assert_cmpint(rmdir(dir), ==, 0);
    return 0;
}
