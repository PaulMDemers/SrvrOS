#ifndef SRVROS_POSIX_LIMITS_H
#include <srvros/path_limits.h>
#include <srvros/exec_limits.h>
#include <srvros/io_limits.h>
#include <srvros/thread_limits.h>
#define SRVROS_POSIX_LIMITS_H

#define PTHREAD_THREADS_MAX SRV_PROCESS_THREADS_MAX
#define CHAR_BIT 8
#define SCHAR_MIN (-128)
#define SCHAR_MAX 127
#define UCHAR_MAX 255
#define CHAR_MIN SCHAR_MIN
#define CHAR_MAX SCHAR_MAX

#define SHRT_MIN (-32768)
#define SHRT_MAX 32767
#define USHRT_MAX 65535

#define INT_MIN (-2147483647 - 1)
#define INT_MAX 2147483647
#define UINT_MAX 4294967295U
#define SEM_VALUE_MAX INT_MAX

#define LONG_MIN (-9223372036854775807L - 1L)
#define LONG_MAX 9223372036854775807L
#define ULONG_MAX 18446744073709551615UL
#define SSIZE_MAX LONG_MAX

#define LLONG_MIN (-9223372036854775807LL - 1LL)
#define LLONG_MAX 9223372036854775807LL
#define ULLONG_MAX 18446744073709551615ULL

#define ARG_MAX SRV_EXEC_BYTES_MAX
#define PATH_MAX SRV_PATH_MAX
#define NAME_MAX SRV_NAME_MAX
#define HOST_NAME_MAX 63
#define LOGIN_NAME_MAX 32
#define OPEN_MAX SRV_OPEN_MAX
#define IOV_MAX 16
#define PIPE_BUF SRV_PIPE_BUF
#define _POSIX_PIPE_BUF 512

/* Standard minima, not aliases for this implementation's current limits. */
#define _POSIX_ARG_MAX 4096
#define _POSIX_PATH_MAX 256
#define _POSIX_NAME_MAX 14
#define _POSIX_OPEN_MAX 20
#define _POSIX_THREAD_KEYS_MAX 128
#define _POSIX_THREAD_DESTRUCTOR_ITERATIONS 4

#endif
