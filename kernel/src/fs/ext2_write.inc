/* Explicit writable admission only. Reserve and flush new allocations before
 * publishing references. Retire old blocks only after the switch is durable.
 * A failed write/barrier leaves the mount quarantined for offline checking. */
static void put16(uint8_t *p,unsigned n) { p[0]=n;p[1]=n>>8; }
static void put32(uint8_t *p,unsigned n) { put16(p,n);put16(p+2,n>>16); }
static void zero(uint8_t *p,unsigned n) { for(unsigned i=0;i<n;i++) p[i]=0; }
static unsigned now(void) {
    int64_t us=timer_realtime_us();
    return us>0?(unsigned)(us/1000000):1;
}
static bool transport(struct volume *v) {
    struct block_device *parent=block_parent(v->device);
    return v->device->write && parent && parent->flush && block_device_online(v->device);
}
static bool can_write(struct volume *v) {
    return v->ready && v->writable && !v->failed && transport(v);
}
static unsigned group_size(struct volume *v,unsigned index) {
    unsigned left=v->blocks-v->first-index*v->bpg;
    return left<v->bpg?left:v->bpg;
}
static bool admit_writes(struct volume *v) {
    if(!transport(v)) return false;
    unsigned free=0,used=9; /* reserved inodes 1..10 excluding root */
    for(unsigned k=0;k<10;k++) if(!bit(v->group[0].inodes,k)) return false;
    for(struct entry *e=v->head;e;e=e->next) if(e->owner) used++;
    for(unsigned i=0;i<v->groups;i++) {
        struct group *g=v->group+i;
        if(g->found!=g->dirs) return false;
        /* The walk consumed every reachable block and structural reservation.
         * Do not allocate on volumes containing unaccounted ownership. */
        for(unsigned k=0;k<group_size(v,i);k++) if(bit(g->blocks,k)) return false;
        kfree(g->blocks);g->blocks=NULL;
        free+=g->unused;
    }
    return free==v->unused && free+used==v->inodes;
}
static bool publish_entry(struct entry *e) {
    bool rw=e->volume->writable && !e->inode->protected;
    const struct vfs_metadata dir={.mode=VFS_MODE_IFDIR|(rw?0755:0555),.nlink=2};
    const struct vfs_metadata file={.mode=VFS_MODE_IFREG|0644,.nlink=1};
    if(e->inode->directory) return vfs_register_directory_with_metadata(e->path,&dir);
    if(!rw) return vfs_register_readonly_file(e->path,e->inode->size,e,read_all,release);
    return vfs_register_file_with_metadata(e->path,e->inode->size,e,read_all,release,&file);
}
static bool store(struct volume *v,uint64_t pos,const uint8_t *p,unsigned n) {
    return can_write(v) && block_write(v->device,pos,p,n) && can_write(v);
}
static bool barrier(struct volume *v) {
    struct block_device *parent=block_parent(v->device);
    return can_write(v) && parent->flush(parent) && can_write(v);
}
static bool store_block(struct volume *v,unsigned b,const uint8_t *p) {
    return b && b<v->blocks && store(v,(uint64_t)b*v->unit,p,v->unit);
}
static bool clean_flag(struct volume *v,bool clean) {
    uint8_t state[2]={clean,0};
    return store(v,1024+58,state,2) && barrier(v);
}
static bool save_groups(struct volume *v) {
    uint8_t counts[8];
    for(unsigned i=0;i<v->groups;i++) {
        struct group *g=v->group+i;
        if(!g->changed) continue;
        put16(counts,g->free);put16(counts+2,g->unused);put16(counts+4,g->dirs);
        if(!store_block(v,g->bm,g->allocated) || !store_block(v,g->im,g->inodes) ||
           !store(v,(uint64_t)(v->first+1)*v->unit+32*i+12,counts,6)) return false;
        g->changed=false;
    }
    put32(counts,v->free);put32(counts+4,v->unused);
    if(!store(v,1024+12,counts,8)) return false;
    put32(counts,now());
    return store(v,1024+48,counts,4) && barrier(v);
}
static uint64_t inode_pos(struct volume *v,unsigned number) {
    unsigned i=number-1;
    return (uint64_t)v->group[i/v->ipg].table*v->unit+i%v->ipg*v->isize;
}
static unsigned reserve_inode(struct volume *v,bool directory) {
    for(unsigned i=0;i<v->groups;i++) {
        struct group *g=v->group+i;
        if(!g->unused) continue;
        for(unsigned k=0;k<v->ipg;k++) if(!bit(g->inodes,k)) {
            g->inodes[k/8]|=1u<<(k%8);
            g->changed=true;g->unused--;v->unused--;
            if(directory) g->dirs++;
            return 1+i*v->ipg+k;
        }
    }
    return 0;
}
static bool reserve_blocks(struct volume *v,unsigned *out,unsigned n) {
    for(unsigned i=0;i<v->groups && n;i++) {
        struct group *g=v->group+i;
        if(!g->free) continue;
        for(unsigned k=0;k<group_size(v,i) && n;k++) if(!bit(g->allocated,k)) {
            g->allocated[k/8]|=1u<<(k%8);
            g->changed=true;g->free--;v->free--;
            *out++=v->first+i*v->bpg+k;n--;
        }
    }
    return !n;
}
static bool retire(struct volume *v,struct inode *f,bool remove) {
    for(unsigned i=0;i<f->count+f->indirect;i++) {
        if(!f->map[i]) continue;
        unsigned index=f->map[i]-v->first;
        struct group *g=v->group+index/v->bpg;
        if(!take(g->allocated,index%v->bpg)) return false;
        g->changed=true;g->free++;v->free++;
    }
    if(remove) {
        unsigned index=f->number-1;
        struct group *g=v->group+index/v->ipg;
        if(!take(g->inodes,index%v->ipg)) return false;
        g->changed=true;g->unused++;v->unused++;
        if(f->directory) g->dirs--;
    }
    return save_groups(v);
}

/* An aligned directory record owns its slack up to the next record. */
static unsigned record_size(unsigned len) { return (8+len+3)&~3u; }
static void record(struct volume *v,uint8_t *p,unsigned span,const char *name,unsigned number,bool dir) {
    unsigned n=length(name);
    zero(p,span);put32(p,number);put16(p+4,span);p[6]=n;
    if(v->types) p[7]=dir?2:1;
    for(unsigned i=0;i<n;i++) p[8+i]=name[i];
}
struct slot {
    unsigned block,offset,split;
};
static bool locate(struct volume *v,struct inode *dir,const char *name,unsigned existing,
                   uint8_t *buf,struct slot *slot) {
    unsigned len=length(name);
    for(unsigned i=0;i<dir->count;i++) {
        if(!read_block(v,dir->map[i],buf)) return false;
        for(unsigned pos=0;pos<v->unit;) {
            if(v->unit-pos<8) return false;
            uint8_t *p=buf+pos;
            unsigned span=le16(p+4),ino=le32(p),used=ino?record_size(p[6]):0;
            if(span<8 || span%4 || span>v->unit-pos || used>span) return false;
            bool match=false;
            if(existing && ino==existing && p[6]==len) {
                match=true;
                for(unsigned k=0;k<len;k++) if(p[8+k]!=(uint8_t)name[k]) match=false;
            }
            if(match || (!existing && span-used>=record_size(len))) {
                *slot=(struct slot){dir->map[i],pos,existing?0:used};
                return true;
            }
            pos+=span;
        }
    }
    /* A new direct directory block needs no indirect pointer edits. */
    if(existing || dir->count>=12 || v->dir_bytes>DIRECTORY_LIMIT-v->unit) return false;
    *slot=(struct slot){0};
    return true;
}
static bool edit_dir(struct volume *v,struct inode *dir,const char *name,struct inode *child,
                     struct slot slot,bool remove,uint8_t *buf) {
    bool grow=!slot.block;
    if(grow) {
        if(!reserve_blocks(v,&slot.block,1)) return false;
        zero(buf,v->unit);put16(buf+4,v->unit);
    } else if(!read_block(v,slot.block,buf)) return false;
    uint8_t *p=buf+slot.offset;
    unsigned span=le16(p+4);
    if(span>v->unit-slot.offset || span<slot.split+record_size(length(name))) return false;
    if(remove) {
        if(le32(p)!=child->number) return false;
        zero(p,span);put16(p+4,span);
    } else {
        if(slot.split) put16(p+4,slot.split);
        record(v,p+slot.split,span-slot.split,name,child->number,child->directory);
    }
    if(!store_block(v,slot.block,buf) || !barrier(v)) return false;
    if(grow && !save_groups(v)) return false;
    uint64_t pos=inode_pos(v,dir->number);
    if(!block_read(v->device,pos,buf,128)) return false;
    if(grow) {
        put32(buf+40+4*dir->count,slot.block);
        dir->map[dir->count++]=slot.block;dir->size+=v->unit;
        put32(buf+4,dir->size);put32(buf+28,dir->size/512);
        v->dir_bytes+=v->unit;v->mapped++;
    }
    if(child->directory) {
        if(remove) dir->links--;
        else dir->links++;
        put16(buf+26,dir->links);
    }
    put32(buf+12,now());put32(buf+16,now());
    return store(v,pos,buf,128) && barrier(v);
}

static unsigned pointer_blocks(unsigned count,unsigned per) {
    if(count<=12) return 0;
    return count<=12+per?1:2+(count-13)/per;
}
static bool write_map(struct volume *v,struct inode *f,const uint8_t *data,unsigned parent,
                      uint8_t *raw,uint8_t *buf) {
    unsigned n=f->count,per=v->unit/4;
    if(!reserve_blocks(v,f->map,n+f->indirect)) return false;
    zero(raw+40,60);put32(raw+4,f->size);put32(raw+28,(n+f->indirect)*(v->unit/512));
    for(unsigned i=0;i<n;i++) {
        unsigned bytes=f->size-i*v->unit;
        if(bytes>v->unit) bytes=v->unit;
        if(f->directory) {
            record(v,buf,12,".",f->number,true);
            record(v,buf+12,v->unit-12,"..",parent,true);
        } else {
            for(unsigned j=0;j<bytes;j++) buf[j]=data[i*v->unit+j];
            zero(buf+bytes,v->unit-bytes);
        }
        if(!store_block(v,f->map[i],buf)) return false;
        if(i<12) put32(raw+40+4*i,f->map[i]);
    }
    /* Pointer blocks follow the data map in mount-walk order. */
    if(n>12) {
        put32(raw+88,f->map[n]);
        for(unsigned i=0;i<per;i++) put32(buf+4*i,12+i<n?f->map[12+i]:0);
        if(!store_block(v,f->map[n],buf)) return false;
    }
    if(n>12+per) {
        put32(raw+92,f->map[n+1]);
        for(unsigned k=0;k<f->indirect-2;k++) {
            unsigned start=12+per*(1+k);
            for(unsigned i=0;i<per;i++) put32(buf+4*i,start+i<n?f->map[start+i]:0);
            if(!store_block(v,f->map[n+2+k],buf)) return false;
        }
        for(unsigned i=0;i<per;i++) put32(buf+4*i,i<f->indirect-2?f->map[n+2+i]:0);
        if(!store_block(v,f->map[n+1],buf)) return false;
    }
    return barrier(v) && save_groups(v);
}

enum operation { WRITE, MKDIR, UNLINK, RMDIR, RENAME };
static struct entry *lookup(struct volume *v,const char *path) {
    for(struct entry *e=v->head;e;e=e->next) if(same(e->path,path)) return e;
    return NULL;
}
static struct entry *parent_of(struct volume *v,const char *path,const char **name) {
    unsigned n=length(path),p=n;
    while(p && path[p-1]!='/') p--;
    if(!p || p==n || n-p>SRV_NAME_MAX || same(path+p,".") || same(path+p,"..")) return NULL;
    for(unsigned i=p;i<n;i++) if((uint8_t)path[i]<32 || path[i]==127) return NULL;
    *name=path+p;
    for(struct entry *e=v->head;e;e=e->next)
        if(e->inode->directory && !e->inode->protected && length(e->path)==p-1 && under(path,e->path))
            return e;
    return NULL;
}
static void drop(struct volume *v,struct entry *e) {
    struct entry *prev=v->head;
    while(prev->next!=e) prev=prev->next;
    prev->next=e->next;
    if(v->tail==e) v->tail=prev;
    if(!e->inode->directory) v->files--;
    v->nodes--;kfree(e);
}
static bool mutate(struct volume *v,enum operation op,const char *path,const char *to,
                   const uint8_t *data,unsigned size,unsigned mode,bool *retryable,uint8_t *buf) {
    struct entry *e=lookup(v,path);
    bool move=op==RENAME,remove=op==UNLINK || op==RMDIR,dir=op==MKDIR || op==RMDIR;
    bool create=!e;
    if((create && (remove || move)) || (e && (e==v->head || e->inode->protected ||
       e->inode->directory!=dir || op==MKDIR))) return false;
    if((move || remove) && process_has_open_vfs_prefix(path)) return false;
    if(move && (lookup(v,to) || vfs_lookup(to))) return false;
    if(op==RMDIR) for(struct entry *a=v->head;a;a=a->next)
        if(a->parent==e->inode->number) return false;
    const char *name=NULL,*dest=NULL;
    struct entry *parent=parent_of(v,path,&name),*target=move?parent_of(v,to,&dest):parent;
    if(!parent || !target) return false;
    struct slot from={0},insert={0};
    if(e && !locate(v,parent->inode,name,e->inode->number,buf,&from)) return false;
    if((create || move) && !locate(v,target->inode,move?dest:name,0,buf,&insert)) return false;
    bool grow=(create || move) && !insert.block;
    unsigned count=op==MKDIR?1:(size+v->unit-1)/v->unit,extra=pointer_blocks(count,v->unit/4);
    if(count+extra+grow>v->free || (create && !v->unused)) {
        if(retryable) *retryable=true;
        return false;
    }
    struct inode *old=e?e->inode:NULL;
    if(v->mapped+count+grow-(op==WRITE && old?old->count:0)>MAP_LIMIT ||
       v->dir_bytes+(grow+(op==MKDIR))*v->unit>DIRECTORY_LIMIT ||
       (create && (v->nodes>=NODE_LIMIT || vfs_lookup(path) || !vfs_reserve_nodes(1)))) return false;
    struct entry *added=NULL;
    if(create || move) {
        const char *end=move?to:path;
        added=kcalloc(1,sizeof(*added)+length(end)+1);
        if(!added) return false;
        copy(added->path,end);added->volume=v;added->parent=target->inode->number;
    }
    struct inode *fresh=NULL;
    if(!remove && !move) {
        fresh=new_map(v,count,dir);
        if(!fresh) { kfree(added);return false; }
        fresh->size=dir?v->unit:size;fresh->directory=dir;
        fresh->count=count;fresh->indirect=extra;
        fresh->links=old?old->links:(dir?2:1);
    }
    uint8_t *raw=buf+v->unit;
    if(old && !block_read(v->device,inode_pos(v,old->number),raw,v->isize)) {
        kfree(fresh);kfree(added);return false;
    }
    /* All memory and capacity checks precede the first media change. */
    bool ok=clean_flag(v,false);
    if(ok && fresh) {
        if(create) {
            fresh->number=reserve_inode(v,dir);
            zero(raw,v->isize);
            put16(raw,(dir?VFS_MODE_IFDIR:VFS_MODE_IFREG)|mode);
            put16(raw+26,fresh->links);put32(raw+8,now());
        } else {
            fresh->number=old->number;
            put16(raw,le16(raw)&~06000u);
        }
        put32(raw+12,now());put32(raw+16,now());
        ok=fresh->number && write_map(v,fresh,data,parent->inode->number,raw,buf) &&
           store(v,inode_pos(v,fresh->number),raw,v->isize) && barrier(v);
        if(ok && old) ok=retire(v,old,false);
    }
    if(ok && (create || move))
        ok=edit_dir(v,target->inode,move?dest:name,move?old:fresh,insert,false,buf);
    if(ok && (move || remove)) ok=edit_dir(v,parent->inode,name,old,from,true,buf);
    bool last=remove && (dir || old->links==1);
    if(ok && (move || remove)) {
        if(remove) put16(raw+26,last?0:old->links-1);
        if(last) put32(raw+20,now());
        put32(raw+12,now());
        ok=store(v,inode_pos(v,old->number),raw,v->isize) && barrier(v);
        if(ok && last) ok=retire(v,old,true);
    }
    if(ok) ok=clean_flag(v,true);
    if(ok && (move || remove)) ok=vfs_unregister_path(path);
    if(ok && added) {
        added->inode=move?old:fresh;added->owner=move?e->owner:true;
        ok=publish_entry(added);
        if(ok) {
            v->tail->next=added;v->tail=added;v->nodes++;
            if(!dir) v->files++;
            added=NULL;
        }
    }
    if(ok && (move || remove)) {
        if(last) {
            if(dir) v->dir_bytes-=old->size;
            v->mapped-=old->count;
        } else if(remove) {
            old->links--;
            if(e->owner) for(struct entry *a=v->head;a;a=a->next)
                if(a!=e && a->inode==old) { a->owner=true;break; }
        }
        drop(v,e);
        if(last) kfree(old);
    } else if(ok && fresh) {
        v->mapped+=count;
        if(dir) v->dir_bytes+=v->unit;
        if(old) {
            /* All existing hard links share the new block map. */
            for(struct entry *a=v->head;a;a=a->next) if(a->inode==old) {
                a->inode=fresh;
                if(!vfs_register_file_with_release(a->path,size,a,read_all,release)) ok=false;
            }
            v->mapped-=old->count;kfree(old);
        }
        fresh=NULL;
    }
    if(!ok) v->failed=true;
    kfree(added);kfree(fresh);
    return ok;
}

static bool change(enum operation op,const char *path,const char *to,const uint8_t *data,
                   uint64_t size,uint64_t mode,bool *retryable) {
    if(!path || length(path)>=SRV_PATH_MAX || size>READ_LIMIT || (!data && size) ||
       (op==RENAME && (!to || length(to)>=SRV_PATH_MAX))) return false;
    if(mode==UINT64_MAX) mode=op==MKDIR?0755:0644;
    if(mode&~0777ull) return false;
    struct fs_scope scope;
    if(!fs_scope_enter(&scope)) return false;
    bool ok=false;
    for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++) {
        struct volume *v=mounts+i;
        if(!can_write(v) || v->active || !under(path,v->path) || (to && !under(to,v->path))) continue;
        v->active=true;
        uint8_t *buf=kmalloc(2*v->unit);
        if(buf) ok=mutate(v,op,path,to,data,size,mode,retryable,buf);
        kfree(buf);v->active=false;break;
    }
    fs_scope_leave(&scope);
    return ok;
}
static bool write_ext2(const char *path,const uint8_t *data,uint64_t size,uint64_t mode,
                       uint64_t uid,uint64_t gid,bool *retryable) {
    return !uid && !gid && change(WRITE,path,NULL,data,size,mode,retryable);
}
static bool mkdir_ext2(const char *path,uint64_t mode,uint64_t uid,uint64_t gid) {
    return !uid && !gid && change(MKDIR,path,NULL,NULL,0,mode,NULL);
}
static bool unlink_ext2(const char *path) { return change(UNLINK,path,NULL,NULL,0,0,NULL); }
static bool rmdir_ext2(const char *path) { return change(RMDIR,path,NULL,NULL,0,0,NULL); }
static bool rename_ext2(const char *path,const char *to) { return change(RENAME,path,to,NULL,0,0,NULL); }
