/* Classic big-endian JBD v2, 32-bit tags and optional revoke
 * records. Never reuse journal space until checkpoint is durable. */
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
    if(!jbd_tail(v,0) || !recovery_flag(v,false)) return false;
    v->pending=false;v->outstanding=0;j->count=0;
    return true;
}
/* Retiring a logged directory block cancels its older images before the
 * allocator can reuse it for unjournaled data. Keep buffer ownership when
 * removing the page from the cumulative in-memory view. */
static bool jbd_revoke(struct volume *v,unsigned b) {
    struct ext_log *j=v->log;
    struct log_page *p=log_lookup(v,b);
    if(!p) return true;
    if(!v->revokes || j->revoked_count>=LOG_MAX || p==j->pages) return false;
    j->revoked[j->revoked_count++]=b;
    struct log_page tmp=*p;
    *p=j->pages[--j->count];
    j->pages[j->count]=tmp;
    return true;
}
static bool jbd_commit(struct volume *v) {
    struct ext_log *j=v->log;
    uint8_t *desc=j->entries,*buf=j->scratch;
    unsigned start=v->outstanding?v->cursor:1,pos=start+1,off=12,last=0;
    /* Eight maximal transactions fit even in a 1024-block journal. */
    if(start+j->count+3>=v->journal->count || !j->pages[0].dirty) return false;
    jbd_header(v,desc,1);
    for(unsigned i=0;i<j->count;i++) {
        struct log_page *p=j->pages+i;
        if(!p->dirty) continue;
        unsigned flags=i?JBD_SAME_UUID:0;
        if(!i) p->new[1024%v->unit+96]|=EXT_RECOVER;
        if(be32(p->new)==JBD_MAGIC) {
            flags|=JBD_ESCAPE;
            big32(p->new,0);
        }
        last=off+7;
        big32(desc+off,p->home);big32(desc+off+4,flags);off+=8;
        if(!i) for(unsigned k=0;k<16;k++) desc[off++]=v->uuid[k];
        if(!jbd_write(v,pos++,p->new)) return false;
        if(flags&JBD_ESCAPE) big32(p->new,JBD_MAGIC);
        p->dirty=false;
    }
    desc[last]|=JBD_LAST;
    if(j->revoked_count) {
        jbd_header(v,buf,5);
        big32(buf+12,16+4*j->revoked_count);
        for(unsigned k=0;k<j->revoked_count;k++) big32(buf+16+4*k,j->revoked[k]);
        if(!jbd_write(v,pos++,buf)) return false;
        j->revoked_count=0;
    }
    /* During append keep the previous zero end header until the tags, data,
     * revokes, empty commit and next end marker are durable. Publish only
     * the first sector's header, then commit behind a separate barrier. */
    zero(buf,v->unit);
    if(v->outstanding) zero(desc,12);
    if(!jbd_write(v,start,desc) || !jbd_write(v,pos,buf) ||
       !jbd_write(v,pos+1,buf) || !barrier(v)) return false;
    if(v->outstanding) {
        big32(desc,JBD_MAGIC);big32(desc+4,1);big32(desc+8,v->sequence);
        if(!jbd_write(v,start,desc) || !barrier(v)) return false;
    } else if(!recovery_flag(v,true) || !jbd_tail(v,1)) return false;
    jbd_header(v,buf,2);
    if(!jbd_write(v,pos,buf) || !barrier(v)) return false;
    v->cursor=pos+1;v->outstanding++;v->sequence++;
    if(v->revokes && v->outstanding<8 && j->count<LOG_MAX/2) return true;
    return jbd_checkpoint(v);
}

/* Keep positions, not data, until the committed prefix is known. Staged
 * changes never affect earlier transactions until their own commit. */
#define JBD_TARGETS 4096u
#define JBD_SCAN_LIMIT 16384u
struct jbd_target {
    unsigned home,image,staged;
    bool escape,staged_escape,revoke;
};
struct jbd_scan_state {
    unsigned count,pos,left,records;
    struct jbd_target targets[JBD_TARGETS];
};
static struct jbd_target *jbd_target(struct volume *v,struct jbd_scan_state *s,unsigned home) {
    /* Revoke lists can pack thousands of repeated references into a few
     * blocks. Bound lookup work independently of the ring length. */
    if(home<v->first || home>=v->blocks || ++s->records>JBD_SCAN_LIMIT) return NULL;
    for(unsigned i=0;i<s->count;i++) if(s->targets[i].home==home) return s->targets+i;
    if(s->count==JBD_TARGETS) return NULL;
    struct jbd_target *t=s->targets+s->count++;
    t->home=home;
    return t;
}
static bool jbd_tags(struct volume *v,struct jbd_scan_state *s,const uint8_t *desc) {
    unsigned off=12;
    for(;;) {
        if(!s->left || off+8>v->unit) return false;
        struct jbd_target *t=jbd_target(v,s,be32(desc+off));
        unsigned flags=be32(desc+off+4);
        if(!t || t->staged || (flags&~(JBD_ESCAPE|JBD_SAME_UUID|JBD_LAST)) ||
           (off==12 && (flags&JBD_SAME_UUID))) return false;
        off+=8;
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
        }
        t->staged=s->pos;t->staged_escape=flags&JBD_ESCAPE;
        s->pos=advance(v,s->pos);s->left--;
        if(flags&JBD_LAST) return true;
    }
}
static bool jbd_revokes(struct volume *v,struct jbd_scan_state *s,const uint8_t *buf) {
    unsigned end=be32(buf+12);
    if(!v->revokes || end<16 || end>v->unit || end%4) return false;
    for(unsigned k=16;k<end;k+=4) {
        struct jbd_target *t=jbd_target(v,s,be32(buf+k));
        if(!t) return false;
        t->revoke=true;
    }
    return true;
}
static bool jbd_prefix(struct volume *v,struct jbd_scan_state *s) {
    uint8_t *buf=v->log->scratch;
    unsigned seq=v->sequence;
    bool active=false,committed=false;
    while(s->left) {
        if(!jbd_read(v,s->pos,buf)) return false;
        s->pos=advance(v,s->pos);s->left--;
        if(be32(buf)!=JBD_MAGIC) {
            /* Between commits the descriptor may be primed behind a zero
             * header. Inside a transaction only a zero commit slot is safe. */
            if(!committed && !active) return false;
            for(unsigned i=0;i<(active?v->unit:12);i++) if(buf[i]) return false;
            v->sequence=seq;
            return true;
        }
        unsigned id=be32(buf+8);
        if(id!=seq) {
            /* A previously used ring may have an older transaction at end. */
            if(!active && committed && (v->sequence-id)<0x80000000u && id!=v->sequence) {
                v->sequence=seq;
                return true;
            }
            return false;
        }
        switch(be32(buf+4)) {
        case 1:
            if(!jbd_tags(v,s,buf)) return false;
            active=true;
            break;
        case 5:
            if(!jbd_revokes(v,s,buf)) return false;
            active=true;
            break;
        case 2:
            if(!active) return false;
            for(unsigned i=0;i<s->count;i++) {
                struct jbd_target *t=s->targets+i;
                if(t->revoke) t->image=0;
                else if(t->staged) { t->image=t->staged;t->escape=t->staged_escape; }
                t->staged=0;t->revoke=false;
            }
            active=false;committed=true;seq++;
            break;
        default: return false;
        }
    }
    return false; /* Never circle back to the tail or accept a truncated scan. */
}
static bool jbd_scan(struct volume *v,unsigned start) {
    if(!start) return true;
    struct ext_log *j=v->log;
    struct jbd_scan_state *s=kcalloc(1,sizeof(*s));
    if(!s) return false;
    s->pos=start;s->left=v->journal->count-1;
    if(s->left>JBD_SCAN_LIMIT) s->left=JBD_SCAN_LIMIT;
    bool ok=jbd_prefix(v,s);
    for(unsigned i=0;ok && i<s->count;i++) {
        struct jbd_target *t=s->targets+i;
        if(!t->image) continue;
        if(j->count==LOG_MAX) { ok=false;break; }
        struct log_page *p=j->pages+j->count++;
        p->home=t->home;
        ok=jbd_read(v,t->image,p->new);
        if(ok && t->escape) {
            if(be32(p->new)) ok=false;
            else big32(p->new,JBD_MAGIC);
        }
    }
    kfree(s);
    if(!ok) return false;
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
