/* Ext4 shares the namespace transaction with classic ext. Encode only
 * inline extent roots and linear directories on the write path. */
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
    return store(v,inode_pos(v,f->number),raw,v->isize);
}
static bool ext4_encode(struct inode *f,uint8_t *raw) {
    uint8_t *root=raw+40;
    zero(root,60);
    put32(raw+32,le32(raw+32)|EXT4_EXTENTS);
    put16(root,0xf30a);put16(root+4,4);
    unsigned entries=0;
    for(unsigned i=0;i<f->count;) {
        if(entries==4) return false;
        unsigned n=1;
        while(n<32768 && i+n<f->count && f->map[i+n]==f->map[i]+n) n++;
        uint8_t *e=root+12+12*entries++;
        put32(e,i);put16(e+4,n);put32(e+8,f->map[i]);
        i+=n;
    }
    put16(root+2,entries);
    return true;
}

/* Prefer long free runs. Plan before changing allocation bits, so
 * fragmentation beyond the inline extent budget is a clean refusal. */
struct ext4_run { unsigned start,count; };
static bool ext4_plan(struct volume *v,struct inode *f) {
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
    return n==f->count;
}
static void ext4_reserve(struct volume *v,struct inode *f) {
    for(unsigned i=0;i<f->count;i++) {
        unsigned index=f->map[i]-v->first,k=index%v->bpg;
        struct group *g=v->group+index/v->bpg;
        g->allocated[k/8]|=1u<<(k%8);
        g->changed=true;g->free--;v->free--;
    }
}
