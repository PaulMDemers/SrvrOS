#ifndef SRVROS_AIO_H
#define SRVROS_AIO_H
#include <stdint.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Ordered, process-local file I/O. One worker per queue. Buffers belong
 * to the caller and must remain available until the matching completion.
 * The completion fd is borrowed for POLLIN only. Reap via srv_aio_take.
 * Do not share a queue across fork or destroy it during an API call. */
#define SRV_AIO_DEPTH 16
enum srv_aio_op { SRV_AIO_READ, SRV_AIO_WRITE, SRV_AIO_SYNC };
struct srv_aio;
struct srv_aio_result {
    uint64_t token;
    ssize_t result;
    int error;
};
struct srv_aio *srv_aio_create(void);
int srv_aio_fd(struct srv_aio *queue);
int srv_aio_submit(struct srv_aio *queue, enum srv_aio_op operation, int fd,
                   void *buffer, size_t size, off_t offset, uint64_t token);
int srv_aio_take(struct srv_aio *queue, struct srv_aio_result *out);
int srv_aio_destroy(struct srv_aio *queue);

#ifdef __cplusplus
}
#endif
#endif
