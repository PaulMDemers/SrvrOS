/* Stage existing metadata. Only fresh allocations bypass the log. */
static unsigned now(void) {
    int64_t us=timer_realtime_us();
    return us>0?(unsigned)(us/1000000):1;
}
static bool can_write(struct volume *v) {
    return v->ready && v->writable && !v->failed && transport(v);
}
static unsigned group_size(struct volume *v,unsigned index) {
    unsigned left=v->blocks-v->first-index*v->bpg;
    return left<v->bpg?left:v->bpg;
}
static bool validate_ownership(struct volume *v) {
    if(v->writable && !transport(v)) return false;
    unsigned free=0,used=9+(v->orphan!=0)+v->audited_inodes; /* reserved inodes 1..10 excluding root */
    for(unsigned i=0;i<v->orphan_count;i++) {
        struct inode *f=v->orphans[i];
        if(f->links!=f->refs) return false;
        if(!f->links) used++;
    }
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

    bool ok;
    if(e->volume->credential_mount && rw && !e->inode->link) {
        /* Native inode numbers are local to this filesystem. Allocate the
         * VFS identity in the boot range so a growing system cannot occupy
         * a saved /work sidecar ID before the workspace is mounted. */
        ok=e->inode->directory?vfs_register_boot_directory(e->path):
           vfs_register_boot_file(e->path,e->inode->size,e,read_all,release);
        if(!ok) return false;
        struct vfs_metadata m=e->inode->metadata;
        m.inode=vfs_lookup(e->path)->metadata.inode;
        ok=vfs_set_metadata(e->path,&m);
    } else {
        if(e->inode->directory) return vfs_register_directory_with_metadata(e->path,rw?&e->inode->metadata:&dir);
        if(e->inode->link && rw)
            return vfs_register_symlink_with_metadata(e->path,e->inode->link,e->inode->size,&e->inode->metadata);
        ok=e->inode->link?vfs_register_readonly_symlink(e->path,e->inode->link,e->inode->size):
           rw?vfs_register_file_with_metadata(e->path,e->inode->size,e,read_all,release,&e->inode->metadata):
           vfs_register_readonly_file(e->path,e->inode->size,e,read_all,release);
    }
    if(!ok || e->owner) return ok;
    for(struct entry *a=e->volume->head;a && a!=e;a=a->next)
        if(a->inode==e->inode && a->owner)
            return vfs_bind_file_alias(e->path,a->path,e->inode->links);
    return false;
}
static bool store_block(struct volume *v,unsigned b,const uint8_t *p) {
    return b && b<v->blocks && store(v,(uint64_t)b*v->unit,p,v->unit);
}
static uint64_t inode_pos(struct volume *v,unsigned number) {
    unsigned i=number-1;
    return (uint64_t)v->group[i/v->ipg].table*v->unit+i%v->ipg*v->isize;
}
#include "ext4_write.inc"

static bool save_groups(struct volume *v) {
    uint8_t counts[8];
    for(unsigned i=0;i<v->groups;i++) {
        struct group *g=v->group+i;
        if(!g->changed) continue;
        put16(counts,g->free);put16(counts+2,g->unused);put16(counts+4,g->dirs);
        if(!store_block(v,g->bm,g->allocated) || !store_block(v,g->im,g->inodes) ||
           (v->ext4?!ext4_save_group(v,i):!store(v,(uint64_t)(v->first+1)*v->unit+32*i+12,counts,6))) return false;
        g->changed=false;
    }
    put32(counts,v->free);put32(counts+4,v->unused);
    if(!store(v,1024+12,counts,8)) return false;
    put32(counts,now());
    return store(v,1024+48,counts,4);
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
            if(!uses_jbd(v) && probe_block(v,v->first+i*v->bpg+k)) continue;
            g->allocated[k/8]|=1u<<(k%8);
            g->changed=true;g->free--;v->free--;
            *out++=v->first+i*v->bpg+k;n--;
        }
    }
    return !n;
}
static bool free_blocks(struct volume *v,const unsigned *map,unsigned count) {
    for(unsigned i=0;i<count;i++) {
        if(!map[i]) continue;
        if(v->outstanding && !jbd_revoke(v,map[i])) return false;
        unsigned index=map[i]-v->first;
        struct group *g=v->group+index/v->bpg;
        if(!take(g->allocated,index%v->bpg)) return false;
        g->changed=true;g->free++;v->free++;
    }
    return true;
}
static bool retire(struct volume *v,struct inode *f,bool remove,unsigned keep) {
    if(!free_blocks(v,f->map+keep,f->count+f->indirect-keep)) return false;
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
static unsigned pointer_blocks(unsigned,unsigned);
static bool write_map(struct volume *,struct inode *,const uint8_t *,unsigned,unsigned,uint8_t *,uint8_t *);
static struct inode *fc_grow(struct volume *,struct inode *,unsigned);
#include "ext_dx.inc"
struct slot {
    unsigned block,offset,split,expected,growth;
};
static bool locate(struct volume *v,struct inode *dir,const char *name,unsigned existing,
                   uint8_t *buf,struct slot *slot) {
    unsigned len=length(name);
    unsigned first=0,end=dir->count,growth=0,slack=0;
    if(dir->indexed) {
        if(existing && same(name,"..")) {
            *slot=(struct slot){dir->map[0],12,0,existing,0};
            return true;
        }
        first=1;
        if(!existing) {
            struct dx_path path;
            if(!dx_route(v,dir,name,buf,&path)) return false;
            first=path.leaf;end=first+1;
            unsigned off=path.node?8:32;
            growth=1+(le16(buf+off)==le16(buf+off+2));
        }
    }
    for(unsigned i=first;i<end;i++) {
        if(!read_block(v,dir->map[i],buf)) return false;
        if(dir->indexed && existing && !le32(buf) && le32(buf+4)==v->unit) continue;
        for(unsigned pos=0;pos<directory_space(v);) {
            if(v->unit-pos<8) return false;
            uint8_t *p=buf+pos;
            unsigned span=le16(p+4),ino=le32(p),used=ino?record_size(p[6]):0;
            if(span<8 || span%4 || span>directory_space(v)-pos || used>span) return false;
            if(dir->indexed && !existing) slack+=span-used;
            bool match=false;
            if(existing && ino==existing && p[6]==len) {
                match=true;
                for(unsigned k=0;k<len;k++) if(p[8+k]!=(uint8_t)name[k]) match=false;
            }
            if(match || (!existing && span-used>=record_size(len))) {
                *slot=(struct slot){dir->map[i],pos,existing?0:used,ino,0};
                return true;
            }
            pos+=span;
        }
    }
    if(dir->indexed) {
        if(existing) return false;
        *slot=(struct slot){.growth=slack>=record_size(len)?0:growth};
        return true;
    }
    if(v->fc_capture && !existing) {
        *slot=(struct slot){.growth=1};
        return true;
    }
    /* A new direct directory block needs no indirect pointer edits. */
    if(existing || dir->count>=12 || v->dir_bytes>DIRECTORY_LIMIT-v->unit) return false;
    if(v->ext4) {
        unsigned runs=1;
        for(unsigned i=1;i<dir->count;i++) if(dir->map[i]!=dir->map[i-1]+1) runs++;
        if(runs>=4 || dir->indirect) return false;
    }
    *slot=(struct slot){.growth=1};
    return true;
}
enum edit { INSERT, REMOVE, REPLACE };
static bool edit_dir(struct volume *v,struct inode *dir,const char *name,struct inode *child,
                     struct slot slot,enum edit action,uint8_t *buf) {
    if(dir->indexed && !slot.block) return action==INSERT && dx_split(v,dir,name,child,buf);
    /* Ordinary growth updates the inode here. Fast recovery stages the
     * leaf now and encodes the directory map after the last insertion. */
    bool direct=!slot.block && !v->fc_capture;
    if(!slot.block) {
        if(v->fc_capture) {
            dir=fc_grow(v,dir,1);
            if(!dir) return false;
            slot.block=dir->map[dir->count-1];
        } else if(!reserve_blocks(v,&slot.block,1)) return false;
        zero(buf,v->unit);put16(buf+4,directory_space(v));
    } else if(!read_block(v,slot.block,buf)) return false;
    uint8_t *p=buf+slot.offset;
    unsigned span=le16(p+4);
    if(span>v->unit-slot.offset || span<slot.split+record_size(length(name))) return false;
    if(le32(p)!=slot.expected) return false;
    if(action==REPLACE) {
        put32(p,child->number);
    } else if(action==REMOVE) {
        zero(p,span);put16(p+4,span);
    } else {
        if(slot.split) put16(p+4,slot.split);
        record(v,p+slot.split,span-slot.split,name,child->number,child->directory);
    }
    if(v->types && action!=REMOVE)
        p[slot.split+7]=child->link?7:child->directory?2:1;
    seal_directory(v,dir,buf);
    if(direct && !v->journal_data && !dir->journal_data) {
        if(!payload(v,slot.block,buf)) return false;
    } else if(!store_block(v,slot.block,buf)) return false;
    if(direct && !save_groups(v)) return false;
    uint64_t pos=inode_pos(v,dir->number);
    if(!meta_read(v,pos,buf,v->isize)) return false;
    if(direct) {
        if(!v->ext4) put32(buf+40+4*dir->count,slot.block);
        dir->map[dir->count++]=slot.block;dir->size+=v->unit;
        if(v->ext4 && !ext4_encode(v,dir,buf)) return false;
        put32(buf+4,dir->size);put32(buf+28,dir->size/512);
        v->dir_bytes+=v->unit;v->mapped++;
    }
    /* A replaced directory already contributed one parent link. */
    if(child->directory && action!=REPLACE) {
        if(action==REMOVE) dir->links--;
        else dir->links++;
        put16(buf+26,dir->links);
    }
    put32(buf+12,now());put32(buf+16,now());
    return save_inode(v,dir,buf);
}

static unsigned pointer_blocks(unsigned count,unsigned per) {
    if(count<=12) return 0;
    return count<=12+per?1:2+(count-13)/per;
}
/* Large full-data writes checkpoint fresh contents and pointer blocks
 * in isolation. Allocation maps and the inode stay private until the
 * final metadata transaction, even when the file exceeds the ring. */
static bool staged_write(struct volume *v,unsigned count,bool flagged) {
    return count>64 && (v->journal_data || flagged);
}
static bool fresh_block(struct volume *v,struct inode *f,unsigned home,const uint8_t *data) {
    if(!v->journal_data && !f->journal_data) return payload(v,home,data);
    if(!store_block(v,home,data)) return false;
    return f->directory || !staged_write(v,f->count,f->journal_data) ||
           v->log->count<JBD_STAGE_BLOCKS || jbd_commit(v,true);
}
static bool write_map(struct volume *v,struct inode *f,const uint8_t *data,unsigned parent,unsigned keep,
                      uint8_t *raw,uint8_t *buf) {
    unsigned n=f->count,per=v->unit/4;
    if(v->ext4) {
        ext4_reserve(v,f,keep);
        if(!reserve_blocks(v,f->map+n,f->indirect)) return false;
    }
    else if(!reserve_blocks(v,f->map+keep,n-keep+f->indirect)) return false;
    zero(raw+40,60);put32(raw+4,f->size);put32(raw+28,(n+f->indirect)*(v->unit/512));
    if(f->link && !n) {
        for(unsigned i=0;i<f->size;i++) raw[40+i]=data[i];
        return save_groups(v);
    }
    if(!v->ext4) for(unsigned i=0;i<keep && i<12;i++) put32(raw+40+4*i,f->map[i]);
    for(unsigned i=keep;i<n;i++) {
        unsigned bytes=f->size-i*v->unit;
        if(bytes>v->unit) bytes=v->unit;
        if(f->indexed) {
            /* The split stages new leaves and index nodes separately. */
            if(i<12) put32(raw+40+4*i,f->map[i]);
            continue;
        }
        if(f->directory) {
            record(v,buf,12,".",f->number,true);
            record(v,buf+12,directory_space(v)-12,"..",parent,true);
            seal_directory(v,f,buf);
        } else {
            for(unsigned j=0;j<bytes;j++) buf[j]=data[(i-keep)*v->unit+j];
            zero(buf+bytes,v->unit-bytes);
        }
        if(!fresh_block(v,f,f->map[i],buf)) return false;
        if(i<12) put32(raw+40+4*i,f->map[i]);
    }
    if(v->ext4 && !ext4_encode(v,f,raw)) return false;
    /* Pointer blocks follow the data map in mount-walk order. */
    if(!v->ext4 && n>12) {
        put32(raw+88,f->map[n]);
        for(unsigned i=0;i<per;i++) put32(buf+4*i,12+i<n?f->map[12+i]:0);
        if(!fresh_block(v,f,f->map[n],buf)) return false;
    }
    if(!v->ext4 && n>12+per) {
        put32(raw+92,f->map[n+1]);
        for(unsigned k=0;k<f->indirect-2;k++) {
            unsigned start=12+per*(1+k);
            for(unsigned i=0;i<per;i++) put32(buf+4*i,start+i<n?f->map[start+i]:0);
            if(!fresh_block(v,f,f->map[n+2+k],buf)) return false;
        }
        for(unsigned i=0;i<per;i++) put32(buf+4*i,i<f->indirect-2?f->map[n+2+i]:0);
        if(!fresh_block(v,f,f->map[n+1],buf)) return false;
    }
    if(!f->directory && staged_write(v,n,f->journal_data)) {
        if(v->log->count && !jbd_commit(v,true)) return false;
        if(!journal_begin(v)) return false;
    }
    return save_groups(v);
}

enum operation { WRITE, APPEND, SYMLINK, MKDIR, UNLINK, RMDIR, RENAME, HARDLINK };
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
static bool empty_dir(struct volume *v,const struct inode *dir) {
    for(struct entry *e=v->head;e;e=e->next)
        if(e->parent==dir->number) return false;
    return true;
}
static bool last_link(const struct inode *f) {
    return f->directory || f->links<=1;
}
/* Both unlink and replacement retire an inode only after its directory
 * record is durably gone. Other names retain the original allocation. */
static bool unlink_inode(struct volume *v,struct inode *f,uint8_t *raw) {
    bool last=last_link(f);
    put16(raw+26,last?0:f->links-1);
    if(last) put32(raw+20,now());
    put32(raw+12,now());
    return save_inode(v,f,raw) &&
           (!last || retire(v,f,true,0));
}
static void forget(struct volume *v,struct entry *e) {
    struct inode *f=e->inode;
    bool last=last_link(f);
    if(last) {
        if(f->directory) v->dir_bytes-=f->size;
        v->mapped-=f->count;
    } else {
        f->links--;
        if(e->owner) for(struct entry *a=v->head;a;a=a->next)
            if(a!=e && a->inode==f) { a->owner=true;break; }
    }
    drop(v,e);
    if(last) kfree(f);
}

/* Writable entries own full-capacity paths borrowed by the VFS. Rewrite
 * descendants before their root so even a borrowed source remains valid. */
static void rebase(struct volume *v,struct entry *root,const char *to) {
    unsigned a=length(root->path),b=length(to);
    for(struct entry *e=v->head;e;e=e->next) {
        if(e==root || !under(e->path,root->path)) continue;
        unsigned n=length(e->path)-a;
        if(b>a) {
            for(unsigned i=n+1;i;i--) e->path[b+i-1]=e->path[a+i-1];
        } else {
            for(unsigned i=0;i<=n;i++) e->path[b+i]=e->path[a+i];
        }
        for(unsigned i=0;i<b;i++) e->path[i]=to[i];
    }
    copy(root->path,to);
    vfs_reindex_borrowed_paths();
}

static bool change_parent(struct volume *v,struct inode *dir,struct slot up,unsigned parent,uint8_t *buf) {
    if(!read_block(v,up.block,buf) || le32(buf+up.offset)!=up.expected) return false;
    put32(buf+up.offset,parent);
    if(dir->indexed) return dx_store(v,dir,0,buf);
    seal_directory(v,dir,buf);
    return store_block(v,up.block,buf);
}

static bool move_entry(struct volume *v,const char *path,const char *to,bool *published,uint8_t *buf) {
    struct entry *e=lookup(v,path),*victim=lookup(v,to);
    if(!e || e==v->head || victim==v->head || e->inode->protected ||
       (published && (!victim || e->inode->directory || e->inode->link || victim->inode->link))) return false;
    /* Renaming two names of the same inode is a successful no-op. */
    if(victim && victim->inode==e->inode) return true;
    if(under(to,path) || under(path,to) || process_has_open_vfs_prefix(path) ||
       process_has_open_vfs_prefix(to)) return false;
    struct inode *f=e->inode,*old=victim?victim->inode:NULL;
    if(old) {
        if(old->protected || old->directory!=f->directory ||
           (old->directory && !empty_dir(v,old))) return false;
    } else if(vfs_lookup(to)) return false;
    const char *name,*dest;
    struct entry *parent=parent_of(v,path,&name),*target=parent_of(v,to,&dest);
    if(!parent || !target) return false;
    unsigned a=length(path),b=length(to);
    for(struct entry *child=v->head;child;child=child->next)
        if(under(child->path,path) && length(child->path)-a+b>=SRV_PATH_MAX) return false;

    struct slot from,insert,up={0};
    bool reparent=f->directory && parent!=target;
    if(!locate(v,parent->inode,name,f->number,buf,&from) ||
       !locate(v,target->inode,dest,old?old->number:0,buf,&insert) ||
       (insert.growth>v->free || insert.growth>MAP_LIMIT-v->mapped) ||
       (reparent && !locate(v,f,"..",parent->inode->number,buf,&up))) return false;
    uint8_t *raw=buf+v->unit;
    if(old && !meta_read(v,inode_pos(v,old->number),raw,v->isize)) return false;

    /* Remove in the private overlay first if a split could relocate the
     * source record. Its slack may even avoid allocating another leaf. */
    bool first=parent==target && parent->inode->indexed && !insert.block;
    bool ok=journal_begin(v);
    if(ok && first) ok=edit_dir(v,parent->inode,name,f,from,REMOVE,buf) &&
                       locate(v,parent->inode,dest,0,buf,&insert);
    if(ok) ok=edit_dir(v,target->inode,dest,f,insert,old?REPLACE:INSERT,buf);
    if(ok && reparent) ok=change_parent(v,f,up,target->inode->number,buf);
    if(ok && !first) ok=edit_dir(v,parent->inode,name,f,from,REMOVE,buf);
    if(ok) {
        ok=meta_read(v,inode_pos(v,f->number),buf,v->isize);
        if(ok) { put32(buf+12,now());ok=save_inode(v,f,buf); }
    }
    if(ok && old) ok=unlink_inode(v,old,raw);
    if(ok) ok=journal_commit(v);
    if(ok) {
        uint64_t flags=vfs_view_write_begin();
        if(victim) ok=vfs_unregister_path(victim->path);
        if(ok) {
            rebase(v,e,to);
            e->parent=target->inode->number;
            if(victim) forget(v,victim);
            if(published) *published=true;
        }
        vfs_view_write_end(flags);
    }
    if(!ok) v->failed=true;
    return ok;
}

/* Insert a second directory entry and raise i_links_count in the same
 * metadata transaction. No payload or inode allocation is needed. */
static bool add_name(struct volume *v,const char *path,const char *to,uint8_t *buf) {
    struct entry *e=lookup(v,path);
    if(!e || e->inode->directory || e->inode->protected ||
       e->inode->links>=65000 || lookup(v,to) || v->nodes>=tree_node_limit(v)) return false;
    const char *name;
    struct entry *parent=parent_of(v,to,&name);
    struct slot slot;
    if(!parent || !locate(v,parent->inode,name,0,buf,&slot) ||
       slot.growth>v->free || slot.growth>MAP_LIMIT-v->mapped || !vfs_reserve_nodes(1)) return false;
    struct inode *f=e->inode;
    uint8_t *raw=buf+v->unit;
    if(!meta_read(v,inode_pos(v,f->number),raw,v->isize) || le16(raw+26)!=f->links) return false;
    struct entry *alias=kcalloc(1,sizeof(*alias)+SRV_PATH_MAX);
    if(!alias) return false;
    copy(alias->path,to);
    alias->volume=v;alias->parent=parent->inode->number;alias->inode=f;
    put16(raw+26,f->links+1);
    put32(raw+12,now());
    bool ok=journal_begin(v) && edit_dir(v,parent->inode,name,f,slot,INSERT,buf) &&
        save_inode(v,f,raw) && journal_commit(v);
    if(ok) {
        f->links++;
        uint64_t flags=vfs_view_write_begin();
        ok=publish_entry(alias);
        if(ok) {
            v->tail->next=alias;v->tail=alias;v->nodes++;v->files++;
        } else vfs_unregister_path(to);
        vfs_view_write_end(flags);
    }
    if(!ok) { v->failed=true;kfree(alias); }
    return ok;
}

static bool mutate(struct volume *v,enum operation op,const char *path,
                   const uint8_t *data,unsigned size,unsigned mode,uint32_t uid,uint32_t gid,bool *retryable,uint8_t *buf) {
    struct entry *e=lookup(v,path);
    bool remove=op==UNLINK || op==RMDIR,dir=op==MKDIR || op==RMDIR;
    bool create=!e,link=op==SYMLINK;
    if(op==APPEND && (!e || size<=e->inode->size)) return false;
    if(e && (link || (e->inode->link && !remove))) return false;
    if((create && remove) || (e && (e==v->head || e->inode->protected ||
       e->inode->directory!=dir || op==MKDIR))) return false;
    if(remove && process_has_open_vfs_prefix(path)) return false;
    if(op==RMDIR && !empty_dir(v,e->inode)) return false;
    const char *name;
    struct entry *parent=parent_of(v,path,&name);
    struct slot slot;
    if(!parent || !locate(v,parent->inode,name,e?e->inode->number:0,buf,&slot)) return false;
    unsigned grow=slot.growth;
    unsigned count=op==MKDIR?1:(size+v->unit-1)/v->unit,extra=v->ext4?0:pointer_blocks(count,v->unit/4);
    if(link && size<60) count=0;
    /* Preserve complete prefix blocks. Replace the partial tail and
     * pointer tree on fresh blocks, then switch the inode atomically. */
    unsigned keep=op==APPEND?e->inode->size/v->unit:0;
    if(count-keep+extra+grow>v->free || (create && !v->unused)) {
        if(retryable) *retryable=true;
        return false;
    }
    struct inode *old=e?e->inode:NULL;
    bool flagged=old?old->journal_data:parent->inode->journal_data;
    bool staging=staged_write(v,count,flagged);
    if(v->mapped+count+grow-((op==WRITE || op==APPEND) && old?old->count:0)>MAP_LIMIT ||
       v->dir_bytes+(grow+(op==MKDIR))*v->unit>DIRECTORY_LIMIT ||
       (create && (v->nodes>=tree_node_limit(v) || vfs_lookup(path) || !vfs_reserve_nodes(1)))) return false;
    struct entry *added=NULL;
    if(create) {
        added=kcalloc(1,sizeof(*added)+SRV_PATH_MAX);
        if(!added) return false;
        copy(added->path,path);added->volume=v;added->parent=parent->inode->number;
    }
    struct inode *fresh=NULL;
    if(!remove) {
        fresh=new_map(v,count+(link?(size+4)/4:0),dir);
        if(!fresh) { kfree(added);return false; }
        if(link) {
            fresh->link=(char *)(fresh->map+count);
            copy(fresh->link,(const char *)data);
        }
        fresh->journal_data=flagged;
        fresh->size=dir?v->unit:size;fresh->directory=dir;
        fresh->count=count;fresh->indirect=extra;
        for(unsigned i=0;i<keep;i++) fresh->map[i]=old->map[i];
        if(v->ext4 && (!ext4_plan(v,fresh,keep) || count-keep+fresh->indirect+grow>v->free)) {
            if(retryable) *retryable=true;
            kfree(fresh);kfree(added);return false;
        }
        fresh->links=old?old->links:(dir?2:1);
    }
    uint8_t *raw=buf+v->unit;
    if(old && !meta_read(v,inode_pos(v,old->number),raw,v->isize)) {
        kfree(fresh);kfree(added);return false;
    }
    /* Only fresh blocks may reach disk before journal_commit. */
    bool ok=true;
    if(staging && v->outstanding) ok=jbd_checkpoint(v);
    if(ok && !staging) ok=journal_begin(v);
    if(ok && fresh) {
        if(create) {
            fresh->number=reserve_inode(v,dir);
            zero(raw,v->isize);
            put16(raw,(link?VFS_MODE_IFLNK:dir?VFS_MODE_IFDIR:VFS_MODE_IFREG)|mode);
            put16(raw+2,uid);put16(raw+120,uid>>16);
            put16(raw+24,gid);put16(raw+122,gid>>16);
            if(flagged) put32(raw+32,0x4000);
            put16(raw+26,fresh->links);put32(raw+8,now());
        } else {
            fresh->number=old->number;
            put16(raw,le16(raw)&~06000u);
        }
        if(v->ext4) {
            if(create && v->isize>=160) put16(raw+128,32);
            fresh->seed=jbd_crc32c(ext4_number_crc(v->ext4_seed,fresh->number),raw+100,4);
        }
        put32(raw+12,now());put32(raw+16,now());
        ok=fresh->number && write_map(v,fresh,data,parent->inode->number,keep,raw,buf) &&
           save_inode(v,fresh,raw);
        if(ok && old) ok=retire(v,old,false,keep);
    }
    if(ok && create) ok=edit_dir(v,parent->inode,name,fresh,slot,INSERT,buf);
    if(ok && remove) ok=edit_dir(v,parent->inode,name,old,slot,REMOVE,buf) && unlink_inode(v,old,raw);
    if(ok) ok=journal_commit(v);
    if(ok && staging && v->outstanding) ok=jbd_checkpoint(v);
    if(ok && remove) ok=vfs_unregister_path(path);
    if(ok && added) {
        added->inode=fresh;added->owner=true;
        ok=publish_entry(added);
        if(ok) {
            v->tail->next=added;v->tail=added;v->nodes++;
            if(link) v->has_links=true;
            if(!dir) v->files++;
            added=NULL;
        }
    }
    if(ok && remove) {
        forget(v,e);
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

/* Update all names only after a durable transaction. Never replace the
 * shared VFS identity while refreshing an existing hard link. */
static void refresh_metadata(struct volume *v) {
    for(struct entry *e=v->head;e;e=e->next) {
        if(!e->inode->metadata_dirty || e->inode->link) continue;
        const struct vfs_node *node=vfs_lookup(e->path);
        if(!node || node->immutable) continue;
        struct vfs_metadata m=e->inode->metadata;
        m.inode=node->metadata.inode;
        (void)vfs_set_metadata(e->path,&m);
    }
    for(struct entry *e=v->head;e;e=e->next) e->inode->metadata_dirty=false;
}

static bool ext_metadata_changed(const char *path,const struct vfs_metadata *m) {
    if(!m || m->uid>UINT32_MAX || m->gid>UINT32_MAX || m->atime>INT32_MAX ||
       m->mtime>INT32_MAX || m->ctime>INT32_MAX) return false;
    struct fs_scope scope;
    if(!fs_scope_enter(&scope)) return false;
    bool ok=false;
    for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++) {
        struct volume *v=mounts+i;
        if(!can_write(v) || v->active || !under(path,v->path)) continue;
        struct entry *e=lookup(v,path);
        if(!e || e->inode->protected || reader_busy(path,false)) break;
        /* Only timestamps can change on a symlink. Preserve the inline
         * target bytes and never accept an owner or mode change here. */
        if(e->inode->link && (m->mode!=e->inode->metadata.mode ||
           m->uid!=e->inode->metadata.uid || m->gid!=e->inode->metadata.gid)) break;
        struct inode *f=e->inode;
        uint8_t *raw=kmalloc(v->isize);
        if(!raw) break;
        v->active=true;
        if(meta_read(v,inode_pos(v,f->number),raw,v->isize)) {
            unsigned mode=(le16(raw)&VFS_MODE_IFMT)|(m->mode&07777);
            if(m->uid!=f->metadata.uid || m->gid!=f->metadata.gid) mode&=~06000u;
            put16(raw,mode);
            put16(raw+2,m->uid);put16(raw+120,m->uid>>16);
            put16(raw+24,m->gid);put16(raw+122,m->gid>>16);
            if(v->ext4 && v->isize>=144 && le16(raw+128)>=16) {
                if(m->atime!=f->metadata.atime) put32(raw+140,0);
                if(m->mtime!=f->metadata.mtime) put32(raw+136,0);
                put32(raw+132,0);
            }
            put32(raw+8,m->atime);put32(raw+12,m->ctime);put32(raw+16,m->mtime);
            ok=journal_begin(v) && save_inode(v,f,raw) && journal_commit(v);
            if(ok) refresh_metadata(v);
            else v->failed=true;
        }
        v->active=false;kfree(raw);
        break;
    }
    fs_scope_leave(&scope);
    return ok;
}

static bool change(enum operation op,const char *path,const char *to,const uint8_t *data,
                   uint64_t size,uint64_t mode,uint64_t uid,uint64_t gid,
                   bool *retryable,bool *published) {
    if(!path || length(path)>=SRV_PATH_MAX || size>READ_LIMIT || (!data && size) ||
       ((op==RENAME || op==HARDLINK) && (!to || length(to)>=SRV_PATH_MAX))) return false;
    if(mode==UINT64_MAX) mode=op==MKDIR?0755:0644;
    if((mode&~0777ull) || uid>UINT32_MAX || gid>UINT32_MAX) return false;
    struct fs_scope scope;
    if(!fs_scope_enter(&scope)) return false;
    bool ok=false;
    for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++) {
        struct volume *v=mounts+i;
        if(!can_write(v) || v->active || !under(path,v->path) || (to && !under(to,v->path))) continue;
        if((uid || gid) && !v->credential_mount) break;
        if(reader_busy(path,true) || (to && reader_busy(to,true))) break;
        v->active=true;
        uint8_t *buf=kmalloc(2*v->unit);
        if(buf && large_prepare(v,path,op==RMDIR) && (!to || large_prepare(v,to,true)))
            ok=op==HARDLINK?add_name(v,path,to,buf):
                    op==RENAME?move_entry(v,path,to,published,buf):
                              mutate(v,op,path,data,size,mode,uid,gid,retryable,buf);
        if(ok) refresh_metadata(v);
        kfree(buf);v->active=false;break;
    }
    fs_scope_leave(&scope);
    return ok;
}
static bool write_ext2(const char *path,const uint8_t *data,uint64_t size,uint64_t mode,
                       uint64_t uid,uint64_t gid,bool *retryable) {
    return change(WRITE,path,NULL,data,size,mode,uid,gid,retryable,NULL);
}
static bool mkdir_ext2(const char *path,uint64_t mode,uint64_t uid,uint64_t gid) {
    return change(MKDIR,path,NULL,NULL,0,mode,uid,gid,NULL,NULL);
}
static bool hardlink_ext(const char *from,const char *to) {
    return change(HARDLINK,from,to,NULL,0,0,0,0,NULL,NULL);
}
static bool symlink_ext(const char *target,const char *path) {
    if(!target || !*target || length(target)>=SRV_PATH_MAX) return false;
    return change(SYMLINK,path,NULL,(const uint8_t *)target,length(target),0777,0,0,NULL,NULL);
}
static bool unlink_ext2(const char *path) { return change(UNLINK,path,NULL,NULL,0,0,0,0,NULL,NULL); }
static bool rmdir_ext2(const char *path) { return change(RMDIR,path,NULL,NULL,0,0,0,0,NULL,NULL); }
static bool rename_ext2(const char *path,const char *to) { return change(RENAME,path,to,NULL,0,0,0,0,NULL,NULL); }
static bool replace_ext2(const char *path,const char *to,bool *published) {
    return published && change(RENAME,path,to,NULL,0,0,0,0,NULL,published);
}

static int64_t stream_new(struct volume *v,char *path,unsigned mode,uint64_t uid,uint64_t gid) {
    if(uid>UINT32_MAX || gid>UINT32_MAX || mode>0777) return SRV_ERR_INVAL;
    if(!large_prepare(v,path,false)) return SRV_ERR_IO;
    if(lookup(v,path) || vfs_lookup(path)) return SRV_ERR_EXIST;
    uint8_t *buf=kmalloc(2*v->unit);
    if(!buf) return SRV_ERR_NOMEM;
    bool full=false,ok=mutate(v,WRITE,path,NULL,0,mode,uid,gid,&full,buf);
    kfree(buf);
    if(ok) refresh_metadata(v);
    return ok?0:full?SRV_ERR_NOSPC:SRV_ERR_IO;
}

static int64_t stream_extend(struct range_reader *h,struct entry *e,const uint8_t *data,unsigned n) {
    struct volume *v=e->volume;
    unsigned size=e->inode->size,per=v->unit/4,tail=size%v->unit;
    if(size!=h->node->size || e->inode->links!=1) return SRV_ERR_IO;
    if(n>STREAM_LIMIT-size || (!v->ext4 && (size+n+v->unit-1)/v->unit>12+per+per*per))
        return SRV_ERR_FBIG;
    uint8_t *buf=kmalloc(2*v->unit+tail+n);
    if(!buf) return SRV_ERR_NOMEM;
    uint8_t *suffix=buf+2*v->unit;
    bool full=false,ok=!tail || read_range(e,suffix,size-tail,tail,NULL,NULL);
    for(unsigned i=0;i<n;i++) suffix[tail+i]=data[i];
    if(ok) ok=mutate(v,APPEND,e->path,suffix,size+n,0,0,0,&full,buf);
    kfree(buf);
    if(ok) refresh_metadata(v);
    return ok?(int64_t)n:full?SRV_ERR_NOSPC:SRV_ERR_IO;
}
