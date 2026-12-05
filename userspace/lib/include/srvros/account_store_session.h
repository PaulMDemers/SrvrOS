#ifndef SRVROS_ACCOUNT_STORE_SESSION_H
#define SRVROS_ACCOUNT_STORE_SESSION_H
#include <sys/types.h>
#include <pwd.h>
#include <unistd.h>
#include <srvros/profile_session.h>

/* Authenticated account homes are bound to the kernel credential drop. */
static inline int srv_profile_has_store(const struct srv_profile_session *session) {
    uid_t uid=geteuid();
    if(uid) {
        struct passwd entry,*found=NULL;
        char storage[256];
        if(getpwuid_r(uid,&entry,storage,sizeof(storage),&found) || !found)return 0;
        if(srv_profile_account_home_valid(entry.pw_dir))return !strcmp(entry.pw_dir,session->home);
    }
    return !srv_profile_account_home_valid(session->home) && session->id[0]!=0;
}
#endif
