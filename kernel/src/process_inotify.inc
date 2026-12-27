/* Linux-compatible inotify descriptions. Descriptor aliases, including
 * inherited ones, share masks, pending records and nonblocking status. */
#include <srvros/vector_io.h>

static struct watch_stream *inotify_stream(uint64_t handle) {
    if(!handle || handle>WATCH_STREAMS) return NULL;
    struct watch_stream *s=&watch_streams[handle-1];
    return s->refs && !s->queue ? s : NULL;
}

static unsigned inotify_bytes(struct watch_stream *s) {
    return s->bytes+(s->overflow ? sizeof(struct inotify_event) : 0);
}

static void inotify_close(uint64_t handle) {
    uint64_t flags=process_irq_save();
    struct watch_stream *s=inotify_stream(handle);
    if(s) watch_unref(s);
    scheduler_wake_all(&fd_poll_wait_queue);
    process_irq_restore(flags);
}

int64_t process_inotify_init(struct process *p,uint64_t options) {
    if(!p || (options&~(uint64_t)(IN_CLOEXEC|IN_NONBLOCK))) return SRV_ERR_INVAL;
    uint64_t flags=process_irq_save();
    int64_t result=SRV_ERR_MFILE;
    for(unsigned i=0;i<PROCESS_MAX_OPEN_FILES;i++) {
        if(p->files[i].used) continue;
        struct watch_stream *s=watch_stream_new(NULL);
        if(!s) break;
        s->status_flags=(options&IN_NONBLOCK)?SRV_FD_NONBLOCK:0;
        p->files[i]=(struct process_file){.used=true,.type=PROCESS_FILE_INOTIFY,
            .handle=(uint64_t)(s-watch_streams)+1,.flags=(options&IN_CLOEXEC)?SRV_FD_CLOEXEC:0};
        result=i;
        break;
    }
    process_irq_restore(flags);
    return result;
}

int64_t process_inotify_add(struct process *p,uint64_t fd,const struct vfs_node *node,bool directory,uint64_t mask) {
    const uint64_t supported=IN_ALL_EVENTS|IN_ONLYDIR|IN_DONT_FOLLOW|IN_EXCL_UNLINK|
        IN_MASK_CREATE|IN_MASK_ADD|IN_ONESHOT;
    if(!(mask&IN_ALL_EVENTS) || (mask&~supported) || ((mask&IN_MASK_ADD) && (mask&IN_MASK_CREATE)))
        return SRV_ERR_INVAL;
    if(!directory && (mask&IN_ONLYDIR)) return SRV_ERR_NOTDIR;
    uint64_t flags=process_irq_save();
    struct process_file *f=process_file_at(p,fd);
    int64_t result=f?SRV_ERR_INVAL:SRV_ERR_BADF;
    if(!f || f->type!=PROCESS_FILE_INOTIFY) goto out;
    struct watch_stream *s=inotify_stream(f->handle);
    if(!s) goto out;
    uint32_t events=mask&(IN_ALL_EVENTS|IN_ONESHOT|IN_EXCL_UNLINK);
    const struct vfs_node *alias=node;
    do {
        const char *path=alias->path;
        uint32_t hash=watch_hash(path);
        for(struct path_watch *w=watch_index[hash%WATCH_BUCKETS];w;w=w->bucket_next) {
            if(w->stream!=s || w->hash!=hash) continue;
            const char *tail=watch_suffix(w->path,path);
            if(!tail || *tail) continue;
            if(mask&IN_MASK_CREATE) { result=SRV_ERR_EXIST;goto out; }
            w->mask=(mask&IN_MASK_ADD)?w->mask|events:events;
            result=w->id;
            goto out;
        }
        alias=alias->alias_next;
    } while(alias && alias!=node);
    result=watch_install(s,node->path,directory,events);
out:
    process_irq_restore(flags);
    return result;
}

int64_t process_inotify_remove(struct process *p,uint64_t fd,int64_t wd) {
    uint64_t flags=process_irq_save();
    struct process_file *f=process_file_at(p,fd);
    int64_t result=f?SRV_ERR_INVAL:SRV_ERR_BADF;
    if(f && f->type==PROCESS_FILE_INOTIFY) {
        struct watch_stream *s=inotify_stream(f->handle);
        for(struct path_watch *w=s?s->first:NULL;w;w=w->next) {
            if(w->id!=(uint64_t)wd) continue;
            inotify_ignore(w);
            result=0;
            break;
        }
    }
    process_irq_restore(flags);
    return result;
}

struct inotify_wait {
    struct process *owner;
    uint64_t fd,generation;
    struct watch_stream *stream;
};

static bool inotify_ready(void *arg) {
    struct inotify_wait *w=arg;
    return w->owner->file_generations[w->fd]!=w->generation || stream_ready(w->stream) ||
        process_signal_pending_current() || process_should_exit_current();
}

/* Commit complete records only, even if the header crosses an iovec. */
int64_t process_inotify_read(struct process *p,uint64_t fd,uint64_t length,
                             const struct srv_iovec *iov,uint64_t count,
                             bool (*copy)(void *,const void *,uint64_t)) {
    static const struct inotify_event overflow={.wd=-1,.mask=IN_Q_OVERFLOW};
    uint64_t flags=process_irq_save();
    int64_t result=SRV_ERR_BADF;
    struct process_file *f=process_file_at(p,fd);
    if(!f || f->type!=PROCESS_FILE_INOTIFY) goto done;
    struct watch_stream *s=inotify_stream(f->handle);
    if(!s) goto done;
    struct inotify_wait wait={p,fd,p->file_generations[fd],s};
    while(!stream_ready(s)) {
        if(s->status_flags&SRV_FD_NONBLOCK) { result=SRV_ERR_AGAIN; goto done; }
        process_irq_restore(flags);
        bool woke=scheduler_wait(&fd_poll_wait_queue,inotify_ready,&wait);
        flags=process_irq_save();
        if(p->file_generations[fd]!=wait.generation) goto done;
        if(!woke || process_signal_pending_current() || process_should_exit_current()) {
            result=SRV_ERR_INTR;
            goto done;
        }
    }
    uint64_t index=0,offset=0;
    result=0;
    /* Bound time spent copying with interrupts excluded. */
    for(unsigned batch=0;batch<64 && stream_ready(s);batch++) {
        struct watch_record *r=s->head;
        const void *source=r?(const void *)&r->linux_event:(const void *)&overflow;
        unsigned size=sizeof(overflow)+(r?r->linux_event.len:0);
        if(size>length-(uint64_t)result) {
            if(!result) result=SRV_ERR_INVAL;
            break;
        }
        for(unsigned copied=0;copied<size;) {
            while(index<count && offset==iov[index].length) { index++;offset=0; }
            if(index==count) goto fault;
            uint64_t part=iov[index].length-offset;
            if(part>size-copied) part=size-copied;
            if(!copy((uint8_t *)iov[index].base+offset,(const uint8_t *)source+copied,part))
                goto fault;
            copied+=part;
            offset+=part;
        }
        result+=size;
        if(r) watch_pop(s);
        else s->overflow=false;
    }
    goto done;
fault:
    if(!result) result=SRV_ERR_FAULT;
done:
    process_irq_restore(flags);
    return result;
}
