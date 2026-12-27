#ifndef SRVROS_USER_LAYOUT_H
#define SRVROS_USER_LAYOUT_H

/* The stack and executable stay below the mmap arena. TLS is addressed
 * relative to FS, independently of the application's small code model. */
#define USER_MMAP_BASE 0x10000000ull
#define USER_MMAP_LIMIT (USER_MMAP_BASE + (4ull << 30))
#define USER_TLS_BASE USER_MMAP_LIMIT
#define USER_TLS_LIMIT (USER_TLS_BASE + (64ull << 20))

#endif
