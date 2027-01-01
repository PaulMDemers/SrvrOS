/* Git invokes this helper once for a plan reviewed in the editor. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    const char *plan = getenv("SRVR_CODE_TODO");
    if (argc != 2 || !plan || !*plan || strlen(plan) > 8192) return 1;
    FILE *todo = fopen(argv[1], "w");
    if (!todo) return 1;
    int failed = fputs(plan, todo) < 0;
    return fclose(todo) != 0 || failed;
}
