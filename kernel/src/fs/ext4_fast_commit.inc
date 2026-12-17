/* Apply only complete, checksummed metadata deltas to the in-memory
 * journal view. The normal tree and ownership walk still gates checkpoint. */
static bool fc_inode(struct volume *v,const uint8_t *data,unsigned len) {
    if(len<132 || len-4>v->isize) return false;
    unsigned ino=le32(data);
    if(ino<11 || ino>v->inodes || ino==v->orphan) return false;
    struct inode f={.number=ino};
    uint8_t *raw=v->log->entries;
    if(!ext4_raw(v,ino,raw,&f.seed)) return false;
    unsigned type=le16(raw)&0170000;
    if((type!=VFS_MODE_IFREG && type!=VFS_MODE_IFLNK) ||
       !le16(raw+26) || (le32(raw+32)&0x30)) return false;
    /* A linked inode on the validated classic chain uses i_dtime as
     * its next pointer. Keep it intact until cleanup clears the chain. */
    if(le32(raw+20)) {
        unsigned i=0;
        while(i<v->orphan_count && v->orphans[i]->number!=ino) i++;
        if(i==v->orphan_count || !v->orphans[i]->truncating) return false;
    }
    unsigned extra=v->isize>128?le16(raw+128):0;
    data+=4;len-=4;
    if(len!=128+extra || (le16(data)&0170000)!=type) return false;
    for(unsigned i=0;i<len;i++) {
        /* Mode, owner, timestamps and inode version. Never change size,
         * allocation, links, generation, flags or extent topology. */
        if(i<4 || (i>=8 && i<20) || (i>=24 && i<26) || (i>=36 && i<40) ||
           (i>=120 && i<124) || (i>=132 && i<156)) raw[i]=data[i];
        else if(i>=20 && i<24 && !le32(data+20)) continue;
        else if(v->metadata_csum && (i==124 || i==125 || i==130 || i==131)) continue;
        else if(raw[i]!=data[i]) return false;
    }
    return save_inode(v,&f,raw);
}

#include "ext4_fc_ops.inc"

static bool fc_scan(struct volume *v,uint8_t *buf,struct fc_plan *plan) {
    unsigned first=v->ring_end+1,crc=0,records=0;
    bool complete=false;
    for(unsigned b=first;b<v->journal->count;b++) {
        if(b-first>=JBD_SCAN_LIMIT || !jbd_read(v,b,buf)) return false;
        if(!le16(buf)) {
            for(unsigned k=0;k<v->unit;k++) if(buf[k]) return false;
            if(b==first) return !v->fc_only;
            break;
        }
        if(b==first) {
            if(le16(buf)!=FC_HEAD || le16(buf+2)!=8 || le32(buf+4)) return false;
            unsigned tid=le32(buf+8);
            /* A newer full transaction supersedes a previous fast log. */
            if(tid!=v->sequence) return !v->fc_only && v->sequence-tid<0x80000000u;
            if(v->log->staging || v->journal_data) return false;
        }
        complete=false;
        for(unsigned off=0;off<v->unit;) {
            if(v->unit-off<4 || ++records>JBD_SCAN_LIMIT) return false;
            unsigned tag=le16(buf+off),len=le16(buf+off+2);
            const uint8_t *data=buf+off+4;
            if(len>v->unit-off-4) return false;
            unsigned end=off+4+len;
            if(tag==FC_TAIL) {
                if(len<8 || end!=v->unit || le32(data)!=v->sequence ||
                   le32(data+4)!=jbd_crc32c(crc,buf+off,8)) return false;
                crc=0;complete=true;
            } else {
                if(tag==FC_HEAD) {
                    if(off || b!=first) return false;
                } else if(tag==FC_PAD) {
                    if(end!=v->unit) return false;
                } else if(!fc_collect(v,plan,tag,data,len)) return false;
                crc=jbd_crc32c(crc,buf+off,4+len);
            }
            off=end;
        }
    }
    if(!complete) return false;
    v->sequence++;
    return true;
}

static bool ext4_fast_replay(struct volume *v,uint8_t *buf) {
    struct fc_plan plan={0};
    bool ok=fc_scan(v,buf,&plan);
    if(ok && (plan.structural || (plan.head && (v->orphan_head || v->orphan_present))))
        ok=fc_apply(v,&plan,buf);
    else if(ok) ok=fc_stage(v,&plan,buf);
    fc_release(&plan);
    return ok;
}
