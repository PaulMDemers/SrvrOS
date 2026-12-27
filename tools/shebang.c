/* Exercise the actual kernel loader, argv copying and exec replacement. */
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <srvros/exec_limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(x) do { if(!(x)) { printf("shebang failed line %d errno %d\n",__LINE__,errno);return 1; } } while(0)

static int script(const char *name,const char *text,mode_t mode) {
    int fd=open(name,O_WRONLY|O_CREAT|O_TRUNC,mode);
    if(fd<0) return -1;
    ssize_t written=write(fd,text,strlen(text));
    return close(fd)==0 && written==(ssize_t)strlen(text) && chmod(name,mode)==0 ? 0 : -1;
}

int main(int argc,char **argv) {
    if(argc>1 && !strcmp(argv[1],"inner option")) {
        CHECK(argc==7 && !strcmp(argv[0],"/fat/bin/shebang"));
        CHECK(!strcmp(argv[2],"/vol/scripts/inner") && !strcmp(argv[3],"outer option"));
        CHECK(!strcmp(argv[4],"/vol/scripts/alias") && !strcmp(argv[5],"with spaces") && !argv[6][0]);
        CHECK(getenv("MARKER") && !strcmp(getenv("MARKER"),"kept"));
        return 23;
    }
    if(argc>1 && !strcmp(argv[1],"split word")) {
        CHECK(argc==5 && !strcmp(argv[2],"two") && !strcmp(argv[3],"/vol/scripts/replace"));
        CHECK(atoi(argv[4])==getpid());
        puts("shebang execve and env -S preserved pid");
        return 0;
    }
    CHECK(mkdir("/vol/scripts",0755)==0 && chdir("/vol/scripts")==0 && setenv("MARKER","kept",1)==0);
    CHECK(script("inner","#! /fat/bin/shebang\tinner option  \r\n",0755)==0);
    CHECK(script("outer","#!/vol/scripts/inner outer option\n",0755)==0);
    CHECK(symlink("outer","alias")==0);
    char *args[]={"false-name","with spaces","",NULL};
    pid_t pid;
    int status=0;
    CHECK(posix_spawn(&pid,"alias",NULL,NULL,args,environ)==0);
    CHECK(waitpid(pid,&status,0)==pid && WIFEXITED(status) && WEXITSTATUS(status)==23);
    CHECK(script("denied","#!/bin/sh\nexit 1\n",0644)==0);
    CHECK(script("indirect","#!/vol/scripts/denied\n",0755)==0);
    CHECK(script("bad","#!  \n",0755)==0);
    CHECK(script("loop","#!/vol/scripts/loop\n",0755)==0);
    CHECK(script("missing","#!/vol/scripts/no-such-interpreter\n",0755)==0);
    CHECK(execv("denied",args)==-1 && errno==EACCES);
    CHECK(execv("indirect",args)==-1 && errno==EACCES);
    CHECK(execv("missing",args)==-1 && errno==ENOENT);
    CHECK(execv("bad",args)==-1 && errno==ENOEXEC);
    CHECK(execv("loop",args)==-1 && errno==ELOOP);
    char *many[SRV_EXEC_ARGS_MAX+1]={0};
    for(unsigned i=0;i<SRV_EXEC_ARGS_MAX;i++) many[i]="a";
    CHECK(execv("alias",many)==-1 && errno==E2BIG);
    /* The original two arguments plus empty env fit exactly. Expanding
     * the interpreter path and script operand must exceed the byte cap. */
    static char padding[SRV_EXEC_BYTES_MAX - 4*sizeof(char *) - 2];
    memset(padding,'a',sizeof(padding)-1);
    char *full[]={"a",padding,NULL},*empty[]={NULL};
    CHECK(execve("alias",full,empty)==-1 && errno==E2BIG);
    CHECK(script("shell","#!/bin/sh\nexit 19\n",0755)==0);
    CHECK(posix_spawn(&pid,"shell",NULL,NULL,args,environ)==0);
    CHECK(waitpid(pid,&status,0)==pid && WIFEXITED(status) && WEXITSTATUS(status)==19);
    CHECK(script("unknown","#!/usr/bin/env /vol/scripts/missing-command\n",0755)==0);
    CHECK(posix_spawn(&pid,"unknown",NULL,NULL,args,environ)==0);
    CHECK(waitpid(pid,&status,0)==pid && WIFEXITED(status) && WEXITSTATUS(status)==127);
    CHECK(script("broken","#!/usr/bin/env -S shebang 'unclosed\n",0755)==0);
    CHECK(posix_spawn(&pid,"broken",NULL,NULL,args,environ)==0);
    CHECK(waitpid(pid,&status,0)==pid && WIFEXITED(status) && WEXITSTATUS(status)==2);
    puts("shebang nested argv, permissions, limits, shell and rollback verified");
    CHECK(script("replace","#!/usr/bin/env -S shebang 'split word' two\n",0755)==0);
    CHECK(setenv("PATH","/vol/scripts:/fat/bin",1)==0);
    char self[32];
    snprintf(self,sizeof(self),"%d",(int)getpid());
    char *next[]={"unused",self,NULL};
    execv("replace",next);
    perror("replace");
    return 1;
}
