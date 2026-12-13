#ifndef SRVROS_ACCOUNT_LOCK_H
#define SRVROS_ACCOUNT_LOCK_H
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <srvros/profile_session.h>

static inline unsigned srv_account_lock_minutes(const char *home) {
    char path[160], value[4];
    if(!srv_profile_account_home_valid(home))return 5;
    snprintf(path,sizeof(path),"%s/idle-lock",home);
    int fd=open(path,O_RDONLY|O_NOFOLLOW);
    if(fd<0)return 5;
    ssize_t n=read(fd,value,sizeof(value));
    close(fd);
    if(n==2 && !memcmp(value,"1\n",2))return 1;
    if(n==3 && !memcmp(value,"15\n",3))return 15;
    if(n==3 && !memcmp(value,"30\n",3))return 30;
    return 5;
}

static inline int srv_account_save_lock(const char *home,unsigned minutes) {
    char path[160],temporary[160],value[5];
    if(!srv_profile_account_home_valid(home) ||
        (minutes!=1 && minutes!=5 && minutes!=15 && minutes!=30))return 0;
    snprintf(path,sizeof(path),"%s/idle-lock",home);
    snprintf(temporary,sizeof(temporary),"%s/idle-lock-XXXXXX",home);
    int length=snprintf(value,sizeof(value),"%u\n",minutes),fd=mkstemp(temporary);
    if(fd<0)return 0;
    int ok=write(fd,value,length)==length && fsync(fd)==0;
    if(close(fd)<0)ok=0;
    if(ok && rename(temporary,path)==0)return 1;
    unlink(temporary);
    return 0;
}
#endif
