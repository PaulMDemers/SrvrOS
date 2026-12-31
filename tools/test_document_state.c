/* Drive the same saved-document state used by the GTK and Qt editors. */
#include <srvros/document_state.h>
#include <srvros/document_commit.h>
#include <srvros/sys.h>
#include <assert.h>
#include <stdio.h>
#include <unistd.h>

static unsigned attempts;
static int fail, bad_receipt;
static struct srv_document_snapshot expected, committed;
static const char *previous, *replacement, *destination;

long srv_file_change(const struct srv_file_change *q) {
    const struct srv_document_commit *request = (const struct srv_document_commit *)q;
    assert(q->struct_size == sizeof(*request) && q->operation == SRV_FILE_PUBLISH);
    assert(!strcmp(q->path, destination) && q->length == strlen(replacement));
    if (q->length) assert(!memcmp(replacement, q->data, q->length));
    assert(q->expected_device == expected.identity.device && q->expected_inode == expected.identity.inode);
    assert(q->expected_size == expected.size && q->expected_mtime == expected.modified);
    if (previous && *previous) {
        assert(request->original && strlen(previous) == q->expected_size);
        assert(!memcmp(request->original, previous, q->expected_size));
    } else assert(!request->original);
    ++attempts;
    if (fail) return SRV_FILE_CHANGED;
    if (!bad_receipt) *request->receipt = committed;
    return 0;
}

int main(void) {
    const char source[] = "\xef\xbb\xbf" "original\r\n";
    FILE *f = tmpfile();
    assert(f && fwrite(source, 1, sizeof(source)-1, f) == sizeof(source)-1 && !fflush(f));
    struct srv_document_state state = {0};
    struct srv_document_snapshot opened;
    int fd = fileno(f);
    assert(!srv_document_begin_read(fd, (struct desk_file_identity){0}, &opened));
    struct desk_file_identity wrong = opened.identity;
    ++wrong.device;
    struct srv_document_snapshot rejected;
    assert(srv_document_begin_read(fd, wrong, &rejected));
    assert(!srv_document_finish_read(&state, "/fat/a", fd, &opened, source, sizeof(source)-1));
    assert(srv_document_finish_read(&state, "/fat/b", fd, &opened, source, 1));
    fclose(f);

    destination = "/fat/a";
    expected = opened;
    previous = source;
    char data[] = "next\r\n";
    replacement = "next\r\n";
    committed = (struct srv_document_snapshot){{9, 22}, sizeof(data)-1, 51};
    assert(srv_document_save(&state, "/fat/b", NULL, data, sizeof(data)-1) && !attempts);
    fail = 1;
    assert(srv_document_save(&state, destination, NULL, data, sizeof(data)-1) && attempts == 1);
    fail = 0;
    bad_receipt = 1;
    assert(srv_document_save(&state, destination, NULL, data, sizeof(data)-1) && attempts == 2);
    bad_receipt = 0;
    assert(!srv_document_save(&state, destination, NULL, data, sizeof(data)-1));
    data[0] = 'X';
    expected = committed;
    previous = replacement;
    replacement = "";
    committed = (struct srv_document_snapshot){{9, 22}, 0, 52};
    assert(!srv_document_save(&state, destination, NULL, NULL, 0));
    expected = committed;
    previous = replacement;
    replacement = "abc";
    committed = (struct srv_document_snapshot){{9, 22}, 3, 53};
    assert(!srv_document_save(&state, destination, NULL, "abc", 3));

    struct srv_document_selection as = {.result = {SRV_DOCUMENT_BOUND, SRV_DOCUMENT_SAVE_AS, 1, 0, {"/fat/b"}}};
    destination = "/fat/b";
    previous = NULL;
    expected = as.snapshots[0];
    committed = (struct srv_document_snapshot){{10, 22}, 3, 70};
    fail = 1;
    assert(srv_document_save(&state, destination, &as, "abc", 3));
    assert(!strcmp(state.path, "/fat/a") && state.saved.identity.device == 9);
    fail = 0;
    assert(!srv_document_save(&state, destination, &as, "abc", 3));
    expected = committed;
    previous = "abc";
    replacement = "last";
    committed = (struct srv_document_snapshot){{10, 22}, 4, 71};
    assert(!srv_document_save(&state, destination, NULL, "last", 4));
    srv_document_reset(&state);
    assert(!state.original && !state.path[0] && !state.saved.identity.inode);
    assert(srv_document_save(&state, destination, NULL, "last", 4));
    puts("document-state: PASS raw bytes, failed saves, repeated saves, empty files, Save As and New");
}
