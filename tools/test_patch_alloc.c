#define _POSIX_C_SOURCE 200809L
#include <stdlib.h>
#include <stddef.h>
static unsigned calls, live, fail_at;
static void *test_malloc(size_t n) { if (++calls == fail_at) return NULL; void *p = malloc(n); if (p) live++; return p; }
static void *test_realloc(void *p,size_t n) { if (++calls == fail_at) return NULL; void *q = realloc(p,n); if (q && !p) live++; return q; }
static void test_free(void *p) { if (p) live--; free(p); }
#define malloc test_malloc
#define realloc test_realloc
#define free test_free
#define main patch_program_main
#include "../userspace/patch/patch.c"
#undef main
#undef malloc
#undef realloc
#undef free
#include <unistd.h>
#include <stdio.h>
int main(void) {
    static const struct { const char *text; size_t index; } headers[] = {
        {"@@ -0,0 +1 @@\n", 0}, {"@@ -59,0 +60 @@\n", 59},
        {"@@ -59 +59,2 @@\n", 58}, {"@@ -3,2 +2,0 @@\n", 2}
    };
    for (size_t i = 0; i < sizeof(headers) / sizeof(headers[0]); i++) {
        struct text_line header = {headers[i].text, strlen(headers[i].text)};
        size_t index;
        if (!parse_hunk_header(&header, &index) || index != headers[i].index) return 8;
    }
    FILE *file = tmpfile();
    if (!file) return 1;
    for (unsigned i = 0; i < 20000; i++)
        if (fputs("line of source text\n", file) < 0) return 2;
    if (fputs("last", file) < 0 || fflush(file)) return 3;
    /* Exercise every allocation failure, then require a bounded number of
     * allocations on a source file larger than Bash's subst.c. */
    for (fail_at = 1; fail_at < 32; fail_at++) {
        if (lseek(fileno(file), 0, SEEK_SET) < 0) return 4;
        calls = 0;
        struct line_vec lines = {0};
        int ok = read_lines_from_fd(fileno(file), &lines);
        if (ok) {
            if (calls >= fail_at || lines.count != 20001 || lines.items[19999].length != 20 ||
                memcmp(lines.items[19999].data, "line of source text\n", 20) ||
                lines.items[20000].length != 4 || strcmp(lines.items[20000].data, "last")) return 5;
            free_lines(&lines);
        }
        if (lines.storage || lines.items || lines.count || lines.capacity || live) return 6;
        if (ok) return fclose(file) != 0;
    }
    return 7;
}
