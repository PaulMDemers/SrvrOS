/* Run the staged compiler argument lists directly, without shell expansion. */
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>

extern char **environ;
#define CC "/fat/sdk/bootstrap/cc"

int main(void) {
    FILE *in = fopen("commands", "r");
    if (!in) return 1;
    char line[1024];
    int count = 0;
    while (fgets(line, sizeof line, in)) {
        char *args[64] = {CC, "-I."};
        char *p = line, *end = strchr(line, '\n');
        if (!end) return 1;
        *end = 0;
        printf("USERCC %s\n", line);
        fflush(stdout);
        int n = 2;
        while (*p) {
            if (*p == ' ') { p++; continue; }
            if (n >= 63) return 1;
            args[n++] = p;
            while (*p && *p != ' ') p++;
            if (*p) *p++ = 0;
        }
        pid_t pid;
        int status;
        if (posix_spawn(&pid, CC, NULL, NULL, args, environ) ||
            waitpid(pid, &status, 0) != pid || status != 0) return 1;
        count++;
    }
    return !count || ferror(in) || fclose(in);
}
