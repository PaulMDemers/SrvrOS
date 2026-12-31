#include <assert.h>
#include <stdio.h>
#include <sys/socket.h>
#include "../userspace/wayland/document_filter.h"
#include "../userspace/wayland/document_drop.h"
#include <srvros/io_limits.h>
#include <srvros/sys.h>

static struct srv_file_change published;
static int publish_status, publishes;

long srv_file_change(const struct srv_file_change *change) {
    assert(change->abi_version == SRV_ABI_VERSION && change->struct_size == sizeof(*change));
    assert(change->operation == SRV_FILE_PUBLISH && !change->destination);
    published = *change;
    publishes++;
    return publish_status;
}

static int checked_exchange(int pair[2], const struct srv_document_selection *reply, size_t size,
                            struct srv_document_selection *out) {
    struct srv_document_request request = {.version = SRV_DOCUMENT_BOUND, .mode = reply->result.mode};
    assert(write(pair[1], reply, size) == (ssize_t)size);
    int count = srv_document_select_bound(&request, out);
    struct srv_document_request received;
    assert(read(pair[1], &received, sizeof(received)) == sizeof(received));
    assert(!memcmp(&received, &request, sizeof(request)));
    return count;
}

static void bound(int pair[2]) {
    struct srv_document_selection reply = {
        .result = {SRV_DOCUMENT_BOUND, SRV_DOCUMENT_OPEN_MANY, 2, 0, {"/fat/a", "/fat/b"}},
        .snapshots = {{{UINT64_MAX, 42}, 18, 67}, {{2, 42}, 19, 68}}
    }, out;
    assert(sizeof(reply) <= SRV_PIPE_BUF);
    assert(checked_exchange(pair, &reply, sizeof(reply), &out) == 2);
    assert(out.snapshots[0].identity.device == UINT64_MAX && out.snapshots[1].identity.device == 2);
    assert(srv_document_matches(&out, SRV_DOCUMENT_OPEN_MANY, 1, "/fat/b"));
    assert(!srv_document_matches(&out, SRV_DOCUMENT_OPEN_MANY, 1, "/fat/a"));
    reply.snapshots[1].identity.device = 0;
    assert(checked_exchange(pair, &reply, sizeof(reply), &out) < 0);
    reply.snapshots[1] = (struct srv_document_snapshot){0};
    assert(checked_exchange(pair, &reply, sizeof(reply), &out) < 0);
    reply.result.count = 0;
    assert(!checked_exchange(pair, &reply, sizeof(reply), &out));
    assert(out.result.count == 2 && out.snapshots[1].identity.device == 2);
    reply.result.count = 1;
    reply.result.mode = SRV_DOCUMENT_OPEN;
    assert(checked_exchange(pair, &reply, sizeof(reply.result), &out) < 0);
    reply.result.version = 2;
    assert(checked_exchange(pair, &reply, sizeof(reply), &out) < 0);
    reply.result.version = SRV_DOCUMENT_BOUND;
    assert(checked_exchange(pair, &reply, sizeof(reply), &out) == 1);
    assert(srv_document_publish(&out, "/fat/a", "x", 1) == SRV_FILE_INVALID && !publishes);

    reply.result.mode = SRV_DOCUMENT_SAVE_AS;
    assert(checked_exchange(pair, &reply, sizeof(reply), &out) == 1);
    assert(srv_document_publish(&out, "/fat/b", "x", 1) == SRV_FILE_INVALID && !publishes);
    publish_status = SRV_FILE_CHANGED;
    assert(srv_document_publish(&out, "/fat/a", "x", 1) == SRV_FILE_CHANGED && publishes == 1);
    assert(published.expected_device == UINT64_MAX && published.expected_inode == 42);
    assert(published.expected_size == 18 && published.expected_mtime == 67);
    reply.snapshots[0].identity = (struct desk_file_identity){0};
    assert(checked_exchange(pair, &reply, sizeof(reply), &out) < 0);
    reply.snapshots[0] = (struct srv_document_snapshot){0};
    assert(checked_exchange(pair, &reply, sizeof(reply), &out) == 1);
    publish_status = SRV_FILE_EXISTS;
    assert(srv_document_publish(&out, "/fat/a", NULL, 0) == SRV_FILE_EXISTS && publishes == 2);
    assert(!published.expected_device && !published.expected_inode && !published.length);
    publish_status = 0;
    assert(!srv_document_publish(&out, "/fat/a", "abc", 3) && publishes == 3);
    assert(!strcmp(published.path, "/fat/a") && published.length == 3 && !memcmp(published.data, "abc", 3));
}

static int exchange(int pair[2], struct srv_document_request *request,
                    struct srv_document_result *reply, struct srv_document_result *out) {
    struct srv_document_request received;
    assert(write(pair[1], reply, sizeof(*reply)) == sizeof(*reply));
    int count = srv_document_select(request, out);
    assert(read(pair[1], &received, sizeof(received)) == sizeof(received));
    assert(!memcmp(&received, request, sizeof(received)));
    return count;
}

static void rules(void) {
    struct srv_document_request r = {.version = 2, .mode = SRV_DOCUMENT_OPEN, .filters = 1};
    struct srv_document_filter *group = &r.filter[0];
    strcpy(group->label, "Photos and notes");
    assert(!document_needs_content(&r));
    assert(!srv_document_mime(group, "Image/JPEG"));
    assert(document_needs_content(&r));
    assert(document_visible(&r, "no-extension", 0, "image/jpeg"));
    assert(!document_visible(&r, "trick.jpg", 0, "application/pdf"));
    assert(document_visible(&r, "photo.jpg", 0, ""));
    assert(document_type_matches("image/*", "file.txt", "image/png"));
    assert(!document_type_matches("text/*", "file.txt", "image/png"));
    assert(document_type_matches("text/markdown", "readme.md", "text/plain"));
    assert(document_type_matches("application/json", "data.json", "text/plain"));
    assert(document_type_matches("text/plain", "noextension", "text/plain"));
    assert(document_type_matches("audio/x-wav", "file", "audio/wav"));
    assert(document_type_matches("text/xml", "file", "application/xml"));
    assert(!strcmp(group->patterns[0], "image/jpeg"));
    assert(!srv_document_pattern(group, "note-[a-c][0-9].md"));
    assert(srv_document_request_valid(&r));
    assert(document_visible(&r, "photo.JpEg", 0, NULL));
    assert(!document_visible(&r, "photo.jpg.exe", 0, NULL));
    assert(!document_visible(&r, ".hidden.jpg", 0, NULL));
    assert(document_visible(&r, "note-b4.md", 0, NULL));
    assert(document_visible(&r, "note-b4.md", 0, "application/pdf"));
    assert(!document_visible(&r, "note-x4.md", 0, NULL));
    assert(document_visible(&r, "unrelated", 1, NULL));
    assert(!srv_document_mime(group, "text/*"));
    assert(document_visible(&r, "Log.TXT", 0, NULL));
    assert(!document_visible(&r, "chart.png", 0, NULL));
    assert(!srv_document_mime(group, "image/*"));
    assert(document_visible(&r, "chart.png", 0, NULL));
    assert(!document_visible(&r, "unknown", 0, NULL));
    assert(srv_document_mime(group, "image/unknown"));
    assert(srv_document_mime(group, "text/plain; charset=UTF-8"));
    assert(srv_document_pattern(group, "image/png"));
    assert(group->count == 4);
    assert(!srv_document_mime(group, "application/octet-stream"));
    assert(!document_needs_content(&r));
    assert(document_visible(&r, "unknown", 0, NULL));
    assert(!srv_document_mime(group, "*/*"));
    assert(srv_document_mime(group, "image/gif"));
    strcpy(group->patterns[0], "unknown/type");
    assert(!srv_document_request_valid(&r));
    strcpy(group->patterns[0], "[z-a]");
    assert(!srv_document_request_valid(&r));

    assert(document_match("*[!0-9].txt", "réel.txt"));
    assert(!document_match("*[!0-9].txt", "réel3.txt"));
    assert(document_match("[^xy]?", "é😀"));
    assert(document_match("[α-ω][一二三]", "π二"));
    assert(document_match("[a-cx-z]*[0-9]", "zé9"));
    assert(document_match("[]-]", "]"));
    assert(document_match("[]-]", "-"));
    assert(document_match("a\\*b\\?\\[", "a*b?["));
    assert(document_match("[a\\-z]", "-"));
    assert(!document_match("[a\\-z]", "b"));
    assert(!document_match("file?.[ch]", "file.cpp"));
    const char *bad[] = {"[", "[]", "[!]", "[a-", "[z-a]", "[[:digit:]]",
                         "x\\", "a/b", "x\n", "\xc0\xaf", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xe1\x80"};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i)
        assert(!srv_document_glob_valid(bad[i]));
}

static void advanced(int pair[2]) {
    struct srv_document_request request = {.version = 2, .mode = SRV_DOCUMENT_OPEN_MANY,
                                           .filters = 2, .path = "/fat/tmp/"};
    struct srv_document_result reply = {2, SRV_DOCUMENT_OPEN_MANY, 2, 1,
                                        {"/fat/tmp/a.txt", "/fat/tmp/b.md"}}, out;
    assert(sizeof(request) <= SRV_PIPE_BUF && sizeof(reply) <= SRV_PIPE_BUF);
    struct srv_document_filter *text = &request.filter[0], *all = &request.filter[1];
    strcpy(text->label, "Documents");
    strcpy(all->label, "All files");
    assert(!srv_document_pattern(text, "*.txt"));
    assert(!srv_document_pattern(text, "?.md"));
    assert(!srv_document_pattern(text, "[abc]"));
    assert(srv_document_pattern(text, "folder/*"));
    assert(!srv_document_pattern(all, "*"));
    assert(document_visible(&request, "a.txt", 0, NULL));
    assert(document_visible(&request, "é.md", 0, NULL));
    assert(!document_visible(&request, "ab.md", 0, NULL));
    assert(!document_visible(&request, ".hidden.txt", 0, NULL));
    assert(!document_visible(&request, "abc", 0, NULL));
    assert(document_visible(&request, "abc", 1, NULL));
    assert(document_match("a**b*c?", "aabbbcZ"));
    assert(!document_match("*abc?", "abc"));
    assert(exchange(pair, &request, &reply, &out) == 2);
    assert(out.selected == 1 && !strcmp(out.paths[1], "/fat/tmp/b.md"));
    reply.count = 0;
    assert(!exchange(pair, &request, &reply, &out));
    reply.count = SRV_DOCUMENT_FILES + 1;
    assert(exchange(pair, &request, &reply, &out) < 0);
    reply.count = 2;
    reply.selected = 2;
    assert(exchange(pair, &request, &reply, &out) < 0);
    reply.selected = 0;
    strcpy(reply.paths[1], reply.paths[0]);
    assert(exchange(pair, &request, &reply, &out) < 0);
    strcpy(reply.paths[1], "/fat/../oops");
    assert(exchange(pair, &request, &reply, &out) < 0);
    assert(out.count == 2 && !strcmp(out.paths[1], "/fat/tmp/b.md"));
    request.mode = SRV_DOCUMENT_FOLDER;
    assert(!srv_document_request_valid(&request));
    request.filters = 0;
    reply.mode = SRV_DOCUMENT_FOLDER;
    assert(exchange(pair, &request, &reply, &out) < 0);
    reply.count = 1;
    strcpy(reply.paths[0], "/fat");
    assert(exchange(pair, &request, &reply, &out) == 1);
    assert(!strcmp(out.paths[0], "/fat"));
}

/* Queue one reply in advance so the synchronous client can be exercised
 * without a compositor, another thread or any document I/O. */
int main(void) {
    int files[2];assert(!pipe(files));
    struct editor_document record={.path="/fat/note",.identity={UINT64_MAX,17}};
    struct editor_drop drop={0};
    assert(write(files[1],&record,17)==17 && editor_drop_read(&drop,files[0])==0);
    assert(write(files[1],(char *)&record+17,sizeof(record)-17)==sizeof(record)-17);
    assert(editor_drop_read(&drop,files[0])==1 && !strcmp(drop.document.path,record.path));
    assert(desk_identity_equal(drop.document.identity,record.identity));
    record.identity.device=0;
    assert(write(files[1],&record,sizeof(record))==sizeof(record) && editor_drop_read(&drop,files[0])<0);
    close(files[0]);close(files[1]);
    int sizes[2];
    assert(!pipe(sizes));
    unsigned char burst[] = {16, 20};
    assert(write(sizes[1], burst, 2) == 2 && editor_text_size(sizes[0]) == 20);
    assert(write(sizes[1], burst, 1) == 1 && editor_text_size(sizes[0]) == 16);
    assert(write(sizes[1], "x", 1) == 1 && editor_text_size(sizes[0]) < 0);
    close(sizes[1]);
    assert(editor_text_size(sizes[0]) < 0);
    close(sizes[0]);
    char path[SRV_DOCUMENT_PATH] = "unchanged", descriptor[32];
    unsetenv(SRV_DOCUMENT_DIALOG_ENV);
    assert(srv_document_dialog(SRV_DOCUMENT_OPEN, NULL, path) == -1);
    int pair[2];
    assert(!socketpair(AF_UNIX, SOCK_SEQPACKET, 0, pair));
    snprintf(descriptor, sizeof(descriptor), "%d", pair[0]);
    assert(!setenv(SRV_DOCUMENT_DIALOG_ENV, descriptor, 1));
    struct srv_document_message reply = {1, SRV_DOCUMENT_SAVE_AS, "/fat/tmp/new"};
    struct srv_document_message request;
    assert(write(pair[1], &reply, sizeof(reply)) == sizeof(reply));
    assert(srv_document_dialog(SRV_DOCUMENT_SAVE_AS, "/fat/tmp/old", path) == 1);
    assert(!strcmp(path, reply.path));
    assert(read(pair[1], &request, sizeof(request)) == sizeof(request));
    assert(request.version == 1 && request.mode == SRV_DOCUMENT_SAVE_AS);
    assert(!strcmp(request.path, "/fat/tmp/old"));

    reply = (struct srv_document_message){1, SRV_DOCUMENT_OPEN, ""};
    assert(write(pair[1], &reply, sizeof(reply)) == sizeof(reply));
    assert(!srv_document_dialog(SRV_DOCUMENT_OPEN, NULL, path));
    assert(read(pair[1], &request, sizeof(request)) == sizeof(request));
    assert(request.mode == SRV_DOCUMENT_OPEN && !request.path[0]);
    struct srv_document_message invalid[] = {
        {2, SRV_DOCUMENT_OPEN, ""}, {1, SRV_DOCUMENT_SAVE_AS, "/fat/tmp/note"},
        {1, SRV_DOCUMENT_OPEN, "/fatty/note"}, {1, SRV_DOCUMENT_OPEN, "/fat/tmp/note"}
    };
    invalid[3].path[SRV_DOCUMENT_PATH-1] = 'x';
    for (size_t i = 0; i < sizeof(invalid)/sizeof(*invalid); ++i) {
        assert(write(pair[1], &invalid[i], sizeof(reply)) == sizeof(reply));
        assert(srv_document_dialog(SRV_DOCUMENT_OPEN, NULL, path) == -1);
        assert(read(pair[1], &request, sizeof(request)) == sizeof(request));
    }
    assert(write(pair[1], &reply, 1) == 1);
    assert(srv_document_dialog(SRV_DOCUMENT_OPEN, NULL, path) == -1);
    assert(!strcmp(path, "/fat/tmp/new"));
    assert(read(pair[1], &request, sizeof(request)) == sizeof(request));
    rules();
    advanced(pair);
    bound(pair);
    close(pair[0]);
    close(pair[1]);
    puts("document dialog: MIME and glob filters, bound Open and Save As, multiple paths, folders, cancellation and invalid replies passed");
}
