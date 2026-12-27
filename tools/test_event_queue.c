/* Exercise the actual queue against counted readiness sources. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <srvros/process.h>
#include <srvros/filesystem.h>
#include <srvros/scheduler.h>
#include <srvros/net.h>
#include <srvros/timer.h>

struct process {
    uint64_t pid, file_generations[PROCESS_MAX_OPEN_FILES];
    struct process_file files[PROCESS_MAX_OPEN_FILES];
};
static struct process owner={.pid=7}, foreign={.pid=8};
static unsigned probes;
static bool readable, serial_ready;
static uint64_t buffered;
uint64_t keyboard_buffered_count(void) { return buffered; }
bool serial_has_char(void) { return serial_ready; }
static uint64_t pending_key;
static struct scheduler_wait_queue fd_poll_wait_queue;
static uint64_t process_irq_save(void) { return 0; }
static void process_irq_restore(uint64_t flags) { (void)flags; }
#include "../kernel/src/process_events.inc"
#include "../kernel/src/process_inotify.inc"

static int allocations;
static int fail_after=-1;
void *kmalloc(size_t n) {
    if(!fail_after) return NULL;
    if(fail_after>0) fail_after--;
    void *block=malloc(n);
    assert(block);
    allocations++;
    return block;
}
void kfree(void *p) { assert(p && allocations>0); allocations--;free(p); }
bool scheduler_wait(struct scheduler_wait_queue *q,scheduler_wait_condition_fn fn,void *arg) {
    (void)q;(void)fn;(void)arg;
    assert(0);return false;
}

struct process_file *process_file_at(struct process *p,uint64_t fd) {
    return fd<PROCESS_MAX_OPEN_FILES && p->files[fd].used ? &p->files[fd] : NULL;
}
uint16_t net_peek_events(uint64_t handle,uint16_t mask) {
    assert(handle && mask==SRV_POLLIN);
    probes++;
    return readable ? SRV_POLLIN : 0;
}
uint16_t process_file_poll(struct process *p,int64_t fd,uint16_t mask) {
    (void)p;(void)fd;(void)mask;
    assert(0);
    return 0;
}
uint64_t timer_monotonic_us(void) { return 1000; }
uint64_t timer_ticks(void) { return 1; }
void scheduler_wake_all(struct scheduler_wait_queue *q) { q->waiters=0; }
void scheduler_io_set_user_safe(bool safe) { assert(!safe); }
void scheduler_io_wait(void) {}
bool process_should_exit_current(void) { return false; }
bool process_signal_pending_current(void) { return false; }
void scheduler_yield(void) { assert(0); }
bool scheduler_wait_timeout(struct scheduler_wait_queue *q,scheduler_wait_condition_fn fn,
                            void *arg,uint64_t deadline) {
    assert(!deadline && pending_key && !fn(arg));
    /* One edge between empty observation and atomic waiter enrollment. */
    q->waiters=1;
    readable=true;
    process_tcp_wake(pending_key);
    pending_key=0;
    assert(!q->waiters && fn(arg));
    return true;
}

static bool copy_record(void *out,const void *record,uint64_t length) {
    if(!out) return false;
    assert(length==sizeof(struct srv_watch_event) || length==32 || length==16);
    memcpy(out,record,length);
    return true;
}

static void expect(long q,uint64_t watch,uint32_t kind,const char *name) {
    struct srv_watch_event e;
    assert(process_watch_next(&owner,q,&e,copy_record)==1);
    assert(e.watch==watch && e.kind==kind && !e.reserved && !strcmp(e.name,name));
}

static void filesystem_events(void) {
    long q=process_event_create(&owner);
    long shallow=process_watch_add(&owner,q,"/a",true,0);
    long tree=process_watch_add(&owner,q,"/a",true,SRV_WATCH_RECURSIVE);
    long file=process_watch_add(&owner,q,"/a/b/doc",false,0);
    assert(shallow>0 && tree>shallow && file>tree);
    assert(process_watch_add(&foreign,q,"/a",true,0)==SRV_ERR_BADF);
    assert(process_watch_add(&owner,q,"/a",true,2)==SRV_ERR_INVAL);
    struct srv_event e;
    process_watch_publish("/ab/other",SRV_WATCH_CREATE,NULL);
    assert(!process_event_wait(&owner,q,&e,1,0));
    process_watch_publish("/a/b/doc",SRV_WATCH_CHANGE,NULL);
    assert(process_event_wait(&owner,q,&e,1,0)==1 && e.fd==SRV_WATCH_READY_FD);
    assert(process_watch_next(&foreign,q,NULL,copy_record)==SRV_ERR_BADF);
    assert(process_watch_next(&owner,q,NULL,copy_record)==SRV_ERR_FAULT);
    expect(q,tree,SRV_WATCH_CHANGE,"b/doc");
    expect(q,file,SRV_WATCH_CHANGE,"doc");
    process_watch_publish("/a/b",SRV_WATCH_FROM|SRV_WATCH_DIRECTORY,"/a/longer");
    assert(!process_watch_remove(&owner,q,shallow));
    expect(q,tree,SRV_WATCH_FROM,"b");
    expect(q,tree,SRV_WATCH_TO,"longer");
    expect(q,file,SRV_WATCH_FROM,"doc");
    process_watch_publish("/a/longer/doc",SRV_WATCH_DELETE,NULL);
    process_watch_publish("/a/longer/doc",SRV_WATCH_CREATE,NULL);
    expect(q,tree,SRV_WATCH_DELETE,"longer/doc");
    expect(q,file,SRV_WATCH_DELETE,"doc");
    expect(q,tree,SRV_WATCH_CREATE,"longer/doc");
    assert(!process_event_wait(&owner,q,&e,1,0));
    for(unsigned i=0;i<SRV_WATCH_DEPTH+2;i++)
        process_watch_publish("/a/x",SRV_WATCH_CHANGE,NULL);
    for(unsigned i=0;i<SRV_WATCH_DEPTH;i++) expect(q,tree,SRV_WATCH_CHANGE,"x");
    expect(q,0,SRV_WATCH_OVERFLOW,"");
    process_watch_publish("/a/y",SRV_WATCH_CHANGE,NULL);
    expect(q,tree,SRV_WATCH_CHANGE,"y");
    assert(!process_event_close(&owner,q) && !watch_count);
    puts("watch: PASS recursion, rename, delete, ownership, copy retry and overflow");
}

static void large_tree(void) {
    long q=process_event_create(&owner);
    fail_after=2;
    assert(process_watch_add(&owner,q,"/",true,0)==SRV_ERR_NOMEM);
    assert(!allocations && !watch_count && !stream_count);
    fail_after=-1;
    long fd=process_inotify_init(&owner,IN_NONBLOCK);
    assert(fd>=0);
    struct watch_stream *s=inotify_stream(owner.files[fd].handle);
    char path[64];
    for(unsigned i=0;i<WATCH_SLOTS;i++) {
        snprintf(path,sizeof(path),"/tree/shop%u",i);
        assert(process_inotify_add(&owner,fd,&(struct vfs_node){.path=path},true,IN_CREATE)==(long)i+1);
    }
    assert(process_inotify_add(&owner,fd,&(struct vfs_node){.path="/full"},true,IN_CREATE)==SRV_ERR_NOSPC);
    assert(process_watch_add(&owner,q,"/full",true,0)==SRV_ERR_NOSPC);
    assert(process_inotify_add(&owner,fd,&(struct vfs_node){.path="/tree/shop10"},true,IN_CREATE)==11);
    fail_after=0;
    for(unsigned i=0;i<SRV_WATCH_DEPTH+2;i++) {
        snprintf(path,sizeof(path),"/tree/shop%u/sale",i*3);
        process_watch_publish(path,SRV_WATCH_CREATE,NULL);
    }
    assert(inotify_bytes(s)==32*SRV_WATCH_DEPTH+16);
    _Alignas(16) unsigned char bytes[32];
    struct srv_iovec v={.base=NULL,.length=sizeof(bytes)};
    assert(process_inotify_read(&owner,fd,sizeof(bytes),&v,1,copy_record)==SRV_ERR_FAULT);
    v.base=bytes;
    struct inotify_event *e=(void *)bytes;
    for(unsigned i=0;i<SRV_WATCH_DEPTH;i++) {
        assert(process_inotify_read(&owner,fd,sizeof(bytes),&v,1,copy_record)==32);
        assert(e->wd==(int)(i*3+1) && e->mask==IN_CREATE && !e->cookie && e->len==16);
        assert(!strcmp(e->name,"sale"));
    }
    assert(process_inotify_read(&owner,fd,sizeof(bytes),&v,1,copy_record)==16);
    assert(e->wd==-1 && e->mask==IN_Q_OVERFLOW && !e->len);
    assert(process_inotify_read(&owner,fd,sizeof(bytes),&v,1,copy_record)==SRV_ERR_AGAIN);
    process_watch_publish("/tree/shop4095/last",SRV_WATCH_CREATE,NULL);
    assert(process_inotify_read(&owner,fd,sizeof(bytes),&v,1,copy_record)==32);
    assert(e->wd==WATCH_SLOTS && !strcmp(e->name,"last"));
    inotify_close(owner.files[fd].handle);
    owner.files[fd]=(struct process_file){0};
    assert(!process_event_close(&owner,q) && !allocations && !watch_count && !stream_count);
    fail_after=-1;
    puts("inotify: PASS 4096 paths, 1024 events, overflow recovery, allocation failure and release");
}

int main(void) {
    /* A duplicated console descriptor must stay quiet between keystrokes.
     * An unrelated wake cannot manufacture input, and peeking is repeatable. */
    long console=process_event_create(&owner);
    struct srv_event input;
    owner.files[7]=(struct process_file){.used=true,.type=PROCESS_FILE_STDIO,.handle=0};
    assert(!process_event_set(&owner,console,7,SRV_POLLIN,42));
    assert(!process_event_wait(&owner,console,&input,1,0));
    event_notify(0);
    assert(!process_event_wait(&owner,console,&input,1,0));
    buffered=1;
    event_notify(0);
    assert(process_event_wait(&owner,console,&input,1,0)==1 && input.fd==7 && input.token==42);
    assert(process_event_wait(&owner,console,&input,1,0)==1 && input.events==SRV_POLLIN);
    buffered=0;
    assert(!process_event_wait(&owner,console,&input,1,0));
    serial_ready=true;
    event_notify(0);
    assert(process_event_wait(&owner,console,&input,1,0)==1 && input.events==SRV_POLLIN);
    assert(!process_event_set(&owner,console,7,0,0));
    assert(!process_event_wait(&owner,console,&input,1,0));
    serial_ready=false;
    assert(!process_event_close(&owner,console));
    filesystem_events();
    large_tree();
    struct srv_event e[SRV_EVENT_BATCH];
    long id=process_event_create(&owner);
    assert(id>0 && process_event_close(&foreign,id)==SRV_ERR_BADF);
    for(unsigned i=0;i<PROCESS_MAX_OPEN_FILES;i++) {
        owner.files[i]=(struct process_file){.used=true,.type=PROCESS_FILE_NET_CONNECTION,.handle=i+1};
        assert(process_event_set(&owner,id,i,SRV_POLLIN,i+10)==0);
    }
    assert(process_event_wait(&owner,id,e,1,0)==0 && probes==PROCESS_MAX_OPEN_FILES);
    probes=0;
    for(unsigned i=0;i<100;i++) process_tcp_wake(1+EVENT_BUCKETS);
    assert(process_event_wait(&owner,id,e,1,0)==0 && !probes);
    pending_key=90;
    assert(process_event_wait(&owner,id,e,1,-1)==1 && e[0].fd==89 && probes==1);
    for(unsigned i=0;i<100;i++) process_tcp_wake(90);
    assert(process_event_wait(&owner,id,e,64,0)==1 && e[0].token==99 && probes==2);
    readable=false;
    assert(process_event_wait(&owner,id,e,64,0)==0 && probes==3);
    event_invalidate(&owner,89);
    owner.file_generations[89]++;
    assert(process_event_wait(&owner,id,e,1,0)==1 && e[0].events==SRV_POLLNVAL && probes==3);
    assert(!process_event_set(&owner,id,UINT64_MAX,SRV_POLLIN,23));
    event_child_exit(foreign.pid);
    assert(!process_event_wait(&owner,id,e,1,0));
    event_child_exit(owner.pid);
    event_child_exit(owner.pid);
    assert(process_event_wait(&owner,id,e,1,0)==1 && e[0].fd==-1 && e[0].token==23);
    assert(!process_event_wait(&owner,id,e,1,0));
    readable=true;
    for(unsigned i=0;i<PROCESS_MAX_OPEN_FILES;i++)
        assert(!process_event_set(&owner,id,i,SRV_POLLIN,i));
    for(unsigned batch=0;batch<4;batch++) {
        assert(process_event_wait(&owner,id,e,SRV_EVENT_BATCH,0)==SRV_EVENT_BATCH);
        for(unsigned i=0;i<SRV_EVENT_BATCH;i++)
            assert(e[i].token==(batch*SRV_EVENT_BATCH+i)%PROCESS_MAX_OPEN_FILES);
    }
    assert(process_watch_add(&owner,id,"/",true,0)>0);
    process_watch_publish("/item",SRV_WATCH_CREATE,NULL);
    assert(process_event_wait(&owner,id,e,1,0)==1 && e->fd==SRV_WATCH_READY_FD);
    assert(process_event_wait(&owner,id,e,1,0)==1 && e->fd>=0);
    event_interrupt(&owner);
    event_retire(&owner);
    assert(!watch_count);
    for(unsigned i=0;i<=EVENT_BUCKETS;i++) assert(!event_index[i]);
    for(unsigned i=0;i<EVENT_QUEUES+1;i++) {
        long next=process_event_create(&owner);
        assert(next>id && !process_event_close(&owner,next));
    }
    assert(process_event_wait(&owner,id,e,1,0)==SRV_ERR_BADF);
    puts("event-queue: PASS targeted TCP, coalescing, enrollment race, generations, child exits and retirement");
}
