/* Full ownership walk for a large, clean ext4 mount. Keep only link
 * accounting and the pending directory queue. File extents are consumed
 * directly from allocation bitmaps, including sparse and oversized files
 * which the VFS will never expose. Never recurse on directory depth. */
struct audit_seen {
    uint16_t remaining;
    uint8_t type;
};
struct audit_dir { unsigned number,parent; };
/* Avoid one heap allocation per pending directory on a workstation tree. */
#define AUDIT_BATCH 256u
struct audit_batch {
    struct audit_batch *next;
    unsigned count;
    struct audit_dir dirs[AUDIT_BATCH];
};
struct audit_attr {
    struct audit_attr *next;
    unsigned block,remaining;
};
struct ext4_audit {
    struct audit_seen **seen;
    struct audit_batch *first,*last;
    struct audit_attr *attrs[256];
    uint8_t *raw,*attr;
    uint64_t missing;
};

/* External EA blocks may be shared. They are never writable through this
 * mount. Verify the checksum and consume exactly the declared references. */
static bool audit_attr(struct volume *v,unsigned block) {
    if(!block) return true;
    struct ext4_audit *a=v->audit;
    struct audit_attr **bucket=&a->attrs[block%256];
    for(struct audit_attr *item=*bucket;item;item=item->next) if(item->block==block) {
        if(!item->remaining) return false;
        item->remaining--;
        return true;
    }
    uint8_t *p=a->attr;
    if(!claim(v,block) || !read_block(v,block,p) || le32(p)!=0xea020000 ||
       !le32(p+4) || le32(p+4)>1024 || le32(p+8)!=1) return false;
    unsigned expected=le32(p+16);
    put32(p+16,0);
    unsigned seed=ext4_number_crc(ext4_number_crc(v->ext4_seed,block),0);
    if(jbd_crc32c(seed,p,v->unit)!=expected) return false;
    if(le32(p+4)>1) {
        struct audit_attr *item=kmalloc(sizeof(*item));
        if(!item) return false;
        *item=(struct audit_attr){*bucket,block,le32(p+4)-1};
        *bucket=item;
    }
    return true;
}

static bool audit_queue(struct ext4_audit *a,unsigned number,unsigned parent) {
    if(!a->last || a->last->count==AUDIT_BATCH) {
        struct audit_batch *batch=kcalloc(1,sizeof(*batch));
        if(!batch) return false;
        if(a->last) a->last->next=batch;
        else a->first=batch;
        a->last=batch;
    }
    a->last->dirs[a->last->count++]=(struct audit_dir){number,parent};
    return true;
}

static bool audit_child(struct volume *v,struct inode *parent,unsigned ino,unsigned type) {
    if(ino<11 || ino>v->inodes || ino==v->orphan || !type || type>7) return false;
    struct ext4_audit *a=v->audit;
    unsigned group=(ino-1)/v->ipg;
    if(!a->seen[group]) a->seen[group]=kcalloc(v->ipg,sizeof(struct audit_seen));
    if(!a->seen[group]) return false;
    struct audit_seen *seen=&a->seen[group][(ino-1)%v->ipg];
    if(seen->type) {
        if(type==2 || seen->type!=type || !seen->remaining) return false;
        seen->remaining--;
        a->missing--;
        return true;
    }
    seen->type=type;
    v->audited_inodes++;
    if(!(v->audited_inodes%65536))
        console_printf("ext4: checking ownership inodes=%u\n",(uint64_t)v->audited_inodes);
    if(type==2) {
        parent->refs++;
        return audit_queue(a,ino,parent->number);
    }
    static const uint8_t modes[]={0,8,4,2,6,1,12,10};
    uint8_t *raw=a->raw;
    struct inode f={.number=ino,.account_only=true};
    if(!ext4_raw(v,ino,raw,&f.seed) || le16(raw)>>12!=modes[type] ||
       !le16(raw+26) || le32(raw+20) || le32(raw+116) ||
       !audit_attr(v,le32(raw+104))) return false;
    seen->remaining=le16(raw+26)-1;
    a->missing+=seen->remaining;
    unsigned used=le32(raw+104)!=0,flags=le32(raw+32);
    if(flags&EXT4_EXTENTS) {
        if((type!=1 && type!=7) ||
           !ext4_tree(v,&f,raw+40,le16(raw+46),0,UINT32_MAX,true,&used)) return false;
    } else if(type==1 || (type==7 && (le32(raw+4)>=60 || le32(raw+108)))) return false;
    return (uint64_t)used*(v->unit/512)==le32(raw+28);
}

static bool audit_tree(struct volume *v,uint8_t *buf) {
    struct ext4_audit *a=kcalloc(1,sizeof(*a));
    if(!a) return false;
    v->audit=a;
    a->seen=kcalloc(v->groups,sizeof(*a->seen));
    a->raw=kmalloc(v->isize);
    a->attr=kmalloc(v->unit);
    unsigned mapped=v->mapped;
    v->inspect_mode=VFS_MODE_IFDIR;
    v->audited_inodes=1;
    bool ok=a->seen && a->raw && a->attr && audit_queue(a,2,2);
    while(a->first) {
        struct audit_batch *batch=a->first;
        /* Discoveries may extend the current batch or append a new one. */
        for(unsigned i=0;ok && i<batch->count;i++) {
            const struct audit_dir *item=batch->dirs+i;
            struct inode *f=ext4_inode(v,item->number,false,NULL);
            struct entry e={.inode=f,.parent=item->parent};
            uint8_t *roles=f && f->indexed?ext4_index(v,f,buf):NULL;
            ok=f && (!f->indexed || roles) && directory_entries(v,&e,buf,roles,NULL) &&
               (f->refs==f->links || (f->indexed && f->links==1 && f->refs>65000));
            kfree(roles);kfree(f);
            v->mapped=mapped;v->dir_bytes=0;
        }
        a->first=batch->next;
        kfree(batch);
    }
    if(a->seen) for(unsigned i=0;i<v->groups;i++) kfree(a->seen[i]);
    for(unsigned i=0;i<256;i++) while(a->attrs[i]) {
        struct audit_attr *attr=a->attrs[i];
        if(attr->remaining) ok=false;
        a->attrs[i]=attr->next;kfree(attr);
    }
    ok=ok && !a->missing;
    kfree(a->raw);kfree(a->attr);kfree(a->seen);kfree(a);
    v->audit=NULL;
    return ok;
}
