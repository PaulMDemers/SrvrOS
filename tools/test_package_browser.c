/* Drive the same review and commit calls as Packages, pausing while the
 * interoperability fixture changes a profile or publishes new metadata. */
#include "../userspace/srvpkg/repository.h"

#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    const char *home = getenv("HOME");
    if (!home || argc != 3) return 2;
    struct repo_browser view = {0};
    const char *error = repo_browse(home, argv[1], &view);
    if (error) { fprintf(stderr, "%s\n", error); return 1; }
    unsigned index = 0;
    while (index < view.catalog.count && strcmp(view.catalog.items[index].package.id, argv[2])) ++index;
    if (index == view.catalog.count) return 2;
    error = repo_browser_apply(home, argv[1], &view, index, 1);
    if (!error) {
        printf("Review ready %u\n", view.review.count);
        fflush(stdout);
        if (getchar() != 'y') return 2;
        error = repo_browser_apply(home, argv[1], &view, index, 0);
    }
    if (error) fprintf(stderr, "%s\n", error);
    return error ? 1 : 0;
}
