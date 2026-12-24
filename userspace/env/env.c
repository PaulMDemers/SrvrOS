#include <errno.h>
#include <srvros/exec_limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* A shebang supplies one opaque argument. Split only the explicit -S
 * operand, leaving the script pathname and all its arguments untouched. */
static int split_string(char *text, char **out, int capacity) {
    char *src=text, *dst=text;
    int n=0;
    while (*src) {
        while (*src==' ' || *src=='\t') src++;
        if (!*src) break;
        if (n==capacity) return -1;
        out[n++]=dst;
        char quote=0;
        while (*src) {
            char c=*src++;
            if (!quote && (c==' ' || c=='\t')) break;
            if (quote && c==quote) { quote=0;continue; }
            if (!quote && (c=='\'' || c=='"')) { quote=c;continue; }
            if (c=='\\' && quote!='\'') {
                if (!*src) return -1;
                c=*src++;
            }
            *dst++=c;
        }
        if (quote) return -1;
        *dst++=0;
    }
    return n;
}

int main(int argc, char **argv) {
    char *expanded[SRV_EXEC_ARGS_MAX+1];
    int start = 1;
    if (argc > 1 && (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
        puts("usage: env [-S string] [-i] [-u NAME] [NAME=value ...] [command [arg ...]]");
        return 0;
    }
    if (argc>1 && !strncmp(argv[1],"-S",2)) {
        int tail=argv[1][2]?2:3;
        if (tail>argc) return 2;
        char *text=tail==2?argv[1]+2:argv[2];
        expanded[0]=argv[0];
        int n=split_string(text,expanded+1,SRV_EXEC_ARGS_MAX-1-(argc-tail));
        if (n<=0) { fputs("env: invalid split string\n",stderr);return 2; }
        for (int i=tail;i<argc;i++) expanded[++n]=argv[i];
        expanded[++n]=NULL;
        argc=n;
        argv=expanded;
    }
    while (start < argc) {
        if (strcmp(argv[start], "--") == 0) {
            start++;
            break;
        }
        if (strcmp(argv[start], "-i") == 0 || strcmp(argv[start], "-") == 0) {
            clearenv();
            start++;
            continue;
        }
        if (strcmp(argv[start], "-u") == 0) {
            if (start + 1 >= argc || unsetenv(argv[start+1])<0) return 2;
            start += 2;
            continue;
        }
        break;
    }
    while (start < argc && strchr(argv[start], '=') != 0) {
        if (putenv(argv[start]) < 0) {
            printf("env: failed: %s\n", argv[start]);
            return 1;
        }
        start++;
    }
    if (start < argc) {
        /* Keep the caller's PID, descriptors, signal state and wait status. */
        execvp(argv[start], &argv[start]);
        int error=errno;
        fprintf(stderr,"env: %s: %s\n",argv[start],strerror(error));
        return error==ENOENT || error==ENOTDIR ? 127 : 126;
    }
    for (size_t i = 0; environ && environ[i] != 0; i++) printf("%s\n", environ[i]);
    return 0;
}
