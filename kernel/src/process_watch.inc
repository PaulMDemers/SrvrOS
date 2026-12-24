/* CPU0 IF0 protects the path index and the shared record pool. No VFS
 * lookups or allocation on the producer path. Native and Linux consumers
 * have separate stream lifetimes and share matching and storage. */
#include <srvros/inotify.h>
#include <srvros/heap.h>
#define WATCH_STREAMS 32
#define WATCH_SLOTS 4096
#define WATCH_BUCKETS 2048
#define WATCH_RECORDS 4096

struct watch_record {
    struct watch_record *next;
    union {
        struct srv_watch_event native;
        struct {
            int32_t wd;
            uint32_t mask, cookie, len;
            char name[SRV_PATH_MAX];
        } linux_event;
    };
};
_Static_assert(sizeof(struct inotify_event)==16,"inotify wire header");
struct watch_stream {
    struct event_queue *queue; /* NULL for inotify descriptions */
    uint64_t refs, status_flags;
    struct path_watch *first;
    struct watch_record *head,*tail;
    unsigned count, bytes;
    int32_t last_wd;
    bool overflow;
};
struct path_watch {
    struct path_watch *bucket_next,*next,**prev;
    struct watch_stream *stream;
    uint64_t id;
    uint32_t mask,hash;
    bool directory,recursive;
    char path[SRV_PATH_MAX];
};
static struct watch_stream watch_streams[WATCH_STREAMS];
/* Allocate small contiguous blocks only during registration. The lists
 * recycle slots immediately. Last stream close returns blocks to the heap. */
#define WATCH_BLOCK 64u
static struct watch_record *record_blocks[WATCH_RECORDS/WATCH_BLOCK],*free_records;
static struct path_watch *watch_blocks[WATCH_SLOTS/WATCH_BLOCK],*free_watches,*watch_index[WATCH_BUCKETS];
static unsigned record_capacity,slots_used,watch_count,stream_count;
static uint64_t watch_serial;
static uint32_t move_cookie;

static struct path_watch *watch_at(unsigned index) {
    return &watch_blocks[index/WATCH_BLOCK][index%WATCH_BLOCK];
}

static bool watch_grow(void) {
    if(!free_watches && !(slots_used%WATCH_BLOCK) && !watch_blocks[slots_used/WATCH_BLOCK]) {
        struct path_watch *block=kmalloc(WATCH_BLOCK*sizeof(*block));
        if(!block) return false;
        watch_blocks[slots_used/WATCH_BLOCK]=block;
    }
    while(record_capacity<WATCH_RECORDS && record_capacity<stream_count*SRV_WATCH_DEPTH) {
        struct watch_record *block=kmalloc(WATCH_BLOCK*sizeof(*block));
        if(!block) return false;
        record_blocks[record_capacity/WATCH_BLOCK]=block;
        record_capacity+=WATCH_BLOCK;
        for(unsigned i=0;i<WATCH_BLOCK;i++) {
            block[i].next=free_records;
            free_records=&block[i];
        }
    }
    return true;
}

static void watch_pool_release(void) {
    for(unsigned i=0;i<WATCH_SLOTS/WATCH_BLOCK && watch_blocks[i];i++) {
        kfree(watch_blocks[i]);
        watch_blocks[i]=NULL;
    }
    while(record_capacity) {
        record_capacity-=WATCH_BLOCK;
        kfree(record_blocks[record_capacity/WATCH_BLOCK]);
    }
    slots_used=0;
    free_watches=NULL;
    free_records=NULL;
}

static bool stream_ready(const struct watch_stream *s) {
    return s && (s->head || s->overflow);
}
static bool watch_pending(const struct event_queue *q) { return stream_ready(q->stream); }

static struct watch_stream *watch_stream_new(struct event_queue *q) {
    for(unsigned i=0;i<WATCH_STREAMS;i++) {
        struct watch_stream *s=&watch_streams[i];
        if(!s->refs) {
            *s=(struct watch_stream){.queue=q,.refs=1};
            stream_count++;
            return s;
        }
    }
    return NULL;
}

static void watch_wake(struct watch_stream *s) {
    if(s->queue) {
        if(s->queue->wait.waiters) scheduler_wake_all(&s->queue->wait);
    } else {
        event_notify(UINT64_MAX-(uint64_t)(s-watch_streams+1));
        scheduler_wake_all(&fd_poll_wait_queue);
    }
}

static void watch_overflow(struct watch_stream *s) {
    if(!s->overflow) {
        s->overflow=true;
        watch_wake(s);
    }
}

static struct watch_record *watch_reserve(struct watch_stream *s) {
    if(s->overflow) return NULL;
    if(s->count==SRV_WATCH_DEPTH || !free_records) {
        watch_overflow(s);
        return NULL;
    }
    struct watch_record *r=free_records;
    free_records=r->next;
    r->next=NULL;
    if(s->tail) s->tail->next=r;
    else s->head=r;
    s->tail=r;
    s->count++;
    return r;
}

static void watch_pop(struct watch_stream *s) {
    struct watch_record *r=s->head;
    if(!s->queue) s->bytes-=16+r->linux_event.len;
    s->head=r->next;
    if(!s->head) s->tail=NULL;
    s->count--;
    r->next=free_records;
    free_records=r;
}

static uint32_t watch_hash(const char *path) {
    uint32_t hash=0;
    while(*path) hash=hash*33u+(uint8_t)*path++;
    return hash;
}
static void watch_index_add(struct path_watch *w) {
    w->hash=watch_hash(w->path);
    struct path_watch **link=&watch_index[w->hash%WATCH_BUCKETS];
    w->bucket_next=*link;
    *link=w;
}
static void watch_index_remove(struct path_watch *w) {
    if(!w->path[0]) return;
    struct path_watch **link=&watch_index[w->hash%WATCH_BUCKETS];
    while(*link!=w) link=&(*link)->bucket_next;
    *link=w->bucket_next;
}

static void watch_free(struct path_watch *w) {
    watch_index_remove(w);
    *w->prev=w->next;
    if(w->next) w->next->prev=w->prev;
    w->stream=NULL;
    w->next=free_watches;
    free_watches=w;
    watch_count--;
}

static void watch_unref(struct watch_stream *s) {
    if(--s->refs) return;
    while(s->first) watch_free(s->first);
    while(s->head) watch_pop(s);
    s->queue=NULL;
    if(!--stream_count) watch_pool_release();
}

static void watch_release(struct event_queue *q) {
    if(q->stream) watch_unref(q->stream);
    q->stream=NULL;
}

/* Return a suffix at a component boundary, empty for the entry itself. */
static const char *watch_suffix(const char *root,const char *path) {
    if(!*root) return NULL;
    if(root[0]=='/' && !root[1]) return path+1;
    while(*root && *root==*path) { root++; path++; }
    if(*root || (*path && *path!='/')) return NULL;
    return *path ? path+1 : path;
}

static const char *watch_leaf(const char *path) {
    const char *leaf=path;
    for(;*path;path++) if(*path=='/') leaf=path+1;
    return leaf;
}

static unsigned watch_length(const char *path) {
    unsigned n=0;
    while(path[n]) n++;
    return n;
}

static int64_t watch_install(struct watch_stream *s,const char *path,bool directory,uint32_t mask) {
    unsigned n=watch_length(path);
    if(n>=SRV_PATH_MAX) return SRV_ERR_NAMETOOLONG;
    if((!free_watches && slots_used==WATCH_SLOTS) ||
       (s->queue ? watch_serial==INT64_MAX : s->last_wd==INT32_MAX)) return SRV_ERR_NOSPC;
    if(!watch_grow()) return SRV_ERR_NOMEM;
    struct path_watch *w=free_watches;
    if(w) free_watches=w->next;
    else w=watch_at(slots_used++);
    w->stream=s;
    w->directory=directory;
    w->recursive=s->queue && (mask&SRV_WATCH_RECURSIVE);
    w->mask=mask;
    w->id=s->queue ? ++watch_serial : (uint64_t)++s->last_wd;
    __builtin_memcpy(w->path,path,n+1);
    w->prev=&s->first;
    w->next=s->first;
    if(s->first) s->first->prev=&w->next;
    s->first=w;
    watch_index_add(w);
    watch_count++;
    return (int64_t)w->id;
}

static void watch_emit(struct path_watch *w,uint32_t kind,const char *name) {
    struct watch_stream *s=w->stream;
    if(kind==SRV_WATCH_ATTRIB) kind=SRV_WATCH_CHANGE;
    if(kind==SRV_WATCH_UNMOUNT) kind=SRV_WATCH_DELETE;
    if(kind>=SRV_WATCH_OVERFLOW) return;
    unsigned n=watch_length(name);
    if(n>=SRV_PATH_MAX) { watch_overflow(s);return; }
    struct watch_record *r=watch_reserve(s);
    if(!r) return;
    r->native=(struct srv_watch_event){.watch=w->id,.kind=kind};
    __builtin_memcpy(r->native.name,name,n);
    if(s->count==1) watch_wake(s);
}

static void inotify_emit(struct path_watch *w,uint32_t mask,uint32_t cookie,const char *name) {
    struct watch_stream *s=w->stream;
    unsigned n=watch_length(name);
    unsigned len=n ? (n+16u)&~15u : 0;
    if(len>SRV_PATH_MAX) { watch_overflow(s);return; }
    /* Linux merges consecutive identical unread events. */
    struct watch_record *r=s->tail;
    if(r && r->linux_event.wd==(int32_t)w->id && r->linux_event.mask==mask &&
       r->linux_event.cookie==cookie && r->linux_event.len==len &&
       (!n || !__builtin_memcmp(r->linux_event.name,name,n+1))) return;
    r=watch_reserve(s);
    if(!r) return;
    r->linux_event.wd=(int32_t)w->id;
    r->linux_event.mask=mask;
    r->linux_event.cookie=cookie;
    r->linux_event.len=len;
    if(len) {
        __builtin_memcpy(r->linux_event.name,name,n);
        __builtin_memset(r->linux_event.name+n,0,len-n);
    }
    s->bytes+=16+len;
    if(s->count==1) watch_wake(s);
}

static void inotify_ignore(struct path_watch *w) {
    inotify_emit(w,IN_IGNORED,0,"");
    watch_free(w);
}

static void watch_match(struct path_watch *w,const char *path,uint32_t kind,bool dir,uint32_t cookie) {
    const char *name=watch_suffix(w->path,path);
    if(!name) return;
    bool self=!*name;
    if(kind&FS_WATCH_SELF) {
        if(!self) return;
        kind&=~FS_WATCH_SELF;
    }
    if(!self) {
        if(!w->directory) return;
        if(!w->recursive)
            for(const char *c=name;*c;c++) if(*c=='/') return;
    }
    if(w->stream->queue) {
        watch_emit(w,kind,self?watch_leaf(path):name);
        return;
    }
    uint32_t mask;
    switch(kind) {
    case SRV_WATCH_CHANGE: mask=IN_MODIFY;break;
    case SRV_WATCH_ATTRIB: mask=IN_ATTRIB;break;
    case SRV_WATCH_CREATE: mask=IN_CREATE;break;
    case SRV_WATCH_OPEN: mask=IN_OPEN;break;
    case SRV_WATCH_ACCESS: mask=IN_ACCESS;break;
    case SRV_WATCH_CLOSE_WRITE: mask=IN_CLOSE_WRITE;break;
    case SRV_WATCH_CLOSE_READ: mask=IN_CLOSE_NOWRITE;break;
    case SRV_WATCH_FROM: mask=self?IN_MOVE_SELF:IN_MOVED_FROM;break;
    case SRV_WATCH_TO: mask=self?IN_DELETE_SELF:IN_MOVED_TO;break;
    case SRV_WATCH_DELETE: mask=self?IN_DELETE_SELF:IN_DELETE;break;
    case SRV_WATCH_UNMOUNT: mask=IN_UNMOUNT;break;
    default: return;
    }
    if(!(w->mask&mask) && mask!=IN_UNMOUNT) return;
    inotify_emit(w,mask|(dir?IN_ISDIR:0),mask&IN_MOVE?cookie:0,name);
    if(w->mask&IN_ONESHOT) inotify_ignore(w);
}

/* Hash each component once. Unrelated siblings cost no path scan. */
static void watch_deliver(const char *path,uint32_t kind,bool dir,uint32_t cookie) {
    uint32_t hash=0;
    for(unsigned i=0;i+1<SRV_PATH_MAX && path[i];i++) {
        hash=hash*33u+(uint8_t)path[i];
        if(i && path[i+1] && path[i+1]!='/') continue;
        struct path_watch *next;
        for(struct path_watch *w=watch_index[hash%WATCH_BUCKETS];w;w=next) {
            next=w->bucket_next;
            if(w->hash==hash && w->path[i+1]==0 && !__builtin_memcmp(w->path,path,i+1))
                watch_match(w,path,kind,dir,cookie);
        }
    }
}

static void watch_detach(struct path_watch *w) {
    if(!w->stream->queue) inotify_ignore(w);
    else { watch_index_remove(w); w->path[0]=0; }
}

static void watch_rebase(struct path_watch *w,const char *destination,const char *tail) {
    unsigned n=watch_length(destination),length=watch_length(tail);
    if(n+(length ? length+1 : 0)>=sizeof(w->path)) {
        watch_overflow(w->stream);
        watch_detach(w);
        return;
    }
    watch_index_remove(w);
    if(length) {
        __builtin_memmove(w->path+n+1,tail,length+1);
        w->path[n]='/';
    } else w->path[n]=0;
    __builtin_memcpy(w->path,destination,n);
    watch_index_add(w);
}

static void watch_retarget(const char *path,const char *destination,bool dir,bool unmount) {
    /* Only a directory move or unmount can affect descendant watches. */
    struct path_watch *w=watch_index[watch_hash(path)%WATCH_BUCKETS];
    for(unsigned i=0;dir ? i<slots_used : w!=NULL;i++) {
        struct path_watch *candidate=dir?watch_at(i):w;
        if(!dir) w=w->bucket_next;
        if(!candidate->stream || !candidate->path[0]) continue;
        const char *tail=watch_suffix(path,candidate->path);
        if(!tail || (!dir && *tail)) continue;
        if(*tail && candidate->stream->queue)
            watch_emit(candidate,destination?SRV_WATCH_FROM:SRV_WATCH_DELETE,watch_leaf(candidate->path));
        if(*tail && unmount && !candidate->stream->queue)
            inotify_emit(candidate,IN_UNMOUNT,0,"");
        if(destination) watch_rebase(candidate,destination,tail);
        else watch_detach(candidate);
    }
}

void process_watch_publish(const char *path,uint32_t kind,const char *destination) {
    if(!path || path[0]!='/') return;
    bool dir=(kind&SRV_WATCH_DIRECTORY)!=0;
    kind&=~SRV_WATCH_DIRECTORY;
    uint64_t flags=process_irq_save();
    if(watch_count && kind==FS_WATCH_REBIND) {
        watch_retarget(path,destination,false,false);
    } else if(watch_count) {
        if(destination && !++move_cookie) move_cookie++;
        watch_deliver(path,kind,dir,move_cookie);
        if(destination) {
            watch_deliver(destination,SRV_WATCH_TO,dir,move_cookie);
            watch_retarget(destination,NULL,dir,false);
            watch_retarget(path,destination,dir,false);
        } else if(kind==SRV_WATCH_DELETE || kind==SRV_WATCH_UNMOUNT)
            watch_retarget(path,NULL,dir,kind==SRV_WATCH_UNMOUNT);
    }
    process_irq_restore(flags);
}

int64_t process_watch_add(struct process *p,uint64_t id,const char *path,bool directory,uint64_t options) {
    if(!path || path[0]!='/' || (options&~(uint64_t)SRV_WATCH_RECURSIVE)) return SRV_ERR_INVAL;
    uint64_t flags=process_irq_save();
    struct event_queue *q=event_lookup(p,id);
    int64_t result=SRV_ERR_BADF;
    if(q) {
        if(!q->stream) q->stream=watch_stream_new(q);
        result=q->stream ? watch_install(q->stream,path,directory,options) : SRV_ERR_NOSPC;
        if(result<0 && q->stream && !q->stream->first) watch_release(q);
    }
    process_irq_restore(flags);
    return result;
}

int64_t process_watch_remove(struct process *p,uint64_t id,uint64_t watch) {
    uint64_t flags=process_irq_save();
    struct event_queue *q=event_lookup(p,id);
    int64_t result=q ? SRV_ERR_NOENT : SRV_ERR_BADF;
    if(q && q->stream) {
        struct watch_stream *s=q->stream;
        for(struct path_watch *w=s->first;w;w=w->next) {
            if(w->id!=watch) continue;
            watch_free(w);
            result=0;
            break;
        }
        if(!s->first) watch_release(q);
        else if(!result) {
            struct watch_record **link=&s->head;
            s->tail=NULL;
            while(*link) {
                struct watch_record *r=*link;
                if(r->native.watch==watch) {
                    *link=r->next;
                    r->next=free_records;
                    free_records=r;
                    s->count--;
                } else { s->tail=r; link=&r->next; }
            }
        }
    }
    process_irq_restore(flags);
    return result;
}

int64_t process_watch_next(struct process *p,uint64_t id,void *dest,
                           bool (*copy)(void *,const void *,uint64_t)) {
    static const struct srv_watch_event overflow={.kind=SRV_WATCH_OVERFLOW};
    uint64_t flags=process_irq_save();
    struct event_queue *q=event_lookup(p,id);
    int64_t result=q ? 0 : SRV_ERR_BADF;
    if(q && watch_pending(q)) {
        struct watch_stream *s=q->stream;
        const struct srv_watch_event *e=s->head ? &s->head->native : &overflow;
        result=SRV_ERR_FAULT;
        if(copy(dest,e,sizeof(*e))) {
            if(s->head) watch_pop(s);
            else s->overflow=false;
            result=1;
        }
    }
    process_irq_restore(flags);
    return result;
}
