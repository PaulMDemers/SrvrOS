#ifndef SRVROS_THREAD_CONTEXT_H
#define SRVROS_THREAD_CONTEXT_H

#define SRV_THREAD_CONTEXT_VERSION 1u
#define SRV_THREAD_CONTEXT_ENABLE 0u
#define SRV_THREAD_CONTEXT_REQUEST 1u
#define SRV_THREAD_CONTEXT_SNAPSHOT 2u
#define SRV_THREAD_CONTEXT_RESUME 3u
#define SRV_THREAD_CONTEXT_CANCEL 4u

#ifndef __ASSEMBLER__
#include <srvros/signal_abi.h>

struct srv_thread_context_v1 {
    uint32_t size;
    uint32_t version;
    uint64_t target_tid;
    uint64_t ticket;
    uint64_t fs_base;
    struct signal_context_snapshot context;
};

#ifdef __cplusplus
static_assert(sizeof(struct srv_thread_context_v1) == 720, "thread context wire size");
static_assert(offsetof(struct srv_thread_context_v1, context) == 32, "saved context offset");
static_assert(alignof(struct srv_thread_context_v1) == 16, "thread context alignment");
extern "C" {
#else
_Static_assert(sizeof(struct srv_thread_context_v1) == 720, "thread context wire size");
_Static_assert(offsetof(struct srv_thread_context_v1, context) == 32, "saved context offset");
_Static_assert(_Alignof(struct srv_thread_context_v1) == 16, "thread context alignment");
#endif

/* Native results are nonnegative on success or a negative SrvrOS error.
 * Request returns a positive ticket. The requesting thread owns the ticket. */
long srv_thread_suspend_enable(void);
long srv_thread_suspend_request(uint64_t tid);
long srv_thread_suspend_snapshot(uint64_t ticket, struct srv_thread_context_v1 *out);
long srv_thread_suspend_resume(uint64_t ticket);
long srv_thread_suspend_cancel(uint64_t ticket);

#ifdef __cplusplus
}
#endif
#endif

#endif
