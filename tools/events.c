/* Guest exercise for persistent readiness and ordered file completions. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <srvros/sys.h>
#include <srvros/aio.h>

#define CHECK(x) do { if (!(x)) { printf("events: failed line %d errno %d\n", __LINE__, errno); abort(); } } while (0)

static void readiness(long q) {
    int pipefd[2];
    CHECK(pipe2(pipefd,O_NONBLOCK)==0);
    int first=pipefd[0], second=dup(first);
    CHECK(second>=0);
    struct srv_event e[2];
    CHECK(srv_event_set(q,first,POLLIN,1)==0);
    CHECK(srv_event_set(q,second,POLLIN,2)==0);
    CHECK(srv_event_wait(q,e,0,0)==SRV_ERR_INVAL);
    CHECK(srv_event_wait(q,e,2,0)==0);
    long start=srv_monotonic_us();
    CHECK(srv_event_wait(q,e,2,15)==0 && srv_monotonic_us()-start>=15000);
    CHECK(write(pipefd[1],"a",1)==1);
    CHECK(srv_event_wait(q,e,1,0)==1 && e[0].events==POLLIN);
    uint64_t token=e[0].token;
    CHECK(srv_event_wait(q,e,1,0)==1 && token!=e[0].token);
    CHECK(srv_event_set(q,second,0,0)==0);
    CHECK(srv_event_set(q,first,POLLIN,UINT64_MAX)==0);
    CHECK(srv_event_wait(q,e,2,0)==1 && e[0].token==UINT64_MAX);
    CHECK(dup2(second,first)==first);
    CHECK(srv_event_wait(q,e,2,0)==1 && e[0].events==POLLNVAL && e[0].token==UINT64_MAX);
    CHECK(srv_event_wait(q,e,2,0)==0);
    CHECK(srv_event_set(q,first,POLLIN,4)==0);
    char c;
    CHECK(read(first,&c,1)==1 && c=='a');
    CHECK(srv_event_wait(q,e,1,0)==0);
    CHECK(close(pipefd[1])==0);
    CHECK(srv_event_wait(q,e,2,1000)==1 && (e[0].events&POLLHUP));
    CHECK(srv_event_set(q,first,0,0)==0);
    CHECK(close(first)==0 && close(second)==0);
    puts("events: timeout, rotation, level, removal, replacement and hangup passed");
}

static void children(long q) {
    CHECK(srv_event_set(q,-1,POLLIN,77)==0);
    pid_t pid=fork();
    if (!pid) {
        /* An inherited numeric queue ID must not give access to the parent. */
        _exit(srv_event_close(q)==SRV_ERR_BADF ? 23 : 1);
    }
    CHECK(pid>0);
    struct srv_event event;
    CHECK(srv_event_wait(q,&event,1,3000)==1 && event.fd==-1 && event.token==77);
    int status;
    CHECK(waitpid(pid,&status,WNOHANG)==pid && WIFEXITED(status) && WEXITSTATUS(status)==23);
    CHECK(srv_event_set(q,-1,0,0)==0 && srv_event_wait(q,&event,1,0)==0);
    puts("events: fork isolation and child exit before nonblocking reap passed");
}

static void *close_queue(void *arg) {
    usleep(30000);
    CHECK(srv_event_close(*(long *)arg)==0);
    return NULL;
}

static void cancel_wait(long q) {
    pthread_t worker;
    CHECK(!pthread_create(&worker,NULL,close_queue,&q));
    struct srv_event out;
    CHECK(srv_event_wait(q,&out,1,3000)==SRV_ERR_BADF);
    CHECK(!pthread_join(worker,NULL));
    CHECK(srv_event_close(q)==SRV_ERR_BADF);
    puts("events: concurrent close interrupted waiter");
}

static void file_io(long q) {
    char payload[]="catalog", copy[sizeof(payload)]={0};
    struct srv_aio *io=srv_aio_create();
    CHECK(io);
    int fd=open("/fat/events.dat",O_CREAT|O_TRUNC|O_RDWR,0600);
    CHECK(fd>=0 && srv_event_set(q,srv_aio_fd(io),POLLIN,42)==0);
    struct srv_aio_result result;
    CHECK(srv_aio_take(io,&result)<0 && errno==EAGAIN);
    CHECK(srv_aio_submit(io,SRV_AIO_READ,-1,copy,sizeof(copy),0,12)<0 && errno==EBADF);
    for (unsigned i=0;i<SRV_AIO_DEPTH-2;i++)
        CHECK(srv_aio_submit(io,SRV_AIO_WRITE,fd,payload,sizeof(payload),i*sizeof(payload),i)==0);
    CHECK(srv_aio_submit(io,SRV_AIO_SYNC,fd,NULL,0,0,SRV_AIO_DEPTH-2)==0);
    CHECK(srv_aio_submit(io,SRV_AIO_READ,fd,copy,sizeof(copy),sizeof(payload),SRV_AIO_DEPTH-1)==0);
    CHECK(srv_aio_submit(io,SRV_AIO_SYNC,fd,NULL,0,0,99)<0 && errno==EAGAIN);
    CHECK(close(fd)==0);
    CHECK(srv_aio_destroy(io)<0 && errno==EBUSY);
    struct srv_event e;
    for (unsigned i=0;i<SRV_AIO_DEPTH;i++) {
        CHECK(srv_event_wait(q,&e,1,3000)==1 && e.token==42 && e.events==POLLIN);
        CHECK(srv_aio_take(io,&result)==0 && result.token==i && result.error==0);
        CHECK(result.result==(i==SRV_AIO_DEPTH-2 ? 0 : (ssize_t)sizeof(payload)));
    }
    CHECK(!memcmp(copy,payload,sizeof(copy)) && srv_event_wait(q,&e,1,0)==0);
    fd=open("/fat/events.dat",O_RDONLY);
    CHECK(fd>=0 && srv_aio_submit(io,SRV_AIO_WRITE,fd,payload,sizeof(payload),0,100)==0);
    CHECK(srv_event_wait(q,&e,1,3000)==1);
    CHECK(srv_aio_take(io,&result)==0 && result.token==100 && result.result==-1 && result.error);
    CHECK(close(fd)==0 && srv_event_set(q,srv_aio_fd(io),0,0)==0);
    CHECK(srv_aio_destroy(io)==0);
    puts("events: ordered writes, sync, read, descriptor lifetime, errors and backpressure passed");
}

int main(void) {
    long q=srv_event_create();
    CHECK(q>0);
    readiness(q);
    children(q);
    file_io(q);
    cancel_wait(q);
    puts("events: ok");
    return 0;
}
