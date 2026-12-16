/* Classic big-endian JBD v2, 32-bit tags, one outstanding metadata
 * transaction. Never reuse journal space until checkpoint is durable. */
#define JBD_MAGIC 0xc03b3998u
#define JBD_ESCAPE 1u
#define JBD_SAME_UUID 2u
#define JBD_LAST 8u
#define EXT_RECOVER 4u

static uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0]<<24) | ((uint32_t)p[1]<<16) | ((uint32_t)p[2]<<8) | p[3];
}
static void big32(uint8_t *p,uint32_t n) {
    p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n;
}
static unsigned advance(struct volume *v,unsigned pos) {
    return pos+1==v->journal->count?1:pos+1;
}
static bool jbd_read(struct volume *v,unsigned pos,uint8_t *out) {
    return pos<v->journal->count &&
        block_read(v->device,(uint64_t)v->journal->map[pos]*v->unit,out,v->unit);
}
static bool jbd_write(struct volume *v,unsigned pos,const uint8_t *data) {
    return pos<v->journal->count && payload(v,v->journal->map[pos],data);
}
static void jbd_header(struct volume *v,uint8_t *p,unsigned type) {
    zero(p,v->unit);
    big32(p,JBD_MAGIC);big32(p+4,type);big32(p+8,v->sequence);
}
static bool jbd_tail(struct volume *v,unsigned start) {
    uint8_t *p=v->log->scratch;
    if(!jbd_read(v,0,p)) return false;
    big32(p+24,v->sequence);big32(p+28,start);
    return jbd_write(v,0,p) && barrier(v);
}
static bool recovery_flag(struct volume *v,bool set) {
    uint8_t flags=(v->types?2:0)|(set?EXT_RECOVER:0);
    return v->writable && transport(v) &&
        block_write(v->device,1024+96,&flags,1) && barrier(v);
}
static bool jbd_checkpoint(struct volume *v) {
    struct ext_log *j=v->log;
    for(unsigned i=0;i<j->count;i++) {
        struct log_page *p=j->pages+i;
        if(p->home==v->first) p->new[1024%v->unit+96]|=EXT_RECOVER;
        if(!payload(v,p->home,p->new)) return false;
    }
    if(!barrier(v)) return false;
    v->sequence++;
    if(!jbd_tail(v,0) || !recovery_flag(v,false)) return false;
    v->pending=false;j->count=0;
    return true;
}
static bool jbd_commit(struct volume *v) {
    struct ext_log *j=v->log;
    uint8_t *desc=j->entries,*buf=j->scratch;
    jbd_header(v,desc,1);
    unsigned off=12;
    for(unsigned i=0;i<j->count;i++) {
        struct log_page *p=j->pages+i;
        unsigned flags=i?JBD_SAME_UUID:0;
        if(!i) p->new[1024%v->unit+96]|=EXT_RECOVER;
        if(be32(p->new)==JBD_MAGIC) {
            flags|=JBD_ESCAPE;
            big32(p->new,0);
        }
        if(i+1==j->count) flags|=JBD_LAST;
        big32(desc+off,p->home);big32(desc+off+4,flags);off+=8;
        if(!i) for(unsigned k=0;k<16;k++) desc[off++]=v->uuid[k];
        if(!jbd_write(v,i+2,p->new)) return false;
        if(flags&JBD_ESCAPE) big32(p->new,JBD_MAGIC);
    }
    /* While the log is inactive, invalidate stale commit and next descriptor
     * slots. Order fresh file data and the entire descriptor before activation. */
    zero(buf,v->unit);
    unsigned commit=j->count+2;
    if(!jbd_write(v,1,desc) || !jbd_write(v,commit,buf) || !jbd_write(v,commit+1,buf) ||
       !barrier(v) || !recovery_flag(v,true) || !jbd_tail(v,1)) return false;
    jbd_header(v,buf,2);
    return jbd_write(v,commit,buf) && barrier(v) && jbd_checkpoint(v);
}

/* The initial pass uses only structural locations and the journal map.
 * Replay is staged in memory, then geometry and ownership are checked again
 * against the resulting tree before the first write. */
static bool jbd_scan(struct volume *v,unsigned start) {
    struct ext_log *j=v->log;
    uint8_t *desc=j->entries,*buf=j->scratch;
    if(!start) return true;
    if(!jbd_read(v,start,desc) || be32(desc)!=JBD_MAGIC || be32(desc+4)!=1 ||
       be32(desc+8)!=v->sequence) return false;
    unsigned off=12,pos=start;
    for(;;) {
        if(j->count==LOG_MAX || off+8>v->unit) return false;
        unsigned home=be32(desc+off),flags=be32(desc+off+4);off+=8;
        if(home<v->first || home>=v->blocks || log_lookup(v,home) ||
           (flags&~(JBD_ESCAPE|JBD_SAME_UUID|JBD_LAST))) return false;
        if(!(flags&JBD_SAME_UUID)) {
            if(off+16>v->unit) return false;
            bool empty=true,match=true;
            for(unsigned k=0;k<16;k++) {
                if(desc[off+k]) empty=false;
                if(desc[off+k]!=v->uuid[k]) match=false;
            }
            /* debugfs emits a zero tag UUID for private internal journals. */
            if(!empty && !match) return false;
            off+=16;
        } else if(!j->count) return false;
        struct log_page *p=j->pages+j->count++;
        p->home=home;pos=advance(v,pos);
        if(!jbd_read(v,pos,p->new)) return false;
        if(flags&JBD_ESCAPE) {
            if(be32(p->new)) return false;
            big32(p->new,JBD_MAGIC);
        }
        if(flags&JBD_LAST) break;
    }
    pos=advance(v,pos);
    if(!jbd_read(v,pos,buf)) return false;
    if(be32(buf)!=JBD_MAGIC) {
        /* The writer primes this slot with zeroes before publishing s_start. */
        for(unsigned k=0;k<v->unit;k++) if(buf[k]) return false;
        j->count=0;
        return true;
    }
    if(be32(buf+4)!=2 || be32(buf+8)!=v->sequence ||
       !jbd_read(v,advance(v,pos),buf)) return false;
    if(be32(buf)==JBD_MAGIC && be32(buf+8)==v->sequence+1) return false;
    for(unsigned i=0;i<j->count;i++) {
        struct log_page *p=j->pages+i;
        if(!block_read(v->device,(uint64_t)p->home*v->unit,p->old,v->unit)) return false;
        for(unsigned k=0;k<v->unit;k++) {
            if(p->new[k]==p->old[k]) continue;
            if(p->home==v->first && !mutable_super(k-1024%v->unit)) return false;
            if(p->home>v->first && p->home-v->first<=(v->groups*32+v->unit-1)/v->unit &&
               (k%32<12 || k%32>=18)) return false;
        }
    }
    return true;
}
