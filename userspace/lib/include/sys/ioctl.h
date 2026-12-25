#ifndef SRVROS_SYS_IOCTL_H
#define SRVROS_SYS_IOCTL_H

#include <srvros/syscall_numbers.h>

#define TIOCGPGRP SRV_TIOCGPGRP
#define TIOCSPGRP SRV_TIOCSPGRP
#define TIOCGWINSZ SRV_TIOCGWINSZ
#define TIOCSWINSZ SRV_TIOCSWINSZ
#define FIONREAD SRV_FIONREAD
#define FIONBIO 0x5421

struct winsize {
    unsigned short ws_row;
    unsigned short ws_col;
    unsigned short ws_xpixel;
    unsigned short ws_ypixel;
};

#ifdef __cplusplus
extern "C" {
#endif
int ioctl(int fd, unsigned long request, ...);
#ifdef __cplusplus
}
#endif

#endif
