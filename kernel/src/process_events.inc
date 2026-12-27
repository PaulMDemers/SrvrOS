/* Persistent, level-triggered readiness on CPU0. All list, queue and
 * descriptor observations run with interrupts excluded. No allocations or
 * calls into a device driver on the producer path. Slot storage stays valid
 * across close while a waiter is parked. IDs are never reused. */
#define EVENT_QUEUES 64
#define EVENT_BUCKETS 128
struct event_watch {
    struct event_watch *next;
    struct event_queue *queue;
    uint64_t key, generation, token;
    uint16_t mask;
    bool queued;
};
struct event_queue {
    struct process *owner;
    uint64_t id, child_token;
    bool children, child_pending, watch_turn;
    struct watch_stream *stream;
    struct scheduler_wait_queue wait;
    unsigned head, count;
    uint16_t pending[PROCESS_MAX_OPEN_FILES];
    struct event_watch watch[PROCESS_MAX_OPEN_FILES];
};
static struct event_queue event_queues[EVENT_QUEUES];
static uint64_t event_serial;
static struct event_watch *event_index[EVENT_BUCKETS+1];

static unsigned event_bucket(uint64_t key) {
    /* Zero groups console, listeners, UDP and PTYs. Duplex pipes use UINT64_MAX. */
    return key ? 1 + key % EVENT_BUCKETS : 0;
}

static void event_enqueue(struct event_watch *w) {
    if(w->queued) return;
    struct event_queue *q=w->queue;
    w->queued=true;
    q->pending[(q->head+q->count++)%PROCESS_MAX_OPEN_FILES]=(uint16_t)(w-q->watch);
    if(q->wait.waiters) scheduler_wake_all(&q->wait);
}

static void event_notify(uint64_t key) {
    uint64_t flags=process_irq_save();
    for(struct event_watch *w=event_index[event_bucket(key)];w;w=w->next)
        if(w->key==key) event_enqueue(w);
    process_irq_restore(flags);
}

void process_tcp_wake(uint64_t handle) {
    event_notify(handle);
    scheduler_wake_all(&fd_poll_wait_queue);
}

static void event_interrupt(struct process *p) {
    uint64_t flags=process_irq_save();
    for(unsigned i=0;i<EVENT_QUEUES;i++)
        if(event_queues[i].owner==p && event_queues[i].wait.waiters)
            scheduler_wake_all(&event_queues[i].wait);
    process_irq_restore(flags);
}

/* Called after publishing a reapable child. Coalesce exits until the
 * consumer can drain waitpid(WNOHANG). No child pointer survives publication. */
static void event_child_exit(uint64_t parent) {
    if(!parent) return;
    uint64_t flags=process_irq_save();
    for(unsigned i=0;i<EVENT_QUEUES;i++) {
        struct event_queue *q=&event_queues[i];
        if(q->owner && q->children && q->owner->pid==parent) {
            q->child_pending=true;
            scheduler_wake_all(&q->wait);
        }
    }
    process_irq_restore(flags);
}

static void event_invalidate(struct process *p,uint64_t fd) {
    uint64_t flags=process_irq_save();
    for(unsigned i=0;i<EVENT_QUEUES;i++) {
        struct event_queue *q=&event_queues[i];
        if(q->owner==p && q->watch[fd].mask) event_enqueue(&q->watch[fd]);
    }
    process_irq_restore(flags);
}

static void event_remove(struct event_watch *w) {
    if(!w->mask) return;
    struct event_watch **link=&event_index[event_bucket(w->key)];
    while(*link!=w) link=&(*link)->next;
    *link=w->next;
    /* An existing pending index remains unique until popped. */
    w->mask=0;
    w->next=NULL;
}

static struct event_queue *event_lookup(struct process *,uint64_t);
#include "process_watch.inc"

static void event_release(struct event_queue *q) {
    watch_release(q);
    for(unsigned i=0;i<PROCESS_MAX_OPEN_FILES;i++) event_remove(&q->watch[i]);
    if(q->wait.waiters) scheduler_wake_all(&q->wait);
    q->owner=NULL;
    q->id=0;
}

static void event_retire(struct process *p) {
    for(unsigned i=0;i<EVENT_QUEUES;i++)
        if(event_queues[i].owner==p) event_release(&event_queues[i]);
}

static struct event_queue *event_lookup(struct process *p,uint64_t id) {
    if(!p || !id) return NULL;
    struct event_queue *q=&event_queues[id%EVENT_QUEUES];
    return q->owner==p && q->id==id ? q : NULL;
}

int64_t process_event_create(struct process *p) {
    if(!p) return SRV_ERR_INVAL;
    uint64_t flags=process_irq_save();
    int64_t result=SRV_ERR_NFILE;
    for(unsigned i=0;i<EVENT_QUEUES && event_serial<INT64_MAX;i++) {
        uint64_t id=++event_serial;
        struct event_queue *q=&event_queues[id%EVENT_QUEUES];
        if(q->owner || q->wait.waiters) continue;
        q->head=q->count=0;
        q->children=q->child_pending=q->watch_turn=false;
        for(unsigned j=0;j<PROCESS_MAX_OPEN_FILES;j++) q->watch[j].queued=false;
        q->owner=p;
        q->id=id;
        result=(int64_t)id;
        break;
    }
    process_irq_restore(flags);
    return result;
}

int64_t process_event_close(struct process *p,uint64_t id) {
    uint64_t flags=process_irq_save();
    struct event_queue *q=event_lookup(p,id);
    if(q) event_release(q);
    process_irq_restore(flags);
    return q ? 0 : SRV_ERR_BADF;
}

int64_t process_event_set(struct process *p,uint64_t id,uint64_t fd,uint64_t mask,uint64_t token) {
    if(fd!=UINT64_MAX && fd>=PROCESS_MAX_OPEN_FILES) return SRV_ERR_BADF;
    if(mask&~(uint64_t)(SRV_POLLIN|SRV_POLLOUT)) return SRV_ERR_INVAL;
    uint64_t flags=process_irq_save();
    struct event_queue *q=event_lookup(p,id);
    int64_t result=SRV_ERR_BADF;
    if(!q) goto out;
    if(fd==UINT64_MAX) {
        if(mask&SRV_POLLOUT) { result=SRV_ERR_INVAL; goto out; }
        q->children=mask!=0;
        if(!mask) q->child_pending=false;
        q->child_token=token;
        result=0;
        goto out;
    }
    struct event_watch *w=&q->watch[fd];
    if(!mask) {
        event_remove(w);
        result=0;
        goto out;
    }
    struct process_file *f=process_file_at(p,fd);
    if(!f || p->file_generations[fd]==UINT64_MAX) goto out;
    if(f->type==PROCESS_FILE_VFS || f->type==PROCESS_FILE_VFS_WRITE) {
        result=SRV_ERR_NOTSUP;
        goto out;
    }
    event_remove(w);
    w->queue=q;
    w->mask=mask;
    w->generation=p->file_generations[fd];
    w->token=token;
    /* TCP handles carry a high-bit type tag. Pipe handles are small
     * one-based slot indices. Aliases share a key but retain distinct fds. */
    switch(f->type) {
    case PROCESS_FILE_NET_CONNECTION:
    case PROCESS_FILE_PIPE_READ:
    case PROCESS_FILE_PIPE_WRITE: w->key=f->handle; break;
    case PROCESS_FILE_PIPE_DUPLEX: w->key=UINT64_MAX; break;
    case PROCESS_FILE_INOTIFY: w->key=UINT64_MAX-f->handle; break;
    default: w->key=0; break;
    }
    unsigned bucket=event_bucket(w->key);
    w->next=event_index[bucket];
    event_index[bucket]=w;
    event_enqueue(w); /* Sample already-ready sources, including modifications. */
    result=0;
out:
    process_irq_restore(flags);
    return result;
}

/* Visit the original candidates at most once. Requeue live levels at the
 * tail so batches smaller than the ready set rotate without starvation. */
static unsigned event_drain(struct event_queue *q,struct srv_event *out,unsigned capacity) {
    unsigned count=0;
    if(q->child_pending) {
        out[count++]=(struct srv_event){q->child_token,-1,SRV_POLLIN,0};
        q->child_pending=false;
    }
    /* With a single slot, alternate filesystem and descriptor levels. */
    bool files=watch_pending(q);
    if(files && count<capacity && (count+1<capacity || !q->watch_turn)) {
        out[count++]=(struct srv_event){0,SRV_WATCH_READY_FD,SRV_POLLIN,0};
        q->watch_turn=true;
        files=false;
    } else q->watch_turn=false;
    for(unsigned n=q->count;n && count<capacity;n--) {
        unsigned fd=q->pending[q->head];
        q->head=(q->head+1)%PROCESS_MAX_OPEN_FILES;
        q->count--;
        struct event_watch *w=&q->watch[fd];
        w->queued=false;
        if(!w->mask) continue;
        struct process_file *f=process_file_at(q->owner,fd);
        uint16_t ready;
        if(!f || q->owner->file_generations[fd]!=w->generation)
            ready=SRV_POLLNVAL;
        /* Like poll_one_ready(), sample input without consuming it. Both
         * keyboard and UART RX signal the key-zero group via poll_wake. */
        else if(f->type==PROCESS_FILE_STDIO && f->handle==0)
            ready=(keyboard_buffered_count() || serial_has_char()) ? w->mask&SRV_POLLIN : 0;
        else if(f->type==PROCESS_FILE_NET_CONNECTION || f->type==PROCESS_FILE_NET_LISTENER ||
                f->type==PROCESS_FILE_NET_UDP)
            ready=net_peek_events(f->handle,w->mask);
        else
            ready=process_file_poll(q->owner,fd,w->mask);
        if(!ready) continue;
        out[count++]=(struct srv_event){w->token,(int32_t)fd,ready,0};
        if(ready&SRV_POLLNVAL) event_remove(w);
        else event_enqueue(w);
    }
    if(files && count<capacity)
        out[count++]=(struct srv_event){0,SRV_WATCH_READY_FD,SRV_POLLIN,0};
    return count;
}

struct event_sleep { struct event_queue *queue; uint64_t id; };
static bool event_pending(void *arg) {
    struct event_sleep *s=arg;
    return s->queue->id!=s->id || s->queue->count || s->queue->child_pending || watch_pending(s->queue) ||
        process_should_exit_current() || process_signal_pending_current();
}

int64_t process_event_wait(struct process *p,uint64_t id,struct srv_event *out,
                           unsigned capacity,int64_t timeout) {
    if(!capacity || capacity>SRV_EVENT_BATCH || !out) return SRV_ERR_INVAL;
    uint64_t now=timer_monotonic_us(),end=UINT64_MAX;
    if(timeout>=0 && (uint64_t)timeout<=(UINT64_MAX-now)/1000) end=now+timeout*1000ull;
    for(;;) {
        uint64_t flags=process_irq_save();
        scheduler_io_set_user_safe(false);
        scheduler_io_wait();
        struct event_queue *q=event_lookup(p,id);
        int64_t result=SRV_ERR_BADF;
        if(q) {
            if(process_should_exit_current() || process_signal_pending_current()) result=SRV_ERR_INTR;
            else result=event_drain(q,out,capacity);
        }
        process_irq_restore(flags);
        if(result || !timeout) return result;
        uint64_t deadline=0;
        if(timeout>0) {
            now=timer_monotonic_us();
            if(now>=end) return 0;
            uint64_t ticks=timer_ticks(),left=end-now;
            uint64_t span=left/10000+(left%10000!=0);
            deadline=span>UINT64_MAX-ticks ? UINT64_MAX : ticks+span;
        }
        struct event_sleep sleep={q,id};
        if(!scheduler_wait_timeout(&q->wait,event_pending,&sleep,deadline)) scheduler_yield();
    }
}
