#include <assert.h>
#include <stdio.h>
#include <sys/socket.h>
#include <srvros/document_dialog.h>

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
    close(pair[0]);
    close(pair[1]);
    puts("document dialog: selection, cancellation and invalid replies passed");
}
