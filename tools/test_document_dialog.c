#include <assert.h>
#include <stdio.h>
#include <sys/socket.h>
#include "../userspace/wayland/document_filter.h"
#include <srvros/io_limits.h>

static int exchange(int pair[2], struct srv_document_request *request,
                    struct srv_document_result *reply, struct srv_document_result *out) {
    struct srv_document_request received;
    assert(write(pair[1], reply, sizeof(*reply)) == sizeof(*reply));
    int count = srv_document_select(request, out);
    assert(read(pair[1], &received, sizeof(received)) == sizeof(received));
    assert(!memcmp(&received, request, sizeof(received)));
    return count;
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
    assert(srv_document_pattern(text, "[abc]"));
    assert(srv_document_pattern(text, "folder/*"));
    assert(!srv_document_pattern(all, "*"));
    assert(document_visible(&request, "a.txt", 0));
    assert(document_visible(&request, "é.md", 0));
    assert(!document_visible(&request, "ab.md", 0));
    assert(!document_visible(&request, ".hidden.txt", 0));
    assert(!document_visible(&request, "abc", 0));
    assert(document_visible(&request, "abc", 1));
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
    advanced(pair);
    close(pair[0]);
    close(pair[1]);
    puts("document dialog: filters, multiple paths, folders, cancellation and invalid replies passed");
}
