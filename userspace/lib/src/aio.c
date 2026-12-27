#include <srvros/aio.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <unistd.h>

struct aio_request {
    enum srv_aio_op op;
    int fd;
    void *buffer;
    size_t size;
    off_t offset;
    struct srv_aio_result completion;
};

struct srv_aio {
    pthread_t worker;
    pthread_mutex_t lock;
    pthread_cond_t available;
    int pipe[2], stop;
    unsigned first, count, done;
    struct aio_request ring[SRV_AIO_DEPTH];
};

static void *aio_work(void *arg) {
    struct srv_aio *q=arg;
    pthread_mutex_lock(&q->lock);
    for (;;) {
        while (!q->stop && q->count==q->done)
            pthread_cond_wait(&q->available,&q->lock);
        if (q->stop) break;
        /* Reaping older entries moves first and done in opposite directions.
         * This slot remains owned by the worker until it publishes done. */
        struct aio_request *r=&q->ring[(q->first+q->done)%SRV_AIO_DEPTH];
        pthread_mutex_unlock(&q->lock);
        ssize_t n;
        if (r->op==SRV_AIO_READ) n=pread(r->fd,r->buffer,r->size,r->offset);
        else if (r->op==SRV_AIO_WRITE) n=pwrite(r->fd,r->buffer,r->size,r->offset);
        else n=fsync(r->fd);
        int error=n<0 ? errno : 0;
        if (close(r->fd)<0 && !error) { error=errno; n=-1; }
        pthread_mutex_lock(&q->lock);
        r->completion.result=n;
        r->completion.error=error;
        if (!q->done++) {
            /* Only one byte is ever outstanding. A broken notifier reports
             * HUP to waiters. Completed results are still reapable. */
            do n=write(q->pipe[1],"!",1); while (n<0 && errno==EINTR);
            if (n!=1) {
                close(q->pipe[1]);
                q->pipe[1]=-1;
            }
        }
    }
    pthread_mutex_unlock(&q->lock);
    return NULL;
}

struct srv_aio *srv_aio_create(void) {
    struct srv_aio *q=calloc(1,sizeof(*q));
    if (!q) return NULL;
    int err=pthread_mutex_init(&q->lock,NULL);
    if (err) goto failed;
    err=pthread_cond_init(&q->available,NULL);
    if (err) goto mutex;
    if (pipe2(q->pipe,O_CLOEXEC|O_NONBLOCK)<0) { err=errno; goto cond; }
    err=pthread_create(&q->worker,NULL,aio_work,q);
    if (!err) return q;
    close(q->pipe[0]);
    close(q->pipe[1]);
cond:
    pthread_cond_destroy(&q->available);
mutex:
    pthread_mutex_destroy(&q->lock);
failed:
    free(q);
    errno=err;
    return NULL;
}

int srv_aio_fd(struct srv_aio *q) {
    if (!q) { errno=EINVAL; return -1; }
    return q->pipe[0];
}

int srv_aio_submit(struct srv_aio *q,enum srv_aio_op op,int fd,
                   void *buffer,size_t size,off_t offset,uint64_t token) {
    if (!q || (unsigned)op>SRV_AIO_SYNC || offset<0 ||
        (op!=SRV_AIO_SYNC && !buffer && size)) { errno=EINVAL; return -1; }
    pthread_mutex_lock(&q->lock);
    int err=0;
    if (q->stop || q->pipe[1]<0) err=EIO;
    else if (q->count==SRV_AIO_DEPTH) err=EAGAIN;
    else {
        int copy=fcntl(fd,F_DUPFD_CLOEXEC,0);
        if (copy<0) err=errno;
        else {
            unsigned slot=(q->first+q->count++)%SRV_AIO_DEPTH;
            q->ring[slot]=(struct aio_request){op,copy,buffer,size,offset,{token,0,0}};
            pthread_cond_signal(&q->available);
        }
    }
    pthread_mutex_unlock(&q->lock);
    if (err) { errno=err; return -1; }
    return 0;
}

int srv_aio_take(struct srv_aio *q,struct srv_aio_result *out) {
    if (!q || !out) { errno=EINVAL; return -1; }
    pthread_mutex_lock(&q->lock);
    if (!q->done) {
        pthread_mutex_unlock(&q->lock);
        errno=EAGAIN;
        return -1;
    }
    *out=q->ring[q->first].completion;
    q->first=(q->first+1)%SRV_AIO_DEPTH;
    q->count--;
    if (!--q->done && q->pipe[1]>=0) {
        char byte;
        ssize_t n;
        do n=read(q->pipe[0],&byte,1); while (n<0 && errno==EINTR);
    }
    pthread_mutex_unlock(&q->lock);
    return 0;
}

int srv_aio_destroy(struct srv_aio *q) {
    if (!q) { errno=EINVAL; return -1; }
    pthread_mutex_lock(&q->lock);
    if (q->count) {
        pthread_mutex_unlock(&q->lock);
        errno=EBUSY;
        return -1;
    }
    q->stop=1;
    pthread_cond_signal(&q->available);
    pthread_mutex_unlock(&q->lock);
    int err=pthread_join(q->worker,NULL);
    if (err) { errno=err; return -1; }
    close(q->pipe[0]);
    if (q->pipe[1]>=0) close(q->pipe[1]);
    pthread_cond_destroy(&q->available);
    pthread_mutex_destroy(&q->lock);
    free(q);
    return 0;
}
