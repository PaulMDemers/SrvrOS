/* Fast commits describe outcomes. Keep the ordered range and name changes
 * and the last inode snapshot until every tail has passed its checksum. */
enum fc_tag { FC_ADD=1,FC_DEL,FC_CREATE,FC_LINK,FC_UNLINK,FC_INODE,FC_PAD,FC_TAIL,FC_HEAD };
struct fc_record {
    struct fc_record *next,*range;
    unsigned tag,len;
    uint8_t data[];
};
struct fc_file {
    struct fc_file *next;
    struct fc_record *snapshot,*ranges,*last;
    struct inode *inode,*tree;
    unsigned ino,parent,from,to;
    bool fresh,linked,has_link,deleting;
};
struct fc_plan {
    struct fc_record *head,*tail;
    struct fc_file *files;
    unsigned bytes,count,work;
    bool structural;
};
static void fc_release(struct fc_plan *plan) {
    while(plan->head) {
        struct fc_record *r=plan->head;
        plan->head=r->next;kfree(r);
    }
    while(plan->files) {
        struct fc_file *p=plan->files;
        plan->files=p->next;
        kfree(p->tree);
        if(p->fresh) kfree(p->inode);
        kfree(p);
    }
}
static struct fc_file *fc_find(struct fc_plan *plan,unsigned ino) {
    for(struct fc_file *p=plan->files;p;p=p->next) if(p->ino==ino) return p;
    return NULL;
}
static bool fc_collect(struct volume *v,struct fc_plan *plan,unsigned tag,const uint8_t *d,unsigned len) {
    bool name=tag>=FC_CREATE && tag<=FC_UNLINK;
    if(!tag || tag>FC_INODE || (name && (len<=8 || len>8+SRV_NAME_MAX)) ||
       (tag==FC_ADD && len!=16) || (tag==FC_DEL && len!=12) ||
       (tag==FC_INODE && (len<132 || len>4+v->isize))) return false;
    unsigned ino=le32(d+(name?4:0));
    if(ino<11 || ino>v->inodes || ino==v->orphan || len>DIRECTORY_LIMIT-plan->bytes) return false;
    plan->bytes+=len;
    if(tag!=FC_INODE) plan->structural=true;
    struct fc_file *p=fc_find(plan,ino);
    if(!p) {
        if(++plan->count>NODE_LIMIT || !(p=kcalloc(1,sizeof(*p)))) return false;
        p->ino=ino;p->next=plan->files;plan->files=p;
    }
    struct fc_record *r=kcalloc(1,sizeof(*r)+len);
    if(!r) return false;
    if(plan->tail) plan->tail->next=r;
    else plan->head=r;
    plan->tail=r;r->tag=tag;r->len=len;
    for(unsigned i=0;i<len;i++) r->data[i]=d[i];
    if(tag==FC_INODE) p->snapshot=r;
    if(tag==FC_LINK) p->has_link=true;
    if(tag==FC_CREATE) {
        if(p->parent || !le32(d)) return false;
        p->parent=le32(d);
    }
    if(tag==FC_ADD || tag==FC_DEL) {
        if(p->last) p->last->range=r;
        else p->ranges=r;
        p->last=r;
    }
    return true;
}
static struct inode *fc_existing(struct volume *v,unsigned ino) {
    for(struct entry *e=v->head;e;e=e->next) if(e->inode->number==ino) return e->inode;
    return NULL;
}
static bool fc_allocate(struct volume *v,unsigned b) {
    if(b<v->first || b>=v->blocks || !b) return false;
    unsigned index=b-v->first,k=index%v->bpg;
    struct group *g=v->group+index/v->bpg;
    if(!g->free || bit(g->allocated,k)) return false;
    g->allocated[k/8]|=1u<<(k%8);
    g->free--;v->free--;g->changed=true;
    return true;
}

/* The orphan walk has already separated the live prefix from blocks
 * beyond EOF. Only a mapping retained at the same offset may reuse it. */
static unsigned fc_original(struct inode *f,unsigned i) {
    if(i>=f->count) return 0;
    unsigned unwritten=f->map[f->count+f->aux_limit+i];
    return unwritten?unwritten|EXT4_UNWRITTEN:f->map[i];
}

static bool fc_map(struct volume *v,struct fc_plan *plan,struct fc_file *p,
                   uint8_t *raw,unsigned *map,unsigned count) {
    struct inode *f=p->inode;
    unsigned size=le32(raw+4),keep=(size+v->unit-1)/v->unit,used=0;
    if(!p->fresh) {
        for(unsigned i=0;i<f->count;i++) map[i]=fc_original(f,i);
        if(!f->truncating && !free_blocks(v,f->map,f->count+f->indirect)) return false;
    }
    for(struct fc_record *r=p->ranges;r;r=r->range) {
        uint8_t *e=r->data+4;
        unsigned start=le32(e),b=0,len=le32(e+4);
        if(r->tag==FC_ADD) {
            len=le16(e+4);b=le32(e+8);
            if(le16(e+6) || !b || b>=v->blocks) return false;
            if(len>32768) { len-=32768;b|=EXT4_UNWRITTEN; }
            if(len>v->blocks-(b&~EXT4_UNWRITTEN)) return false;
        }
        if(f->truncating && r->tag==FC_DEL) {
            /* A deletion may span blocks already excluded by i_size. */
            unsigned limit=STREAM_LIMIT/v->unit;
            if(!len || start>=limit || len>limit-start) return false;
            if(start>=count) continue;
            if(len>count-start) len=count-start;
        }
        if(!len || start>=count || len>count-start || len>MAP_LIMIT-plan->work) return false;
        plan->work+=len;
        for(unsigned k=0;k<len;k++) map[start+k]=b?b+k:0;
    }
    /* Growth must replace or punch a partial old EOF block. Its old
     * slack can contain bytes discarded by the interrupted truncate. */
    if(f->truncating && size>f->size && f->size%v->unit && f->map[f->count-1] &&
       map[f->count-1]==f->map[f->count-1]) return false;
    for(unsigned i=0;i<count;i++) if(map[i]) {
        bool retained=f->truncating && map[i]==fc_original(f,i);
        if(i>=keep || (!retained && !fc_allocate(v,map[i]&~EXT4_UNWRITTEN))) return false;
        used++;
    }
    p->tree->size=size;p->tree->count=keep;p->tree->seed=f->seed;
    ext4_layout(v,p->tree,&p->tree->indirect);
    put32(raw+28,(used+p->tree->indirect)*(v->unit/512));
    return true;
}

/* Allocate tree nodes only after all explicit data ranges have been
 * reserved. No allocator choice may consume a subsequent ADD_RANGE. */
static bool fc_encode(struct volume *v,struct fc_file *p,uint8_t *raw) {
    struct inode *f=p->tree;
    return meta_read(v,inode_pos(v,p->ino),raw,v->isize) &&
           reserve_blocks(v,f->map+f->count,f->indirect) &&
           ext4_encode(v,f,raw) && save_inode(v,p->inode,raw);
}

/* A short target lives in i_block. A long one needs exactly one
 * initialized data block, explicitly allocated by the range log. Never
 * import physical pointers from the inode snapshot. */
static bool fc_symlink(struct volume *v,struct fc_file *p,uint8_t *raw) {
    struct inode *f=p->inode;
    struct fc_record *r=p->ranges;
    f->size=le32(raw+4);
    bool fast=!le32(raw+32);
    if(fast) {
        if(r || f->size>=60 || raw[40+f->size] || le32(raw+28)) return false;
    } else {
        if(f->size<60 || !r || r->range || r->tag!=FC_ADD || le32(r->data+4) ||
           le32(r->data+8)!=1 || le32(raw+28)!=v->unit/512) return false;
        f->count=1;f->map[0]=le32(r->data+12);
        uint8_t end;
        if(!fc_allocate(v,f->map[0]) || !ext4_encode(v,f,raw) ||
           !meta_read(v,(uint64_t)f->map[0]*v->unit+f->size,&end,1) || end) return false;
    }
    return load_link(v,f,raw,fast) && save_inode(v,f,raw);
}

static bool fc_prepare(struct volume *v,struct fc_plan *plan,struct fc_file *p,uint8_t *raw) {
    struct inode *f=fc_existing(v,p->ino);
    const uint8_t *snap=p->snapshot?p->snapshot->data+4:NULL;
    unsigned len=snap?p->snapshot->len-4:0;
    if(snap && (len%4 || len!=128+(v->isize>128 && len>128?le16(snap+128):0) ||
                le32(snap+4)>STREAM_LIMIT || le32(snap+108) || le32(snap+104) ||
                le32(snap+116) || (le32(snap+20) && (!f || !f->truncating)))) return false;
    if(p->parent) {
        if(f || !snap) return false;
        unsigned mode=le16(snap)&0170000,index=p->ino-1,k=index%v->ipg;
        bool dir=mode==VFS_MODE_IFDIR,link=mode==VFS_MODE_IFLNK;
        unsigned size=le32(snap+4),flags=le32(snap+32);
        if(flags!=EXT4_EXTENTS && !(link && flags==0)) return false;
        if(link && (!size || size>=SRV_PATH_MAX || size>=v->unit)) return false;
        struct group *g=v->group+index/v->ipg;
        if((!dir && !link && mode!=VFS_MODE_IFREG) || !g->unused || bit(g->inodes,k)) return false;
        if(dir && p->ranges) return false;
        g->inodes[k/8]|=1u<<(k%8);g->unused--;v->unused--;g->changed=true;
        if(dir) g->dirs++;
        f=new_map(v,link?1+(size+4)/4:dir?1:0,dir);
        if(!f) return false;
        p->fresh=true;p->inode=f;
        f->number=p->ino;f->directory=dir;f->links=dir?2:0;
        f->seed=ext4_number_crc(ext4_number_crc(v->ext4_seed,p->ino),le32(snap+100));
        zero(raw,v->isize);
        for(unsigned i=0;i<len;i++) raw[i]=snap[i];
        if(dir) return true;
        if(link) return fc_symlink(v,p,raw);
    } else {
        if(!f || f->protected || (f->link && p->ranges) || f->journal_data ||
           !meta_read(v,inode_pos(v,p->ino),raw,v->isize)) return false;
        p->inode=f;
        if(snap) {
            if(le32(snap+20) && le32(snap+20)!=le32(raw+20)) return false;
            if((le16(raw)&0170000)!=(le16(snap)&0170000) || le32(raw+100)!=le32(snap+100) ||
               le32(raw+32)!=le32(snap+32) ||
               (!f->directory && !p->ranges && le32(raw+4)!=le32(snap+4))) return false;
            if(f->link && !f->count)
                for(unsigned i=0;i<f->size;i++) if(raw[40+i]!=snap[40+i]) return false;
            for(unsigned i=0;i<len;i++)
                if(i<4 || (i>=8 && i<20) || (i>=24 && i<26) || (i>=36 && i<40) ||
                   (i>=120 && i<124) || (i>=132 && i<156)) raw[i]=snap[i];
            if(!f->directory) put32(raw+4,le32(snap+4));
        }
    }
    if(p->ranges || p->fresh) {
        if(f->directory || !snap) return false;
        unsigned count=(le32(raw+4)+v->unit-1)/v->unit;
        if(count<f->count) count=f->count;
        if(count>MAP_LIMIT-plan->work) return false;
        plan->work+=count;
        p->tree=new_map(v,count,false);
        if(!p->tree || !fc_map(v,plan,p,raw,p->tree->map,count)) return false;
        /* Reserve even a transient mapping to catch conflicting claims.
         * Do not publish a new tree for an expected final unlink. */
        if(f->truncating && !le16(snap+26)) {
            p->deleting=true;
            return true;
        }
    }
    return save_inode(v,f,raw);
}

static bool fc_mkdir(struct volume *v,struct fc_file *p,uint8_t *buf) {
    struct inode *f=p->inode;
    if(v->mapped>=MAP_LIMIT || v->dir_bytes>DIRECTORY_LIMIT-v->unit ||
       !reserve_blocks(v,f->map,1)) return false;
    v->mapped++;v->dir_bytes+=v->unit;
    f->count=1;f->size=v->unit;
    zero(buf,v->unit);
    record(v,buf,12,".",f->number,true);
    record(v,buf+12,directory_space(v)-12,"..",p->parent,true);
    seal_directory(v,f,buf);
    if(!store_block(v,f->map[0],buf)) return false;
    zero(buf,v->isize);
    for(unsigned i=0;i<p->snapshot->len-4;i++) buf[i]=p->snapshot->data[i+4];
    put32(buf+4,v->unit);put32(buf+28,v->unit/512);put16(buf+26,2);
    return ext4_encode(v,f,buf) && save_inode(v,f,buf);
}

/* The walk and the plan own the original inodes. Keep a separate map
 * across repeated insertions, including into a just-created directory.
 * Only the final extent tree may have pages in the promoted journal. */
struct fc_dir {
    struct fc_dir *next;
    struct inode *original,*grown;
    unsigned capacity;
};
static struct fc_dir *fc_directory(struct volume *v,unsigned ino) {
    for(struct fc_dir *d=v->fc_dirs;d;d=d->next)
        if(d->original->number==ino) return d;
    return NULL;
}
static struct inode *fc_grow(struct volume *v,struct inode *old,unsigned add) {
    if(add>MAP_LIMIT-v->mapped || add*v->unit>DIRECTORY_LIMIT-v->dir_bytes) return NULL;
    struct fc_dir *d=fc_directory(v,old->number);
    if(!d) {
        d=kcalloc(1,sizeof(*d));
        if(!d) return NULL;
        d->original=old;d->next=v->fc_dirs;v->fc_dirs=d;
    }
    unsigned count=old->count+add;
    if(count>d->capacity) {
        unsigned capacity=count*2;
        if(capacity>DIRECTORY_LIMIT/v->unit) capacity=DIRECTORY_LIMIT/v->unit;
        struct inode *f=new_map(v,capacity,true);
        if(!f) return NULL;
        *f=*old;f->indirect=0;f->aux_limit=0;
        for(unsigned i=0;i<old->count;i++) f->map[i]=old->map[i];
        kfree(d->grown);d->grown=f;d->capacity=capacity;
    }
    struct inode *f=d->grown;
    if(!reserve_blocks(v,f->map+f->count,add)) return NULL;
    f->count=count;f->size=count*v->unit;
    v->mapped+=add;v->dir_bytes+=add*v->unit;
    return f;
}
static bool fc_save_dir(struct volume *v,struct fc_dir *d,uint8_t *buf) {
    struct inode *f=d->grown,*old=d->original;
    ext4_layout(v,f,&f->indirect);
    if(!meta_read(v,inode_pos(v,f->number),buf,v->isize) ||
       !reserve_blocks(v,f->map+f->count,f->indirect) || !ext4_encode(v,f,buf)) return false;
    put32(buf+4,f->size);
    put32(buf+28,(f->count+f->indirect)*(v->unit/512));
    return save_inode(v,f,buf) && free_blocks(v,old->map+old->count,old->indirect);
}

/* Pair LINK and UNLINK per directory, even across intervening edits.
 * Do not treat either half as a second parent or retire the subtree.
 * The final ownership walk also rejects cycles and unreachable inodes. */
static bool fc_move(struct volume *v,struct fc_file *p,unsigned parent,bool remove,uint8_t *buf) {
    unsigned *side=remove?&p->from:&p->to;
    if(*side) return false;
    *side=parent;
    if(!p->from || !p->to) return true;
    struct fc_dir *map=fc_directory(v,p->ino);
    struct inode *dir=map?map->grown:p->inode;
    struct slot up;
    if(!locate(v,dir,"..",p->from,buf,&up) ||
       (p->from!=p->to && !change_parent(v,dir,up,p->to,buf))) return false;
    p->from=p->to=0;
    return true;
}

static bool fc_name(struct volume *v,struct fc_plan *plan,struct fc_record *r,uint8_t *buf) {
    unsigned parent=le32(r->data),ino=le32(r->data+4);
    struct fc_file *p=fc_find(plan,ino),*d=fc_find(plan,parent);
    struct inode *dir=d?d->inode:fc_existing(v,parent),*f=p->inode;
    if(!dir || !dir->directory || dir->protected || !dir->links || dir==f ||
       (d && d->fresh && !d->linked)) return false;
    char name[SRV_NAME_MAX+1];
    for(unsigned i=8;i<r->len;i++) {
        unsigned c=r->data[i];
        if(c<32 || c==127 || c=='/') return false;
        name[i-8]=c;
    }
    name[r->len-8]=0;
    if(same(name,".") || same(name,"..")) return false;
    bool remove=r->tag==FC_UNLINK;
    if(r->tag==FC_CREATE) {
        if(!p->fresh || p->linked || (f->directory && !fc_mkdir(v,p,buf))) return false;
        p->linked=true;
    } else if(p->fresh && !p->linked) return false;
    bool move=f->directory && p->has_link && r->tag!=FC_CREATE;
    if(remove && !f->links) return false;
    if(remove && f->directory && !move && (p->fresh || fc_directory(v,ino) || !empty_dir(v,f))) return false;
    struct slot slot;
    struct fc_dir *map=fc_directory(v,parent);
    if(map) dir=map->grown;
    if(!locate(v,dir,name,remove?ino:0,buf,&slot) ||
       !edit_dir(v,dir,name,f,slot,remove?REMOVE:INSERT,buf)) return false;
    map=fc_directory(v,parent);
    if(map) map->original->links=map->grown->links;
    if(move) return fc_move(v,p,parent,remove,buf);
    if(remove) f->links=f->directory?0:f->links-1;
    else if(!f->directory && ++f->links>65535) return false;
    return true;
}
static bool fc_finish(struct volume *v,struct fc_file *p,uint8_t *buf) {
    struct inode *f=p->inode;
    if(!meta_read(v,inode_pos(v,p->ino),buf,v->isize)) return false;
    if(p->from || p->to) return false;
    if(p->snapshot && le16(p->snapshot->data+4+26)!=f->links) return false;
    /* Directory snapshots may precede or follow the logged insertions.
     * Never allocate from a size hint or import the snapshot's pointers. */
    if(f->directory && p->snapshot) {
        unsigned size=le32(p->snapshot->data+8);
        if(size!=f->size && size!=le32(buf+4)) return false;
    }
    if(p->deleting) {
        /* Link counts matched the snapshot. Cleanup will release the
         * original map, so cancel only the new reservations here. */
        for(unsigned i=0;i<p->tree->count;i++) {
            unsigned b=p->tree->map[i];
            if(!b || b==fc_original(f,i)) continue;
            b&=~EXT4_UNWRITTEN;
            if(!free_blocks(v,&b,1)) return false;
        }
        return true;
    }
    if(f->truncating && p->tree) {
        /* All allocation decisions are complete. Retire the old tree
         * and reclaim the unchanged prefix without allowing other inodes
         * to claim it between the two operations. */
        struct inode *tree=p->tree;
        if(!f->links || !free_blocks(v,f->map,f->count+f->indirect) || !release_tail(v,f))
            return false;
        for(unsigned i=0;i<tree->count;i++) {
            unsigned b=tree->map[i];
            if(b && b==fc_original(f,i) && !fc_allocate(v,b&~EXT4_UNWRITTEN)) return false;
        }
        put32(buf+20,0);
        f->truncating=false;
        put16(buf+26,f->links);
        return save_inode(v,f,buf) && clear_slack(v,tree,buf);
    }
    if(!f->links) {
        if(p->fresh || p->ranges) return false;
        if(f->truncating) return true; /* Orphan cleanup owns the final unlink. */
        put32(buf+20,now());
        if(!retire(v,f,true,0)) return false;
    }
    put16(buf+26,f->links);
    return save_inode(v,f,buf);
}

static bool fc_stage(struct volume *v,struct fc_plan *plan,uint8_t *buf) {
    bool ok=true;
    if(!plan->structural) {
        for(struct fc_record *r=plan->head;ok && r;r=r->next)
            ok=fc_inode(v,r->data,r->len);
        return ok;
    }
    /* Keep every orphan allocation pinned until all explicit ranges,
     * directory allocations and inode creations have been resolved. */
    for(unsigned i=0;i<v->orphan_count;i++)
        if(!v->orphans[i]->truncating && fc_find(plan,v->orphans[i]->number)) return false;
    for(struct fc_file *p=plan->files;ok && p;p=p->next) ok=fc_prepare(v,plan,p,buf);
    for(struct fc_file *p=plan->files;ok && p;p=p->next)
        if(p->tree && !p->deleting) ok=fc_encode(v,p,buf);
    for(struct fc_record *r=plan->head;ok && r;r=r->next)
        if(r->tag>=FC_CREATE && r->tag<=FC_UNLINK) ok=fc_name(v,plan,r,buf);
    while(v->fc_dirs) {
        struct fc_dir *d=v->fc_dirs;
        v->fc_dirs=d->next;
        if(ok) ok=fc_save_dir(v,d,buf);
        kfree(d->grown);kfree(d);
    }
    for(struct fc_file *p=plan->files;ok && p;p=p->next) ok=fc_finish(v,p,buf);
    return ok;
}

/* The incoming journal may contain the only valid copy of an extent
 * node that cleanup has now freed. Omit that image from the replacement
 * transaction. Keep its buffer in the unused suffix for trim_images().
 * The final walk must prove ownership again for every retained node. */
static void fc_prune_trees(struct volume *v) {
    struct ext_log *j=v->log;
    for(unsigned i=0;i<j->count;) {
        struct log_page *p=j->pages+i;
        if(p->tree && available(v,p->home)) {
            struct log_page tmp=*p;
            *p=j->pages[--j->count];
            j->pages[j->count]=tmp;
            continue;
        }
        p->tree=false;
        i++;
    }
    reindex(j);
}

/* Walk the original journal view before interpreting any physical block
 * numbers. All changes are confined to log pages until a second complete
 * walk validates the resulting filesystem and publish reserves VFS space. */
static bool fc_apply(struct volume *v,struct fc_plan *plan,uint8_t *buf) {
    struct volume base=*v;
    base.claim=0;base.fc_capture=plan->structural;base.fc_promote=true;v->group=NULL;
    bool ok=ext4_hidden(&base,buf) && collect_orphans(&base,buf) &&
            walk(&base,buf) && validate_ownership(&base) && checked_log(&base);
    if(ok) ok=fc_stage(&base,plan,buf);
    if(ok && (base.orphan_head || base.orphan_present)) {
        ok=stage_orphans(&base,buf);
        if(ok) fc_prune_trees(&base);
    }
    if(ok) ok=save_groups(&base);
    base.log=NULL;base.journal=NULL;
    discard(&base);
    if(!ok) return false;
    struct log_page *sb=log_lookup(v,v->first);
    if(!sb) return false;
    jbd_super(v,sb->new+1024%v->unit,true);
    v->mapped=0;v->fc_promote=true;
    return ext4_geometry(v->device,v)==FS_MATCH && open_jbd(v,buf);
}
