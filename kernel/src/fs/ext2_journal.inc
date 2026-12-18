/* Transient redo log for classic ext2. Scratch blocks stay free in both
 * allocation maps. Only the locator makes the staged images authoritative. */
static void put16(uint8_t *p,unsigned n) { p[0]=n;p[1]=n>>8; }
static void put32(uint8_t *p,unsigned n) { put16(p,n);put16(p+2,n>>16); }
static void zero(uint8_t *p,unsigned n) { for(unsigned i=0;i<n;i++) p[i]=0; }
static bool transport(struct volume *v) {
    struct block_device *parent=block_parent(v->device);
    return v->device->write && parent && parent->flush && block_device_online(v->device);
}

#define EXT2_LOG_MAX 80u
#define JBD_TARGETS 16384u
#define JBD_BATCH 40u
#define PROBES 32u
struct log_page {
    unsigned home,prior,redo,next;
    bool dirty,tree;
    uint8_t *old,*new;
};
struct ext_log {
    unsigned count,locator,index,identity;
    bool staging;
    /* Only blocks retained from a previous batch can be revoked. */
    unsigned revoked[JBD_BATCH],revoked_count;
    unsigned capacity,allocated,*buckets;
    uint8_t *scratch,*entries;
    struct log_page pages[];
};
static bool log_alloc(struct volume *v) {
    /* Ext2 uses one fixed index block. For JBD reserve descriptors up
     * to the scan budget, allocating image pairs only as they are used. */
    unsigned cap=EXT2_LOG_MAX;
    if(uses_jbd(v)) cap=v->ring_end<JBD_TARGETS?v->ring_end:JBD_TARGETS;
    unsigned units=2+(uses_jbd(v)?0:2*cap);
    unsigned index_size=uses_jbd(v)?cap*sizeof(unsigned):0;
    struct ext_log *j=kcalloc(1,sizeof(*j)+cap*sizeof(struct log_page)+index_size+units*v->unit);
    if(!j) return false;
    v->log=j;
    j->capacity=cap;
    if(index_size) j->buckets=(unsigned *)(j->pages+cap);
    j->scratch=(uint8_t *)(j->pages+cap)+index_size;
    j->entries=j->scratch+v->unit;
    if(!uses_jbd(v)) for(unsigned i=0;i<cap;i++) {
        j->pages[i].old=j->scratch+(2+2*i)*v->unit;
        j->pages[i].new=j->pages[i].old+v->unit;
    }
    return true;
}
static void trim_images(struct ext_log *j,unsigned keep) {
    while(j->allocated>keep) kfree(j->pages[--j->allocated].old);
}
/* One-based chains keep page storage stable across descriptor batches. */
static unsigned block_hash(unsigned b) {
    b^=b>>16;b*=0x7feb352du;
    return b^(b>>15);
}
static void index_page(struct ext_log *j,unsigned i) {
    struct log_page *p=j->pages+i;
    unsigned bucket=block_hash(p->home)%j->capacity;
    p->next=j->buckets[bucket];
    j->buckets[bucket]=i+1;
}
static void reindex(struct ext_log *j) {
    zero((uint8_t *)j->buckets,j->capacity*sizeof(unsigned));
    for(unsigned i=0;i<j->count;i++) index_page(j,i);
}
static struct log_page *log_append(struct volume *v,unsigned home) {
    struct ext_log *j=v->log;
    if(j->count>=j->capacity) return NULL;
    struct log_page *p=j->pages+j->count;
    if(uses_jbd(v) && j->count==j->allocated) {
        p->old=kmalloc(2*v->unit);
        if(!p->old) return NULL;
        p->new=p->old+v->unit;
        j->allocated++;
    }
    p->home=home;p->tree=false;
    if(j->buckets) index_page(j,j->count);
    j->count++;
    return p;
}
static unsigned checksum(unsigned crc,const uint8_t *bytes,unsigned n) {
    for(unsigned i=0;i<n;i++) {
        crc^=bytes[i];
        for(unsigned k=0;k<8;k++) crc=(crc>>1)^((crc&1)?0xedb88320u:0);
    }
    return crc;
}
static bool mutable_super(unsigned i) {
    return (i>=12 && i<20) || (i>=48 && i<52) || i==58;
}
static unsigned identity(const uint8_t *s) {
    unsigned crc=~0u;
    for(unsigned i=0;i<256;i++) if(!mutable_super(i)) crc=checksum(crc,s+i,1);
    return crc;
}
static unsigned digest(struct volume *v) {
    struct ext_log *j=v->log;
    unsigned crc=checksum(j->identity,j->entries,v->unit);
    for(unsigned i=0;i<j->count;i++) {
        crc=checksum(crc,j->pages[i].old,v->unit);
        crc=checksum(crc,j->pages[i].new,v->unit);
    }
    return crc;
}
static struct log_page *log_lookup(struct volume *v,unsigned b) {
    struct ext_log *j=v->log;
    if(!j || j->staging) return NULL;
    if(j->buckets) {
        for(unsigned n=j->buckets[block_hash(b)%j->capacity];n;n=j->pages[n-1].next)
            if(j->pages[n-1].home==b) return j->pages+n-1;
    } else for(unsigned i=0;i<j->count;i++) if(j->pages[i].home==b) return j->pages+i;
    return NULL;
}
static bool meta_read(struct volume *v,uint64_t pos,uint8_t *out,unsigned n) {
    unsigned off=pos%v->unit;
    if(n>v->unit-off || pos/v->unit>=v->blocks) return false;
    struct log_page *p=log_lookup(v,pos/v->unit);
    if(!p) return block_read(v->device,pos,out,n);
    const uint8_t *data=v->before?p->old:p->new;
    for(unsigned i=0;i<n;i++) out[i]=data[off+i];
    return true;
}
static bool store(struct volume *v,uint64_t pos,const uint8_t *data,unsigned n) {
    unsigned off=pos%v->unit,b=pos/v->unit;
    if(n>v->unit-off || pos/v->unit>=v->blocks) return false;
    struct log_page *p=log_lookup(v,b);
    if(!p) {
        p=log_append(v,b);
        if(!p) return false;
        if(!block_read(v->device,(uint64_t)b*v->unit,p->old,v->unit)) return false;
        for(unsigned k=0;k<v->unit;k++) p->new[k]=p->old[k];
    }
    p->dirty=true;
    for(unsigned k=0;k<n;k++) p->new[off+k]=data[k];
    return true;
}
static bool journal_begin(struct volume *v) {
    const uint8_t state[2]={1,0};
    return (!v->log->count || v->outstanding) && store(v,1082,state,2);
}
static bool payload(struct volume *v,unsigned b,const uint8_t *data) {
    return v->writable && transport(v) && b<v->blocks &&
           block_write(v->device,(uint64_t)b*v->unit,data,v->unit);
}
static bool barrier(struct volume *v) {
    struct block_device *d=block_parent(v->device);
    return transport(v) && d->flush(d) && transport(v);
}
#include "ext3_jbd.inc"
static unsigned candidate(struct volume *v,unsigned i) {
    unsigned range=v->blocks-v->first;
    return v->blocks-1-(i<8?i:(unsigned)((uint64_t)range*(i-7)/25));
}
static bool probe_block(struct volume *v,unsigned b) {
    for(unsigned i=0;i<PROBES;i++) if(candidate(v,i)==b) return true;
    return false;
}
static bool available(struct volume *v,unsigned b) {
    if(b<=v->first || b>=v->blocks) return false;
    unsigned i=b-v->first;
    return !bit(v->group[i/v->bpg].allocated,i%v->bpg);
}
/* Exclude the old allocation map too, including blocks retired by this
 * transaction. Descending scratch addresses give a simple uniqueness check. */
static bool plan(struct volume *v) {
    struct ext_log *j=v->log;
    unsigned remaining=1+2*j->count,group=v->groups;
    j->locator=0;
    for(unsigned b=v->blocks-1;b>v->first;b--) {
        if(!available(v,b)) continue;
        unsigned i=b-v->first;
        if(group!=i/v->bpg) {
            group=i/v->bpg;
            if(!block_read(v->device,(uint64_t)v->group[group].bm*v->unit,j->scratch,v->unit)) return false;
        }
        if(bit(j->scratch,i%v->bpg)) continue;
        if(probe_block(v,b)) {
            if(!j->locator) j->locator=b;
        } else if(remaining) {
            unsigned n=1+2*j->count-remaining--;
            if(!n) j->index=b;
            else if(n%2) j->pages[n/2].prior=b;
            else j->pages[n/2-1].redo=b;
        }
        if(j->locator && !remaining) return true;
    }
    return false;
}
/* A committed log remains replayable until the clean superblock is durable.
 * Mark dirty before changing any other home location. */
static bool journal_apply(struct volume *v) {
    struct ext_log *j=v->log;
    uint8_t dirty[2]={0};
    if(!v->writable || !transport(v) || !block_write(v->device,1082,dirty,2) || !barrier(v)) return false;
    for(unsigned i=1;i<j->count;i++)
        if(!payload(v,j->pages[i].home,j->pages[i].new)) return false;
    if(!barrier(v) || !payload(v,v->first,j->pages[0].new) || !barrier(v)) return false;
    zero(j->scratch,v->unit);
    if(!payload(v,j->locator,j->scratch) || !barrier(v)) return false;
    j->count=0;v->pending=false;
    return true;
}
static const uint8_t signature[]="SRVRE201";
static bool journal_commit(struct volume *v) {
    if(uses_jbd(v)) return jbd_commit(v,false);
    struct ext_log *j=v->log;
    if(!plan(v)) return false;
    zero(j->entries,v->unit);
    zero(j->scratch,v->unit);
    if(!payload(v,j->locator,j->scratch)) return false;
    for(unsigned i=0;i<j->count;i++) {
        struct log_page *p=j->pages+i;
        uint8_t *e=j->entries+12*i;
        put32(e,p->home);put32(e+4,p->prior);put32(e+8,p->redo);
        if(!payload(v,p->prior,p->old) || !payload(v,p->redo,p->new)) return false;
    }
    if(!payload(v,j->index,j->entries) || !barrier(v)) return false;
    uint8_t *h=j->scratch;
    for(unsigned i=0;i<8;i++) h[i]=signature[i];
    put32(h+8,j->identity);put32(h+12,j->locator);put32(h+16,j->count);
    put32(h+20,j->index);put32(h+24,digest(v));put32(h+28,checksum(~0u,h,28));
    for(unsigned i=0;i<32;i++) h[v->unit/2+i]=h[i];
    return payload(v,j->locator,h) && barrier(v) && journal_apply(v);
}

/* Discovery only needs immutable group descriptor pointers. Ignore ordinary
 * file contents at probe addresses, even if they resemble a locator. */
static bool discover(struct volume *v,const uint8_t *s,uint8_t *buf) {
    unsigned id=identity(s),expected=0;
    if(v->writable && !log_alloc(v)) return false;
    for(unsigned i=0;i<PROBES;i++) {
        unsigned b=candidate(v,i);
        if(b<=v->first || (v->pending && v->log->locator==b)) continue;
        if(!block_read(v->device,(uint64_t)b*v->unit,buf,v->unit)) return false;
        unsigned half=v->unit/2;
        bool match=false;
        for(unsigned k=0;k<v->unit;k+=half) {
            unsigned n=0;
            while(n<8 && buf[k+n]==signature[n]) n++;
            if(n==8) match=true;
        }
        if(!match) continue;
        unsigned rel=b-v->first;
        uint8_t ptr[4],mask;
        if(!block_read(v->device,(uint64_t)(v->first+1)*v->unit+32*(rel/v->bpg),ptr,4) ||
           le32(ptr)>=v->blocks || !block_read(v->device,(uint64_t)le32(ptr)*v->unit+
           (rel%v->bpg)/8,&mask,1)) return false;
        if(mask&(1u<<(rel%v->bpg%8))) continue;
        if(v->pending || (!v->log && !log_alloc(v))) return false;
        const uint8_t *h=NULL;
        for(unsigned k=0;k<v->unit;k+=half) {
            unsigned n=0;
            while(n<half && !buf[k+n]) n++;
            if(n==half) continue;
            const uint8_t *copy=buf+k;
            for(n=0;n<8;n++) if(copy[n]!=signature[n]) return false;
            if(le32(copy+8)!=id || le32(copy+12)!=b || le32(copy+28)!=checksum(~0u,copy,28)) return false;
            if(h) for(n=0;n<32;n++) if(h[n]!=copy[n]) return false;
            for(n=32;n<half;n++) if(copy[n]) return false;
            h=copy;
        }
        if(!h) return false;
        v->pending=true;
        v->log->locator=b;v->log->count=le32(h+16);v->log->index=le32(h+20);
        expected=le32(h+24);
    }
    struct ext_log *j=v->log;
    if(j) j->identity=id;
    if(!v->pending) return true;
    if(!j->count || j->count>EXT2_LOG_MAX || j->index<=v->first || j->index>=v->blocks ||
       probe_block(v,j->index) ||
       !block_read(v->device,(uint64_t)j->index*v->unit,j->entries,v->unit)) return false;
    unsigned limit=j->index;
    for(unsigned i=0;i<j->count;i++) {
        struct log_page *p=j->pages+i;
        uint8_t *e=j->entries+12*i;
        p->home=le32(e);p->prior=le32(e+4);p->redo=le32(e+8);
        if((!i && p->home!=v->first) || p->home>=v->blocks ||
           p->prior>=limit || p->redo>=p->prior || p->redo<=v->first ||
           probe_block(v,p->prior) || probe_block(v,p->redo) ||
           log_lookup(v,p->home)!=p) return false;
        limit=p->redo;
        if(!block_read(v->device,(uint64_t)p->prior*v->unit,p->old,v->unit) ||
           !block_read(v->device,(uint64_t)p->redo*v->unit,p->new,v->unit) ||
           !block_read(v->device,(uint64_t)p->home*v->unit,buf,v->unit)) return false;
        for(unsigned k=0;k<v->unit;k++) {
            /* Torn home writes can contain either image at each byte. */
            if(buf[k]!=p->old[k] && buf[k]!=p->new[k] &&
               (i || k!=1082%v->unit || buf[k])) return false;
            if(p->old[k]==p->new[k]) continue;
            if(!i && !mutable_super(k-1024%v->unit)) return false;
            if(p->home>v->first && p->home-v->first<=((v->groups*32+v->unit-1)/v->unit)
               && (k%32<12 || k%32>=18)) return false;
        }
    }
    return digest(v)==expected;
}
/* Ext2 requires metadata in both trees. Ext3 also permits the mapped
 * contents and pointers of inodes that opt into full data journaling. */
static bool checked_log(struct volume *v) {
    struct ext_log *j=v->log;
    /* Staged images were excluded from the mount overlay. No inode
     * references them yet, so retire the log without writing free space. */
    if(j->staging) {
        for(unsigned i=0;i<j->count;i++) if(!available(v,j->pages[i].home)) return false;
        j->count=0;j->staging=false;reindex(j);
        return true;
    }
    if(!uses_jbd(v) && (!available(v,j->locator) || !available(v,j->index))) return false;
    for(unsigned i=0;i<j->count;i++) {
        struct log_page *p=j->pages+i;
        unsigned b=p->home;
        if(!uses_jbd(v) && (!available(v,p->prior) || !available(v,p->redo))) return false;
        if(b>=v->first && b<=v->first+(v->groups*(v->wide?64:32)+v->unit-1)/v->unit) continue;
        if(b<v->first) return false;
        struct group *g=v->group+(b-v->first)/v->bpg;
        if(b==g->bm || b==g->im || b-g->table<v->ipg*v->isize/v->unit) continue;
        bool found=uses_jbd(v) && p->tree;
        /* flex_bg metadata may be outside its nominal group. */
        if(v->ext4) for(unsigned k=0;k<v->groups;k++) {
            g=v->group+k;
            if(b==g->bm || b==g->im || b-g->table<v->ipg*v->isize/v->unit) { found=true;break; }
        }
        /* The orphan file has its own validated layout and CRCs. */
        if(v->orphan_file) for(unsigned k=0;k<v->orphan_file->count;k++)
            if(v->orphan_file->map[k]==b) { found=true;break; }
        for(struct entry *e=v->head;e && !found;e=e->next) {
            struct inode *f=e->inode;
            bool full=uses_jbd(v) && (v->journal_data || f->journal_data);
            if(!e->owner) continue;
            if(!f->directory && !full) {
                /* Ordered data may only zero slack past a verified EOF.
                 * No byte exposed by the recovered inode may change. */
                unsigned end=f->size%v->unit;
                if(uses_jbd(v) && end && f->count && !f->link && f->map[f->count-1]==b) {
                    for(unsigned k=0;k<v->unit;k++)
                        if(p->new[k]!=(k<end?p->old[k]:0)) return false;
                    found=true;
                }
                continue;
            }
            unsigned n=f->count+(full?f->indirect:0);
            for(unsigned k=0;k<n;k++) if(f->map[k]==b) { found=true;break; }
        }
        if(!found) return false;
    }
    return true;
}
