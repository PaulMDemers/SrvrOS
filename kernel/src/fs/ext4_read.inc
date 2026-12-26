/* Extent-based ext4. All addresses must fit 32 bits. */
#define EXT4_EXTENTS 0x80000u
/* Private extent-builder flag. The volume geometry limits physical
 * addresses to less than 2^31. Never expose tagged values to file reads. */
#define EXT4_UNWRITTEN 0x80000000u
#define EXT4_INODE_UNINIT 1u
#define EXT4_BLOCK_UNINIT 2u

static unsigned ext4_number_crc(unsigned seed,unsigned number) {
    uint8_t bytes[4];
    put32(bytes,number);
    return jbd_crc32c(seed,bytes,4);
}
static unsigned ext4_free_bits(const uint8_t *map,unsigned count) {
    unsigned n=0;
    for(unsigned i=0;i<count;i++) if(!bit(map,i)) n++;
    return n;
}
static bool ext4_bitmap(struct volume *v,const uint8_t *desc,bool inode,uint8_t *map) {
    unsigned count=inode?v->ipg:v->bpg,flag=inode?EXT4_INODE_UNINIT:EXT4_BLOCK_UNINIT;
    if(le16(desc+18)&flag) {
        /* Synthesize unused inode groups. For uninitialized block groups
         * permit structural reservations only, then remove all free bits. */
        for(unsigned i=0;i<v->unit;i++) map[i]=inode?0:255;
        return true;
    }
    if(!read_block(v,le32(desc+(inode?4:0)),map)) return false;
    if(!v->metadata_csum) return true;
    unsigned crc=jbd_crc32c(v->ext4_seed,map,count/8);
    return le16(desc+(inode?26:24))==(crc&65535) &&
        (!v->wide || le16(desc+(inode?58:56))==crc>>16);
}
static bool ext4_groups(struct volume *v,unsigned reserved) {
    unsigned stride=v->wide?64:32,span=v->ipg*v->isize/v->unit;
    unsigned backups=1+(v->groups*stride+v->unit-1)/v->unit+reserved;
    unsigned free=0,unused=0;
    v->group=kcalloc(v->groups,sizeof(*v->group));
    if(!v->group) return false;
    for(unsigned i=0;i<v->groups;i++) {
        uint8_t d[64];
        if(!meta_read(v,(uint64_t)(v->first+1)*v->unit+i*stride,d,stride)) return false;
        if(v->metadata_csum) {
            unsigned expected=le16(d+30);
            put16(d+30,0);
            if((jbd_crc32c(ext4_number_crc(v->ext4_seed,i),d,stride)&65535)!=expected) return false;
        }
        if(v->wide && (le32(d+32) || le32(d+36) || le32(d+40) || le32(d+44) ||
                       le32(d+48) || le32(d+52))) return false;
        unsigned flags=le16(d+18);
        if((flags&~7u) || (!v->metadata_csum && (flags&3)) || le32(d+20)) return false;
        struct group *g=v->group+i;
        g->bm=le32(d);g->im=le32(d+4);g->table=le32(d+8);
        g->free=le16(d+12);g->unused=le16(d+14);g->dirs=le16(d+16);
        g->uninit=flags&EXT4_BLOCK_UNINIT;
        if(!g->bm || !g->im || !g->table || g->bm>=v->blocks || g->im>=v->blocks ||
           g->table>=v->blocks || span>v->blocks-g->table) return false;
        g->blocks=kmalloc(v->unit);g->inodes=kmalloc(v->unit);
        if(!g->blocks || !g->inodes || !ext4_bitmap(v,d,false,g->blocks) ||
           !ext4_bitmap(v,d,true,g->inodes)) return false;
        unsigned n=v->blocks-v->first-i*v->bpg;
        if(n>v->bpg) n=v->bpg;
        if((!g->uninit && ext4_free_bits(g->blocks,n)!=g->free) ||
           ext4_free_bits(g->inodes,v->ipg)!=g->unused) return false;
        if(v->writable) {
            g->allocated=kmalloc(v->unit);
            if(!g->allocated) return false;
            for(unsigned k=0;k<v->unit;k++) g->allocated[k]=g->blocks[k];
            if(flags&EXT4_INODE_UNINIT)
                for(unsigned k=v->ipg/8;k<v->unit;k++) g->inodes[k]=255;
        }
        if(!i || power(i,3) || power(i,5) || power(i,7)) {
            if(backups>n) return false;
            for(unsigned k=0;k<backups;k++) if(!take(g->blocks,k)) return false;
        }
        free+=g->free;unused+=g->unused;
    }
    if(free!=v->free || unused!=v->unused) return false;
    /* flex_bg can store bitmaps and tables in a different group. */
    for(unsigned i=0;i<v->groups;i++) {
        struct group *g=v->group+i;
        if(!claim(v,g->bm) || !claim(v,g->im)) return false;
        for(unsigned k=0;k<span;k++) if(!claim(v,g->table+k)) return false;
    }
    for(unsigned i=0;i<v->groups;i++) {
        struct group *g=v->group+i;
        if(!g->uninit) continue;
        unsigned n=v->blocks-v->first-i*v->bpg;
        if(n>v->bpg) n=v->bpg;
        if(n-ext4_free_bits(g->blocks,n)!=g->free) return false;
        /* Only structural claims have been consumed. Invert those bits
         * to materialize an uninitialized allocation map, keeping padding set. */
        if(v->writable) for(unsigned k=0;k<n;k++)
            if(bit(g->blocks,k)) take(g->allocated,k);
        zero(g->blocks,v->unit);
    }
    return true;
}
static enum fs_probe_result ext4_geometry(struct block_device *dev,struct volume *v) {
    uint8_t s[1024];
    if(block_device_size(dev)<2048) return FS_NO_MATCH;
    if(!(v && v->pending?meta_read(v,1024,s,sizeof s):block_read(dev,1024,s,sizeof s))) return FS_PROBE_ERROR;
    unsigned compat=le32(s+92),incompat=le32(s+96),ro=le32(s+100);
    /* filetype + extents distinguish this from the classic drivers.
     * Require sparse_super. Replay requires explicit write admission. */
    if(le16(s+56)!=0xef53 || le32(s+76)!=1 || le32(s+72) || le16(s+58)!=1 ||
       le32(s+84)!=11 || le16(s+90) || (compat&~0x143cu) ||
       (incompat&0x42)!=0x42 || (incompat&~0x22c6u) || !(ro&1) || (ro&~0x1046bu))
        return FS_NO_MATCH;
    bool csum=ro&0x400,wide=incompat&128;
    bool writable=v && v->writable,dirty=incompat&EXT_RECOVER;
    if((compat&0x400) && !(compat&4)) return FS_NO_MATCH;
    if((ro&0x10000) && !(compat&4096)) return FS_NO_MATCH;
    if((dirty || le32(s+232) || (ro&0x10000)) && !writable) return FS_NO_MATCH;
    if(writable && (!(compat&4) || !transport(v))) return FS_NO_MATCH;
    /* The flag and checksum occupy different sectors. Accept a torn flag
     * update only when the opposite bit explains the exact CRC, or a
     * committed superblock replaces a torn checkpoint during the second pass. */
    if(csum && jbd_crc32c(~0u,s,1020)!=le32(s+1020)) {
        if(!writable) return FS_NO_MATCH;
        s[96]^=EXT_RECOVER;
        bool flag_only=jbd_crc32c(~0u,s,1020)==le32(s+1020);
        s[96]^=EXT_RECOVER;
        if((!flag_only && (!dirty || v->pending)) || (v->pending && log_lookup(v,v->first))) return FS_NO_MATCH;
        dirty=true;
    }
    if((csum && s[373]!=1) ||
       (!csum && (incompat&0x2000)) || le32(s+336) || le32(s+340) || le32(s+344) ||
       (wide?le16(s+254)!=64:(le16(s+254) && le16(s+254)!=32))) return FS_NO_MATCH;
    unsigned shift=le32(s+24),blocks=le32(s+4),first=le32(s+20);
    if(shift>2 || le32(s+28)!=shift || first!=(shift==0) || blocks<=first) return FS_NO_MATCH;
    unsigned unit=1024u<<shift,bpg=le32(s+32),ipg=le32(s+40),isize=le16(s+88);
    if((uint64_t)blocks*unit>block_device_size(dev) || !bpg || bpg%8 || bpg>8*unit ||
       le32(s+36)!=bpg || ipg<11 || ipg%8 || ipg>8*unit || isize<128 || isize>unit ||
       unit%isize || ipg*isize%unit) return FS_NO_MATCH;
    unsigned groups=1+(blocks-first-1)/bpg;
    /* The Air7,2 root has 1,862 groups. Only selected read-only views
     * and the full large-volume audit may use the larger bitmap budget. */
    unsigned limit=v && ((v->selected && !writable) || v->large) && unit==4096 ? 2048u : GROUP_LIMIT;
    if(groups>limit || groups*ipg!=le32(s) || le32(s+224)!=((compat&4)?8u:0u) ||
       le32(s+228) || ((compat&4096) && (le32(s+640)<11 || le32(s+640)>le32(s))))
        return FS_NO_MATCH;
    for(unsigned k=208;k<224;k++) if(s[k]) return FS_NO_MATCH;
    if(!v) return FS_MATCH;
    if(writable && (dev->block_size<512 || unit%dev->block_size)) return FS_NO_MATCH;
    v->recover=dirty && !v->pending;
    v->unit=unit;v->first=first;v->blocks=blocks;v->groups=groups;v->types=true;
    v->bpg=bpg;v->ipg=ipg;v->isize=isize;v->inodes=le32(s);
    v->free=le32(s+12);v->unused=le32(s+16);
    v->wide=wide;v->metadata_csum=csum;v->has_journal=compat&4;v->resize=compat&16;
    v->dir_index=compat&32;
    v->unsigned_hash=(le32(s+352)&2)!=0;
    for(unsigned k=0;k<4;k++) v->hash_seed[k]=le32(s+236+4*k);
    v->journal_data=(le32(s+256)&0x60)==0x20;
    v->fast_commit=(compat&0x400)!=0;
    v->orphan_head=le32(s+232);v->orphan_present=(ro&0x10000)!=0;
    v->orphan=(compat&4096)?le32(s+640):0;
    for(unsigned i=0;i<16;i++) v->uuid[i]=s[104+i];
    v->ext4_seed=(incompat&0x2000)?le32(s+624):jbd_crc32c(~0u,v->uuid,16);
    if(v->recover) {
        /* Checkpoint may have updated only some of the free counts and
         * bitmaps. Read the journal via the fixed first inode table only. */
        uint8_t d[64];
        v->group=kcalloc(groups,sizeof(*v->group));
        if(!v->group || !meta_read(v,(uint64_t)(first+1)*unit,d,wide?64:32)) return FS_NO_MATCH;
        v->group[0].table=le32(d+8);
        return v->group[0].table && v->group[0].table<blocks?FS_MATCH:FS_NO_MATCH;
    }
    return ext4_groups(v,v->resize?le16(s+206):0)?FS_MATCH:FS_NO_MATCH;
}
static enum fs_probe_result probe_ext4(struct block_device *dev) {
    return ext4_geometry(dev,NULL);
}
static bool ext4_raw(struct volume *v,unsigned ino,uint8_t *raw,unsigned *seed) {
    unsigned index=(ino-1)%v->ipg;
    struct group *g=v->group+(ino-1)/v->ipg;
    if((!v->recover && !bit(g->inodes,index)) ||
       !meta_read(v,(uint64_t)g->table*v->unit+index*v->isize,raw,v->isize)) return false;
    *seed=jbd_crc32c(ext4_number_crc(v->ext4_seed,ino),raw+100,4);
    if(!v->metadata_csum) return true;
    unsigned extra=v->isize>128?le16(raw+128):0;
    if(extra>v->isize-128 || extra%4) return false;
    unsigned expected=le16(raw+124);
    put16(raw+124,0);
    if(extra>=4) {
        expected|=(unsigned)le16(raw+130)<<16;
        put16(raw+130,0);
    }
    unsigned sum=jbd_crc32c(*seed,raw,v->isize);
    return expected==(extra>=4?sum:sum&65535);
}

/* Keep tree and unwritten blocks outside the logical read map. Whole-file
 * replacement must free both without ever exposing uninitialized bytes. */
static bool ext4_retain(struct inode *f,unsigned b) {
    if(!f->aux_limit) return !f->truncating;
    if(f->indirect+f->dropped>=f->aux_limit) return false;
    f->map[f->count+f->indirect++]=b;
    return true;
}

/* Called only on a validated node whose first range survives, or the
 * inline root. All later ranges can be removed without rebalancing. */
static bool trim_extents(uint8_t *p,unsigned count) {
    unsigned n=le16(p+2);
    for(unsigned i=0;i<n;i++) {
        uint8_t *e=p+12+12*i;
        unsigned start=le32(e);
        if(start>=count) {
            zero(e,12*(n-i));put16(p+2,i);
            if(!i) put16(p+6,0);
            return true;
        }
        if(le16(p+6)) continue;
        unsigned len=le16(e+4),flag=len>32768?32768:0;
        if(len-flag>count-start) {
            put16(e+4,flag+count-start);
            zero(e+12,12*(n-i-1));put16(p+2,i+1);
            return true;
        }
    }
    return false;
}

/* Each index key bounds a disjoint logical range. Physical ownership is
 * consumed even for unwritten extents, whose map stays zero-filled. */
static bool ext4_tree(struct volume *v,struct inode *f,const uint8_t *p,unsigned depth,
                      unsigned low,unsigned high,bool root,unsigned *used) {
    unsigned n=le16(p+2),max=root?4:(v->unit-12)/12;
    if(depth>5 || le16(p)!=0xf30a || le16(p+6)!=depth || le16(p+4)!=max ||
       n>max || (!n && (depth || !root))) return false;
    unsigned tail=12+max*12;
    if(!root && v->metadata_csum && jbd_crc32c(f->seed,p,tail)!=le32(p+tail)) return false;
    unsigned next=low;
    for(unsigned i=0;i<n;i++) {
        const uint8_t *e=p+12+i*12;
        unsigned logical=le32(e);
        if(logical<next || logical>=high || (!root && !i && logical!=low)) return false;
        if(depth) {
            unsigned block=le32(e+4),end=i+1<n?le32(e+12):high;
            if(end<=logical || end>high || le16(e+8) || !claim(v,block)) return false;
            if(!f->account_only && (logical>=f->count?!drop_block(f,block):!ext4_retain(f,block))) return false;
            /* The root directory can also grow an external extent tree. */
            if(f->number==2 || (f->number>=11 && f->number!=v->orphan)) tree_target(v,block);
            (*used)++;
            uint8_t *buf=kmalloc(v->unit);
            if(!buf) return false;
            bool ok=read_block(v,block,buf) && ext4_tree(v,f,buf,depth-1,logical,end,false,used);
            if(ok && f->truncating && logical<f->count && trim_extents(buf,f->count)) {
                if(v->metadata_csum) {
                    unsigned child_tail=12+12*((v->unit-12)/12);
                    put32(buf+child_tail,jbd_crc32c(f->seed,buf,child_tail));
                }
                ok=queue_trim(v,block,buf);
            }
            kfree(buf);
            if(!ok) return false;
            next=end;
        } else {
            unsigned b=le32(e+8),len=le16(e+4);
            bool unwritten=len>32768;
            if(unwritten) len-=32768;
            if(!len || len>high-logical || le16(e+6) || b>=v->blocks || len>v->blocks-b)
                return false;
            for(unsigned k=0;k<len;k++) {
                if(!claim(v,b+k)) return false;
                if(f->account_only) continue;
                if(logical+k>=f->count) {
                    if(!drop_block(f,b+k)) return false;
                } else if(!unwritten) f->map[logical+k]=b+k;
                else {
                    if(!ext4_retain(f,b+k)) return false;
                    if(v->fc_capture) f->map[f->count+f->aux_limit+logical+k]=b+k;
                }
            }
            *used+=len;next=logical+len;
        }
    }
    return true;
}
/* Both classic and extent-backed links fit in a single logical block.
 * Retain the target with the inode so lookup never performs device I/O. */
static bool load_link(struct volume *v,struct inode *f,const uint8_t *raw,bool fast) {
    f->link=(char *)(f->map+f->count+f->indirect);
    if(fast) {
        for(unsigned i=0;i<f->size;i++) f->link[i]=raw[40+i];
    } else if(!f->map[0] || !meta_read(v,(uint64_t)f->map[0]*v->unit,
                                      (uint8_t *)f->link,f->size)) return false;
    for(unsigned i=0;i<f->size;i++) if(!f->link[i]) return false;
    v->has_links=true;
    return true;
}
static struct inode *ext4_inode(struct volume *v,unsigned ino,bool hidden,unsigned *next) {
    if(!ino || ino>v->inodes || (!hidden && ((ino!=2 && ino<11) || ino==v->orphan))) return NULL;
    uint8_t *raw=kmalloc(v->isize);
    if(!raw) return NULL;
    struct inode *f=NULL;
    unsigned seed;
    if(!ext4_raw(v,ino,raw,&seed)) goto done;
    unsigned mode=le16(raw)&0170000,flags=le32(raw+32),size=le32(raw+4),links=le16(raw+26);
    bool dir=mode==VFS_MODE_IFDIR,link=mode==VFS_MODE_IFLNK;
    if(v->inspect_mode && mode!=v->inspect_mode) goto done;
    bool fast=link && !(flags&EXT4_EXTENTS);
    if(next) {
        if(mode!=VFS_MODE_IFREG || (flags&0x30)) goto done;
        *next=le32(raw+20);
    } else if(!links || le32(raw+20)) goto done;
    if((link && (hidden || !size || size>=SRV_PATH_MAX || (fast && size>=60))) ||
       ((flags&0x1000) && (!dir || !v->dir_index)) ||
       (!dir && !link && mode!=VFS_MODE_IFREG) ||
       (le32(raw+104) && (!v->audit || !audit_attr(v,le32(raw+104)))) ||
       le32(raw+108) || le32(raw+116) || (!fast && !(flags&EXT4_EXTENTS)) || (flags&~0x950f8u) ||
       (!hidden && size>STREAM_LIMIT) || (hidden && (dir || links!=1 || !size || size%v->unit)) ||
       (dir && (!size || size%v->unit || size>DIRECTORY_LIMIT-v->dir_bytes))) goto done;
    unsigned count=size/v->unit+(size%v->unit!=0),used=le32(raw+104)!=0;
    if(fast) count=0;
    /* Recovery also needs the physical address of each unwritten block.
     * Keep those addresses outside the zero-filled logical read map. */
    unsigned slots=count+(link?(size+4)/4:0)+(v->fc_capture?count:0);
    unsigned aux=v->writable && !hidden && !fast?le32(raw+28)/(v->unit/512):0;
    bool truncating=next && links;
    if(count>MAP_LIMIT-v->mapped || (truncating?aux>MAP_LIMIT-v->trim_slots:aux>6*count) ||
       !(f=new_map(v,slots+aux,dir))) goto done;
    if(truncating) v->trim_slots+=aux;
    f->truncating=truncating;
    f->aux_limit=aux;
    inode_metadata(f,raw);
    f->indexed=flags&0x1000;
    f->journal_data=flags&0x4000;
    f->protected=flags&0x30;
    f->seed=seed;f->number=ino;f->directory=dir;f->count=count;
    f->size=size;f->links=links;f->refs=dir?2:1;
    if((!fast && !ext4_tree(v,f,raw+40,le16(raw+46),0,truncating?STREAM_LIMIT/v->unit:count,true,&used)) ||
       (uint64_t)used*(v->unit/512)!=le32(raw+28)) goto invalid;
    if(dir || hidden || link) for(unsigned k=0;k<count;k++) if(!f->map[k]) goto invalid;
    if(link && !load_link(v,f,raw,fast)) goto invalid;
    v->mapped+=count;
    if(dir) { v->dir_bytes+=size;v->group[(ino-1)/v->ipg].found++; }
    goto done;
invalid:
    kfree(f);f=NULL;
done:
    kfree(raw);
    return f;
}
static bool ext4_hidden(struct volume *v,uint8_t *buf) {
    unsigned seed;
    if(v->resize && (!ext4_raw(v,7,buf,&seed) || !claim(v,le32(buf+92)))) return false;
    if(!v->orphan) return true;
    v->orphan_file=ext4_inode(v,v->orphan,true,NULL);
    return v->orphan_file && v->orphan_file->size<=DIRECTORY_LIMIT;
}
static bool ext4_directory_tail(struct volume *v,struct inode *f,const uint8_t *buf) {
    unsigned n=v->unit-12;
    return !le32(buf+n) && le32(buf+n+4)==0xde00000c &&
           le32(buf+n+8)==jbd_crc32c(f->seed,buf,n);
}

/* Walk the HTree once at admission. Lookup uses the validated directory
 * entries, so hash collisions need no special lookup or name folding. */
#define DX_INDEX 1u
#define DX_LEAF 2u
static bool ext4_dx_header(struct volume *v,struct inode *f,const uint8_t *buf,unsigned off) {
    unsigned count=le16(buf+off+2),limit=(v->unit-off)/8-v->metadata_csum;
    if(le16(buf+off)!=limit || !count || count>limit) return false;
    if(!v->metadata_csum) return true;
    unsigned crc=jbd_crc32c(f->seed,buf,off+8*count);
    /* A converted directory can retain its old leaf marker in the
     * reserved word of dx_tail. Hash it as stored, zeroing only the CRC. */
    crc=jbd_crc32c(crc,buf+v->unit-8,4);
    return ext4_number_crc(crc,0)==le32(buf+v->unit-4);
}
static bool ext4_dx(struct volume *v,struct inode *f,uint8_t *roles,unsigned b,
                    unsigned lower,unsigned upper,uint8_t *buf) {
    if(!read_block(v,f->map[b],buf)) return false;
    unsigned off=b?8:32;
    if(!b) {
        /* Only the original one- and two-level layouts, without large_dir. */
        if(le32(buf)!=f->number || le16(buf+4)!=12 || buf[6]!=1 || buf[8]!='.' ||
           !le32(buf+12) || le16(buf+16)!=v->unit-12 || buf[18]!=2 ||
           buf[20]!='.' || buf[21]!='.' || le32(buf+24) ||
           buf[28]>5 || buf[29]!=8 || buf[30]>1 || buf[31]) return false;
    } else if(le32(buf) || le32(buf+4)!=v->unit) return false;
    if(!ext4_dx_header(v,f,buf,off)) return false;
    unsigned n=le16(buf+off+2),last=lower;
    bool branch=!b && buf[30];
    for(unsigned i=0;i<n;i++) {
        const uint8_t *d=buf+off+i*8;
        unsigned hash=i?le32(d):lower,child=le32(d+4);
        if(hash<last || hash>upper || child>=f->count || roles[child]) return false;
        roles[child]=branch?DX_INDEX:DX_LEAF;
        last=hash;
    }
    if(!branch) return true;
    uint8_t *node=kmalloc(v->unit);
    if(!node) return false;
    bool ok=true;
    for(unsigned i=0;ok && i<n;i++) {
        const uint8_t *d=buf+off+i*8;
        ok=ext4_dx(v,f,roles,le32(d+4),i?le32(d):lower,i+1<n?le32(d+8):upper,node);
    }
    kfree(node);
    return ok;
}
static uint8_t *ext4_index(struct volume *v,struct inode *f,uint8_t *buf) {
    uint8_t *roles=kcalloc(f->count,1);
    if(!roles) return NULL;
    roles[0]=DX_INDEX;
    bool ok=ext4_dx(v,f,roles,0,0,~0u,buf);
    for(unsigned i=1;ok && i<f->count;i++) if(!roles[i]) ok=false;
    if(ok) return roles;
    kfree(roles);
    return NULL;
}

/* Absolute links restart at this volume. Only the opt-in desktop mount
 * can discover a missing component, without recursive VFS lookup. */
static const char *ext4_follow(struct volume *v,const char *path,bool follow_final) {
    const char *suffix[40],*p=path+length(v->path);
    unsigned pending=0,followed=0,steps=0;
    struct entry *dir=v->head;
    for(;;) {
        if(*p=='/' && !dir->inode->directory) return NULL;
        while(*p=='/') p++;
        if(!*p) {
            if(!pending) return dir->path;
            p=suffix[--pending];
            continue;
        }
        if(++steps>SRV_PATH_MAX) return NULL;
        const char *name=p;
        while(*p && *p!='/') p++;
        unsigned len=p-name;
        if(len==1 && *name=='.') continue;
        if(len==2 && name[0]=='.' && name[1]=='.') {
            if(dir==v->head) return NULL;
            struct entry *parent=v->head;
            while(parent && parent->inode->number!=dir->parent) parent=parent->next;
            if(!parent) return NULL;
            dir=parent;
            continue;
        }
        unsigned offset=length(dir->path)+1;
        struct entry *e=v->head->next;
        for(;e;e=e->next) {
            if(e->parent!=dir->inode->number) continue;
            const char *component=e->path+offset;
            unsigned i=0;
            while(i<len && component[i]==name[i]) i++;
            if(i==len && !component[i]) break;
        }
        if(!e && v->desktop) e=browse_component(v,dir,name,len);
        /* Namespace lookup copies the result before releasing admission.
         * Preserve the physical parent for O_CREAT and dangling links. */
        if(!e && followed && !pending && !*p && v->writable && (!v->desktop || v->large) &&
           dir->inode->directory && offset+len<sizeof(v->resolved_leaf)) {
            copy(v->resolved_leaf,dir->path);
            v->resolved_leaf[offset-1]='/';
            for(unsigned i=0;i<len;i++) v->resolved_leaf[offset+i]=name[i];
            v->resolved_leaf[offset+len]=0;
            return v->resolved_leaf;
        }
        if(!e) return followed || (v->desktop && !v->large)?NULL:path;
        if(!e->inode->link) { dir=e;continue; }
        if(!follow_final && !*p && !pending) return e->path;
        if(++followed>40) return "";
        if(*p) suffix[pending++]=p;
        p=e->inode->link;
        if(*p=='/') {
            dir=v->head;
            if(under(p,v->path)) p+=length(v->path);
        }
    }
}
static const char *ext4_links(const char *path,bool follow_final) {
    for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++) {
        struct volume *v=mounts+i;
        if(v->ready && v->has_links && under(path,v->path)) return ext4_follow(v,path,follow_final);
    }
    return path;
}
