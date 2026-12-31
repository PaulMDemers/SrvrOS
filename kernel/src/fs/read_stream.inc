/* Shared by FAT, ext and ISO 9660. Entries and volume claims remain
 * live under an exclusive stream lease until close. All public callbacks
 * run in the same storage window as other filesystem operations. */
#include <srvros/syscall_numbers.h>
struct range_reader {
    uint64_t token;
    const struct vfs_node *node;
    unsigned index,cluster;
    bool writing,failed;
};
static struct range_reader readers[SRV_FILE_STREAM_GLOBAL_MAX];
static uint64_t next_reader=1;
static unsigned active_readers;
static struct range_reader *reader_get(uint64_t token) {
    if(token) for(unsigned i=0;i<SRV_FILE_STREAM_GLOBAL_MAX;i++)
        if(readers[i].token==token) return readers+i;
    return NULL;
}
static bool reader_busy(const char *path,bool subtree) {
    if(!active_readers || !path) return false;
    const struct vfs_node *node=vfs_lookup(path);
    for(unsigned i=0;i<SRV_FILE_STREAM_GLOBAL_MAX;i++) {
        const struct vfs_node *n=readers[i].node;
        if(!n) continue;
        if(node && node->read_all==read_all && same_file(n->private_data,node->private_data)) return true;
        if(subtree && under(n->path,path)) return true;
    }
    return false;
}
static int64_t reader_open(const char *path) {
    struct fs_scope scope;
    if(!path || !fs_scope_enter(&scope)) return SRV_ERR_BUSY;
    const struct vfs_node *n=vfs_lookup(path);
    int64_t result=SRV_ERR_NOENT;
    if(n && n->read_all==read_all) {
        const struct entry *e=n->private_data;
        struct volume *v=e->volume;
        if(v->failed || !v->ready || !block_device_online(v->device)) result=SRV_ERR_IO;
        else if(v->active || reader_busy(n->path,false) || process_has_open_vfs_prefix(n->path))
            result=SRV_ERR_BUSY;
        else if(next_reader>INT64_MAX) result=SRV_ERR_OVERFLOW;
        else {
            result=SRV_ERR_NFILE;
            for(unsigned i=0;i<SRV_FILE_STREAM_GLOBAL_MAX;i++) if(!readers[i].node) {
                readers[i]=(struct range_reader){.token=next_reader++,.node=n};
                active_readers++;result=readers[i].token;break;
            }
        }
    } else if(n) result=SRV_ERR_NOTSUP;
    fs_scope_leave(&scope);
    return result;
}
static int64_t reader_pread(uint64_t token,void *buffer,uint64_t count,uint64_t pos) {
    if(count>SRV_FILE_STREAM_CHUNK || (!buffer && count) || pos>UINT64_MAX-count) return SRV_ERR_INVAL;
    struct fs_scope scope;
    if(!fs_scope_enter(&scope)) return SRV_ERR_BUSY;
    struct range_reader *h=reader_get(token);
    int64_t result=SRV_ERR_BADF;
    if(h && !h->writing) {
        const struct entry *e=h->node->private_data;
        struct volume *v=e->volume;
        if(v->failed || !v->ready || !block_device_online(v->device)) result=SRV_ERR_IO;
        else if(v->active) result=SRV_ERR_BUSY;
        else if(pos>=h->node->size || !count) result=0;
        else {
            if(count>h->node->size-pos) count=h->node->size-pos;
            v->active=true;
            bool ok=read_range(e,buffer,pos,count,&h->index,&h->cluster);
            v->active=false;
            result=ok && block_device_online(v->device)?(int64_t)count:SRV_ERR_IO;
        }
    }
    fs_scope_leave(&scope);
    return result;
}
static int64_t reader_stat(uint64_t token,struct srv_file_stream_stat *info) {
    struct range_reader *h=reader_get(token);
    if(!h || !info) return SRV_ERR_BADF;
    const struct vfs_node *n=h->node;
    const struct vfs_metadata *m=&n->metadata;
    *info=(struct srv_file_stream_stat){.device=vfs_node_device(n),.abi_version=SRV_ABI_VERSION,.struct_size=sizeof(*info),
        .size=n->size,.type=n->type,.inode=m->inode,.mode=m->mode,.nlink=m->nlink,
        .uid=m->uid,.gid=m->gid,.atime=m->atime,.mtime=m->mtime,.ctime=m->ctime,
        .blksize=4096,.blocks=(n->size+511)/512};
    return 0;
}
#ifdef VOLUME_STREAM_WRITES
static bool can_write(struct volume *);
static int64_t stream_new(struct volume *,char *,unsigned,uint64_t,uint64_t);
static int64_t stream_extend(struct range_reader *,struct entry *,const uint8_t *,unsigned);

static int64_t stream_create(const char *path,uint64_t mode,uint64_t uid,uint64_t gid) {
    if(!path || length(path)>=SRV_PATH_MAX || (mode&~07777ull)) return SRV_ERR_INVAL;
    struct fs_scope scope;
    if(!fs_scope_enter(&scope)) return SRV_ERR_BUSY;
    int64_t result=SRV_ERR_NOTSUP;
    char name[SRV_PATH_MAX];
    copy(name,path);
    for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++) {
        struct volume *v=mounts+i;
        if(!v->ready || !under(name,v->path)) continue;
        if(!v->writable) break;
        if(!can_write(v)) { result=SRV_ERR_IO;break; }
        if(v->active || process_has_open_vfs_prefix(name)) { result=SRV_ERR_BUSY;break; }
        if(next_reader>INT64_MAX) { result=SRV_ERR_OVERFLOW;break; }
        result=SRV_ERR_NFILE;
        for(unsigned j=0;j<SRV_FILE_STREAM_GLOBAL_MAX;j++) if(!readers[j].token) {
            v->active=true;
            result=stream_new(v,name,mode,uid,gid);
            v->active=false;
            if(result<0) break;
            const struct vfs_node *n=vfs_lookup(name);
            if(!n || n->read_all!=read_all || n->size) { result=SRV_ERR_IO;break; }
            result=next_reader++;
            readers[j]=(struct range_reader){.node=n,.token=result,.writing=true};
            active_readers++;
            break;
        }
        break;
    }
    fs_scope_leave(&scope);
    return result;
}

static int64_t stream_append(uint64_t token,const void *data,uint64_t count) {
    if(count>SRV_FILE_STREAM_CHUNK || (!data && count)) return SRV_ERR_INVAL;
    struct fs_scope scope;
    if(!fs_scope_enter(&scope)) return SRV_ERR_BUSY;
    struct range_reader *h=reader_get(token);
    int64_t result=SRV_ERR_BADF;
    if(h && h->writing) {
        struct entry *e=(struct entry *)h->node->private_data;
        struct volume *v=e->volume;
        if(h->failed || !can_write(v)) result=SRV_ERR_IO;
        else if(v->active) result=SRV_ERR_BUSY;
        else if(!count) result=0;
        else {
            v->active=true;
            result=stream_extend(h,e,data,count);
            v->active=false;
        }
        if(result==SRV_ERR_IO) h->failed=true;
    }
    fs_scope_leave(&scope);
    return result;
}
#endif
/* Every successful append commits before returning. */
static int64_t reader_sync(uint64_t token) {
    struct range_reader *h=reader_get(token);
    if(!h) return SRV_ERR_BADF;
    const struct entry *e=h->node->private_data;
    return h->failed || e->volume->failed || !block_device_online(e->volume->device)?SRV_ERR_IO:0;
}
static int64_t reader_close(uint64_t token) {
    struct range_reader *h=reader_get(token);
    if(!h) return SRV_ERR_BADF;
    int64_t result=h->writing?reader_sync(token):0;
    *h=(struct range_reader){0};active_readers--;
    return result;
}
static const struct fs_stream_ops read_streams={
#ifdef VOLUME_STREAM_WRITES
    .create=stream_create,.append=stream_append,
#endif
    .open_read=reader_open,.pread=reader_pread,.stat=reader_stat,
    .busy=reader_busy,.sync=reader_sync,.close=reader_close
};
