/* Explicit whole-file writes. Allocate a new chain, persist its payload
 * and links, switch the short entry, then retire the old chain. Never
 * reuse the live chain for space. A failed barrier quarantines this mount. */
static void put16(uint8_t *p,uint32_t x) { p[0]=x;p[1]=x>>8; }
static void put32(uint8_t *p,uint32_t x) { put16(p,x);put16(p+2,x>>16); }

static bool transport(const struct volume *v) {
    struct block_device *parent=block_parent(v->device);
    return v->device->write && parent && parent->flush && block_device_online(v->device);
}
static bool can_write(const struct volume *v) {
    return v->ready && v->writable && !v->failed && transport(v);
}
static bool barrier(struct volume *v) {
    struct block_device *parent=block_parent(v->device);
    return can_write(v) && parent->flush(parent) && can_write(v);
}
static bool store(struct volume *v,uint64_t pos,const uint8_t *data,uint64_t size) {
    return can_write(v) && block_write(v->device,pos,data,size) && can_write(v);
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
    if(!transport(v) || !g->mirror || g->sector!=v->device->block_size ||
       link_at(v,1)!=end || g->clusters+1>=end-15) return false;
    /* Lost chains or bad/reserved markers need offline inspection. */
    for(unsigned i=0;i<g->clusters;i++)
        if(link_at(v,i+2) && !(v->seen[i/8]&(1u<<(i%8)))) return false;
    if(!block_read(v->device,0,scratch,512) || scratch[16]!=2 ||
       (le16(scratch+19) && le32(scratch+32))) return false;
    if(v->bits==32) {
        /* Only the standard paired boot/FSInfo layout is writable. Never
         * use a media-provided FSInfo pointer as a write destination. */
        if(g->reserved<8 || le16(scratch+40) || le16(scratch+48)!=1 || le16(scratch+50)!=6 ||
           le16(scratch+19) || !block_read(v->device,6ull*g->sector,scratch+512,512)) return false;
        for(unsigned i=0;i<512;i++) if(scratch[i]!=scratch[i+512]) return false;
        for(unsigned i=1;i<=7;i+=6)
            if(!block_read(v->device,(uint64_t)i*g->sector,scratch,512) || !valid_info(scratch)) return false;
    } else if((g->roots*32)%g->sector) return false;
    v->changed=kcalloc((g->table_bytes+g->sector-1)/g->sector,1);
    return v->changed!=NULL;
}

/* FAT12 entries can straddle a sector and share a nibble. The reserved
 * top nibble of each FAT32 entry belongs to the existing medium. */
static void set_link(struct volume *v,unsigned c,uint32_t value) {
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
        if(!store(v,g->mirror+pos,v->table+pos,n) ||
           !store(v,g->table+pos,v->table+pos,n)) return false;
        v->changed[i]=0;
    }
    return barrier(v);
}
static bool clean_flag(struct volume *v,bool clean) {
    if(v->bits==12) return true;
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

static bool new_slot(struct volume *v,const struct entry *dir,const uint8_t raw[32],uint64_t *slot,bool *extends) {
    unsigned c=dir->first,budget=SLOT_LIMIT;
    uint8_t buf[512];
    bool end=false,lfn=false;
    for(;;) {
        unsigned left=c?v->g.unit:v->g.roots*32;
        uint64_t pos=c?offset(v,c):v->g.fixed;
        while(left) {
            unsigned n=left>sizeof buf?sizeof buf:left;
            if(!block_read(v->device,pos,buf,n)) return false;
            for(unsigned i=0;i<n;i+=32) {
                if(!budget) return false;
                budget--;
                const uint8_t *p=buf+i;
                if(end) {
                    /* A new end marker consumes another scan slot on remount. */
                    *extends=true;
                    return !p[0] && v->spare_slots;
                }
                if(!p[0]) {
                    if(*slot) return true;
                    if(lfn) return false;
                    *slot=pos+i;end=true;continue;
                }
                if(p[0]==0xe5) {
                    if(!*slot && !lfn) *slot=pos+i;
                    lfn=false;continue;
                }
                lfn=p[11]==15;
                if(lfn) continue;
                unsigned j=0;
                while(j<11 && lower(p[j])==lower(raw[j])) j++;
                if(j==11) return false;
            }
            left-=n;pos+=n;
        }
        if(!c) break;
        c=link_at(v,c);
        if(c>v->g.clusters+1) break;
    }
    return *slot!=0;
}

static struct entry *prepare_create(struct volume *v,const char *path) {
    unsigned n=length(path),start=n;
    if(n>=SRV_PATH_MAX || v->nodes>=NODE_LIMIT) return NULL;
    while(start && path[start-1]!='/') start--;
    if(!start || start==n) return NULL;
    struct entry *parent=NULL;
    for(struct entry *e=v->head;e;e=e->next) {
        if(same_name(path,e->path)) return NULL;
        if(e->directory && length(e->path)==start-1 && under(path,e->path)) parent=e;
    }
    if(!parent || (parent->raw[11]&1) || vfs_lookup(path)) return NULL;
    uint8_t raw[32]={0};
    uint64_t slot=0;
    bool extends=false;
    if(!encode_name(path+start,raw) || !new_slot(v,parent,raw,&slot,&extends) ||
       !vfs_reserve_nodes(1)) return NULL;
    struct entry *e=kmalloc(sizeof(*e)+n+1);
    if(!e) return NULL;
    *e=(struct entry){.volume=v,.parent=parent,.slot=slot};
    for(unsigned i=0;i<32;i++) e->raw[i]=raw[i];
    copy(e->path,path);
    if(extends) v->spare_slots--;
    return e;
}

static bool replace_data(struct volume *v,struct entry *e,const uint8_t *data,
                         unsigned size,bool remove) {
    unsigned first=0,prev=0,old=e->first,done=0;
    if(!clean_flag(v,false)) return false;
    for(unsigned c=2;done<size && c<=v->g.clusters+1;c++) {
        if(link_at(v,c)) continue;
        unsigned n=size-done;
        if(n>v->g.unit) n=v->g.unit;
        if(!store(v,offset(v,c),data+done,n)) return false;
        if(prev) set_link(v,prev,c);
        else first=c;
        set_link(v,c,end_marker(v));
        v->free--;prev=c;done+=n;
    }
    if(done!=size || (size && (!barrier(v) || !flush_links(v)))) return false;
    if(remove) e->raw[0]=0xe5;
    else {
        e->raw[11]|=0x20;
        if(v->bits==32) put16(e->raw+20,first>>16);
        put16(e->raw+26,first);
        put32(e->raw+28,size);
    }
    if(!store(v,e->slot,e->raw,32) || !barrier(v)) return false;
    e->first=first;e->size=size;
    if(old) {
        while(old<=v->g.clusters+1) {
            unsigned next=link_at(v,old);
            set_link(v,old,0);v->free++;old=next;
        }
        if(!flush_links(v)) return false;
    }
    return update_info(v) && clean_flag(v,true);
}

static bool mutate(struct volume *v,const char *path,const uint8_t *data,
                   unsigned size,bool remove,bool *retryable) {
    struct entry *e=v->head,*prev=NULL;
    while(e && !exact(path,e->path)) { prev=e;e=e->next; }
    bool create=!e;
    if(remove && (create || e->lfn || process_has_open_vfs_prefix(path))) return false;
    if(e) {
        if(e->directory || (e->raw[11]&1)) return false;
        uint8_t current[32];
        if(!block_read(v->device,e->slot,current,32)) return false;
        for(unsigned i=0;i<32;i++) if(current[i]!=e->raw[i]) return false;
    }
    if(size && 1+(size-1)/v->g.unit>v->free) {
        if(retryable) *retryable=true;
        return false;
    }
    if(create && !(e=prepare_create(v,path))) return false;
    bool ok=replace_data(v,e,data,size,remove);
    if(ok && remove) {
        ok=vfs_unregister_path(path);
        if(ok) {
            prev->next=e->next;
            if(v->tail==e) v->tail=prev;
            v->nodes--;v->files--;kfree(e);
        }
    } else if(ok && create) {
        ok=publish_file(e);
        if(ok) { v->tail->next=e;v->tail=e;v->nodes++;v->files++; }
    } else if(ok) {
        /* Rebind the live node in place, retaining its inode and open users. */
        ok=vfs_register_file_with_release(path,size,e,read_all,release);
    }
    if(!ok) {
        if(create) kfree(e);
        v->failed=true;
    }
    return ok;
}

static bool change_file(const char *path,const uint8_t *data,uint64_t size,
                        bool remove,bool *retryable) {
    if(!path || size>READ_LIMIT || (!data && size)) return false;
    struct fs_scope scope;
    if(!fs_scope_enter(&scope)) return false;
    bool ok=false;
    for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++) {
        struct volume *v=&mounts[i];
        if(v->active || !can_write(v) || !under(path,v->path)) continue;
        v->active++;
        ok=mutate(v,path,data,size,remove,retryable);
        v->active--;
        break;
    }
    fs_scope_leave(&scope);
    return ok;
}
static bool write_fat(const char *path,const uint8_t *data,uint64_t size,uint64_t mode,
                      uint64_t uid,uint64_t gid,bool *retryable) {
    if(uid || gid || (mode!=UINT64_MAX && (mode&~07777ull))) return false;
    return change_file(path,data,size,false,retryable);
}
static bool unlink_fat(const char *path) { return change_file(path,NULL,0,true,NULL); }
