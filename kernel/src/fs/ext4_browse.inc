/* Opt-in extension of a verified read-only mount. Directory contents are
 * parsed one level at a time. Only metadata is retained for new names.
 * The existing extent walker validates and pins the map on first use. */
static struct entry *browse_find(struct volume *v,const char *path) {
    for(struct entry *e=v->head;e;e=e->next) if(same(e->path,path)) return e;
    return NULL;
}

/* Unsupported or non-public names are omitted. I/O and integrity failures
 * abort the request. Only the desktop profile permits links. */
static bool browse_child(struct volume *v,struct entry *parent,const struct ext4_dirent *d,
                         uint8_t *raw,struct entry **out) {
    *out=NULL;
    bool link=v->desktop && d->type==7;
    if(d->type!=1 && d->type!=2 && !link) return true;
    unsigned n=length(parent->path);
    if(n+1+d->length>=SRV_PATH_MAX) return true;
    char path[SRV_PATH_MAX];
    copy(path,parent->path);
    path[n++]='/';
    for(unsigned j=0;j<d->length;j++) path[n++]=d->name[j];
    path[n]=0;
    struct entry *e=browse_find(v,path);
    bool dir=d->type==2;
    if(e) {
        *out=e;
        return e->inode->number==d->inode && e->inode->directory==dir && !!e->inode->link==link;
    }
    unsigned seed;
    if(!ext4_raw(v,d->inode,raw,&seed)) return false;
    unsigned mode=le16(raw),size=le32(raw+4),flags=le32(raw+32);
    if((mode&0170000)!=(dir?VFS_MODE_IFDIR:link?VFS_MODE_IFLNK:VFS_MODE_IFREG) ||
       !le16(raw+26) || le32(raw+20)) return false;
    unsigned required=dir?5:4;
    if((mode&required)!=required || le32(raw+104) || le32(raw+108) || le32(raw+116) ||
       (!link && !(flags&EXT4_EXTENTS)) || (flags&~0x950f8u) || size>STREAM_LIMIT ||
       (link && (!size || size>=SRV_PATH_MAX)) ||
       (dir && size>DIRECTORY_LIMIT)) return true;
    if(v->nodes>=(v->desktop?DESKTOP_NODE_LIMIT:NODE_LIMIT)) return false;
    struct inode *f=NULL;
    for(struct entry *it=v->head;it;it=it->next) if(it->inode->number==d->inode) {
        f=it->inode;
        if(dir || f->directory || !!f->link!=link || f->size!=size || f->refs>=f->links) return false;
        break;
    }
    e=kcalloc(1,sizeof(*e)+n+1);
    if(!e) return false;
    if(!f && link) {
        v->inspect_mode=VFS_MODE_IFLNK;
        f=ext4_inode(v,d->inode,false,NULL);
        if(!f) { kfree(e);return false; }
        e->owner=true;
        f->refs=0;
    } else if(!f) {
        f=kcalloc(1,sizeof(*f));
        if(!f) { kfree(e);return false; }
        e->owner=true;
        inode_metadata(f,raw);
        f->number=d->inode;f->directory=dir;f->links=le16(raw+26);
        f->deferred=true;f->size=size;
    }
    e->inode=f;e->volume=v;e->parent=parent->inode->number;
    copy(e->path,path);
    if(!publish_entry(e)) {
        if(e->owner) kfree(f);
        kfree(e);return false;
    }
    f->refs++;
    v->tail->next=e;v->tail=e;v->nodes++;
    if(!dir) v->files++;
    *out=e;
    return true;
}

/* For large directories avoid shifting hundreds of bytes per name on
 * every insertion. Heap sort keeps memory and stack usage bounded. */
static void browse_sift(struct ext4_dirent *a,unsigned root,unsigned count) {
    while(2*root+1<count) {
        unsigned child=2*root+1;
        if(child+1<count && compare_name(a+child,a[child+1].name,a[child+1].length)<0) child++;
        if(compare_name(a+root,a[child].name,a[child].length)>=0) break;
        struct ext4_dirent tmp=a[root];a[root]=a[child];a[child]=tmp;
        root=child;
    }
}
static bool browse_sort(struct dir_scan *scan) {
    struct ext4_dirent *a=scan->entries;
    for(unsigned i=scan->count/2;i;i--) browse_sift(a,i-1,scan->count);
    for(unsigned i=scan->count;i>1;i--) {
        struct ext4_dirent tmp=a[0];a[0]=a[i-1];a[i-1]=tmp;
        browse_sift(a,0,i-1);
    }
    for(unsigned i=1;i<scan->count;i++)
        if(!compare_name(a+i-1,a[i].name,a[i].length)) return false;
    return true;
}

static bool browse_walk(struct volume *v,const char *rest,bool children,
                        struct dir_scan *scan,uint8_t *buf) {
    struct entry *parent=v->head;
    /* Resume at the deepest cached parent. The device is exclusively
     * claimed for the mount lifetime and cached names cannot be changed. */
    for(struct entry *e=parent->next;e;e=e->next) {
        const char *suffix=e->path+length(v->path);
        if(e->inode->directory && under(rest,suffix) && length(e->path)>length(parent->path))
            parent=e;
    }
    rest+=length(parent->path)-length(v->path);
    while(true) {
        if(!parent->inode->directory || (parent->inode->metadata.mode&5)!=5) return false;
        if(!*rest && (!children || parent->inode->listed)) return true;
        if(!materialize(parent)) return false;
        struct inode *f=parent->inode;
        uint8_t *roles=f->indexed?ext4_index(v,f,buf):NULL;
        scan->count=0;
        bool ok=(!f->indexed || roles) && directory_entries(v,parent,buf,roles,scan);
        kfree(roles);
        if(!ok || (v->desktop && !browse_sort(scan))) return false;
        if(!*rest) {
            for(unsigned i=0;i<scan->count;i++) {
                struct entry *entry;
                if(!browse_child(v,parent,scan->entries+i,buf,&entry)) return false;
            }
            f->listed=true;
            return true;
        }
        if(*rest++!='/' || !*rest) return false;
        const char *start=rest;
        while(*rest && *rest!='/') rest++;
        const struct ext4_dirent *d=scan_find(scan,start,rest-start);
        struct entry *next;
        if(!d || !browse_child(v,parent,d,buf,&next) || !next) return false;
        if(!*rest && !children) return true;
        parent=next;
    }
}

static bool browse_populate(const char *path,bool children) {
    for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++) {
        struct volume *v=mounts+i;
        if(!v->browsing || !under(path,v->path)) continue;
        struct fs_scope scope;
        if(!fs_scope_enter(&scope)) return false;
        bool ok=v->ready && !v->active && !v->failed && block_device_online(v->device) &&
                length(path)<SRV_PATH_MAX;
        if(ok) {
            v->active=true;
            struct dir_scan scan={.entries=kcalloc(v->desktop?DESKTOP_NODE_LIMIT:NODE_LIMIT,sizeof(struct ext4_dirent))};
            uint8_t *buf=kmalloc(v->unit);
            ok=scan.entries && buf && browse_walk(v,path+length(v->path),children,&scan,buf);
            kfree(buf);kfree(scan.entries);
            v->active=false;
        }
        fs_scope_leave(&scope);
        return ok;
    }
    return true;
}

static struct entry *browse_component(struct volume *v,struct entry *parent,const char *name,unsigned len) {
    unsigned n=length(parent->path);
    if(!parent->inode->directory || parent->inode->listed || !len || len>255 ||
       n+1+len>=SRV_PATH_MAX || v->active) return NULL;
    char path[SRV_PATH_MAX];
    copy(path,parent->path);path[n++]='/';
    for(unsigned i=0;i<len;i++) path[n++]=name[i];
    path[n]=0;
    return browse_populate(path,false)?browse_find(v,path):NULL;
}

static bool enable_browsing(const char *path,bool desktop) {
    struct fs_scope scope;
    if(!path || !fs_scope_enter(&scope)) return false;
    bool ok=false;
    for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++) {
        struct volume *v=mounts+i;
        if(v->selected && v->ready && !v->active && !v->failed && !v->writable &&
           !v->recover && !v->pending && v->metadata_csum && !v->device->write &&
           !v->device->flush && same(path,v->path)) {
            v->browsing=true;
            if(desktop) {
                v->desktop=v->has_links=true;
                vfs_set_link_resolver(ext4_links);
#ifdef SRVROS_EXFAT_HOST_TEST
                if(vfs_namespace_set_links)
#endif
                    vfs_namespace_set_links(ext4_links);
            }
            vfs_set_populator(browse_populate);
            ok=true;
            break;
        }
    }
    fs_scope_leave(&scope);
    return ok;
}

bool ext4_enable_browsing(const char *path) { return enable_browsing(path,false); }
bool ext4_enable_desktop(const char *path) { return enable_browsing(path,true); }
