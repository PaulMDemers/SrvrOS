/* Classic ext2 and ext3. Validate the reachable tree under a block claim,
 * then publish files backed by retained, checked block numbers. */
#include <srvros/block.h>
#include <srvros/console.h>
#include <srvros/fs_driver.h>
#include <srvros/ext4_inspect.h>
#include <srvros/heap.h>
#include <srvros/mount_snapshot.h>
#include <srvros/process.h>
#include <srvros/vfs.h>
#include <srvros/timer.h>
#include <srvros/vfs_namespace.h>
#ifdef SRVROS_EXFAT_HOST_TEST
#pragma weak vfs_namespace_set_links
#endif
#include "guard.h"

#define NODE_LIMIT 4096u
#define EXT2_NODE_LIMIT 16384u
#define DESKTOP_NODE_LIMIT 8192u
#define GROUP_LIMIT 1024u
#define MAP_LIMIT (1024u*1024u)
#define STREAM_LIMIT (512u*1024u*1024u)
#define READ_LIMIT (64u*1024u*1024u)
#define DIRECTORY_LIMIT (16u*1024u*1024u)

struct group {
    unsigned table,bm,im,free,unused,dirs,found;
    bool changed;
    bool uninit;
    uint8_t *allocated;
    uint8_t *blocks,*inodes;
};
struct inode {
    unsigned number,links,refs,size,count;
    bool directory,protected,journal_data,indexed;
    bool deferred,invalid,listed,account_only;
    char *link;
    unsigned indirect,seed,aux_limit;
    bool metadata_dirty,truncating;
    unsigned dropped;
    struct vfs_metadata metadata;
    uint32_t map[];
};
struct entry {
    struct entry *next;
    struct volume *volume;
    struct inode *inode;
    unsigned parent;
    bool owner;
    char path[];
};
struct volume {
    struct vfs_inode_space vfs_inodes;
    struct block_device *device;
    uint64_t claim;
    bool ready,active,types,writable,failed,ext3;
    bool ext4,wide,metadata_csum,has_journal,resize,dir_index,has_links;
    unsigned inspect_mode;
    bool large,audited;
    unsigned audited_inodes;
    struct ext4_audit *audit;
    bool selected,browsing,desktop,credential_mount;
    uint64_t selected_bytes;
    unsigned ext4_seed,orphan;
    unsigned orphan_head,orphan_count,trim_count,trim_slots;
    struct trim_page *trim;
    bool orphan_present;
    struct inode *orphan_file,**orphans;
    unsigned hash_seed[4];
    bool unsigned_hash;
    uint8_t uuid[16];
    bool recover,revokes,journal_data,wide_tags;
    unsigned csum_version,csum_seed;
    unsigned sequence,outstanding,cursor,ring_end;
    bool fast_commit,fc_active,fc_only,fc_promote,fc_capture;
    unsigned fc_start,fc_space;
    struct inode *journal;
    struct ext_log *log;
    bool pending,before;
    unsigned unused;
    unsigned unit,blocks,free,inodes,first,bpg,ipg,isize,groups;
    struct fc_dir *fc_dirs;
    unsigned nodes,files,mapped,dir_bytes;
    struct group *group;
    struct entry *head,*tail;
    char resolved_leaf[SRV_PATH_MAX];
    char path[sizeof(((struct fs_info *)0)->mountpoint)];
};
static bool uses_jbd(const struct volume *v) { return v->ext3 || v->ext4; }
static struct volume mounts[SRV_MOUNT_VOLUME_MAX];

/* Classic ext2 entries are allocated on demand. Keep the existing bounds
 * for journal recovery and ext4 inspection and desktop projections. */
static unsigned tree_node_limit(const struct volume *v) {
    if(v->large) return DESKTOP_NODE_LIMIT;
    return v->ext3 || v->ext4 ? NODE_LIMIT : EXT2_NODE_LIMIT;
}

static uint32_t le16(const uint8_t *p) { return p[0] | ((uint32_t)p[1]<<8); }
static uint32_t le32(const uint8_t *p) { return le16(p) | (le16(p+2)<<16); }
static unsigned length(const char *p) { unsigned n=0;while(p[n]) n++;return n; }
static void copy(char *d,const char *s) { while((*d++=*s++)) {} }
static bool under(const char *s,const char *root) {
    while(*root && *root==*s) { root++;s++; }
    return !*root && (!*s || *s=='/');
}
static bool same(const char *a,const char *b) {
    while(*a && *a==*b) { a++;b++; }
    return *a==*b;
}
static bool bit(const uint8_t *map,unsigned i) { return map[i/8]&(1u<<(i%8)); }
#include "ext2_journal.inc"
static bool take(uint8_t *map,unsigned i) {
    if(!bit(map,i)) return false;
    map[i/8]&=~(1u<<(i%8));
    return true;
}
static bool claim(struct volume *v,unsigned b) {
    if(!b || b<v->first || b>=v->blocks) return false;
    /* Bootstrap reads only the hidden journal. The complete overlay walk
     * must independently prove ownership before any checkpoint. */
    if(v->ext4 && v->recover && !v->pending) return true;
    unsigned i=b-v->first;
    /* After full accounting, lazy reloads see only the exclusively held
     * filesystem and the writer's current allocation map. */
    if(v->audited) return bit(v->group[i/v->bpg].allocated,i%v->bpg);
    return take(v->group[i/v->bpg].blocks,i%v->bpg);
}
static bool power(unsigned n,unsigned base) {
    while(n>1 && !(n%base)) n/=base;
    return n==1;
}
static bool read_block(struct volume *v,unsigned b,uint8_t *buf) {
    return b<v->blocks && meta_read(v,(uint64_t)b*v->unit,buf,v->unit);
}
static enum fs_probe_result geometry(struct block_device *d,struct volume *v,uint8_t *buf,bool ext3) {
    uint8_t s[256];
    if(block_device_size(d)<2048) return FS_NO_MATCH;
    if(!block_read(d,1024,s,sizeof s)) return FS_PROBE_ERROR;
    unsigned shift=le32(s+24),rev=le32(s+76);
    /* Allow ext_attr, resize_inode, dir_index, filetype, sparse_super
     * and large_file. Only ext3 accepts HAS_JOURNAL. Only explicit writable ext3 can recover. */
    if(le16(s+56)!=0xef53 || rev>1 || shift>2 || le32(s+28)!=shift ||
       (le32(s+92)&~0x38u)!=(ext3?4u:0u) || (le32(s+96)&~(ext3?6u:2u)) || (le32(s+100)&~3u)) return FS_NO_MATCH;
    /* A damaged HAS_JOURNAL bit must not route a journal to ext2. */
    if(!ext3 && rev && (le32(s+224) || le32(s+228))) return FS_NO_MATCH;
    if(ext3) {
        /* Revision 1, internal journal inode 8, no external UUID or device. */
        if(rev!=1 || le32(s+224)!=8 || le32(s+228)) return FS_NO_MATCH;
        for(unsigned i=0;i<16;i++) if(s[208+i]) return FS_NO_MATCH;
    }
    unsigned unit=1024u<<shift,first=le32(s+20),blocks=le32(s+4);
    unsigned bpg=le32(s+32),ipg=le32(s+40),isize=rev?le16(s+88):128;
    if(first!=(unit==1024) || blocks<=first || (uint64_t)blocks*unit>block_device_size(d) ||
       !bpg || bpg>unit*8 || le32(s+36)!=bpg || !ipg || ipg>unit*8 ||
       isize<128 || isize>unit || unit%isize || (ipg*isize)%unit ||
       (rev && le32(s+84)!=11)) return FS_NO_MATCH;
    unsigned groups=1+(blocks-first-1)/bpg;
    if(groups>GROUP_LIMIT || le32(s)!=groups*ipg || ipg<11) return FS_NO_MATCH;
    if(v) {
        v->unit=unit;v->first=first;v->blocks=blocks;
        v->bpg=bpg;v->ipg=ipg;v->isize=isize;v->groups=groups;v->inodes=le32(s);
        bool bootstrap=ext3 && (le32(s+96)&EXT_RECOVER) && !v->pending;
        if(bootstrap && !v->writable) return FS_NO_MATCH;
        if(ext3) {
            uint8_t opts[4];
            if(!block_read(d,1024+256,opts,sizeof opts)) return FS_PROBE_ERROR;
            v->journal_data=(le32(opts)&0x60)==0x20;
            v->recover=bootstrap;
            for(unsigned i=0;i<16;i++) v->uuid[i]=s[104+i];
        } else if(!v->before && !discover(v,s,buf)) return FS_PROBE_ERROR;
        if(v->pending && !meta_read(v,1024,s,sizeof s)) return FS_PROBE_ERROR;
        v->orphan_head=le32(s+232);
        if(le16(s+58)!=1 || (v->orphan_head && (!ext3 || !v->writable)) || (!bootstrap && le32(s+12)>blocks)) return FS_NO_MATCH;
        v->free=le32(s+12);
        v->types=le32(s+96)&2;v->dir_index=le32(s+92)&32;
        if(v->dir_index) {
            uint8_t flags[4];
            if(!meta_read(v,1024+352,flags,4)) return FS_PROBE_ERROR;
            v->unsigned_hash=(le32(flags)&2)!=0;
            for(unsigned k=0;k<4;k++) v->hash_seed[k]=le32(s+236+4*k);
        }
        v->unused=le32(s+16);
        if((v->writable || v->pending) && (le32(s+72)!=0 || le16(s+90) || bpg%8 || ipg%8 ||
           v->device->block_size<512 || unit%v->device->block_size)) return FS_NO_MATCH;
        v->group=kcalloc(groups,sizeof(*v->group));
        if(!v->group) return FS_PROBE_ERROR;
        unsigned backups=1+(groups*32+unit-1)/unit;
        if(le32(s+92)&16) backups+=le16(s+206);
        unsigned free=0;
        for(unsigned i=0;i<groups;i++) {
            uint8_t desc[32];
            if(!meta_read(v,(uint64_t)(first+1)*unit+32*i,desc,32)) return FS_PROBE_ERROR;
            struct group *g=v->group+i;
            unsigned start=first+i*bpg,n=blocks-start;
            if(n>bpg) n=bpg;
            unsigned bm=le32(desc),im=le32(desc+4),table=le32(desc+8),span=ipg*isize/unit;
            if(bm-start>=n || im-start>=n || span>n || table-start>n-span) return FS_NO_MATCH;
            g->table=table;
            g->blocks=kmalloc(unit);g->inodes=kmalloc(unit);
            if(!g->blocks || !g->inodes || !read_block(v,bm,g->blocks) ||
               !read_block(v,im,g->inodes)) return FS_PROBE_ERROR;
            if(!bootstrap && (v->writable || v->pending)) {
                g->bm=bm;g->im=im;g->dirs=le16(desc+16);
                g->allocated=kmalloc(unit);
                if(!g->allocated) return FS_PROBE_ERROR;
                for(unsigned k=0;k<unit;k++) g->allocated[k]=g->blocks[k];
                for(unsigned k=0;k<n;k++) if(!bit(g->blocks,k)) g->free++;
                for(unsigned k=0;k<ipg;k++) if(!bit(g->inodes,k)) g->unused++;
                if(g->free!=le16(desc+12) || g->unused!=le16(desc+14)) return FS_NO_MATCH;
            }
            /* Consume all structural blocks before accepting file pointers.
             * A second use or an unallocated block fails the entire mount. */
            if(!(le32(s+100)&1) || !i || power(i,3) || power(i,5) || power(i,7)) {
                if(backups>n) return FS_NO_MATCH;
                for(unsigned k=0;k<backups;k++) if(!take(g->blocks,k)) return FS_NO_MATCH;
            }
            if(!take(g->blocks,bm-start) || !take(g->blocks,im-start)) return FS_NO_MATCH;
            for(unsigned k=0;k<span;k++) if(!take(g->blocks,table-start+k)) return FS_NO_MATCH;
            free+=le16(desc+12);
        }
        if(!bootstrap && free!=v->free) return FS_NO_MATCH;
        if(le32(s+92)&16) {
            /* Resize inode 7 owns an additional double-indirect block. */
            uint8_t ptr[4];
            if(!meta_read(v,(uint64_t)v->group[0].table*unit+6*isize+92,ptr,4) ||
               (le32(ptr) && !claim(v,le32(ptr)))) return FS_NO_MATCH;
        }
    }
    return FS_MATCH;
}

static enum fs_probe_result probe(struct block_device *d) { return geometry(d,NULL,NULL,false); }
static enum fs_probe_result probe_ext3(struct block_device *d) { return geometry(d,NULL,NULL,true); }

/* The 64 MiB whole-file limit fits the direct, single and double indirect
 * ranges even at 1 KiB. Missing subtrees represent zero-filled holes. */
/* Save only the validated boundary nodes that straddle EOF. Keep these
 * separate until ownership is verified and cleanup can be staged. */
struct trim_page {
    struct trim_page *next;
    unsigned home;
    uint8_t bytes[];
};
static bool queue_trim(struct volume *v,unsigned b,const uint8_t *buf) {
    if(v->trim_count>=v->log->capacity) return false;
    struct trim_page *p=kmalloc(sizeof(*p)+v->unit);
    if(!p) return false;
    p->home=b;p->next=v->trim;v->trim=p;v->trim_count++;
    for(unsigned i=0;i<v->unit;i++) p->bytes[i]=buf[i];
    return true;
}
static void tree_target(struct volume *v,unsigned b) {
    if(v->pending && uses_jbd(v)) {
        struct log_page *p=log_lookup(v,b);
        if(p) p->tree=true;
    }
}
/* Retained metadata grows from the front, retired blocks from the back.
 * The on-disk sector count is untrusted until the full walk completes. */
static bool drop_block(struct inode *f,unsigned b) {
    if(!f->truncating || f->indirect+f->dropped>=f->aux_limit) return false;
    f->map[f->count+f->aux_limit-1-f->dropped++]=b;
    return true;
}
static bool map_tree(struct volume *v,struct inode *f,unsigned b,unsigned depth,
                     unsigned start,unsigned *used) {
    if(!b) return !f->directory || start>=f->count;
    if(!claim(v,b)) return false;
    (*used)++;
    if(start>=f->count) {
        if(!drop_block(f,b)) return false;
    } else if(!depth) f->map[start]=b;
    else if(v->writable) {
        if(f->truncating && f->indirect+f->dropped>=f->aux_limit) return false;
        f->map[f->count+f->indirect++]=b;
    }
    if(!depth) return true;
    if(f->number>=11) tree_target(v,b);
    uint8_t *buf=kmalloc(v->unit);
    if(!buf) return false;
    bool ok=read_block(v,b,buf);
    unsigned step=depth==1?1:v->unit/4;
    bool changed=false;
    for(unsigned i=0;ok && i<v->unit/4;i++) {
        unsigned child=le32(buf+4*i),logical=start+i*step;
        ok=map_tree(v,f,child,depth-1,logical,used);
        if(child && start<f->count && logical>=f->count) {
            put32(buf+4*i,0);changed=true;
        }
    }
    if(ok && changed) ok=queue_trim(v,b,buf);
    kfree(buf);
    return ok;
}

/* At most two root pointer blocks plus one leaf per double-indirect
 * range. Keep the validated pointer blocks for retirement on replacement. */
static struct inode *new_map(struct volume *v,unsigned count,bool dir) {
    unsigned slots=count;
    if(v->writable) {
        if(dir && slots<12) slots=12;
        if(v->ext4) {
            /* Worst case, one extent per logical block. */
            unsigned fan=(v->unit-12)/12;
            for(unsigned n=count;n>4;) { n=(n+fan-1)/fan;slots+=n; }
        } else if(count>12) slots+=2+(count-13)/(v->unit/4);
    }
    return kcalloc(1,sizeof(struct inode)+sizeof(uint32_t)*slots);
}

/* Writable mounts require the Linux inode layout. Keep namespace inode
 * identities local, but import persistent fields for each hard-linked name. */
static void inode_metadata(struct inode *f,const uint8_t *raw) {
    f->metadata=(struct vfs_metadata){
        .mode=le16(raw),.nlink=le16(raw+26),
        .uid=le16(raw+2)|(le16(raw+120)<<16),.gid=le16(raw+24)|(le16(raw+122)<<16),
        .atime=le32(raw+8),.mtime=le32(raw+16),.ctime=le32(raw+12)
    };
}
static struct entry *browse_component(struct volume *,struct entry *,const char *,unsigned);
static bool audit_attr(struct volume *,unsigned);
#include "ext4_read.inc"

static struct inode *load_inode(struct volume *v,unsigned number,bool journal,unsigned *next) {
    if(v->ext4) return ext4_inode(v,number,journal,next);
    if(!number || number>v->inodes || (!journal && number!=2 && number<11)) return NULL;
    unsigned i=(number-1)%v->ipg;
    struct group *g=v->group+(number-1)/v->ipg;
    uint8_t raw[128];
    if(!bit(g->inodes,i) ||
       !meta_read(v,(uint64_t)g->table*v->unit+i*v->isize,raw,sizeof raw)) return NULL;
    unsigned mode=le16(raw)&0170000,size=le32(raw+4),links=le16(raw+26);
    bool dir=mode==VFS_MODE_IFDIR,link=mode==VFS_MODE_IFLNK;
    bool fast=link && !le32(raw+28),indexed=le32(raw+32)&0x1000;
    if((link && (journal || !size || size>=SRV_PATH_MAX || (fast && size>=60))) ||
       (indexed && (!dir || !v->dir_index))) return NULL;
    if(journal && (dir || links!=1 || le32(raw+32) || size%v->unit ||
                   size/v->unit<1024 || size/v->unit>12+v->unit/4+(v->unit/4)*(v->unit/4))) return NULL;
    if(next) {
        if(mode!=VFS_MODE_IFREG || (le32(raw+32)&0x30)) return NULL;
        *next=le32(raw+20);
    } else if(!links || le32(raw+20)) return NULL;
    if((!dir && !link && mode!=VFS_MODE_IFREG) ||
       le32(raw+104) || le32(raw+108) || le32(raw+112) || (!fast && le32(raw+96)) ||
       (le32(raw+32)&~(v->ext3?0x150f8u:0x110f8u)) || (!journal && size>STREAM_LIMIT) ||
       (dir && (!size || size%v->unit || size>DIRECTORY_LIMIT-v->dir_bytes))) return NULL;
    unsigned count=fast?0:(size+v->unit-1)/v->unit;
    unsigned per=v->unit/4;
    if(count>MAP_LIMIT-v->mapped || count>12+per+per*per) return NULL;
    unsigned aux=next && links?le32(raw+28)/(v->unit/512):0;
    if(aux>MAP_LIMIT-v->trim_slots) return NULL;
    v->trim_slots+=aux;
    struct inode *f=new_map(v,count+aux+(link?(size+4)/4:0),dir);
    if(!f) return NULL;
    f->truncating=next && links;f->aux_limit=aux;
    if(v->writable || v->pending) {
        f->protected=(le32(raw+32)&0x30)!=0;
        if(dir) g->found++;
    }
    inode_metadata(f,raw);
    f->indexed=indexed;
    f->journal_data=v->ext3 && (le32(raw+32)&0x4000);
    f->number=number;f->directory=dir;f->size=size;f->count=count;f->links=links;
    f->refs=dir?2:1;
    unsigned used=0;
    for(unsigned k=0;!fast && k<14;k++) {
        unsigned start=k<13?k:12+v->unit/4;
        if(!map_tree(v,f,le32(raw+40+k*4),k<12?0:k-11,start,&used)) { kfree(f);return NULL; }
    }
    if(used*(v->unit/512)!=le32(raw+28)) { kfree(f);return NULL; }
    if(link && !load_link(v,f,raw,fast)) { kfree(f);return NULL; }
    v->mapped+=count;
    if(dir) v->dir_bytes+=size;
    return f;
}

/* Reserve the hidden journal before walking visible files. On recovery,
 * verify the overlay preserves the same journal inode and block map. */
static bool open_jbd(struct volume *v,uint8_t *buf) {
    struct inode *j=load_inode(v,8,true,NULL);
    if(!j) return false;
    bool ok=!v->ext4 || j->count>=1024;
    for(unsigned i=0;i<j->count;i++) if(!j->map[i]) ok=false;
    if(v->pending) {
        ok=ok && j->count==v->journal->count;
        for(unsigned i=0;ok && i<j->count;i++) if(j->map[i]!=v->journal->map[i]) ok=false;
        unsigned offset=7*v->isize;
        struct log_page *p=log_lookup(v,v->group[0].table+offset/v->unit);
        if(p) for(unsigned k=offset%v->unit;k<offset%v->unit+v->isize;k++)
            if(p->old[k]!=p->new[k]) ok=false;
        kfree(j);
        return ok;
    }
    v->journal=j;
    if(!ok || !jbd_read(v,0,buf) || be32(buf)!=JBD_MAGIC || be32(buf+4)!=4 ||
       be32(buf+12)!=v->unit || be32(buf+16)!=j->count || be32(buf+20)!=1 ||
       be32(buf+32) || be32(buf+44) || be32(buf+64)!=1 || !jbd_features(v,buf))
        return false;
    for(unsigned i=0;i<16;i++) if(buf[48+i]!=v->uuid[i]) return false;
    v->revokes=be32(buf+40)&1;
    v->sequence=be32(buf+24);
    unsigned start=be32(buf+28);
    if(start>=v->ring_end || (!v->recover && start)) return false;
    v->fc_active=v->fc_active && start;
    if(!v->writable) { kfree(v->journal);v->journal=NULL;return true; }
    return log_alloc(v) && (!v->recover || jbd_scan(v,start));
}

static bool add(struct volume *v,struct entry *parent,unsigned number,unsigned type,
                const uint8_t *name,unsigned len) {
    const char *base=parent?parent->path:v->path;
    unsigned n=length(base),total=n+(parent?len+1:0);
    if(total>=SRV_PATH_MAX || v->nodes>=tree_node_limit(v)) return false;
    struct entry *e=kcalloc(1,sizeof(*e)+(v->writable?SRV_PATH_MAX:total+1));
    if(!e) return false;
    copy(e->path,base);
    if(parent) {
        e->path[n++]='/';
        for(unsigned k=0;k<len;k++) e->path[n+k]=name[k];
    }
    for(struct entry *old=v->head;old;old=old->next) {
        if(same(e->path,old->path)) { kfree(e);return false; }
        if(old->inode->number==number) {
            if(old->inode->directory) { kfree(e);return false; }
            e->inode=old->inode;
        }
    }
    e->owner=!e->inode;
    bool tracked=false;
    if(!e->owner) e->inode->refs++;
    else {
        for(unsigned i=0;i<v->orphan_count;i++)
            if(v->orphans[i]->number==number) {
                e->inode=v->orphans[i];tracked=true;break;
            }
        if(!e->inode) e->inode=load_inode(v,number,false,NULL);
    }
    if(!e->inode || !e->inode->links || (type && type!=(e->inode->directory?2u:e->inode->link?7u:1u))) {
        if(e->owner && !tracked) kfree(e->inode);
        kfree(e);return false;
    }
    if(tracked) e->inode->refs=1;
    if(!e->inode->directory) v->files++;
    else if(parent) parent->inode->refs++;
    e->parent=parent?parent->inode->number:2;
    e->volume=v;
    if(v->tail) v->tail->next=e;
    else v->head=e;
    v->tail=e;v->nodes++;
    return true;
}

/* Inspection shares the normal parser but only materializes the requested
 * directories. Never load an unrelated child just to enumerate its name. */
#define INSPECT_ENTRIES 1024u
struct dir_scan {
    struct ext4_dirent *entries;
    unsigned count;
};
static int compare_name(const struct ext4_dirent *e,const uint8_t *name,unsigned len) {
    for(unsigned i=0;i<e->length && i<len;i++)
        if(e->name[i]!=name[i]) return (int)e->name[i]-name[i];
    return (int)e->length-(int)len;
}
static bool scan_entry(struct volume *v,struct dir_scan *scan,unsigned ino,unsigned type,
                       const uint8_t *name,unsigned len) {
    unsigned limit=v->desktop?DESKTOP_NODE_LIMIT:v->browsing?NODE_LIMIT:INSPECT_ENTRIES;
    if(ino<11 || ino>v->inodes || ino==v->orphan || type>7 || scan->count>=limit ||
       !bit(v->group[(ino-1)/v->ipg].inodes,(ino-1)%v->ipg)) return false;
    unsigned pos=scan->count;
    while(!v->desktop && pos && compare_name(&scan->entries[pos-1],name,len)>0) {
        scan->entries[pos]=scan->entries[pos-1];
        pos--;
    }
    if(pos && !compare_name(&scan->entries[pos-1],name,len)) return false;
    struct ext4_dirent *d=&scan->entries[pos];
    d->inode=ino;d->type=type;d->length=len;
    for(unsigned i=0;i<len;i++) d->name[i]=name[i];
    scan->count++;
    return true;
}

static bool audit_child(struct volume *,struct inode *,unsigned,unsigned);
static bool directory_entries(struct volume *v,struct entry *e,uint8_t *buf,const uint8_t *roles,
                              struct dir_scan *scan) {
    struct inode *f=e->inode;
    unsigned dots=0;
    for(unsigned b=0;b<f->count;b++) {
        if(roles && b && roles[b]==DX_INDEX) continue;
        if(!read_block(v,f->map[b],buf)) return false;
        unsigned end=v->unit;
        if(v->ext4 && v->metadata_csum && (!roles || b)) {
            if(!ext4_directory_tail(v,f,buf)) return false;
            end-=12;
        }
        for(unsigned pos=0;pos<end;) {
            const uint8_t *d=buf+pos,*name=d+8;
            if(end-pos<8) return false;
            unsigned ino=le32(d),rec=le16(d+4),len=d[6],type=d[7];
            if(rec<8 || rec%4 || rec>end-pos || len>rec-8) return false;
            pos+=rec;
            if(!ino) continue;
            if(!len || (!v->types && type)) return false;
            for(unsigned i=0;i<len;i++)
                if(!name[i] || name[i]=='/' || (!v->audit && (name[i]<32 || name[i]==127))) return false;
            bool dot=len==1 && name[0]=='.';
            bool up=len==2 && name[0]=='.' && name[1]=='.';
            if(dots<2) {
                if((type && type!=2) || (!dots?(!dot || ino!=f->number):(!up || ino!=e->parent)))
                    return false;
                dots++;
            } else {
                if(dot || up) return false;
                bool ok=v->audit ? audit_child(v,f,ino,type) :
                        scan ? scan_entry(v,scan,ino,type,name,len) : add(v,e,ino,type,name,len);
                if(!ok) return false;
            }
        }
    }
    return dots==2;
}

#include "ext4_audit.inc"

/* Iterate directories in discovery order. Never recurse on media depth. */
static bool walk(struct volume *v,uint8_t *buf) {
    if(!add(v,NULL,2,2,NULL,0)) return false;
    for(struct entry *e=v->head;e;e=e->next) {
        struct inode *f=e->inode;
        if(!f->directory) continue;
        uint8_t *roles=NULL;
        if(f->indexed && !(roles=ext4_index(v,f,buf))) return false;
        bool ok=directory_entries(v,e,buf,roles,NULL);
        kfree(roles);
        if(!ok) return false;
    }
    for(struct entry *e=v->head;e;e=e->next)
        if(e->inode->refs!=e->inode->links) return false;
    return true;
}

/* A directory listing retains size and identity only. Claim physical
 * blocks once, when opening a child directory or reading file contents.
 * Hard links share the validated map and the original ownership flag. */
static bool materialize(const struct entry *e) {
    struct volume *v=e->volume;
    struct inode *old=e->inode;
    if(!old->deferred) return true;
    if(old->invalid) return false;
    v->inspect_mode=old->directory?VFS_MODE_IFDIR:VFS_MODE_IFREG;
    struct inode *f=ext4_inode(v,old->number,false,NULL);
    if(!f || f->size!=old->size || f->links!=old->links || f->metadata.mode!=old->metadata.mode) {
        kfree(f);
        old->invalid=true;
        return false;
    }
    f->refs=old->refs;
    f->protected|=old->protected;
    for(struct entry *it=v->head;it;it=it->next) if(it->inode==old) it->inode=f;
    kfree(old);
    return true;
}

static bool same_file(const struct entry *a,const struct entry *b) { return a->inode==b->inode; }
static bool read_range(const struct entry *e,uint8_t *out,unsigned pos,unsigned count,
                       unsigned *index,unsigned *cluster) {
    (void)index;(void)cluster;
    if(!materialize(e)) return false;
    unsigned requested=count;
    struct volume *v=e->volume;
    while(count) {
        unsigned b=e->inode->map[pos/v->unit],within=pos%v->unit,n=v->unit-within;
        if(n>count) n=count;
        if(!b) zero(out,n);
        else if(!meta_read(v,(uint64_t)b*v->unit+within,out,n)) return false;
        out+=n;pos+=n;count-=n;
    }
    if(v->selected) v->selected_bytes+=requested;
    return true;
}
static bool read_all(const struct vfs_node *node,const uint8_t **data,uint64_t *size) {
    struct fs_scope scope;
    if(!data || !size || !fs_scope_enter(&scope)) return false;
    const struct entry *e=node->private_data;
    struct volume *v=e->volume;
    const struct inode *f=e->inode;
    bool ok=f->size<=READ_LIMIT && v->ready && !v->failed && !v->active && block_device_online(v->device);
    if(ok) {
        v->active=true;
        ok=materialize(e);
        f=e->inode;
        uint8_t *out=ok?kmalloc(f->size?f->size:1):NULL;
        ok=out && read_range(e,out,0,f->size,NULL,NULL);
        ok=ok && block_device_online(v->device);
        if(ok) { *data=out;*size=f->size; }
        else kfree(out);
        v->active=false;
    }
    fs_scope_leave(&scope);
    return ok;
}
#define VOLUME_STREAM_WRITES
#include "read_stream.inc"
static void release(const struct vfs_node *node,const uint8_t *data) {
    (void)node;kfree((void *)data);
}
static bool large_prepare(struct volume *,const char *,bool);
#include "ext2_write.inc"

#include "ext_orphans.inc"


static void free_groups(struct volume *v) {
    if(!v->group) return;
    for(unsigned j=0;j<v->groups;j++) {
        kfree(v->group[j].blocks);kfree(v->group[j].inodes);kfree(v->group[j].allocated);
    }
    kfree(v->group);v->group=NULL;
}
static void discard(struct volume *v) {
    if(v->log) trim_images(v->log,0);
    free_groups(v);kfree(v->log);kfree(v->journal);
    release_orphans(v);
    while(v->head) {
        struct entry *e=v->head;v->head=e->next;
        if(e->owner) kfree(e->inode);
        kfree(e);
    }
    if(v->claim) (void)block_claim_release(v->claim);
    *v=(struct volume){0};
}
static const struct ext4_dirent *scan_find(const struct dir_scan *scan,const char *name,unsigned len) {
    for(unsigned i=0;i<scan->count;i++)
        if(!compare_name(&scan->entries[i],(const uint8_t *)name,len)) return &scan->entries[i];
    return NULL;
}

static bool inspect_regular(struct volume *v,const struct dir_scan *scan,
                            const struct ext4_file_set *files,void *context) {
    v->inspect_mode=VFS_MODE_IFREG;
    for(unsigned i=0;i<files->count;i++) {
        const char *name=files->names[i];
        if(!name || !*name || length(name)>255) return false;
        const struct ext4_dirent *entry=scan_find(scan,name,length(name));
        if(!entry || entry->type!=1) return false;
        struct inode *f=ext4_inode(v,entry->inode,false,NULL);
        if(!f) return false;
        struct ext4_file_view view={.name=name,.inode=f->number,.size=f->size,
            .unit=v->unit,.count=f->count,.map=f->map};
        struct entry e={.volume=v,.inode=f};
        unsigned capacity=f->size<65536?f->size:65536;
        uint8_t *data=files->accept(&view,context)?kmalloc(capacity?capacity:1):NULL;
        bool ok=data!=NULL;
        unsigned pos=0;
        while(ok) {
            unsigned n=f->size-pos;
            if(n>capacity) n=capacity;
            ok=read_range(&e,data,pos,n,NULL,NULL) && files->consume(&view,data,pos,n,context);
            pos+=n;
            if(pos==f->size) break;
        }
        kfree(data);
        kfree(f);
        if(!ok) return false;
    }
    return true;
}

/* Only a directory inode is admitted at each step. The ext4 ownership
 * maps remain live for the walk to reject cross-links and cycles. */
static bool inspect_dirs(struct volume *v,const char *path,ext4_visit_fn visit,void *context,
                         uint8_t *buf,struct dir_scan *scan,const struct ext4_file_set *files) {
    unsigned number=2,parent=2;
    for(unsigned depth=0;depth<16;depth++) {
        struct inode *f=ext4_inode(v,number,false,NULL);
        if(!f) return false;
        struct entry dir={.inode=f,.parent=parent};
        uint8_t *roles=f->indexed?ext4_index(v,f,buf):NULL;
        scan->count=0;
        bool ok=(!f->indexed || roles) && directory_entries(v,&dir,buf,roles,scan);
        kfree(roles);
        struct ext4_listing list={.groups=v->groups,.inode=number,.mode=f->metadata.mode,
            .links=f->links,.size=f->size,.first_block=f->map[0],.count=scan->count,.entries=scan->entries};
        kfree(f);
        if(!ok || !visit(&list,context)) return false;
        if(!*path) return !files || inspect_regular(v,scan,files,context);
        const char *name=path;
        while(*path && *path!='/') path++;
        unsigned len=path-name;
        if(!len || len>255 || (*path && !path[1])) return false;
        if(*path) path++;
        const struct ext4_dirent *entry=scan_find(scan,name,len);
        if(!entry || entry->type!=2) return false;
        parent=number;
        number=entry->inode;
    }
    return false;
}

static bool inspect_path(struct block_device *d,const char *path,ext4_visit_fn visit,void *context,
                         const struct ext4_file_set *files) {
    if(!d || d->write || d->flush || !path || *path!='/' || !visit || length(path)>=SRV_PATH_MAX)
        return false;
    struct fs_scope scope;
    if(!fs_scope_enter(&scope)) return false;
    struct volume v={.device=d,.ext4=true,.inspect_mode=VFS_MODE_IFDIR,.claim=block_claim_mount(d)};
    uint8_t *buf=kmalloc(4096);
    struct dir_scan scan={.entries=kcalloc(INSPECT_ENTRIES,sizeof(struct ext4_dirent))};
    bool ok=v.claim && buf && scan.entries && ext4_geometry(d,&v)==FS_MATCH && v.metadata_csum &&
        inspect_dirs(&v,path+1,visit,context,buf,&scan,files);
    kfree(scan.entries);
    kfree(buf);
    discard(&v);
    fs_scope_leave(&scope);
    return ok;
}

bool ext4_inspect_path(struct block_device *d,const char *path,ext4_visit_fn visit,void *context) {
    return inspect_path(d,path,visit,context,NULL);
}

bool ext4_inspect_files(struct block_device *d,const char *path,ext4_visit_fn visit,void *context,
                        const struct ext4_file_set *files) {
    return files && files->names && files->count && files->count<=INSPECT_ENTRIES &&
        files->accept && files->consume && inspect_path(d,path,visit,context,files);
}
#include "ext4_fast_commit.inc"

static bool publish(struct volume *v) {
    fs_bind_vfs();
    for(uint64_t i=0;i<vfs_count();i++) {
        const struct vfs_node *node=vfs_node_at(i);
        if(under(node->path,v->path) ||
           (node->type!=VFS_NODE_DIRECTORY && under(v->path,node->path))) return false;
    }
    if(!vfs_reserve_nodes(v->nodes)) return false;
    if(v->pending) {
        if(v->fc_promote) {
            for(unsigned i=0;i<v->log->count;i++) v->log->pages[i].dirty=true;
            if(!jbd_commit(v,false)) return false;
        } else if(v->writable && !(uses_jbd(v)?jbd_checkpoint(v):journal_apply(v))) return false;
        console_printf("%s: %s journal=%s\n",v->ext4?"ext4":v->ext3?"ext3":"ext2",v->path,v->writable?"replayed":"pending-read-only");
    }
    if(!cleanup_orphans(v)) return false;
    for(struct entry *e=v->head;e;e=e->next)
        if(!publish_entry(e)) { vfs_unregister_prefix(v->path);return false; }
    if(v->has_links || v->writable) {
        vfs_set_link_resolver(ext4_links);
#ifdef SRVROS_EXFAT_HOST_TEST
        if(vfs_namespace_set_links)
#endif
            vfs_namespace_set_links(ext4_links);
    }
    v->ready=true;
    return true;
}
/* Reuse the ordinary ext4 entry, lease and stream implementation, but
 * walk only approved paths. Never resolve symlinks or publish siblings. */
static bool select_entry(struct volume *v,const struct ext4_selection *item,
                         uint8_t *buf,struct dir_scan *scan) {
    if(!item->path || !item->accept || item->path[0]!='/' || length(item->path)>=SRV_PATH_MAX)
        return false;
    const char *name=item->path+1;
    struct entry *parent=v->head;
    for(unsigned depth=0;depth<16;depth++) {
        unsigned n=0;
        while(name[n] && name[n]!='/') n++;
        if(!n || n>255) return false;
        bool dir=name[n]=='/';
        struct inode *f=parent->inode;
        uint8_t *roles=f->indexed?ext4_index(v,f,buf):NULL;
        scan->count=0;
        bool ok=(!f->indexed || roles) && directory_entries(v,parent,buf,roles,scan);
        kfree(roles);
        if(!ok) return false;
        const struct ext4_dirent *child=scan_find(scan,name,n);
        if(!child || child->type!=(dir?2:1)) return false;
        struct entry *next=NULL;
        for(struct entry *e=v->head;e;e=e->next) {
            if(e->inode->number!=child->inode) continue;
            if(!dir || !e->inode->directory || e->parent!=f->number || e==v->head) return false;
            const char *base=e->path+length(parent->path)+1;
            if(length(base)!=n) return false;
            for(unsigned i=0;i<n;i++) if(base[i]!=name[i]) return false;
            next=e;
            break;
        }
        if(!next) {
            v->inspect_mode=dir?VFS_MODE_IFDIR:VFS_MODE_IFREG;
            if(!add(v,parent,child->inode,child->type,child->name,n)) return false;
            next=v->tail;
        }
        if(!dir) {
            f=next->inode;
            struct ext4_file_view view={.name=name,.inode=f->number,.size=f->size,
                .unit=v->unit,.count=f->count,.map=f->map};
            return item->accept(&view,item->context);
        }
        parent=next;
        name+=n+1;
    }
    return false;
}

static bool mount_subset(const char *path,struct block_device *d,
                         const struct ext4_selection *items,unsigned count) {
    if(!path || length(path)>=sizeof mounts[0].path || !d || d->write || d->flush ||
       (count && !items) || count>NODE_LIMIT) return false;
    struct fs_scope scope;
    if(!fs_scope_enter(&scope)) return false;
    bool ok=false;
    if(fs_mountpoint_free(path)) for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++) {
        struct volume *v=mounts+i;
        if(v->device) continue;
        v->device=d;v->ext4=true;v->selected=true;copy(v->path,path);
        v->claim=block_claim_mount(d);
        uint8_t *buf=count?kmalloc(4096):NULL;
        struct dir_scan scan={.entries=count?kcalloc(INSPECT_ENTRIES,sizeof(struct ext4_dirent)):NULL};
        v->inspect_mode=VFS_MODE_IFDIR;
        ok=v->claim && (!count || (buf && scan.entries)) && ext4_geometry(d,v)==FS_MATCH &&
           v->metadata_csum && !v->recover && !v->pending && add(v,NULL,2,2,NULL,0);
        for(unsigned k=0;ok && k<count;k++) ok=select_entry(v,items+k,buf,&scan);
        kfree(scan.entries);kfree(buf);
        if(ok) ok=block_device_online(d) && publish(v);
        if(!ok) discard(v);
        break;
    }
    fs_scope_leave(&scope);
    return ok;
}

bool ext4_mount_selected(const char *path,struct block_device *d,
                         const struct ext4_selection *items,unsigned count) {
    return count && mount_subset(path,d,items,count);
}

bool ext4_mount_root(const char *path,struct block_device *d) {
    return mount_subset(path,d,NULL,0);
}

#include "ext4_browse.inc"

uint64_t ext4_selected_bytes(const char *path) {
    for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++)
        if(mounts[i].selected && mounts[i].ready && same(path,mounts[i].path))
            return mounts[i].selected_bytes;
    return 0;
}

/* Only a clean installed system may supply native credentials. Preserve
 * the existing access to explicitly selected read-only SSD entries. */
static bool ext4_local_access(const char *path) {
    for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++) {
        struct volume *v=mounts+i;
        if(v->ready && !v->failed && under(path,v->path))
            return (v->selected && !v->writable) || (v->credential_mount && can_write(v));
    }
    return false;
}

static bool mount_attempt(const char *path,struct block_device *d,enum fs_admission policy,
                          unsigned kind,bool try_writes,bool large) {
    bool ext3=kind==SRV_MOUNT_EXT3,ext4=kind==SRV_MOUNT_EXT4;
    bool ok=false;
    for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++) {
        struct volume *v=mounts+i;
        if(v->device) continue;
        v->large=large;v->device=d;v->ext3=ext3;v->ext4=ext4;copy(v->path,path);
        bool installed=policy==FS_CLEAN || policy==FS_AUTHENTICATED;
        v->credential_mount=installed && same(path,"/fat");
        v->writable=installed || policy==FS_REQUIRE_WRITE || (try_writes && transport(v));
        v->claim=block_claim_mount(d);
        uint8_t *buf=kmalloc(4096);
        ok=v->claim && buf;
        if(ok) ok=(ext4?ext4_geometry(d,v):geometry(d,v,buf,ext3))==FS_MATCH;
        /* No automatic replay or orphan cleanup at boot or discovery.
         * Only removable discovery may retry with read-only admission. */
        if(ok && (installed || policy==FS_REMOVABLE) && v->writable &&
           (v->pending || v->recover || v->orphan_head || v->orphan_present)) ok=false;
        if(ok && (ext3 || (ext4 && v->has_journal))) ok=open_jbd(v,buf);
        if(ok && installed && (v->pending || v->fc_active)) ok=false;
        if(ok && v->recover) {
            free_groups(v);v->mapped=0;v->pending=true;
            ok=(ext4?ext4_geometry(d,v):geometry(d,v,buf,true))==FS_MATCH && open_jbd(v,buf);
        }
        if(ok && v->fc_active) ok=ext4_fast_replay(v,buf);
        if(ok && ext4) ok=ext4_hidden(v,buf);
        if(ok && large) ok=v->metadata_csum && v->has_journal && v->unit==4096;
        if(ok) ok=collect_orphans(v,buf) && (large?audit_tree(v,buf):walk(v,buf));
        if(ok && (ext4 || v->writable || v->pending)) ok=validate_ownership(v);
        if(ok && large) {
            v->audited=true;
            v->desktop=v->browsing=v->has_links=true;
            ok=add(v,NULL,2,2,NULL,0);
        }
        if(ok && v->pending && uses_jbd(v)) ok=checked_log(v);
        if(ok && v->pending && !uses_jbd(v)) {
            struct volume old={.device=d,.log=v->log,.pending=true,.before=true};
            copy(old.path,path);
            ok=checked_log(v) && geometry(d,&old,buf,false)==FS_MATCH && walk(&old,buf) &&
               validate_ownership(&old) && checked_log(&old);
            old.log=NULL;
            discard(&old);
        }
        kfree(buf);
        if(!v->writable) free_groups(v);
        if(ok) ok=block_device_online(d) && publish(v);
        if(ok && large) {
            vfs_set_populator(browse_populate);
            console_printf("ext4: audited inodes=%u groups=%u\n",(uint64_t)v->audited_inodes,(uint64_t)v->groups);
        }
        if(!ok) discard(v);
        break;
    }
    return ok;
}

bool ext4_mount_large(const char *path,struct block_device *d) {
    struct fs_scope scope;
    if(!d || !d->write || !d->flush || d->block_size!=4096 ||
       !path || length(path)>=sizeof mounts[0].path || !fs_scope_enter(&scope)) return false;
    bool ok=fs_mountpoint_free(path) && mount_attempt(path,d,FS_CLEAN,SRV_MOUNT_EXT4,false,true);
    fs_scope_leave(&scope);
    return ok;
}

static bool mount_classic(const char *path,struct block_device *d,enum fs_admission policy,unsigned kind) {
    bool installed=kind==SRV_MOUNT_EXT4 && (policy==FS_CLEAN || policy==FS_AUTHENTICATED);
    if((!installed && policy!=FS_NORMAL && policy!=FS_REMOVABLE && policy!=FS_REQUIRE_WRITE) ||
       length(path)>=sizeof mounts[0].path)
        return false;
    struct fs_scope scope;
    if(!fs_scope_enter(&scope)) return false;
    bool automatic=policy==FS_REMOVABLE && d->write;
    bool ok=mount_attempt(path,d,policy,kind,automatic,false);
    if(!ok && automatic && block_device_online(d))
        ok=mount_attempt(path,d,policy,kind,false,false);
    fs_scope_leave(&scope);
    return ok;
}
static bool mount_ext2(const char *path,struct block_device *d,enum fs_admission policy) {
    return mount_classic(path,d,policy,SRV_MOUNT_EXT2);
}
static bool mount_ext3(const char *path,struct block_device *d,enum fs_admission policy) {
    return mount_classic(path,d,policy,SRV_MOUNT_EXT3);
}
static bool mount_ext4(const char *path,struct block_device *d,enum fs_admission policy) {
    /* Keep the ext4 journal and orphan checks mandatory for installed roots. */
    if(policy==FS_INSTALLED)policy=FS_CLEAN;
    if(policy==FS_INSTALLED_AUTH)policy=FS_AUTHENTICATED;
    return mount_classic(path,d,policy,SRV_MOUNT_EXT4);
}
static bool unmount_classic(const char *path) {
    struct fs_scope scope;
    if(!fs_scope_enter(&scope)) return false;
    bool ok=false;
    for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++) {
        struct volume *v=mounts+i;
        if(!v->ready || v->active || !same(path,v->path)) continue;
        if(reader_busy(path,true) || process_has_open_vfs_prefix(path)) break;
        if(v->outstanding && !v->failed) {
            v->active=true;
            bool flushed=jbd_checkpoint(v);
            v->active=false;
            if(!flushed) { v->failed=true;break; }
        }
        bool browsing=v->browsing;
        v->ready=false;vfs_unregister_prefix(path);discard(v);
        if(browsing) {
            bool remaining=false;
            for(unsigned j=0;j<SRV_MOUNT_VOLUME_MAX;j++) remaining|=mounts[j].browsing;
            if(!remaining) vfs_set_populator(NULL);
        }
        ok=true;break;
    }
    fs_scope_leave(&scope);
    return ok;
}
static bool describe(unsigned i,struct fs_volume *out,unsigned kind) {
    if(i>=SRV_MOUNT_VOLUME_MAX || !mounts[i].device ||
       mounts[i].ext3!=(kind==SRV_MOUNT_EXT3) || mounts[i].ext4!=(kind==SRV_MOUNT_EXT4)) return false;
    struct volume *v=mounts+i;
    *out=(struct fs_volume){.inodes=&v->vfs_inodes,.path=v->path,.source=v->device->name,.ready=v->ready,
        .files=v->files,.allocation_unit=v->unit,.writable=can_write(v)};
    return true;
}
static bool describe_ext2(unsigned i,struct fs_volume *out) { return describe(i,out,SRV_MOUNT_EXT2); }
static bool describe_ext3(unsigned i,struct fs_volume *out) { return describe(i,out,SRV_MOUNT_EXT3); }
static bool describe_ext4(unsigned i,struct fs_volume *out) { return describe(i,out,SRV_MOUNT_EXT4); }
static bool stat_classic(const char *path,struct fs_info *info) {
    for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++) {
        struct volume *v=mounts+i;
        if(!v->ready || !under(path,v->path)) continue;
        if(v->failed || v->active) return false;
        *info=(struct fs_info){.block_size=v->unit,.blocks=v->blocks,.blocks_free=v->free,
            .blocks_available=can_write(v)?v->free:0,.files=v->files};
        copy(info->filesystem,v->ext4?"ext4":v->ext3?"ext3":"ext2");
        copy(info->mountpoint,v->path);
        return true;
    }
    return false;
}
const struct fs_driver ext2_driver={
    .name="ext2",.removable_writes=true,.filesystem=SRV_MOUNT_EXT2,.slots=SRV_MOUNT_VOLUME_MAX,
    .volume=describe_ext2,.probe=probe,.mount=mount_ext2,.unmount=unmount_classic,.statfs=stat_classic,.streams=&read_streams,.metadata_changed=ext_metadata_changed,
    .write=write_ext2,.mkdir=mkdir_ext2,.hardlink=hardlink_ext,.symlink=symlink_ext,.unlink=unlink_ext2,.rmdir=rmdir_ext2,.rename=rename_ext2,
    .replace=replace_ext2,.replace_empty_directory=true
};

const struct fs_driver ext3_driver={
    .name="ext3",.removable_writes=true,.filesystem=SRV_MOUNT_EXT3,.slots=SRV_MOUNT_VOLUME_MAX,
    .volume=describe_ext3,.probe=probe_ext3,.mount=mount_ext3,.unmount=unmount_classic,.statfs=stat_classic,.streams=&read_streams,.metadata_changed=ext_metadata_changed,
    .write=write_ext2,.mkdir=mkdir_ext2,.hardlink=hardlink_ext,.symlink=symlink_ext,.unlink=unlink_ext2,.rmdir=rmdir_ext2,.rename=rename_ext2,
    .replace=replace_ext2,.replace_empty_directory=true
};

const struct fs_driver ext4_driver={
    .name="ext4",.removable_writes=true,.filesystem=SRV_MOUNT_EXT4,.slots=SRV_MOUNT_VOLUME_MAX,
    .local_access=ext4_local_access,
    .volume=describe_ext4,.probe=probe_ext4,.mount=mount_ext4,.unmount=unmount_classic,.statfs=stat_classic,.streams=&read_streams,.metadata_changed=ext_metadata_changed,
    .write=write_ext2,.mkdir=mkdir_ext2,.hardlink=hardlink_ext,.symlink=symlink_ext,.unlink=unlink_ext2,.rmdir=rmdir_ext2,.rename=rename_ext2,
    .replace=replace_ext2,.replace_empty_directory=true
};
