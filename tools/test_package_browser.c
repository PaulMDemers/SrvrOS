/* Drive the same review and commit calls as Packages, pausing while the
 * interoperability fixture changes a profile, system or catalog. */
#include "../userspace/srvpkg/repository.h"

#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    const char *home = getenv("HOME");
    int list = !strcmp(argv[1], "--system-list"), direct = !strcmp(argv[1], "--system-direct");
    int system_view = list || direct || !strcmp(argv[1], "--system");
    if (!home && !system_view) return 2;
    struct repo_browser view = {0};
    const char *error = system_view ? repo_system_browse(&view) : repo_browse(home, argv[1], &view);
    if (error) { fprintf(stderr, "%s\n", error); return 1; }
    if (list) {
        const char *states[] = {"install", "current", "update", "newer", "held", "suspended"};
        printf("%s generation %u updates %u\n", view.origin, view.catalog.version, view.updates);
        for (unsigned i = 0; i < view.catalog.count; ++i)
            printf("%s %s %s\n", view.catalog.items[i].package.id, states[view.availability[i]], view.installed[i]);
        return 0;
    }
    unsigned index = 0;
    while (index < view.catalog.count && strcmp(view.catalog.items[index].package.id, argv[2])) ++index;
    if (index == view.catalog.count) return 2;
    error = system_view ? repo_system_apply(&view, index, !direct) : repo_browser_apply(home, argv[1], &view, index, 1);
    if (!error && !direct) {
        if (system_view) for (unsigned i = 0; i < view.review.count; ++i) {
            const struct repo_review_item *item = view.review.items + i;
            printf("Verified %s %s-%u %s %s\n", item->release.id, item->release.version,
                   item->release.revision, item->publisher, item->signer);
        }
        printf("Review ready %u\n", view.review.count);
        fflush(stdout);
        int reply = getchar();
        if (system_view && reply == 'x') view.review.items[0].hash[0] = 'X';
        else if (system_view && reply == 's') ++view.review.items[0].size;
        else if (system_view && reply == 'v') ++view.review.items[0].release.revision;
        else if (reply != 'y') return 2;
        error = system_view ? repo_system_apply(&view, index, 0) : repo_browser_apply(home, argv[1], &view, index, 0);
        if (system_view && view.review.count) return 2;
    }
    if (error) fprintf(stderr, "%s\n", error);
    return error ? 1 : 0;
}
