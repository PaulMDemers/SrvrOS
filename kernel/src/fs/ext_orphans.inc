/* Only fully mapped, unlinked regular files can be reclaimed. Directory
 * traversal has already claimed all visible data and structural blocks.
 * Ownership and journal validation finish before the first device write. */
static void release_orphans(struct volume *v) {
    for(unsigned i=0;i<v->orphan_count;i++) kfree(v->orphans[i]);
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

/* Checkpoint any incoming journal first. A single new transaction releases
 * all victims and clears both tracking mechanisms. An interrupted cleanup
 * therefore replays the committed state or discovers the original set. */
static bool cleanup_orphans(struct volume *v) {
    if(!v->orphan_head && !v->orphan_present) { release_orphans(v);return true; }
    uint8_t *buf=kmalloc(v->unit);
    if(!buf) return false;
    bool ok=v->writable && uses_jbd(v) && journal_begin(v);
    for(unsigned i=0;ok && i<v->orphan_count;i++) {
        struct inode *f=v->orphans[i];
        ok=meta_read(v,inode_pos(v,f->number),buf,v->isize) && unlink_inode(v,f,buf);
        if(ok) v->mapped-=f->count;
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
    kfree(buf);
    if(!ok || !journal_commit(v) || (v->outstanding && !jbd_checkpoint(v))) return false;
    v->orphan_head=0;v->orphan_present=false;
    release_orphans(v);
    return true;
}
