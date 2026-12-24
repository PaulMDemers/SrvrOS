/* FAT12/16/32. Validate the allocation graph before publishing any VFS
 * nodes. Only explicit writable mounts may replay a pending journal. */
#include <srvros/block.h>
#include <srvros/console.h>
#include <srvros/fs_driver.h>
#include <srvros/heap.h>
#include <srvros/mount_snapshot.h>
#include <srvros/process.h>
#include <srvros/vfs.h>
#include <srvros/vfs_namespace.h>
#ifdef SRVROS_EXFAT_HOST_TEST
/* Standalone exFAT tools link the registry without the process namespace. */
#pragma weak vfs_namespace_set_spelling
#endif
#include "guard.h"

#define TABLE_LIMIT (16u*1024*1024)
#define NODE_LIMIT 4096u
#define SLOT_LIMIT 65536u
#define READ_LIMIT (64u*1024*1024)

struct layout {
    bool journaled;
    unsigned bits,unit,clusters,roots,root,media,sector,reserved,copies;
    uint64_t table,mirror,table_bytes,fixed,data;
};
struct entry {
    struct entry *next;
    struct volume *volume;
    uint32_t first,size;
    const struct entry *parent;
    uint64_t slot;
    uint8_t raw[32];
    bool directory;
    unsigned lfn,scanned;
    uint64_t fragments[20];
    char path[];
};
struct volume {
    struct block_device *device;
    struct layout g;
    uint64_t claim;
    const char *name;
    unsigned bits,nodes,files,free,active,spare_slots;
    bool ready,writable,failed,pending;
    struct fat_journal *journal;
    uint8_t *table,*seen,*changed;
    uint8_t label[11];
    struct entry *head,*tail;
    char path[sizeof(((struct fs_info *)0)->mountpoint)];
};
static struct volume mounts[SRV_MOUNT_VOLUME_MAX];

static uint32_t le16(const uint8_t *p) { return p[0] | ((uint32_t)p[1]<<8); }
static uint32_t le32(const uint8_t *p) { return le16(p) | (le16(p+2)<<16); }
static bool power2(unsigned n) { return n && !(n&(n-1)); }
static unsigned length(const char *s) { unsigned n=0;while(s[n]) n++;return n; }
static void copy(char *out,const char *s) { while((*out++=*s++)) {} }
static bool under(const char *s,const char *root) {
    while(*root && *root==*s) { root++;s++; }
    return !*root && (!*s || *s=='/');
}

/* Read fields explicitly. BPB fields are unaligned and the type label
 * is advisory. All device offsets below are bytes relative to the view. */
static enum fs_probe_result geometry(struct block_device *d,struct layout *g) {
    uint8_t boot[512];
    uint64_t bytes=block_device_size(d);
    if(bytes<sizeof boot) return FS_NO_MATCH;
    if(!block_read(d,0,boot,sizeof boot)) return FS_PROBE_ERROR;
    if(le16(boot+510)!=0xaa55 || (boot[0]!=0xe9 && !(boot[0]==0xeb && boot[2]==0x90)))
        return FS_NO_MATCH;
    unsigned sector=le16(boot+11),spc=boot[13],reserved=le16(boot+14),copies=boot[16];
    unsigned roots=le16(boot+17),media=boot[21],small=le16(boot+22);
    uint64_t total=le16(boot+19),fat=small?small:le32(boot+36);
    if(!total) total=le32(boot+32);
    if(!power2(sector) || sector<512 || sector>4096 || !power2(spc) || spc>128 ||
       sector*spc>65536 || !reserved || !copies || copies>2 || !fat ||
       (media!=0xf0 && media<0xf8) || total>bytes/sector) return FS_NO_MATCH;
    uint64_t fixed=reserved+copies*fat, data=fixed+(roots*32u+sector-1)/sector;
    if(data>=total) return FS_NO_MATCH;
    uint64_t clusters=(total-data)/spc;
    unsigned bits=clusters<4085?12:clusters<65525?16:32;
    uint64_t needed=((clusters+2)*bits+7)/8;
    if(!clusters || clusters>=0xffffff0 || needed>fat*sector) return FS_NO_MATCH;
    unsigned root=0,active=0;
    bool mirror=copies==2;
    if(bits==32) {
        unsigned flags=le16(boot+40);
        root=le32(boot+44);
        if(roots || small || le16(boot+42) || root<2 || root>clusters+1) return FS_NO_MATCH;
        if(flags&128) { active=flags&15;mirror=false; }
        if(active>=copies) return FS_NO_MATCH;
    } else if(!small || !roots) return FS_NO_MATCH;
    unsigned tag=0;
    while(tag<8 && boot[3+tag]=="SRVRJ001"[tag]) tag++;
    *g=(struct layout){
        .journaled=tag==8,.copies=copies,
        .bits=bits,.sector=sector,.reserved=reserved,.unit=sector*spc,.clusters=clusters,.media=media,
        .table=(reserved+active*fat)*sector,.mirror=mirror?(reserved+fat)*sector:0,
        .table_bytes=needed,.roots=roots,.root=root,.fixed=fixed*sector,.data=data*sector
    };
    return FS_MATCH;
}

static unsigned link_at(const struct volume *v,unsigned c) {
    const uint8_t *p=v->table;
    switch(v->bits) {
        case 12: return (le16(p+c+c/2)>>(c&1?4:0))&0xfff;
        case 16: return le16(p+2*c);
        default: return le32(p+4*c)&0xfffffff;
    }
}
static uint64_t offset(const struct volume *v,unsigned c) {
    return v->g.data+(uint64_t)(c-2)*v->g.unit;
}
static bool metadata_read(struct volume *,uint64_t,uint8_t *,unsigned);
static bool load_table(struct volume *v,uint8_t *scratch) {
    const struct layout *g=&v->g;
    if(g->table_bytes>TABLE_LIMIT) return false;
    v->table=kmalloc(g->table_bytes);
    v->seen=kcalloc((g->clusters+7)/8,1);
    if(!v->table || !v->seen) return false;
    for(uint64_t i=0;i<g->table_bytes;) {
        unsigned n=g->table_bytes-i>4096?4096:g->table_bytes-i;
        if(!metadata_read(v,g->table+i,v->table+i,n)) return false;
        if(g->mirror) {
            if(!metadata_read(v,g->mirror+i,scratch,n)) return false;
            for(unsigned j=0;j<n;j++) if(scratch[j]!=v->table[i+j]) return false;
        }
        i+=n;
    }
    unsigned mask=v->bits==12?0xfff:v->bits==16?0xffff:0xfffffff;
    unsigned reserved=v->bits==12?mask:mask>>2;
    if(link_at(v,0)!=((mask&~255u)|g->media) || (link_at(v,1)&reserved)!=reserved) return false;
    for(unsigned i=2;i<=g->clusters+1;i++) if(!link_at(v,i)) v->free++;
    return true;
}

/* A single ownership bitmap detects loops, cross-links and directory
 * cycles. Reject missing/extra clusters for nonempty regular files. */
static bool claim_chain(struct volume *v,const struct entry *e) {
    if(!e->directory && !e->size) return !e->first;
    unsigned limit=v->bits==12?0xff0:v->bits==16?0xfff0:0xffffff0;
    unsigned c=e->first,count=0;
    for(;;) {
        if(c<2 || c>=limit || c>v->g.clusters+1) return false;
        unsigned bit=c-2,mask=1u<<(bit%8);
        if(v->seen[bit/8]&mask) return false;
        v->seen[bit/8]|=mask;
        count++;
        c=link_at(v,c);
        if(c>=limit+8) break;
    }
    return e->directory || count==1+(e->size-1)/v->g.unit;
}

static bool valid_char(unsigned c) {
    return c>=32 && c!=127 && c!='"' && c!='*' && c!='/' && c!=':' && c!='<' &&
           c!='>' && c!='?' && c!='\\' && c!='|';
}
#include "fat_fold.inc"

/* The mountpoint itself remains byte-exact. */
static struct entry *find_entry(struct volume *v,const char *path) {
    if(!under(path,v->path)) return NULL;
    for(struct entry *e=v->head;e;e=e->next)
        if(same_name(e->path,path)) return e;
    return NULL;
}
static const char *fat_spelling(const char *path) {
    for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++) {
        struct volume *v=mounts+i;
        if(!v->ready) continue;
        struct entry *e=find_entry(v,path);
        if(e) return e->path;
    }
    return NULL;
}

/* Canonicalize an existing entry, or just the parent for creation and
 * case-only moves. A folded match can be longer than the original input. */
static bool canonical_spelling(char *path,size_t capacity,const char *from) {
    for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++) {
        struct volume *v=mounts+i;
        if(!v->ready || !under(path,v->path)) continue;
        unsigned n=length(path),at=n;
        while(at && path[at-1]!='/') at--;
        if(n-at>SRV_NAME_MAX) return false;
        const struct entry *e=find_entry(v,path);
        if(e && (!from || !same_name(e->path,from))) {
            if(length(e->path)>=capacity) return false;
            copy(path,e->path);
            return true;
        }
        if(at<=1) return true;
        path[at-1]=0;
        const struct entry *parent=find_entry(v,path);
        path[at-1]='/';
        if(!parent) return true;
        unsigned base=length(parent->path);
        if(base+1+n-at>=capacity || base+1+n-at>=SRV_PATH_MAX) return false;
        char leaf[SRV_NAME_MAX+1];
        copy(leaf,path+at);copy(path,parent->path);path[base]='/';copy(path+base+1,leaf);
        return true;
    }
    return true;
}

struct long_name {
    uint16_t chars[260];
    unsigned left,slots,sum;
    uint64_t offsets[20];
};
static const unsigned positions[]={1,3,5,7,9,14,16,18,20,22,24,28,30};
static void fragment(struct long_name *l,const uint8_t *d,uint64_t pos) {
    unsigned n=d[0]&63;
    if(d[0]&64) { l->slots=l->left=n;l->sum=d[13]; }
    if((d[0]&128) || !n || n>20 || n!=l->left || d[13]!=l->sum || d[12] || le16(d+26)) {
        l->slots=l->left=0;return;
    }
    l->offsets[l->slots-n]=pos;
    l->left--;
    for(unsigned i=0;i<13;i++) l->chars[(n-1)*13+i]=le16(d+positions[i]);
}
static uint8_t alias_sum(const uint8_t *d) {
    uint8_t sum=0;
    for(unsigned i=0;i<11;i++) sum=((sum>>1)|(sum<<7))+d[i];
    return sum;
}
static bool decode_long(const struct long_name *l,const uint8_t *d,char *out) {
    if(!l->slots || l->left) return false;
    if(alias_sum(d)!=l->sum) return false;
    unsigned n=0;
    for(unsigned i=0;i<13*l->slots;i++) {
        unsigned c=l->chars[i];
        if(!c) {
            for(i++;i<13*l->slots;i++) if(l->chars[i]!=0xffff) return false;
            break;
        }
        if(i>=255 || c==0xffff || !valid_char(c)) return false;
        if(c>=0xd800 && c<=0xdfff) {
            if(c>=0xdc00 || ++i>=13*l->slots || i>=255) return false;
            unsigned lo=l->chars[i];
            if(lo<0xdc00 || lo>=0xe000) return false;
            c=0x10000+((c-0xd800)<<10)+(lo-0xdc00);
        }
        unsigned bytes=c<128?1:c<2048?2:c<65536?3:4;
        if(n+bytes>SRV_NAME_MAX) return false;
        if(bytes==1) out[n++]=c;
        else {
            out[n++]=(bytes==2?0xc0:bytes==3?0xe0:0xf0)|(c>>(6*(bytes-1)));
            while(--bytes) out[n++]=0x80|((c>>(6*(bytes-1)))&63);
        }
    }
    out[n]=0;
    return n && out[n-1]!='.' && out[n-1]!=' ';
}

static bool short_name(const uint8_t *d,char *out) {
    unsigned n=0;
    for(unsigned start=0;start<=8;start+=8) {
        unsigned end=start?11:8;
        while(end>start && d[end-1]==' ') end--;
        if(end==start) { if(!start) return false;break; }
        if(start) out[n++]='.';
        for(unsigned i=start;i<end;i++) {
            unsigned c=d[i];
            if(c>127 || c=='.' || !valid_char(c)) return false;
            out[n++]=d[12]&(start?16:8)?lower(c):c;
        }
    }
    out[n]=0;
    return true;
}

static bool add(struct volume *v,const struct entry *parent,const char *name,
                bool directory,uint32_t first,uint32_t size) {
    unsigned prefix=parent?length(parent->path)+1:0,n=prefix+length(name);
    if(n>=SRV_PATH_MAX || v->nodes>=NODE_LIMIT || (directory && size)) return false;
    struct entry *e=kmalloc(sizeof(*e)+(v->writable?SRV_PATH_MAX:n+1));
    if(!e) return false;
    *e=(struct entry){.volume=v,.parent=parent,.first=first,.size=size,.directory=directory};
    if(parent) { copy(e->path,parent->path);e->path[prefix-1]='/'; }
    copy(e->path+prefix,name);
    for(struct entry *p=v->head;p;p=p->next)
        if(p->parent==parent && same_name(p->path+prefix,name)) { kfree(e);return false; }
    if((parent || first) && !claim_chain(v,e)) { kfree(e);return false; }
    if(v->tail) v->tail->next=e;
    else v->head=e;
    v->tail=e;
    v->nodes++;
    if(!directory) v->files++;
    return true;
}

static bool scan_directory(struct volume *v,struct entry *dir,uint8_t *buf,unsigned *budget) {
    bool strict=v->writable || v->pending;
    struct long_name l={0};
    char name[SRV_NAME_MAX+1];
    unsigned c=dir->first;
    for(;;) {
        uint64_t pos=c?offset(v,c):v->g.fixed;
        unsigned remaining=c?v->g.unit:v->g.roots*32;
        while(remaining) {
            unsigned n=remaining>4096?4096:remaining;
            if(!metadata_read(v,pos,buf,n)) return false;
            for(unsigned i=0;i<n;i+=32) {
                uint8_t *d=buf+i;
                if(!*budget) return false;
                (*budget)--;dir->scanned++;
                if(strict && dir->parent && pos==offset(v,dir->first) && i<64) {
                    if(d[0]!='.' || d[1]!=(i?'.':' ') || d[2]!=' ' ||
                       !(d[11]&16) || (d[11]&8)) return false;
                }
                if(strict && l.slots && (!d[0] || d[0]==0xe5 ||
                   (d[11]==15 && (d[0]&64)))) return false;
                if(!d[0]) return true;
                if(d[0]==0xe5) { l.slots=l.left=0;continue; }
                if(d[11]==15) {
                    fragment(&l,d,pos+i);
                    if(strict && !l.slots) return false;
                    continue;
                }
                unsigned has_lfn=l.slots;
                bool long_ok=decode_long(&l,d,name);
                if(strict && has_lfn && !long_ok) return false;
                l.slots=l.left=0;
                uint32_t first=le16(d+26);
                if(v->bits==32) first|=(uint32_t)le16(d+20)<<16;
                if(strict && (d[11]&0xc0)) return false;
                if(d[11]&8) {
                    if(strict && (dir->parent || has_lfn || (d[11]&16) ||
                                       first || le32(d+28) || v->label[0])) return false;
                    for(unsigned j=0;j<11;j++) v->label[j]=d[j];
                    continue;
                }
                if(d[0]=='.' && (d[1]==' ' || (d[1]=='.' && d[2]==' '))) {
                    if(strict) {
                        if(!dir->parent || has_lfn || !(d[11]&16) || le32(d+28)) return false;
                        unsigned up=dir->parent->parent?dir->parent->first:0;
                        if(pos+i!=offset(v,dir->first)+(d[1]=='.'?32:0)) return false;
                        if(first!=(d[1]=='.'?up:dir->first)) return false;
                        for(unsigned j=2;j<11;j++) if(d[j]!=' ') return false;
                    }
                    continue;
                }
                if(!long_ok && !short_name(d,name)) return false;
                if(!add(v,dir,name,(d[11]&16)!=0,first,le32(d+28))) return false;
                v->tail->slot=pos+i;
                v->tail->lfn=long_ok?has_lfn:0;
                for(unsigned j=0;j<v->tail->lfn;j++) v->tail->fragments[j]=l.offsets[j];
                for(unsigned j=0;j<32;j++) v->tail->raw[j]=d[j];
            }
            remaining-=n;pos+=n;
        }
        if(!c) break;
        c=link_at(v,c);
        if(c>v->g.clusters+1) break; /* Already validated EOC. */
    }
    return !strict || !l.slots;
}

static bool same_file(const struct entry *a,const struct entry *b) { return a==b; }
static bool read_range(const struct entry *e,uint8_t *out,unsigned pos,unsigned count,
                       unsigned *index,unsigned *cluster) {
    struct volume *v=e->volume;
    unsigned unit=v->g.unit;
    if(!*cluster || pos/unit<*index) { *cluster=e->first;*index=0; }
    while(count) {
        while(*index<pos/unit) {
            if(*cluster<2 || *cluster>v->g.clusters+1) return false;
            *cluster=link_at(v,*cluster);(*index)++;
        }
        unsigned within=pos%unit,n=unit-within;
        if(n>count) n=count;
        if(*cluster<2 || *cluster>v->g.clusters+1 ||
           !block_read(v->device,offset(v,*cluster)+within,out,n)) return false;
        out+=n;pos+=n;count-=n;
    }
    return true;
}
static bool read_all(const struct vfs_node *node,const uint8_t **data,uint64_t *size) {
    struct fs_scope scope;
    if(!data || !size || !fs_scope_enter(&scope)) return false;
    const struct entry *e=node->private_data;
    struct volume *v=e->volume;
    bool ok=v->ready && !v->failed && !v->active && block_device_online(v->device) && e->size<=READ_LIMIT;
    if(ok) {
        v->active++;
        uint8_t *out=kmalloc(e->size?e->size:1);
        ok=out!=NULL;
        unsigned index=0,cluster=0;
        if(ok) ok=read_range(e,out,0,e->size,&index,&cluster);
        if(ok) { *data=out;*size=e->size; }
        else kfree(out);
        v->active--;
    }
    fs_scope_leave(&scope);
    return ok;
}
#define VOLUME_STREAM_WRITES
#include "read_stream.inc"
static void release(const struct vfs_node *node,const uint8_t *data) {
    (void)node;kfree((void *)data);
}
static void discard(struct volume *v) {
    while(v->head) {
        struct entry *e=v->head;
        v->head=e->next;kfree(e);
    }
    kfree(v->journal);
    kfree(v->table);kfree(v->seen);kfree(v->changed);
    if(v->claim) (void)block_claim_release(v->claim);
    *v=(struct volume){0};
}

#include "fat_write.inc"

static bool publish(struct volume *v) {
    /* Unregistering a failed or retired mount must never remove prior nodes. */
    for(uint64_t i=0;i<vfs_count();i++) {
        const struct vfs_node *node=vfs_node_at(i);
        if(under(node->path,v->path) ||
           (node->type!=VFS_NODE_DIRECTORY && under(v->path,node->path))) return false;
    }
    if(!vfs_reserve_nodes(v->nodes)) return false;
    bool pending=v->pending;
    if(!journal_recover(v)) return false;
    const struct vfs_metadata directory={.mode=VFS_MODE_IFDIR|(v->writable?0755:0555),.nlink=2};
    for(struct entry *e=v->head;e;e=e->next) {
        bool ok=e->directory ? vfs_register_directory_with_metadata(e->path,&directory) :
            publish_file(e);
        if(!ok) { vfs_unregister_prefix(v->path);return false; }
    }
    fs_bind_vfs();
    vfs_set_spelling_resolver(fat_spelling);
#ifdef SRVROS_EXFAT_HOST_TEST
    if(vfs_namespace_set_spelling)
#endif
        vfs_namespace_set_spelling(canonical_spelling);
    if(v->g.journaled || v->journal)
        console_printf("%s: %s journal=%s\n",v->name,v->path,
            !pending?"clean":v->writable?"replayed":"pending-read-only");
    v->ready=true;
    return true;
}

#define FAT_REMOVABLE_WRITES(bits) ((bits)==12 || (bits)==32)

static bool mount_attempt(const char *path,struct block_device *d,unsigned bits,
                          const char *name,enum fs_admission policy,bool try_writes) {
    bool ok=false;
    for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++) {
        struct volume *v=&mounts[i];
        if(v->device) continue;
        *v=(struct volume){.device=d,.name=name,.bits=bits,.claim=block_claim_mount(d)};
        v->writable=policy==FS_REQUIRE_WRITE || (try_writes && transport(v));
        copy(v->path,path);
        uint8_t *scratch=kmalloc(4096);
        ok=v->claim && scratch && geometry(d,&v->g)==FS_MATCH && v->g.bits==bits &&
           journal_open(v,scratch);
        /* Discovery must never replay a transaction. Only explicit writable
         * admission may commit the validated overlay back to the medium. */
        if(policy==FS_REMOVABLE && v->pending) v->writable=false;
        if(ok) ok=load_table(v,scratch) && add(v,NULL,path,true,v->g.root,0);
        /* A pending read-only view gets the same bounded directory walk
         * and strict allocation checks as writable admission. */
        unsigned budget=SLOT_LIMIT;
        for(struct entry *e=v->head;ok && e;e=e->next)
            if(e->directory) ok=scan_directory(v,e,scratch,&budget);
        v->spare_slots=budget;
        if(ok && (v->writable || v->pending)) ok=admit_writes(v,scratch);
        kfree(scratch);
        if(ok && v->writable && !v->g.journaled && v->journal) {
            /* Reuse ownership bits to track this transaction's retirements. */
            for(unsigned b=0;b<(v->g.clusters+7)/8;b++) v->seen[b]=0;
        } else { kfree(v->seen);v->seen=NULL; }
        if(ok) ok=block_device_online(d) && publish(v);
        if(!ok) discard(v);
        break;
    }
    return ok;
}

static bool mount_fat(const char *path,struct block_device *d,enum fs_admission policy,
                      unsigned bits,const char *name) {
    if(policy!=FS_NORMAL && policy!=FS_REMOVABLE && policy!=FS_REQUIRE_WRITE) return false;
    if(length(path)>=sizeof mounts[0].path) return false;
    struct fs_scope scope;
    if(!fs_scope_enter(&scope)) return false;
    bool automatic=policy==FS_REMOVABLE && FAT_REMOVABLE_WRITES(bits);
    bool ok=mount_attempt(path,d,bits,name,policy,automatic);
    /* A removable mount can still offer a read-only view. Discard all
     * writable state before re-scanning with the read-only name rules. */
    if(!ok && automatic && block_device_online(d))
        ok=mount_attempt(path,d,bits,name,policy,false);
    fs_scope_leave(&scope);
    return ok;
}

static bool unmount_fat(const char *path) {
    struct fs_scope scope;
    if(!fs_scope_enter(&scope)) return false;
    bool ok=false;
    for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++) {
        struct volume *v=&mounts[i];
        if(!v->ready || v->active || !under(path,v->path) || length(path)!=length(v->path)) continue;
        if(reader_busy(path,true) || process_has_open_vfs_prefix(path)) break;
        v->ready=false;
        vfs_unregister_prefix(path);
        discard(v);ok=true;break;
    }
    fs_scope_leave(&scope);
    return ok;
}

static bool stat_fat(const char *path,struct fs_info *info) {
    for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++) {
        struct volume *v=&mounts[i];
        if(!v->ready || !under(path,v->path)) continue;
        if(v->failed || v->active) return false;
        *info=(struct fs_info){.block_size=v->g.unit,.blocks=v->g.clusters,
            .blocks_free=v->free,.blocks_available=can_write(v)?v->free:0,.files=v->files};
        copy(info->filesystem,v->name);copy(info->mountpoint,v->path);
        return true;
    }
    return false;
}

static bool describe(unsigned bits,unsigned i,struct fs_volume *out) {
    if(i>=SRV_MOUNT_VOLUME_MAX || mounts[i].bits!=bits) return false;
    struct volume *v=&mounts[i];
    *out=(struct fs_volume){.path=v->path,.source=v->device->name,.ready=v->ready,
        .files=v->files,.allocation_unit=v->g.unit,.writable=can_write(v)};
    return true;
}
static enum fs_probe_result identify(unsigned bits,struct block_device *d) {
    struct layout g;
    enum fs_probe_result r=geometry(d,&g);
    return r==FS_MATCH && g.bits!=bits ? FS_NO_MATCH : r;
}

/* Separate IDs and explicit type checks, shared slot and allocation budget. */
#define FAT_DRIVER(N) \
    static bool volume##N(unsigned i,struct fs_volume *v) { return describe(N,i,v); } \
    static enum fs_probe_result probe##N(struct block_device *d) { return identify(N,d); } \
    static bool mount##N(const char *path,struct block_device *d,enum fs_admission policy) { \
        return mount_fat(path,d,policy,N,"fat" #N); \
    } \
    const struct fs_driver fat##N##_driver={ \
        .removable_writes=FAT_REMOVABLE_WRITES(N), \
        .name="fat" #N,.filesystem=SRV_MOUNT_FAT##N,.slots=SRV_MOUNT_VOLUME_MAX, \
        .volume=volume##N,.probe=probe##N,.mount=mount##N,.unmount=unmount_fat,.statfs=stat_fat,.streams=&read_streams, \
        .replace=replace_fat,.replace_empty_directory=true, \
        .write=write_fat,.unlink=unlink_fat,.mkdir=mkdir_fat,.rmdir=rmdir_fat,.rename=rename_fat \
    }
FAT_DRIVER(12);
FAT_DRIVER(16);
FAT_DRIVER(32);
