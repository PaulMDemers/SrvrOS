/* Exercise shell command lookup without a directory enumeration or open. */
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdio.h>
#include <string.h>
extern char **environ;
#define main srv_shell_main
#include "../userspace/sh/sh.c"
#undef main

static unsigned probes;
long srv_stat(const char *path,struct srv_stat *info) {
    probes++;
    memset(info,0,sizeof(*info));
    if (!strcmp(path,"/out/local/bin/git") || !strcmp(path,"/fat/bin/git") ||
        !strcmp(path,"/fat/bin/cc")) {
        info->mode=0755;
        return 0;
    }
    if (!strcmp(path,"/out/local/bin/cc")) { info->type=1; return 0; }
    return -1;
}

int main(void) {
    char out[CLI_PATH_MAX];
    path_count=2;
    strcpy(path_entries[0],"/out/local/bin");
    strcpy(path_entries[1],"/fat/bin");
    assert(resolve_command(out,sizeof out,"git") && !strcmp(out,"/out/local/bin/git"));
    assert(probes==1);
    assert(resolve_command(out,sizeof out,"cc") && !strcmp(out,"/fat/bin/cc"));
    assert(probes==3);
    assert(!resolve_command(out,sizeof out,"missing") && probes==5);
    assert(resolve_command(out,sizeof out,"./program") && !strcmp(out,"./program"));
    assert(probes==5);
    puts("shell PATH lookup passed");
}
