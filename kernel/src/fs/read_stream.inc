/* Shared by FAT and the ext family. Entries and volume claims remain
 * live under an exclusive reader lease until close. All public callbacks
 * run in the same storage window as other filesystem operations. */
#include <srvros/syscall_numbers.h>
struct range_reader {
    uint64_t token;
    const struct vfs_node *node;
    unsigned index,cluster;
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
    if(h) {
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
    *info=(struct srv_file_stream_stat){.abi_version=SRV_ABI_VERSION,.struct_size=sizeof(*info),
        .size=n->size,.type=n->type,.inode=m->inode,.mode=m->mode,.nlink=m->nlink,
        .uid=m->uid,.gid=m->gid,.atime=m->atime,.mtime=m->mtime,.ctime=m->ctime,
        .blksize=4096,.blocks=(n->size+511)/512};
    return 0;
}
static int64_t reader_sync(uint64_t token) { return reader_get(token)?0:SRV_ERR_BADF; }
static int64_t reader_close(uint64_t token) {
    struct range_reader *h=reader_get(token);
    if(!h) return SRV_ERR_BADF;
    *h=(struct range_reader){0};active_readers--;
    return 0;
}
static const struct fs_stream_ops read_streams={
    .open_read=reader_open,.pread=reader_pread,.stat=reader_stat,
    .busy=reader_busy,.sync=reader_sync,.close=reader_close
};
