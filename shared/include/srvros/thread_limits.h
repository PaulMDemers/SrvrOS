#ifndef SRVROS_THREAD_LIMITS_H
#define SRVROS_THREAD_LIMITS_H

/* The initial thread has separate TLS, signal and pthread records. */
#define SRV_WORKER_THREADS_MAX 16
#define SRV_PROCESS_THREADS_MAX (1 + SRV_WORKER_THREADS_MAX)

#endif
