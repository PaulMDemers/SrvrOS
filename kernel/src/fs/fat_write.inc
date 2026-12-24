/* Whole-file writes. Allocate a new chain, persist its payload
 * and links, switch the short entry, then retire the old chain. Never
 * reuse the live chain for space. A failed barrier quarantines this mount. */
static void put16(uint8_t *p,uint32_t x) { p[0]=x;p[1]=x>>8; }
static void put32(uint8_t *p,uint32_t x) { put16(p,x);put16(p+2,x>>16); }

static bool transport(const struct volume *v) {
    struct block_device *parent=block_parent(v->device);
    return v->device->write && parent && parent->flush && block_device_online(v->device);
}
#include "fat_journal.inc"

static bool can_write(struct volume *v) {
    return v->ready && v->writable && !v->failed && transport(v);
}
static bool barrier(struct volume *v) {
    if(v->journal) return can_write(v);
    struct block_device *parent=block_parent(v->device);
    return can_write(v) && parent->flush(parent) && can_write(v);
}
/* Payload writes only touch unreferenced clusters until commit. */
static bool store_data(struct volume *v,uint64_t pos,const uint8_t *data,uint64_t size) {
    return can_write(v) && block_write(v->device,pos,data,size) && can_write(v);
}
static bool store(struct volume *v,uint64_t pos,const uint8_t *data,uint64_t size) {
    if(v->journal) return can_write(v) && journal_stage(v,pos,data,size);
    return store_data(v,pos,data,size);
}
static bool valid_info(const uint8_t *p) {
    return le32(p)==0x41615252 && le32(p+484)==0x61417272 && le32(p+508)==0xaa550000;
}
static unsigned end_marker(const struct volume *v) {
    return v->bits==12?0xfff:v->bits==16?0xffff:0xfffffff;
}

static bool admit_writes(struct volume *v,uint8_t *scratch) {
    const struct layout *g=&v->g;
    unsigned end=end_marker(v);
    if(!v->journal || (v->writable && !transport(v)) || (g->copies==2 && !g->mirror) ||
       v->device->block_size<512 || g->sector%v->device->block_size ||
       link_at(v,1)!=end || g->clusters+1>=end-15) return false;
    /* Lost chains or bad/reserved markers need offline inspection. */
    for(unsigned i=0;i<g->clusters;i++)
        if(link_at(v,i+2) && !(v->seen[i/8]&(1u<<(i%8)))) return false;
    if(!block_read(v->device,0,scratch,g->sector) || scratch[16]!=g->copies) return false;
    /* Some FAT12 superfloppies repeat the small BPB sector count in
     * TotSec32. Both fields must agree, regardless of device capacity. */
    unsigned small=le16(scratch+19),large=le32(scratch+32);
    if(small && large && (v->bits!=12 || small!=large)) return false;
    if(v->bits==32) {
        /* Only the standard paired boot/FSInfo layout is writable. Never
         * use a media-provided FSInfo pointer as a write destination. */
        unsigned flags=le16(scratch+40);
        if(g->reserved<8 || (flags && !(g->copies==1 && flags==0x80)) ||
           le16(scratch+48)!=1 || le16(scratch+50)!=6 ||
           le16(scratch+19) || !block_read(v->device,6ull*g->sector,v->journal->header,g->sector) ||
           !identical(scratch,v->journal->header,g->sector)) return false;
        for(unsigned i=1;i<=7;i+=6) {
            if(!metadata_read(v,(uint64_t)i*g->sector,scratch,g->sector) || !valid_info(scratch)) return false;
            if(v->pending && (le32(scratch+488)!=v->free || le32(scratch+492)!=UINT32_MAX)) return false;
        }
    } else if((g->roots*32)%g->sector) return false;
    if(!v->writable) return true;
    v->changed=kcalloc((g->table_bytes+g->sector-1)/g->sector,1);
    return v->changed!=NULL;
}

/* FAT12 entries can straddle a sector and share a nibble. The reserved
 * top nibble of each FAT32 entry belongs to the existing medium. */
static void set_link(struct volume *v,unsigned c,uint32_t value) {
    if(!value && !v->g.journaled && v->journal) {
        unsigned bit=c-2;
        v->seen[bit/8]|=1u<<(bit%8);
    }
    unsigned at=c*v->bits/8,sector=v->g.sector;
    uint8_t *p=v->table+at;
    if(v->bits==12) {
        unsigned shift=(c&1)*4;
        put16(p,(le16(p)&~(0xfffu<<shift))|(value<<shift));
    } else if(v->bits==16) put16(p,value);
    else put32(p,(le32(p)&0xf0000000u)|value);
    v->changed[at/sector]=1;
    v->changed[(at+(v->bits==32?3:1))/sector]=1;
}
static bool flush_links(struct volume *v) {
    const struct layout *g=&v->g;
    for(unsigned i=0;i*g->sector<g->table_bytes;i++) {
        if(!v->changed[i]) continue;
        unsigned pos=i*g->sector,n=g->table_bytes-pos;
        if(n>g->sector) n=g->sector;
        if((g->mirror && !store(v,g->mirror+pos,v->table+pos,n)) ||
           !store(v,g->table+pos,v->table+pos,n)) return false;
        v->changed[i]=0;
    }
    return barrier(v);
}
static bool clean_flag(struct volume *v,bool clean) {
    if(v->bits==12 || v->journal) return true;
    unsigned flag=v->bits==16?0x8000:0x08000000;
    set_link(v,1,clean?end_marker(v):end_marker(v)&~flag);
    return flush_links(v);
}
static bool update_info(struct volume *v) {
    if(v->bits!=32) return true;
    uint8_t counts[8];
    put32(counts,v->free);put32(counts+4,UINT32_MAX);
    return store(v,7ull*v->g.sector+488,counts,8) &&
           store(v,v->g.sector+488,counts,8) && barrier(v);
}

static bool publish_file(struct entry *e) {
    if(!e->volume->writable || (e->raw[11]&1))
        return vfs_register_readonly_file(e->path,e->size,e,read_all,release);
    struct vfs_metadata m={.mode=VFS_MODE_IFREG|0644,.nlink=1};
    return vfs_register_file_with_metadata(e->path,e->size,e,read_all,release,&m);
}

static bool exact(const char *a,const char *b) {
    while(*a && *a==*b) { a++;b++; }
    return *a==*b;
}

/* Preserve spelling using the two NT lowercase flags. Never truncate,
 * transliterate, invent a VFAT alias, or overwrite a hidden short alias. */
static bool encode_name(const char *name,uint8_t raw[32]) {
    for(unsigned i=0;i<11;i++) raw[i]=' ';
    unsigned n=0,part=0,upper=0,small=0;
    for(;*name;name++) {
        unsigned c=(uint8_t)*name;
        if(c=='.') {
            if(part || !n) return false;
            part=1;n=0;continue;
        }
        if(n>=(part?3u:8u)) return false;
        unsigned flag=part?16:8;
        if(c>='a' && c<='z') { small|=flag;c-=32; }
        else if(c>='A' && c<='Z') upper|=flag;
        else if(!(c>='0' && c<='9') && c!='_' && c!='-') return false;
        raw[(part?8:0)+n++]=c;
    }
    if(!n || (upper&small)) return false;
    raw[11]=0x20;raw[12]=small;
    return true;
}

#include "fat_names.inc"

enum change { WRITE_FILE,MAKE_DIR,REMOVE_FILE,REMOVE_DIR,MOVE_ENTRY };

static bool publish_entry(struct entry *e) {
    if(!e->directory) return publish_file(e);
    struct vfs_metadata m={.mode=VFS_MODE_IFDIR|0755,.nlink=2};
    return vfs_register_directory_with_metadata(e->path,&m);
}

static bool write_payload(struct volume *v,struct entry *e,const uint8_t *data,unsigned size) {
    unsigned first=0,prev=0,done=0;
    for(unsigned c=2;done<size && c<=v->g.clusters+1;c++) {
        if(link_at(v,c)) continue;
        unsigned n=size-done;
        if(n>v->g.unit) n=v->g.unit;
        if(!store_data(v,offset(v,c),data+done,n)) return false;
        if(prev) set_link(v,prev,c);
        else first=c;
        set_link(v,c,end_marker(v));
        v->free--;prev=c;done+=n;
    }
    if(done!=size || (size && (!barrier(v) || !flush_links(v)))) return false;
    e->first=first;e->size=size;
    e->raw[11]|=0x20;
    put_first(v,e->raw,first);
    put32(e->raw+28,size);
    return true;
}

static bool release_chain(struct volume *v,unsigned old) {
    if(!old) return true;
    while(old<=v->g.clusters+1) {
        unsigned next=link_at(v,old);
        set_link(v,old,0);v->free++;old=next;
    }
    return flush_links(v);
}

static bool valid_source(struct volume *v,const struct entry *e) {
    uint8_t current[32];
    if(!e->parent || (e->raw[11]&1) || (e->parent->raw[11]&1) ||
       !block_read(v->device,e->slot,current,32)) return false;
    for(unsigned i=0;i<32;i++) if(current[i]!=e->raw[i]) return false;
    return true;
}

static bool move_tree(struct volume *v,struct entry *e,struct insertion *p,
                      const struct entry *target) {
    const struct entry *parent=target?target->parent:p->parent;
    bool reparent=e->directory && e->parent!=parent;
    uint8_t up[32];
    if(reparent) {
        if(!block_read(v->device,offset(v,e->first)+32,up,32) ||
           up[0]!='.' || up[1]!='.' || up[2]!=' ' || !(up[11]&16)) return false;
        put_first(v,up,parent->parent?parent->first:0);
    }
    /* Keep the source on disk until the replacement is durable. Interrupted
     * moves can leave two references and require offline reconciliation. */
    struct entry old=*e;
    if(target) {
        /* The destination already owns a checksummed name run. Reuse its
         * alias, case flags and VFAT fragments. Switch only the short record. */
        for(unsigned i=0;i<11;i++) e->raw[i]=target->raw[i];
        e->raw[12]=target->raw[12];
        e->parent=target->parent;e->slot=target->slot;e->lfn=target->lfn;
        for(unsigned i=0;i<e->lfn;i++) e->fragments[i]=target->fragments[i];
        if(!store(v,e->slot,e->raw,32) || !barrier(v)) return false;
    } else if(!insert_name(v,p,e)) return false;
    if(reparent && (!store(v,offset(v,e->first)+32,up,32) || !barrier(v))) return false;
    return retire_name(v,&old);
}

/* VFS borrows these full-capacity paths. Change the entire subtree under
 * one view lock without retiring live nodes or losing their inodes. */
static void republish_tree(struct volume *v,struct entry *root,const char *to) {
    char from[SRV_PATH_MAX];
    copy(from,root->path);
    unsigned a=length(from),b=length(to);
    uint64_t flags=vfs_view_write_begin();
    for(struct entry *e=v->head;e;e=e->next) {
        if(!under(e->path,from)) continue;
        unsigned n=length(e->path)-a;
        if(b>a) {
            for(unsigned i=n+1;i;i--) e->path[b+i-1]=e->path[a+i-1];
        } else {
            for(unsigned i=0;i<=n;i++) e->path[b+i]=e->path[a+i];
        }
        for(unsigned i=0;i<b;i++) e->path[i]=to[i];
    }
    vfs_reindex_borrowed_paths();
    vfs_view_write_end(flags);
}

static void drop_entry(struct volume *v,struct entry *e) {
    struct entry *prev=v->head;
    while(prev->next!=e) prev=prev->next;
    prev->next=e->next;
    if(v->tail==e) v->tail=prev;
    v->nodes--;
    if(e->directory) v->spare_slots+=e->scanned;
    else v->files--;
    kfree(e);
}

/* A target's chain stays allocated until its replacement and the removal
 * of the old source name are both durable. Publication is reported even
 * if subsequent cluster retirement or a final barrier fails. */
static bool replace_entry(struct volume *v,struct entry *e,struct entry *target,bool *published) {
    if(e->directory!=target->directory || !valid_source(v,target) ||
       under(target->path,e->path) || under(e->path,target->path) ||
       process_has_open_vfs_prefix(target->path)) return false;
    if(target->directory)
        for(struct entry *child=v->head;child;child=child->next)
            if(child->parent==target) return false;
    unsigned old=target->first;
    bool ok=clean_flag(v,false) && move_tree(v,e,NULL,target);
    /* Journaled replacements commit the displaced allocation and name
     * switch together. Legacy media retains its original release order. */
    if(ok && v->journal) ok=release_chain(v,old) && update_info(v) && journal_commit(v);
    if(ok) ok=vfs_unregister_path(target->path);
    if(ok) {
        republish_tree(v,e,target->path);
        drop_entry(v,target);
        if(published) *published=true;
        if(!v->journal) ok=release_chain(v,old) && update_info(v) && clean_flag(v,true);
    }
    if(!ok) v->failed=true;
    return ok;
}

static bool mutate(struct volume *v,enum change op,const char *path,const char *to,
                   const uint8_t *data,unsigned size,bool *retryable,bool *published) {
    struct entry *e=find_entry(v,path);
    struct entry *target=to?find_entry(v,to):NULL;
    if(published && (!e || !target || e==target || e->directory)) return false;
    bool create=!e,move=op==MOVE_ENTRY,remove=op==REMOVE_FILE || op==REMOVE_DIR;
    if(create) {
        if(move || remove || v->nodes>=NODE_LIMIT || !vfs_reserve_nodes(1)) return false;
    } else {
        if(op==MAKE_DIR || (!move && e->directory!=(op==REMOVE_DIR)) || !valid_source(v,e)) return false;
        if((move || remove) && process_has_open_vfs_prefix(path)) return false;
        if(op==REMOVE_DIR)
            for(struct entry *child=v->head;child;child=child->next)
                if(child->parent==e) return false;
        if(move) {
            if(exact(e->path,to)) return true;
            unsigned a=length(path),b=length(to);
            for(struct entry *child=v->head;child;child=child->next)
                if(under(child->path,path) && length(child->path)-a+b>=SRV_PATH_MAX) return false;
            if(target && target!=e) return replace_entry(v,e,target,published);
        }
    }
    struct insertion *p=NULL;
    unsigned clusters=size?1+(size-1)/v->g.unit:0;
    if(create || move) {
        p=kcalloc(1,sizeof(*p));
        if(!p || !plan_name(v,p,move?to:path,e)) { kfree(p);return false; }
        if(op==MAKE_DIR) { clusters++;p->charge+=3; }
        clusters+=p->grow;
    }
    if(clusters>v->free || (p && p->charge>v->spare_slots)) {
        if(retryable) *retryable=true;
        kfree(p);return false;
    }
    if(create) {
        e=kcalloc(1,sizeof(*e)+SRV_PATH_MAX);
        if(!e) { kfree(p);return false; }
        e->volume=v;e->directory=op==MAKE_DIR;
        copy(e->path,path);
    }

    unsigned old=e->first;
    bool ok=clean_flag(v,false) && (!p || grow_directory(v,p));
    if(ok && move) ok=move_tree(v,e,p,NULL);
    else if(ok && remove) ok=retire_name(v,e);
    else if(ok) {
        if(op==MAKE_DIR) {
            e->first=allocate_directory(v,p->parent);
            e->raw[11]=16;put_first(v,e->raw,e->first);
            ok=e->first && barrier(v) && flush_links(v);
        } else ok=write_payload(v,e,data,size);
        if(ok) ok=create?insert_name(v,p,e):store(v,e->slot,e->raw,32) && barrier(v);
    }
    if(ok && !move) ok=release_chain(v,old);
    if(ok) ok=update_info(v) && clean_flag(v,true) && journal_commit(v);
    if(ok && p) {
        if(op==MAKE_DIR) e->scanned=3; /* dot, dot-dot, end marker */
        p->parent->scanned+=p->charge-(op==MAKE_DIR?3:0);
        v->spare_slots-=p->charge;
    }
    if(ok && move) republish_tree(v,e,p->path);
    else if(ok && remove) {
        ok=vfs_unregister_path(path);
        if(ok) drop_entry(v,e);
    } else if(ok && create) {
        ok=publish_entry(e);
        if(ok) {
            v->tail->next=e;v->tail=e;v->nodes++;
            if(!e->directory) v->files++;
        }
    } else if(ok) ok=vfs_register_file_with_release(path,size,e,read_all,release);
    if(!ok) {
        if(create) kfree(e);
        v->failed=true;
    }
    kfree(p);
    return ok;
}

static bool change_entry(enum change op,const char *path,const char *to,const uint8_t *data,
                         uint64_t size,bool *retryable,bool *published) {
    if(!path || size>READ_LIMIT || (!data && size) || (op==MOVE_ENTRY && !to)) return false;
    struct fs_scope scope;
    if(!fs_scope_enter(&scope)) return false;
    bool ok=false;
    for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++) {
        struct volume *v=&mounts[i];
        if(v->active || !can_write(v) || !under(path,v->path) || (to && !under(to,v->path))) continue;
        if(length(path)>=SRV_PATH_MAX || (to && length(to)>=SRV_PATH_MAX)) break;
        char source[SRV_PATH_MAX],destination[SRV_PATH_MAX];
        copy(source,path);
        if(!canonical_spelling(source,sizeof source,NULL)) break;
        if(to) {
            copy(destination,to);
            if(!canonical_spelling(destination,sizeof destination,source)) break;
        }
        if(reader_busy(source,true) || (to && reader_busy(destination,true))) break;
        v->active++;
        ok=mutate(v,op,source,to?destination:NULL,data,size,retryable,published);
        v->active--;
        break;
    }
    fs_scope_leave(&scope);
    return ok;
}
static bool write_fat(const char *path,const uint8_t *data,uint64_t size,uint64_t mode,
                      uint64_t uid,uint64_t gid,bool *retryable) {
    if(uid || gid || (mode!=UINT64_MAX && (mode&~07777ull))) return false;
    return change_entry(WRITE_FILE,path,NULL,data,size,retryable,NULL);
}
static bool mkdir_fat(const char *path,uint64_t mode,uint64_t uid,uint64_t gid) {
    if(uid || gid || (mode!=UINT64_MAX && (mode&~07777ull))) return false;
    return change_entry(MAKE_DIR,path,NULL,NULL,0,NULL,NULL);
}
static bool unlink_fat(const char *path) { return change_entry(REMOVE_FILE,path,NULL,NULL,0,NULL,NULL); }
static bool rmdir_fat(const char *path) { return change_entry(REMOVE_DIR,path,NULL,NULL,0,NULL,NULL); }
static bool rename_fat(const char *path,const char *to) { return change_entry(MOVE_ENTRY,path,to,NULL,0,NULL,NULL); }

static bool replace_fat(const char *path,const char *to,bool *published) {
    if(!published) return false;
    *published=false;
    return change_entry(MOVE_ENTRY,path,to,NULL,0,NULL,published);
}

static int64_t stream_new(struct volume *v,char *path,unsigned mode,uint64_t uid,uint64_t gid) {
    (void)mode;
    if(uid || gid) return SRV_ERR_NOTSUP;
    if(!canonical_spelling(path,SRV_PATH_MAX,NULL)) return SRV_ERR_INVAL;
    if(find_entry(v,path) || vfs_lookup(path)) return SRV_ERR_EXIST;
    bool full=false;
    return mutate(v,WRITE_FILE,path,NULL,NULL,0,&full,NULL)?0:full?SRV_ERR_NOSPC:SRV_ERR_IO;
}

/* The cursor holds the last two clusters of this exclusively created
 * chain. Never overwrite a live partial cluster. Publish its replacement,
 * predecessor link, directory size and free count in one transaction. */
static int64_t stream_extend(struct range_reader *h,struct entry *e,const uint8_t *data,unsigned n) {
    struct volume *v=e->volume;
    unsigned unit=v->g.unit,tail=e->size%unit;
    if(n>UINT32_MAX-e->size) return SRV_ERR_FBIG;
    unsigned need=(tail+n+unit-1)/unit;
    if(need>v->free) return SRV_ERR_NOSPC;
    if(e->size!=h->node->size || !valid_source(v,e)) return SRV_ERR_IO;
    unsigned old=tail?h->cluster:0,prev=tail?h->index:h->cluster;
    if((old && link_at(v,old)!=end_marker(v)) ||
       (prev && link_at(v,prev)!=(old?old:end_marker(v)))) return SRV_ERR_IO;
    uint8_t *buf=kmalloc(unit);
    if(!buf) return SRV_ERR_NOMEM;
    bool ok=!tail || block_read(v->device,offset(v,old),buf,tail);
    unsigned before=prev,done=0;
    for(unsigned c=2;ok && done<n && c<=v->g.clusters+1;c++) {
        if(link_at(v,c)) continue;
        unsigned take=n-done;
        if(take>unit-tail) take=unit-tail;
        for(unsigned i=0;i<take;i++) buf[tail+i]=data[done+i];
        ok=store_data(v,offset(v,c),buf,tail+take);
        if(!ok) break;
        if(prev) set_link(v,prev,c);
        else e->first=c;
        set_link(v,c,end_marker(v));
        v->free--;before=prev;prev=c;done+=take;tail=0;
    }
    kfree(buf);
    if(old) { set_link(v,old,0);v->free++; }
    e->size+=n;
    put_first(v,e->raw,e->first);
    put32(e->raw+28,e->size);
    if(!ok || done!=n || !flush_links(v) || !store(v,e->slot,e->raw,32) ||
       !update_info(v) || !journal_commit(v) ||
       !vfs_register_file_with_release(e->path,e->size,e,read_all,release)) {
        v->failed=true;
        return SRV_ERR_IO;
    }
    h->index=before;h->cluster=prev;
    return n;
}
