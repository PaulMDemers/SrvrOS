#ifndef SRVROS_DESKTOP_DROP_H
#define SRVROS_DESKTOP_DROP_H
/* The low 30 bits identify one release. For a batch, count down the
 * remaining paths in the high two bits. Zero retains the single-file ABI. */
#define DESK_DROP_MAX 4u
#define DESK_DROP_SERIAL 0x3fffffffu
#define DESK_DROP_SHIFT 30
#endif
