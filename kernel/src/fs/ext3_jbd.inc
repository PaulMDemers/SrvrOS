/* Big-endian JBD v2, optional wide tags and revoke
 * records. Never reuse journal space until checkpoint is durable. */
#define JBD_MAGIC 0xc03b3998u
#define JBD_ESCAPE 1u
#define JBD_SAME_UUID 2u
#define JBD_LAST 8u
#define EXT_RECOVER 4u
#define JBD_STAGE_BLOCKS 60u

static uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0]<<24) | ((uint32_t)p[1]<<16) | ((uint32_t)p[2]<<8) | p[3];
}
static void big32(uint8_t *p,uint32_t n) {
    p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n;
}
/* v1 covers the ordered descriptor and escaped image stream with CRC32-BE.
 * v2/v3 use CRC32C with the journal UUID as seed for each control block
 * and UUID + big-endian transaction ID for each escaped image. */
static uint32_t jbd_crc32(uint32_t crc,const uint8_t *p,unsigned n) {
    while(n--) {
        crc^=(uint32_t)*p++<<24;
        for(unsigned k=0;k<8;k++) crc=(crc<<1)^((crc>>31)?0x04c11db7u:0);
    }
    return crc;
}
static uint32_t jbd_crc32c(uint32_t crc,const uint8_t *p,unsigned n) {
    while(n--) {
        crc^=*p++;
        for(unsigned k=0;k<8;k++) crc=(crc>>1)^((crc&1)?0x82f63b78u:0);
    }
    return crc;
}
static bool jbd_crc_field(uint8_t *p,unsigned n,unsigned off,uint32_t seed,bool set) {
    unsigned saved=be32(p+off);
    big32(p+off,0);
    unsigned actual=jbd_crc32c(seed,p,n);
    big32(p+off,set?actual:saved);
    return set || actual==saved;
}
static bool jbd_features(struct volume *v,uint8_t *p) {
    unsigned compat=be32(p+36),incompat=be32(p+40);
    unsigned modern=incompat&0x18;
    v->ring_end=v->journal->count;
    v->fc_active=(incompat&32)!=0;
    if(v->fast_commit) {
        /* Linux clears the journal flag on clean unmount. The filesystem
         * still reserves the fast-commit suffix for its next mount. */
        unsigned reserved=be32(p+84);
        if(!reserved) reserved=256;
        if(reserved<2 || reserved>v->ring_end-1024) return false;
        v->ring_end-=reserved;
        incompat&=~32u;
    }
    v->wide_tags=(incompat&2)!=0;
    if(v->wide_tags) incompat&=~2u;
    /* Async-capable journals still use the same on-disk commit record.
     * Require per-image and control CRCs. Keep our own ordered barriers. */
    if(modern) incompat&=~4u;
    if((compat&~1u) || (incompat&~0x19u) || modern==0x18 || (compat && modern)) return false;
    v->csum_version=modern==16?3:modern==8?2:compat;
    v->csum_seed=jbd_crc32c(~0u,v->uuid,16);
    if(!modern) return !p[80] && !be32(p+252);
    return p[80]==4 && jbd_crc_field(p,1024,252,~0u,false);
}
static unsigned jbd_tag_size(struct volume *v) {
    return v->csum_version==3?16:(v->csum_version==2?10u:8u)+(v->wide_tags?4u:0u);
}
static unsigned jbd_end(struct volume *v) {
    return v->unit-(v->csum_version>=2?4:0);
}
static unsigned jbd_image_crc(struct volume *v,const uint8_t *header,const uint8_t *image) {
    return jbd_crc32c(jbd_crc32c(v->csum_seed,header+8,4),image,v->unit);
}
static bool jbd_control_crc(struct volume *v,uint8_t *p,bool set) {
    if(v->csum_version<2) return true;
    unsigned off=be32(p+4)==2?16:v->unit-4;
    return jbd_crc_field(p,v->unit,off,v->csum_seed,set);
}
static unsigned advance(struct volume *v,unsigned pos) {
    return pos+1==v->ring_end?1:pos+1;
}
static bool jbd_read(struct volume *v,unsigned pos,uint8_t *out) {
    return pos<v->journal->count &&
        block_read(v->device,(uint64_t)v->journal->map[pos]*v->unit,out,v->unit);
}
static bool jbd_write(struct volume *v,unsigned pos,const uint8_t *data) {
    return pos<v->ring_end && payload(v,v->journal->map[pos],data);
}
static void jbd_header(struct volume *v,uint8_t *p,unsigned type) {
    zero(p,v->unit);
    big32(p,JBD_MAGIC);big32(p+4,type);big32(p+8,v->sequence);
}
static bool jbd_tail(struct volume *v,unsigned start) {
    uint8_t *p=v->log->scratch;
    if(!jbd_read(v,0,p)) return false;
    if(v->csum_version>=2 && !jbd_crc_field(p,1024,252,~0u,false)) return false;
    big32(p+24,v->sequence);big32(p+28,start);
    if(v->fast_commit) p[43]&=~32u; /* Only full commits are emitted. */
    if(v->csum_version>=2) jbd_crc_field(p,1024,252,~0u,true);
    return jbd_write(v,0,p) && barrier(v);
}
static void jbd_super(struct volume *v,uint8_t *s,bool set) {
    if(set) s[96]|=EXT_RECOVER;
    else s[96]&=~EXT_RECOVER;
    if(v->metadata_csum) put32(s+1020,jbd_crc32c(~0u,s,1020));
}
static bool recovery_flag(struct volume *v,bool set) {
    if(v->ext4) {
        uint8_t *s=v->log->scratch;
        if(!v->writable || !transport(v) || !block_read(v->device,1024,s,1024)) return false;
        jbd_super(v,s,set);
        return block_write(v->device,1024,s,1024) && barrier(v);
    }
    uint8_t flags=(v->types?2:0)|(set?EXT_RECOVER:0);
    return v->writable && transport(v) &&
        block_write(v->device,1024+96,&flags,1) && barrier(v);
}
static bool jbd_checkpoint(struct volume *v) {
    struct ext_log *j=v->log;
    for(unsigned i=0;i<j->count;i++) {
        struct log_page *p=j->pages+i;
        if(p->home==v->first) jbd_super(v,p->new+1024%v->unit,true);
        if(!payload(v,p->home,p->new)) return false;
    }
    if(!barrier(v)) return false;
    if(!jbd_tail(v,0) || !recovery_flag(v,false)) return false;
    v->pending=false;v->outstanding=0;j->count=0;reindex(j);
    trim_images(j,JBD_STAGE_BLOCKS);
    return true;
}
/* Retiring a logged block cancels its older images before the
 * allocator can reuse it for unjournaled data. Keep buffer ownership when
 * removing the page from the cumulative in-memory view. */
static bool jbd_revoke(struct volume *v,unsigned b) {
    struct ext_log *j=v->log;
    struct log_page *p=log_lookup(v,b);
    if(!p) return true;
    if(!v->revokes || j->revoked_count>=JBD_BATCH || p==j->pages) return false;
    j->revoked[j->revoked_count++]=b;
    struct log_page tmp=*p;
    *p=j->pages[--j->count];
    j->pages[j->count]=tmp;reindex(j);
    return true;
}
/* Even with 1 KiB blocks and v3 tags, leave room after LAST for a
 * staging marker in descriptor padding. Other JBD readers can checkpoint
 * these images normally. SrvrOS can discard them after proving every
 * destination is still free in the original filesystem. */
#define JBD_STAGE_MAGIC 0x53525652u
static bool jbd_commit(struct volume *v,bool staging) {
    struct ext_log *j=v->log;
    uint8_t *desc=j->entries,*buf=j->scratch;
    if(staging && (v->outstanding || j->revoked_count || !j->count ||
                   j->count>JBD_STAGE_BLOCKS)) return false;
    unsigned start=v->fc_promote?v->fc_start:v->outstanding?v->cursor:1,pos=start;
    unsigned tag=jbd_tag_size(v),end=jbd_end(v),sum=~0u;
    unsigned per=(end-12-16)/tag,dirty=0;
    for(unsigned i=0;i<j->count;i++) if(j->pages[i].dirty) dirty++;
    /* Reserve the entire transaction including the commit and zero end
     * marker before writing anything. An append cannot wrap over its tail. */
    unsigned needed=dirty+(dirty+per-1)/per+(j->revoked_count!=0)+2;
    if(!dirty || !j->pages[0].dirty || start+needed>v->ring_end) return false;
    if(v->fc_promote && (staging || v->outstanding || needed>v->fc_space)) return false;

    /* Retain the first descriptor for publication. Stream each subsequent
     * descriptor through scratch. The v1 sum follows descriptor/image order. */
    unsigned i=0;
    while(dirty) {
        unsigned header=pos++,first=i,off=12,last=0;
        uint8_t *current=header==start?desc:buf;
        jbd_header(v,current,1);
        while(dirty && off+tag<=end) {
            struct log_page *p=j->pages+i++;
            if(!p->dirty) continue;
            dirty--;
            unsigned flags=off==12?0:JBD_SAME_UUID;
            if(p->home==v->first) jbd_super(v,p->new+1024%v->unit,true);
            if(be32(p->new)==JBD_MAGIC) {
                flags|=JBD_ESCAPE;
                big32(p->new,0);
            }
            last=off+7;
            big32(current+off,p->home);
            big32(current+off+4,flags);
            if(v->csum_version>=2) {
                unsigned crc=jbd_image_crc(v,current,p->new);
                if(tag==16) big32(current+off+12,crc);
                else { current[off+4]=crc>>8;current[off+5]=crc; }
            }
            off+=tag;
            if(!(flags&JBD_SAME_UUID)) for(unsigned k=0;k<16;k++) current[off++]=v->uuid[k];
            if(!jbd_write(v,pos++,p->new)) return false;
            if(flags&JBD_ESCAPE) big32(p->new,JBD_MAGIC);
        }
        current[last]|=JBD_LAST;
        if(staging) {
            if(dirty || off>end-12) return false;
            big32(desc+end-12,JBD_STAGE_MAGIC);
            big32(desc+end-8,j->count);
            big32(desc+end-4,jbd_crc32c(v->csum_seed,desc,end-4));
        }
        jbd_control_crc(v,current,true);
        if(header!=start && !jbd_write(v,header,current)) return false;
        if(v->csum_version==1) sum=jbd_crc32(sum,current,v->unit);
        for(unsigned k=first;k<i;k++) {
            struct log_page *p=j->pages+k;
            if(!p->dirty) continue;
            p->dirty=false;
            if(v->csum_version!=1) continue;
            bool escape=be32(p->new)==JBD_MAGIC;
            if(escape) big32(p->new,0);
            sum=jbd_crc32(sum,p->new,v->unit);
            if(escape) big32(p->new,JBD_MAGIC);
        }
    }
    if(j->revoked_count) {
        jbd_header(v,buf,5);
        unsigned width=v->wide_tags?8:4;
        big32(buf+12,16+width*j->revoked_count);
        for(unsigned k=0;k<j->revoked_count;k++) big32(buf+12+width*(k+1),j->revoked[k]);
        jbd_control_crc(v,buf,true);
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
    } else if(!v->fc_promote && (!recovery_flag(v,true) || !jbd_tail(v,1))) return false;
    jbd_header(v,buf,2);
    if(v->csum_version==1) {
        buf[12]=1;buf[13]=4;big32(buf+16,sum);
    } else jbd_control_crc(v,buf,true);
    if(!jbd_write(v,pos,buf) || !barrier(v)) return false;
    /* Keep both original logs authoritative until every replacement image
     * and the commit are durable. Switch start, sequence and the FC flag
     * in the same journal superblock sector before writing home blocks. */
    if(v->fc_promote) {
        if(!jbd_tail(v,start)) return false;
        v->fc_promote=false;
    }
    v->cursor=pos+1;v->outstanding++;v->sequence++;
    if(!v->ext4 && !staging && v->revokes && v->outstanding<8 && j->count<JBD_BATCH) return true;
    return jbd_checkpoint(v);
}

/* Keep positions, not data, until the committed prefix is known. Staged
 * changes never affect earlier transactions until their own commit. */
#define JBD_SCAN_LIMIT 65536u
struct jbd_target {
    unsigned home,image,staged,crc,staged_crc,next,changed;
    bool escape,staged_escape,revoke;
};
struct jbd_scan_state {
    unsigned count,pos,left,records,sum,changed;
    unsigned buckets[JBD_TARGETS];
    struct jbd_target targets[JBD_TARGETS];
};
static struct jbd_target *jbd_target(struct volume *v,struct jbd_scan_state *s,unsigned home) {
    /* Revoke lists can pack thousands of repeated references into a few
     * blocks. Bound lookup work independently of the ring length. */
    if(home<v->first || home>=v->blocks || ++s->records>JBD_SCAN_LIMIT) return NULL;
    unsigned bucket=block_hash(home)%JBD_TARGETS;
    unsigned n=s->buckets[bucket];
    while(n && s->targets[n-1].home!=home) n=s->targets[n-1].next;
    if(!n) {
        if(s->count==JBD_TARGETS) return NULL;
        n=++s->count;
        s->targets[n-1].home=home;
        s->targets[n-1].next=s->buckets[bucket];
        s->buckets[bucket]=n;
    }
    /* A commit only needs to visit targets touched in this transaction. */
    struct jbd_target *t=s->targets+n-1;
    if(!t->staged && !t->revoke) {
        t->changed=s->changed;
        s->changed=n;
    }
    return t;
}
static bool jbd_tags(struct volume *v,struct jbd_scan_state *s,const uint8_t *desc) {
    unsigned off=12,tag=jbd_tag_size(v),end=jbd_end(v);
    if(v->csum_version==1) s->sum=jbd_crc32(s->sum,desc,v->unit);
    for(;;) {
        if(!s->left || off+tag>end) return false;
        struct jbd_target *t=jbd_target(v,s,be32(desc+off));
        unsigned flags=be32(desc+off+4);
        unsigned expected=0;
        if(v->csum_version==2) { expected=flags>>16;flags&=0xffff; }
        if((v->wide_tags || tag==16) && be32(desc+off+8)) return false;
        if(tag==16) {
            expected=be32(desc+off+12);
        }
        if(!t || t->staged || (flags&~(JBD_ESCAPE|JBD_SAME_UUID|JBD_LAST)) ||
           (off==12 && (flags&JBD_SAME_UUID))) return false;
        off+=tag;
        /* Validate even images that will be superseded or revoked. */
        if(v->csum_version) {
            uint8_t *image=v->log->entries;
            if(!jbd_read(v,s->pos,image)) return false;
            if(v->csum_version==1) s->sum=jbd_crc32(s->sum,image,v->unit);
            else {
                unsigned crc=jbd_image_crc(v,desc,image);
                if((v->csum_version==2?crc&0xffff:crc)!=expected) return false;
            }
            t->staged_crc=jbd_crc32c(~0u,image,v->unit);
        }
        if(!(flags&JBD_SAME_UUID)) {
            if(off+16>end) return false;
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
        if(flags&JBD_LAST) {
            if(off<=end-12 && be32(desc+end-12)==JBD_STAGE_MAGIC) {
                if(s->count>JBD_STAGE_BLOCKS || be32(desc+end-8)!=s->count ||
                   be32(desc+end-4)!=jbd_crc32c(v->csum_seed,desc,end-4)) return false;
                v->log->staging=true;
            }
            return true;
        }
    }
}
static bool jbd_revokes(struct volume *v,struct jbd_scan_state *s,const uint8_t *buf) {
    unsigned end=be32(buf+12);
    unsigned width=v->wide_tags?8:4;
    if(!v->revokes || end<16 || end>jbd_end(v) || end%width) return false;
    for(unsigned k=16;k<end;k+=width) {
        if(v->wide_tags && be32(buf+k)) return false;
        struct jbd_target *t=jbd_target(v,s,be32(buf+k+width-4));
        if(!t) return false;
        t->revoke=true;
    }
    return true;
}
static bool jbd_prefix(struct volume *v,struct jbd_scan_state *s) {
    uint8_t *buf=v->log->scratch;
    unsigned seq=v->sequence;
    bool active=false,committed=false;
    s->sum=~0u;
    while(s->left) {
        if(!jbd_read(v,s->pos,buf)) return false;
        s->pos=advance(v,s->pos);s->left--;
        if(be32(buf)!=JBD_MAGIC) {
            /* Between commits the descriptor may be primed behind a zero
             * header. Inside a transaction only a zero commit slot is safe. */
            if(!committed && !active) {
                if(!v->fc_active) return false;
                v->fc_only=true;
            }
            for(unsigned i=0;i<((active || v->fc_only)?v->unit:12);i++) if(buf[i]) return false;
            v->sequence=seq;
            return true;
        }
        if(!jbd_control_crc(v,buf,false)) return false;
        unsigned id=be32(buf+8);
        if(id!=seq) {
            /* A previously used ring may have an older transaction at end. */
            if(!active && committed && (v->sequence-id)<0x80000000u && id!=v->sequence) {
                v->sequence=seq;
                return true;
            }
            return false;
        }
        if(v->log->staging && be32(buf+4)!=2) return false;
        switch(be32(buf+4)) {
        case 1:
            if(!jbd_tags(v,s,buf) || (v->log->staging && (active || committed))) return false;
            active=true;
            break;
        case 5:
            if(!jbd_revokes(v,s,buf)) return false;
            active=true;
            break;
        case 2:
            if(!active || (!v->csum_version && (buf[12] || buf[13])) || (v->csum_version==1 &&
               (buf[12]!=1 || buf[13]!=4 || be32(buf+16)!=s->sum))) return false;
            s->sum=~0u;
            while(s->changed) {
                struct jbd_target *t=s->targets+s->changed-1;
                s->changed=t->changed;
                if(t->revoke) t->image=0;
                else if(t->staged) { t->image=t->staged;t->escape=t->staged_escape;t->crc=t->staged_crc; }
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
    s->pos=start;s->left=v->ring_end-1;
    if(s->left>JBD_SCAN_LIMIT) s->left=JBD_SCAN_LIMIT;
    bool ok=jbd_prefix(v,s);
    if(ok && v->fc_active) {
        /* s->pos follows the terminator. Never overwrite it or any part
         * of the scanned prefix, including when the ring wraps. */
        v->fc_start=s->pos;
        v->fc_space=(s->pos<=start?start:v->ring_end)-s->pos;
        if(s->pos>start && start-1>v->fc_space) {
            v->fc_start=1;v->fc_space=start-1;
        }
    }
    for(unsigned i=0;ok && i<s->count;i++) {
        struct jbd_target *t=s->targets+i;
        if(!t->image) continue;
        struct log_page *p=log_append(v,t->home);
        if(!p) { ok=false;break; }
        ok=jbd_read(v,t->image,p->new);
        if(ok && v->csum_version) ok=jbd_crc32c(~0u,p->new,v->unit)==t->crc;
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
            unsigned off=k-1024%v->unit;
            /* Revalidate the resulting orphan set in the overlay walk. */
            if(p->home==v->first && ((off>=232 && off<236) ||
               (v->ext4 && off==102 && (p->old[k]^p->new[k])==1))) continue;
            if(v->ext4) {
                if(p->home==v->first && !mutable_super(off) &&
                   !(v->metadata_csum && off>=1020 && off<1024)) return false;
                unsigned stride=v->wide?64:32,d=k%stride;
                if(p->home>v->first && p->home-v->first<=(v->groups*stride+v->unit-1)/v->unit &&
                   !((d>=12 && d<=18) || (d>=24 && d<32) || (d>=56 && d<60))) return false;
                continue;
            }
            if(p->home==v->first && !mutable_super(k-1024%v->unit)) return false;
            if(p->home>v->first && p->home-v->first<=(v->groups*32+v->unit-1)/v->unit &&
               (k%32<12 || k%32>=18)) return false;
        }
    }
    return true;
}
