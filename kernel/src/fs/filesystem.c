#include <srvros/fs_driver.h>
#include <srvros/block.h>
#include <srvros/mount_snapshot.h>
#include <srvros/syscall_numbers.h>
#include <srvros/vfs.h>
#include <srvros/vfs_namespace.h>
#include <stddef.h>
#include "guard.h"

/* Slots stay in each driver, adjacent to the media claims and private
 * objects that govern publication and retirement. No shadow mount table.
 * Callers serialize namespace changes on the storage owner. */
struct binding {
    const struct fs_driver *driver;
    unsigned slot;
    struct fs_volume volume;
};

static bool equal(const char *a,const char *b) {
    while(*a && *a==*b) { a++; b++; }
    return *a==*b;
}

static bool under(const char *path,const char *root) {
    while(*root && *path==*root) { path++; root++; }
    return !*root && (!*path || *path=='/');
}

const struct fs_driver *fs_driver_named(const char *name) {
    if(!name) return NULL;
    for(unsigned i=0;fs_drivers[i];i++)
        if(equal(name,fs_drivers[i]->name)) return fs_drivers[i];
    return NULL;
}

static const struct fs_driver *probe(struct block_device *device,bool recovery) {
    if(!device) return NULL;
    const struct fs_driver *match=NULL;
    for(unsigned i=0;fs_drivers[i];i++) {
        const struct fs_driver *d=fs_drivers[i];
        if(!d->probe || !d->mount) continue;
        enum fs_probe_result result=d->probe(device);
        if(result==FS_NO_MATCH) continue;
        if(result!=FS_MATCH || match) return NULL;
        match=d;
    }
    /* Preserve manual read-only recovery from a damaged primary. A failed
     * read or ambiguous primary match has already returned above. */
    if(!match && recovery) for(unsigned i=0;fs_drivers[i];i++) {
        const struct fs_driver *d=fs_drivers[i];
        if(!d->mount || !d->recognize_backup || !d->recognize_backup(device)) continue;
        if(match) return NULL;
        match=d;
    }
    return match;
}

const struct fs_driver *fs_probe(struct block_device *device) {
    return probe(device,false);
}

const struct fs_driver *fs_mount_at(unsigned index,struct fs_volume *volume) {
    if(!volume) return NULL;
    for(unsigned i=0;fs_drivers[i];i++) {
        const struct fs_driver *d=fs_drivers[i];
        for(unsigned j=0;j<d->slots;j++) {
            struct fs_volume v;
            if(!d->volume(j,&v) || !v.ready) continue;
            if(!index) { *volume=v;return d; }
            index--;
        }
    }
    return NULL;
}

bool fs_mountpoint_free(const char *path) {
    if(!path || path[0]!='/' || !path[1]) return false;
    unsigned start=1;
    for(unsigned i=1;;i++) {
        if(i>=SRV_PATH_MAX) return false;
        if(path[i] && path[i]!='/') continue;
        unsigned n=i-start;
        if(!n || (path[start]=='.' && (n==1 || (n==2 && path[start+1]=='.')))) return false;
        if(!path[i]) break;
        start=i+1;
    }
    unsigned used=0;
    for(unsigned i=0;fs_drivers[i];i++) {
        const struct fs_driver *d=fs_drivers[i];
        for(unsigned j=0;j<d->slots;j++) {
            struct fs_volume v;
            if(!d->volume(j,&v)) continue;
            if(++used>=SRV_MOUNT_VOLUME_MAX || under(path,v.path) || under(v.path,path)) return false;
        }
    }
    return true;
}

static bool can_mount(const struct fs_driver *driver,const char *path) {
    if(!driver) return false;
    for(unsigned i=0;fs_drivers[i];i++)
        if(fs_drivers[i]==driver) return fs_mountpoint_free(path);
    return false;
}

bool fs_mount_block(const struct fs_driver *d,const char *path,struct block_device *device,
                    enum fs_admission policy) {
    if(policy==FS_INSTALLED || policy==FS_INSTALLED_AUTH) {
        if(!path || !equal(path,"/fat") || !device || !device->backing ||
           !device->backing_offset || device->backing->backing) return false;
    }
    return device && (unsigned)policy<=FS_INSTALLED_AUTH && can_mount(d,path) &&
           d->mount && d->mount(path,device,policy);
}

const struct fs_driver *fs_mount_request(const char *type,const char *path,struct block_device *device) {
    if(!device || !fs_mountpoint_free(path) || !block_claim_available(device,NULL)) return NULL;
    const struct fs_driver *d=type ? fs_driver_named(type) : probe(device,true);
    return fs_mount_block(d,path,device,FS_NORMAL) ? d : NULL;
}

bool fs_mount_image(const struct fs_driver *d,const char *path,const uint8_t *image,uint64_t size) {
    return image && size && can_mount(d,path) && d->mount_image && d->mount_image(path,image,size);
}

static struct binding lookup_slot(const char *path) {
    if(path && path[0]=='/') for(unsigned i=0;fs_drivers[i];i++) {
        const struct fs_driver *d=fs_drivers[i];
        for(unsigned j=0;j<d->slots;j++) {
            struct fs_volume v;
            if(d->volume(j,&v) && under(path,v.path))
                return (struct binding){d,j,v};
        }
    }
    return (struct binding){0};
}

static struct binding resolve(const char *path) {
    struct binding b=lookup_slot(path);
    return b.volume.ready ? b : (struct binding){0};
}

static bool local_access(const char *path) {
    struct binding b=lookup_slot(path);
    return !b.driver || (b.volume.ready && b.driver->local_access && b.driver->local_access(path));
}

static fs_observer_fn observer;
void fs_set_observer(fs_observer_fn fn) { observer=fn; }

static const struct vfs_node *entry_node(const char *path) {
    const struct vfs_node *link=vfs_link_node(path);
    return link?link:vfs_lookup(path);
}

static const struct vfs_node *surviving_alias(const char *path) {
    const struct vfs_node *node=observer?entry_node(path):NULL;
    return node?node->alias_next:NULL;
}

static void alias_events(const struct vfs_node *first,uint32_t kind) {
    if(!first) return;
    const struct vfs_node *a=first;
    do {
        observer(a->path,kind|FS_WATCH_SELF,NULL);
        a=a->alias_next;
    } while(a && a!=first);
}

static void alias_removed(const char *path,const struct vfs_node *next) {
    if(!next) return;
    observer(path,FS_WATCH_REBIND,next->path);
    alias_events(next,SRV_WATCH_ATTRIB);
}

static bool changed(const char *path,uint32_t kind,bool success) {
    if(success && observer) {
        observer(path,kind,NULL);
        if(kind==SRV_WATCH_CHANGE || kind==SRV_WATCH_ATTRIB) {
            const struct vfs_node *node=vfs_lookup(path);
            for(const struct vfs_node *a=node?node->alias_next:NULL;a && a!=node;a=a->alias_next)
                observer(a->path,kind|FS_WATCH_SELF,NULL);
        }
    }
    return success;
}

static bool metadata_changed(const char *path,const struct vfs_metadata *metadata) {
    struct binding b=lookup_slot(path);
    bool directory=metadata && (metadata->mode&VFS_MODE_IFMT)==VFS_MODE_IFDIR;
    bool ok=!b.driver || (b.volume.ready && b.driver->metadata_changed &&
                          b.driver->metadata_changed(path,metadata));
    return changed(path,SRV_WATCH_ATTRIB|(directory?SRV_WATCH_DIRECTORY:0),ok);
}

/* Reserved slots own the scan's provisional IDs before ready is set. */
static struct vfs_inode_space *inode_space(const char *path) {
    return lookup_slot(path).volume.inodes;
}

void fs_bind_vfs(void) {
    vfs_set_inode_space_lookup(inode_space);
    vfs_set_access_guard(local_access);
    vfs_set_metadata_changed_callback(metadata_changed);
}

bool fs_unmount(const char *path) {
    struct binding b=resolve(path);
    return changed(path,SRV_WATCH_UNMOUNT|SRV_WATCH_DIRECTORY,b.driver && equal(path,b.volume.path) && b.driver->unmount && b.driver->unmount(path));
}

bool fs_is_writable(const char *path) {
    struct binding b=resolve(path);
    return b.driver && equal(path,b.volume.path) && b.volume.writable;
}

bool fs_statfs(const char *path,struct fs_info *out) {
    const struct fs_driver *d=resolve(path).driver;
    return d && out && d->statfs && d->statfs(path,out);
}

static const struct fs_driver *writer(const char *path) {
    struct binding b=resolve(path);
    return b.volume.writable ? b.driver : NULL;
}

bool fs_write_file_owned(const char *path,const uint8_t *data,uint64_t size,uint64_t mode,uint64_t uid,uint64_t gid) {
    const struct fs_driver *d=writer(path);
    if(!d || !d->write) return false;
    bool existed=observer && vfs_lookup(path);
    return changed(path,existed ? SRV_WATCH_CHANGE : SRV_WATCH_CREATE,
                   d->write(path,data,size,mode,uid,gid,NULL));
}
bool fs_write_file_mode(const char *path,const uint8_t *data,uint64_t size,uint64_t mode) {
    return fs_write_file_owned(path,data,size,mode,0,0);
}
bool fs_write_file(const char *path,const uint8_t *data,uint64_t size) {
    return fs_write_file_mode(path,data,size,UINT64_MAX);
}
bool fs_write_file_retryable(const char *path,const uint8_t *data,uint64_t size,bool *retryable) {
    if(retryable) *retryable=false;
    const struct fs_driver *d=writer(path);
    return d && d->write && d->write(path,data,size,UINT64_MAX,0,0,retryable);
}
bool fs_create_directory_owned(const char *path,uint64_t mode,uint64_t uid,uint64_t gid) {
    const struct fs_driver *d=writer(path);
    return changed(path,SRV_WATCH_CREATE|SRV_WATCH_DIRECTORY,d && d->mkdir && d->mkdir(path,mode,uid,gid));
}
bool fs_create_directory_mode(const char *path,uint64_t mode) {
    return fs_create_directory_owned(path,mode,0,0);
}
bool fs_create_directory(const char *path) {
    return fs_create_directory_mode(path,UINT64_MAX);
}
bool fs_can_symlink(const char *path) {
    const struct fs_driver *d=resolve(path).driver;
    return d && d->symlink;
}
bool fs_symlink(const char *target,const char *path) {
    const struct fs_driver *d=writer(path);
    return changed(path,SRV_WATCH_CREATE,d && d->symlink && d->symlink(target,path));
}
bool fs_delete_file(const char *path) {
    const struct fs_driver *d=writer(path);
    const struct vfs_node *next=surviving_alias(path);
    bool ok=d && d->unlink && d->unlink(path);
    if(ok) alias_removed(path,next);
    return changed(path,SRV_WATCH_DELETE,ok);
}
bool fs_delete_directory(const char *path) {
    const struct fs_driver *d=writer(path);
    return changed(path,SRV_WATCH_DELETE|SRV_WATCH_DIRECTORY,d && d->rmdir && d->rmdir(path));
}
static struct binding pair(const char *from,const char *to) {
    struct binding a=resolve(from), b=resolve(to);
    return a.driver==b.driver && a.slot==b.slot ? a : (struct binding){0};
}
int64_t fs_hardlink(const char *from,const char *to) {
    struct binding b=pair(from,to);
    if(!b.driver) return SRV_ERR_XDEV;
    if(!b.volume.writable || !b.driver->hardlink) return SRV_ERR_NOTSUP;
    if(!b.driver->hardlink(from,to)) return SRV_ERR_IO;
    if(observer) {
        alias_events(entry_node(from),SRV_WATCH_ATTRIB);
        observer(to,SRV_WATCH_CREATE,NULL);
    }
    return 0;
}
bool fs_same_mount(const char *from,const char *to) {
    return pair(from,to).driver!=NULL;
}
bool fs_can_replace_directory(const char *path) {
    const struct fs_driver *d=writer(path);
    return d && d->replace_empty_directory;
}
bool fs_rename(const char *from,const char *to) {
    struct binding b=pair(from,to);
    const struct vfs_node *source=observer?entry_node(from):NULL;
    const struct vfs_node *next=surviving_alias(to);
    if(b.driver && next && source && source->metadata.inode==next->metadata.inode) return true;
    bool directory=source && source->type==VFS_NODE_DIRECTORY;
    bool success=b.driver && b.volume.writable && b.driver->rename && b.driver->rename(from,to);
    if(success && observer && !equal(from,to)) {
        alias_removed(to,next);
        observer(from,SRV_WATCH_FROM|(directory?SRV_WATCH_DIRECTORY:0),to);
    }
    return success;
}
bool fs_replace_file(const char *from,const char *to,bool *published) {
    if(!published) return false;
    *published=false;
    struct binding b=pair(from,to);
    const struct vfs_node *next=surviving_alias(to);
    bool success=b.driver && b.volume.writable && b.driver->replace && b.driver->replace(from,to,published);
    if(*published) alias_removed(to,next);
    if(*published && observer && !equal(from,to)) observer(from,SRV_WATCH_FROM,to);
    return success;
}
bool fs_creation_capacity(const char *path,uint64_t files,uint64_t directories) {
    const struct fs_driver *d=writer(path);
    return d && d->capacity && d->capacity(path,files,directories);
}
bool fs_readonly_memory_view(const struct vfs_node *node,const uint8_t **data,uint64_t *size) {
    const struct fs_driver *d=node ? resolve(node->path).driver : NULL;
    return d && d->memory_view && d->memory_view(node,data,size);
}

bool fs_stream_busy(const char *path,bool subtree) {
    /* A subtree can contain several mounts. Each backend owns its own
     * comparison rules, including case aliases of leased paths. */
    if(path) for(unsigned i=0;fs_drivers[i];i++) {
        const struct fs_stream_ops *ops=fs_drivers[i]->streams;
        if(ops && ops->busy && ops->busy(path,subtree)) return true;
    }
    return false;
}
const struct fs_stream_ops *fs_stream_for(const char *path) {
    const struct fs_driver *d=resolve(path).driver;
    return d ? d->streams : NULL;
}

static bool copy_field(char *out,size_t capacity,const char *value) {
    for(size_t i=0;i<capacity;i++) {
        out[i]=value[i];
        if(!value[i]) return true;
    }
    return false;
}
static bool snapshot_add(struct srv_mount_snapshot *out,const char *path,const char *root,
                         const struct binding *b,uint32_t flags) {
    if(out->count>=SRV_MOUNT_SNAPSHOT_MAX) return false;
    struct srv_mount_entry *entry=&out->entries[out->count];
    entry->filesystem=b?b->driver->filesystem:SRV_MOUNT_VFS;
    entry->flags=flags | (b && !b->volume.writable ? SRV_MOUNT_READONLY : 0);
    if(!copy_field(entry->mount_path,sizeof(entry->mount_path),path) ||
       !copy_field(entry->root_path,sizeof(entry->root_path),root) ||
       !copy_field(entry->source,sizeof(entry->source),b?b->volume.source:"srvros-vfs")) return false;
    out->count++;
    return true;
}

int64_t fs_mount_snapshot(struct srv_mount_snapshot *out,uint64_t uid,uint64_t gid) {
    if(!out) return SRV_ERR_INVAL;
    struct fs_scope scope;
    if(!fs_scope_enter(&scope)) return SRV_ERR_AGAIN;
    int64_t result=SRV_ERR_OVERFLOW;
    if(!snapshot_add(out,"/","/",NULL,0)) goto done;
    for(unsigned i=0;;i++) {
        struct binding b={0};
        b.driver=fs_mount_at(i,&b.volume);
        if(!b.driver) break;
        if(vfs_check_access(b.volume.path,uid,gid,5u)<0) continue;
        if(!snapshot_add(out,b.volume.path,"/",&b,0)) goto done;
    }
    for(unsigned i=0;;i++) {
        char path[SRV_PATH_MAX];
        const struct vfs_node *node;
        int status=vfs_namespace_system_root(i,path,sizeof(path),&node);
        if(status<0) goto done;
        if(!status) break;
        struct binding b=resolve(node->path);
        if(!b.driver || vfs_check_access(node->path,uid,gid,5u)<0) continue;
        const char *root=node->path;
        for(const char *p=b.volume.path;*p;p++) root++;
        if(!snapshot_add(out,path,*root?root:"/",&b,SRV_MOUNT_PROJECTION)) goto done;
    }
    result=0;
done:
    fs_scope_leave(&scope);
    return result;
}
