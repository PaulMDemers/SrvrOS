#ifndef SRVROS_POSIX_SYS_INOTIFY_H
#define SRVROS_POSIX_SYS_INOTIFY_H

#include <srvros/inotify.h>

#ifdef __cplusplus
extern "C" {
#endif
int inotify_init(void);
int inotify_init1(int flags);
int inotify_add_watch(int fd, const char *path, uint32_t mask);
int inotify_rm_watch(int fd, int wd);

#ifdef __cplusplus
}
#endif
#endif
