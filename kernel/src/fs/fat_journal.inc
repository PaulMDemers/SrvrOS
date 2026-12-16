/* Version 1 is provisioned at format time. All addresses are relative to
 * this block view. Never infer a scratch area from unused-looking bytes. */
#define JOURNAL_LIMIT 120u
#define JOURNAL_HEADER (9u*512)
#define JOURNAL_INDEX (10u*512)
struct journal_page {
    uint32_t sector;
    bool observed;
    uint8_t *before,*after;
};
struct fat_journal {
    unsigned count,identity,digest,size;
    uint32_t locator,map[1+2*JOURNAL_LIMIT];
    struct journal_page pages[JOURNAL_LIMIT];
    uint8_t *index,*header;
    uint8_t storage[];
};

/* One allocation per mount, sized to the logical sector. Keep full
 * sector images and both work buffers off the kernel stack. */
static struct fat_journal *journal_alloc(unsigned size) {
    struct fat_journal *j=kcalloc(1,sizeof(*j)+(2+2*JOURNAL_LIMIT)*size);
    if(!j) return NULL;
    j->size=size;
    j->index=j->storage;
    j->header=j->index+size;
    for(unsigned i=0;i<JOURNAL_LIMIT;i++) {
        j->pages[i].before=j->storage+(2+2*i)*size;
        j->pages[i].after=j->pages[i].before+size;
    }
    return j;
}
static void journal_zero(uint8_t *buf,unsigned size) {
    for(unsigned i=0;i<size;i++) buf[i]=0;
}

static uint32_t journal_crc(uint32_t crc,const uint8_t *data,unsigned n) {
    crc=~crc;
    while(n--) {
        crc^=*data++;
        for(unsigned i=0;i<8;i++) crc=(crc>>1)^((crc&1)?0xedb88320u:0);
    }
    return ~crc;
}
static bool identical(const uint8_t *a,const uint8_t *b,unsigned n) {
    for(unsigned i=0;i<n;i++) if(a[i]!=b[i]) return false;
    return true;
}
static bool blank(const uint8_t *a,unsigned n) {
    for(unsigned i=0;i<n;i++) if(a[i]) return false;
    return true;
}
static uint32_t journal_digest(const struct fat_journal *j,const uint8_t *index) {
    uint32_t crc=journal_crc(j->identity,index,j->size);
    for(unsigned i=0;i<j->count;i++) {
        crc=journal_crc(crc,j->pages[i].before,j->size);
        crc=journal_crc(crc,j->pages[i].after,j->size);
    }
    return crc;
}
#include "fat_scratch.inc"

static bool fixed_open(struct volume *v,uint8_t *buf) {
    /* A surviving descriptor must not silently fall back to ordinary
     * writes when another system changes the boot identifier. */
    if(!v->g.journaled) {
        if(v->g.sector!=512 || v->g.reserved<256) return true;
        return block_read(v->device,8*512,buf,512) &&
               !identical(buf,(const uint8_t *)"SRVRJ001",8);
    }
    if(v->g.sector!=512 || v->g.reserved<256 || !v->g.mirror ||
       !block_read(v->device,0,buf,512)) return false;
    unsigned identity=journal_crc(0,buf,512);
    if(!block_read(v->device,8*512,buf,512) ||
       !identical(buf,(const uint8_t *)"SRVRJ001",8) || le32(buf+8)!=identity ||
       le32(buf+12)!=journal_crc(0,buf,12) || !blank(buf+16,496)) return false;
    if(!block_read(v->device,JOURNAL_HEADER,buf,512)) return false;
    v->pending=!blank(buf,512);
    if(!v->pending && !v->writable) return true;
    struct fat_journal *j=v->journal=journal_alloc(v->g.sector);
    if(!j) return false;
    j->identity=identity;
    if(!v->pending) return true;

    /* Either half may survive an interrupted marker write or clear. Any
     * nonzero damaged or conflicting half requires offline inspection. */
    const uint8_t *header=NULL;
    for(unsigned i=0;i<512;i+=256) {
        uint8_t *h=buf+i;
        if(blank(h,256)) continue;
        if(!identical(h,(const uint8_t *)"SRVRC001",8) || le32(h+8)!=identity ||
           le32(h+20)!=journal_crc(0,h,20) || !blank(h+24,232) ||
           (header && !identical(h,header,24))) return false;
        header=h;
    }
    if(!header) return false;
    j->count=le32(header+12);
    j->digest=le32(header+16);
    return true;
}

/* The two formats share the same index, images and validation. */
static bool journal_open(struct volume *v,uint8_t *buf) {
    if(!fixed_open(v,buf) || (!v->g.journaled && !scratch_open(v,buf))) return false;
    struct fat_journal *j=v->journal;
    if(!j) return true;
    if(v->g.journaled) {
        j->locator=JOURNAL_HEADER/512;
        for(unsigned i=0;i<=2*JOURNAL_LIMIT;i++) j->map[i]=JOURNAL_INDEX/512+i;
    }
    if(!v->pending) return true;
    if(!j->count || j->count>JOURNAL_LIMIT ||
       !block_read(v->device,(uint64_t)j->size*j->map[0],buf,j->size) ||
       !blank(buf+j->count*4,j->size-j->count*4)) return false;
    for(unsigned i=0;i<j->count;i++) {
        struct journal_page *p=j->pages+i;
        p->sector=le32(buf+4*i);
        uint64_t pos=(uint64_t)j->size*p->sector;
        bool info=v->bits==32 && (p->sector==1 || p->sector==7);
        if((!info && pos<v->g.table) || pos>=v->g.data+(uint64_t)v->g.clusters*v->g.unit) return false;
        for(unsigned k=0;k<i;k++) if(j->pages[k].sector==p->sector) return false;
        if(!block_read(v->device,(uint64_t)j->size*j->map[2*i+1],p->before,j->size) ||
           !block_read(v->device,(uint64_t)j->size*j->map[2*i+2],p->after,j->size) ||
           !block_read(v->device,pos,j->header,j->size)) return false;
        for(unsigned k=0;k<j->size;k++) {
            /* A torn home sector may contain either version of each byte. */
            if(j->header[k]!=p->before[k] && j->header[k]!=p->after[k]) return false;
            if(info && (k<488 || k>=496) && p->before[k]!=p->after[k]) return false;
        }
    }
    return journal_digest(j,buf)==j->digest;
}

/* Only the allocation tables, validated directory walk and FSInfo readers
 * use this overlay. Never replay an unvisited sector (especially file data). */
static bool metadata_read(struct volume *v,uint64_t pos,uint8_t *buf,unsigned n) {
    if(!block_read(v->device,pos,buf,n)) return false;
    if(!v->pending) return true;
    struct fat_journal *j=v->journal;
    for(unsigned i=0;i<j->count;i++) {
        struct journal_page *p=j->pages+i;
        uint64_t start=(uint64_t)j->size*p->sector;
        if(start<pos || start>=pos+n) continue;
        unsigned len=pos+n-start<j->size?pos+n-start:j->size;
        if(!identical(p->before+len,p->after+len,j->size-len)) return false;
        for(unsigned k=0;k<len;k++) buf[start-pos+k]=p->after[k];
        p->observed=true;
    }
    return true;
}

static bool journal_stage(struct volume *v,uint64_t pos,const uint8_t *data,uint64_t n) {
    struct fat_journal *j=v->journal;
    unsigned at=pos%j->size;
    if(!n || n>j->size-at || pos/j->size>UINT32_MAX) return false;
    unsigned i=0;
    while(i<j->count && j->pages[i].sector!=pos/j->size) i++;
    if(i==JOURNAL_LIMIT) return false;
    struct journal_page *p=j->pages+i;
    if(i==j->count) {
        if(!block_read(v->device,pos-at,p->before,j->size)) return false;
        for(unsigned k=0;k<j->size;k++) p->after[k]=p->before[k];
        p->sector=pos/j->size;
        j->count++;
    }
    for(unsigned k=0;k<n;k++) p->after[at+k]=data[k];
    return true;
}

static bool journal_write(struct volume *v,uint64_t pos,const uint8_t *data) {
    return v->writable && transport(v) && block_write(v->device,pos,data,v->g.sector) && transport(v);
}
static bool journal_flush(struct volume *v) {
    struct block_device *parent=block_parent(v->device);
    return v->writable && transport(v) && parent->flush(parent) && transport(v);
}
static bool journal_apply(struct volume *v) {
    struct fat_journal *j=v->journal;
    for(unsigned i=0;i<j->count;i++) {
        struct journal_page *p=j->pages+i;
        if(!journal_write(v,(uint64_t)j->size*p->sector,p->after)) return false;
    }
    journal_zero(j->header,j->size);
    if(!journal_flush(v) || !journal_write(v,(uint64_t)j->size*j->locator,j->header) || !journal_flush(v)) return false;
    j->count=0;
    if(v->seen) for(unsigned i=0;i<(v->g.clusters+7)/8;i++) v->seen[i]=0;
    v->pending=false;
    return true;
}
static bool journal_recover(struct volume *v) {
    if(!v->pending) return true;
    for(unsigned i=0;i<v->journal->count;i++)
        if(!v->journal->pages[i].observed) return false;
    if(!v->g.journaled && !scratch_valid(v)) return false;
    return !v->writable || journal_apply(v);
}

static bool journal_commit(struct volume *v) {
    struct fat_journal *j=v->journal;
    if(!j) return true;
    if(!j->count) return false;
    uint8_t *index=j->index,*header=j->header;
    journal_zero(index,j->size);
    journal_zero(header,j->size);
    if(!v->g.journaled) {
        if(!scratch_plan(v,header)) return false;
        /* A free locator may contain deleted data. Zero it before the
         * first barrier so either half of a torn commit is unambiguous. */
        if(!journal_write(v,(uint64_t)j->size*j->locator,index)) return false;
    }
    for(unsigned i=0;i<j->count;i++) {
        struct journal_page *p=j->pages+i;
        put32(index+i*4,p->sector);
        if(!journal_write(v,(uint64_t)j->size*j->map[2*i+1],p->before) ||
           !journal_write(v,(uint64_t)j->size*j->map[2*i+2],p->after)) return false;
    }
    /* This barrier also orders newly allocated file and directory data. */
    if(!journal_write(v,(uint64_t)j->size*j->map[0],index) || !journal_flush(v)) return false;
    for(unsigned i=0;i<8;i++) header[i]="SRVRC001"[i];
    put32(header+8,j->identity);
    put32(header+12,j->count);
    put32(header+16,journal_digest(j,index));
    if(v->g.journaled) put32(header+20,journal_crc(0,header,20));
    else {
        header[7]='2';
        put32(header+252,journal_crc(0,header,252));
    }
    for(unsigned i=0;i<256;i++) header[j->size/2+i]=header[i];
    return journal_write(v,(uint64_t)j->size*j->locator,header) && journal_flush(v) && journal_apply(v);
}
