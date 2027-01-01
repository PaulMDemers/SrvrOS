/* Disposable guest only. Drop credentials before loading any JavaScript. */
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#include <srvros/sys.h>
#include <srvros/process_credentials.h>

int main(int argc,char **argv) {
    const char *home="/fat/home/node-test";
    if(argc<2 || getuid()!=0) return 2;
    if(mkdir(home,0700)==0) {
        if(chown(home,1001,1001)<0) { perror("chown");return 4; }
    } else {
        struct stat st;
        if(errno!=EEXIST || lstat(home,&st) || !S_ISDIR(st.st_mode) ||
           st.st_uid!=1001 || st.st_gid!=1001) return 3;
    }
    long rc=srv_syscall3(SYS_PROCESS_CREDENTIALS,SRV_PROCESS_CREDENTIALS_DROP,1001,1001);
    if(rc || getuid()!=1001 || getgid()!=1001) {
        fprintf(stderr,"credential drop failed %ld\n",rc);return 5;
    }
    if(chdir(home)<0) { perror("chdir");return 6; }
    argv[0]="/fat/bin/node";
    char *env[]={"PATH=/fat/bin","HOME=/fat/home/node-test","NODE_TEST_DIR=/fat/home/node-test","TMPDIR=/fat/home/node-test",NULL};
    execve(argv[0],argv,env);
    perror("exec node");return 7;
}
