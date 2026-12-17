/* Ext4 shares the namespace transaction with classic ext. Build new
 * extent nodes on fresh blocks before publishing the inode root. */
static bool ext4_save_group(struct volume *v,unsigned i) {
    struct group *g=v->group+i;
    unsigned stride=v->wide?64:32;
    uint64_t pos=(uint64_t)(v->first+1)*v->unit+i*stride;
    uint8_t d[64];
    if(!meta_read(v,pos,d,stride)) return false;
    put16(d+12,g->free);put16(d+14,g->unused);put16(d+16,g->dirs);
    if(v->metadata_csum) {
        put16(d+18,le16(d+18)&~(EXT4_BLOCK_UNINIT|EXT4_INODE_UNINIT));
        unsigned tail=le16(d+28);
        if(tail>v->ipg) return false;
        for(unsigned k=v->ipg;k>v->ipg-tail;k--)
            if(bit(g->inodes,k-1)) { tail=v->ipg-k;break; }
        put16(d+28,tail);
        unsigned blocks=jbd_crc32c(v->ext4_seed,g->allocated,v->bpg/8);
        unsigned inodes=jbd_crc32c(v->ext4_seed,g->inodes,v->ipg/8);
        put16(d+24,blocks);put16(d+26,inodes);
        if(v->wide) { put16(d+56,blocks>>16);put16(d+58,inodes>>16); }
        put16(d+30,0);
        put16(d+30,jbd_crc32c(ext4_number_crc(v->ext4_seed,i),d,stride));
    }
    return store(v,pos,d,stride);
}
static unsigned directory_space(struct volume *v) {
    return v->unit-(v->metadata_csum?12:0);
}
static void seal_directory(struct volume *v,struct inode *dir,uint8_t *buf) {
    if(!v->metadata_csum) return;
    unsigned n=directory_space(v);
    put32(buf+n,0);put32(buf+n+4,0xde00000c);
    put32(buf+n+8,jbd_crc32c(dir->seed,buf,n));
}
static bool save_inode(struct volume *v,struct inode *f,uint8_t *raw) {
    if(v->metadata_csum) {
        bool high=v->isize>128 && le16(raw+128)>=4;
        put16(raw+124,0);
        if(high) put16(raw+130,0);
        unsigned sum=jbd_crc32c(f->seed,raw,v->isize);
        put16(raw+124,sum);
        if(high) put16(raw+130,sum>>16);
    }
    if(!store(v,inode_pos(v,f->number),raw,v->isize)) return false;
    inode_metadata(f,raw);
    f->metadata_dirty=true;
    return true;
}
static bool fresh_block(struct volume *,struct inode *,unsigned,const uint8_t *);
static unsigned ext4_span(const struct inode *f,unsigned i) {
    unsigned n=1;
    unsigned limit=(f->map[i]&EXT4_UNWRITTEN)?32767:32768;
    while(n<limit && i+n<f->count && f->map[i+n]==f->map[i]+n) n++;
    return n;
}
/* Fill each level in logical order. The recursion is bounded by the
 * calculated tree depth, independent of any on-disk index fields. */
struct extent_cursor { unsigned logical,node; };
static bool ext4_emit(struct volume *v,struct inode *f,struct extent_cursor *c,
                      uint8_t *p,unsigned depth,bool root) {
    unsigned max=root?4:(v->unit-12)/12,n=0;
    zero(p,root?60:v->unit);
    put16(p,0xf30a);put16(p+4,max);put16(p+6,depth);
    for(;;) {
        while(c->logical<f->count && !f->map[c->logical]) c->logical++;
        if(c->logical==f->count || n==max) break;
        uint8_t *e=p+12+12*n++;
        put32(e,c->logical);
        if(!depth) {
            unsigned span=ext4_span(f,c->logical);
            unsigned b=f->map[c->logical];
            put16(e+4,span+((b&EXT4_UNWRITTEN)?32768:0));put32(e+8,b&~EXT4_UNWRITTEN);
            c->logical+=span;
        } else {
            if(c->node>=f->indirect) return false;
            unsigned b=f->map[f->count+c->node++];
            put32(e+4,b);
            uint8_t *child=kmalloc(v->unit);
            if(!child) return false;
            bool ok=ext4_emit(v,f,c,child,depth-1,false) &&
                    (v->fc_promote?store_block(v,b,child):fresh_block(v,f,b,child));
            kfree(child);
            if(!ok) return false;
        }
    }
    put16(p+2,n);
    if(!root && v->metadata_csum) {
        unsigned tail=12+12*max;
        put32(p+tail,jbd_crc32c(f->seed,p,tail));
    }
    return true;
}
static unsigned ext4_layout(struct volume *v,struct inode *f,unsigned *nodes) {
    unsigned fan=(v->unit-12)/12,runs=0,depth=0;
    for(unsigned i=0;i<f->count;) {
        if(!f->map[i]) { i++;continue; }
        runs++;i+=ext4_span(f,i);
    }
    *nodes=0;
    while(runs>4) {
        runs=(runs+fan-1)/fan;
        *nodes+=runs;depth++;
    }
    return depth;
}
static bool ext4_encode(struct volume *v,struct inode *f,uint8_t *raw) {
    unsigned nodes,depth=ext4_layout(v,f,&nodes);
    struct extent_cursor c={0};
    put32(raw+32,le32(raw+32)|EXT4_EXTENTS);
    return nodes==f->indirect && ext4_emit(v,f,&c,raw+40,depth,true) &&
        c.logical==f->count && c.node==nodes;
}

/* Prefer four long runs for inline files. Fall back to a complete scan
 * when no four runs suffice. Check the tree budget before reservation. */
struct ext4_run { unsigned start,count; };
static bool ext4_plan(struct volume *v,struct inode *f,unsigned keep) {
    if(keep) {
        unsigned at=keep;
        for(unsigned i=0;i<v->groups && at<f->count;i++) {
            if(!v->group[i].free) continue;
            for(unsigned k=0;k<group_size(v,i) && at<f->count;k++)
                if(!bit(v->group[i].allocated,k)) f->map[at++]=v->first+i*v->bpg+k;
        }
        if(at!=f->count) return false;
        ext4_layout(v,f,&f->indirect);
        return true;
    }
    if(!f->count) return true;
    struct ext4_run runs[4]={0};
    unsigned n=0;
    for(unsigned i=0;i<v->groups;i++) {
        struct group *g=v->group+i;
        for(unsigned k=0;k<group_size(v,i);k++) {
            unsigned b=v->first+i*v->bpg+k;
            if(bit(g->allocated,k)) { n=0;continue; }
            n++;
            if(n<f->count && n<32768 && b+1<v->blocks) {
                unsigned next=b+1-v->first;
                if(!bit(v->group[next/v->bpg].allocated,next%v->bpg)) continue;
            }
            struct ext4_run run={b+1-n,n};
            for(unsigned j=0;j<4;j++) if(run.count>runs[j].count) {
                struct ext4_run tmp=runs[j];runs[j]=run;run=tmp;
            }
            n=0;
            if(runs[0].count>=f->count) goto ready;
        }
    }
ready:
    n=0;
    for(unsigned i=0;i<4;i++)
        for(unsigned k=0;k<runs[i].count && n<f->count;k++) f->map[n++]=runs[i].start+k;
    if(n==f->count) return true;
    n=0;
    for(unsigned i=0;i<v->groups && n<f->count;i++)
        for(unsigned k=0;k<group_size(v,i) && n<f->count;k++)
            if(!bit(v->group[i].allocated,k)) f->map[n++]=v->first+i*v->bpg+k;
    if(n!=f->count) return false;
    ext4_layout(v,f,&f->indirect);
    return n+f->indirect<=v->free;
}
static void ext4_reserve(struct volume *v,struct inode *f,unsigned keep) {
    for(unsigned i=keep;i<f->count;i++) {
        unsigned index=f->map[i]-v->first,k=index%v->bpg;
        struct group *g=v->group+index/v->bpg;
        g->allocated[k/8]|=1u<<(k%8);
        g->changed=true;g->free--;v->free--;
    }
}
