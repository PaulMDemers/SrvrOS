/* Load tracked files once, then let the directory walk adopt linked
 * inodes. No checkpoint until ownership and all link counts agree. */
static void release_orphans(struct volume *v) {
    while(v->trim) {
        struct trim_page *p=v->trim;
        v->trim=p->next;kfree(p);
    }
    for(unsigned i=0;i<v->orphan_count;i++)
        if(!v->orphans[i]->refs) kfree(v->orphans[i]);
    kfree(v->orphans);v->orphans=NULL;v->orphan_count=0;
    kfree(v->orphan_file);v->orphan_file=NULL;
}
static bool collect_one(struct volume *v,unsigned ino,unsigned *next) {
    if(!v->writable || !uses_jbd(v) || ino<11 || ino>v->inodes || ino==v->orphan ||
       v->orphan_count>=NODE_LIMIT) return false;
    if(!v->orphans && !(v->orphans=kcalloc(NODE_LIMIT,sizeof(*v->orphans)))) return false;
    /* Check inode identity explicitly, including empty files without data. */
    for(unsigned i=0;i<v->orphan_count;i++) if(v->orphans[i]->number==ino) return false;
    struct inode *f=load_inode(v,ino,false,next);
    if(!f) return false;
    f->refs=0;
    v->orphans[v->orphan_count++]=f;
    return true;
}

static unsigned orphan_crc(struct volume *v,unsigned block,uint8_t *buf) {
    unsigned crc=ext4_number_crc(ext4_number_crc(v->orphan_file->seed,block),0);
    return jbd_crc32c(crc,buf,v->unit-8);
}
static bool collect_orphans(struct volume *v,uint8_t *buf) {
    unsigned ino=v->orphan_head;
    while(ino) if(!collect_one(v,ino,&ino)) return false;
    struct inode *f=v->orphan_file;
    if(!f) return !v->orphan_present;
    unsigned tail=v->unit-8;
    for(unsigned i=0;i<f->count;i++) {
        if(!read_block(v,f->map[i],buf) || le32(buf+tail)!=0x0b10ca04 ||
           (v->metadata_csum && orphan_crc(v,f->map[i],buf)!=le32(buf+tail+4))) return false;
        for(unsigned k=0;k<tail;k+=4) {
            unsigned next,number=le32(buf+k);
            if(number && (!v->orphan_present || !collect_one(v,number,&next) || next)) return false;
        }
    }
    return true;
}

static bool release_tail(struct volume *v,struct inode *f) {
    return free_blocks(v,f->map+f->count+f->aux_limit-f->dropped,f->dropped);
}

static bool clear_slack(struct volume *v,struct inode *f,uint8_t *buf) {
    unsigned end=f->size%v->unit;
    if(!end) return true;
    unsigned b=f->map[f->count-1];
    if(!b || (v->ext4 && (b&EXT4_UNWRITTEN))) return true;
    if(!read_block(v,b,buf)) return false;
    zero(buf+end,v->unit-end);
    return store_block(v,b,buf);
}

static bool finish_truncate(struct volume *v,struct inode *f,uint8_t *raw) {
    if(v->ext4) {
        if(le16(raw+42)>4) return false;
        trim_extents(raw+40,f->count);
    } else for(unsigned i=0;i<14;i++) {
        unsigned start=i<13?i:12+v->unit/4;
        if(start>=f->count) put32(raw+40+4*i,0);
    }
    put32(raw+20,0);
    put32(raw+28,le32(raw+28)-f->dropped*(v->unit/512));
    if(!save_inode(v,f,raw) || !release_tail(v,f) || !save_groups(v)) return false;
    f->truncating=false;
    return clear_slack(v,f,raw);
}

/* Only edit the caller's overlay. During fast replay the caller already
 * owns a transaction containing the committed prefix and namespace edits. */
static bool stage_orphans(struct volume *v,uint8_t *buf) {
    bool ok=true;
    for(unsigned i=0;ok && i<v->orphan_count;i++) {
        struct inode *f=v->orphans[i];
        if(v->fc_capture && f->links && !f->truncating) continue;
        ok=meta_read(v,inode_pos(v,f->number),buf,v->isize);
        if(ok && !f->links && f->truncating) ok=release_tail(v,f);
        if(ok) ok=f->links?finish_truncate(v,f,buf):unlink_inode(v,f,buf);
        if(ok && !f->links) v->mapped-=f->count;
    }
    for(struct trim_page *p=v->trim;ok && p;p=p->next) {
        /* A new tree or final unlink can retire this boundary node. */
        if(v->fc_capture && available(v,p->home)) continue;
        ok=store_block(v,p->home,p->bytes);
    }
    if(ok && v->orphan_head) {
        put32(buf,0);
        ok=store(v,1024+232,buf,4);
    }
    if(ok && v->orphan_present) {
        struct inode *f=v->orphan_file;
        for(unsigned i=0;ok && i<f->count;i++) {
            unsigned block=f->map[i],tail=v->unit-8;
            if(!read_block(v,block,buf)) { ok=false;break; }
            unsigned k=0;
            while(k<tail && !le32(buf+k)) k+=4;
            if(k==tail) continue;
            zero(buf,tail);
            if(v->metadata_csum) put32(buf+tail+4,orphan_crc(v,block,buf));
            ok=store_block(v,block,buf);
        }
        if(ok) ok=meta_read(v,1024+102,buf,1);
        if(ok) {
            buf[0]&=~1u;
            ok=store(v,1024+102,buf,1);
        }
    }
    return ok;
}

/* Outside fast replay the incoming journal is already checkpointed.
 * Start a separate transaction for the entire cleanup. */
static bool cleanup_orphans(struct volume *v) {
    if(!v->orphan_head && !v->orphan_present) { release_orphans(v);return true; }
    uint8_t *buf=kmalloc(v->unit);
    if(!buf) return false;
    bool ok=v->writable && uses_jbd(v) && journal_begin(v) && stage_orphans(v,buf);
    kfree(buf);
    if(!ok || !journal_commit(v) || (v->outstanding && !jbd_checkpoint(v))) return false;
    v->orphan_head=0;v->orphan_present=false;
    release_orphans(v);
    return true;
}
