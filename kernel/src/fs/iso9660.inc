/* Explicit primary-volume ISO 9660 data mounts. A hybrid USB device may
 * retain a CD001 signature even after repartitioning, so never claim it
 * during automatic probing. Ignore optional alternate name namespaces. */
#include <srvros/block.h>
#include <srvros/mount_snapshot.h>
#include <srvros/heap.h>
#include <srvros/process.h>
#include <srvros/vfs.h>
#include "guard.h"

#define ISO_UNIT 2048u
#define ISO_DIR_LIMIT (16u*1024*1024)
struct entry {
    struct volume *volume;
    struct entry *next,*parent;
    unsigned block,size;
    bool directory;
    char path[];
};
struct volume {
    struct vfs_inode_space vfs_inodes;
    struct block_device *device;
    uint64_t claim;
    bool ready,active,failed;
    unsigned blocks,nodes,files,dirs;
    struct entry *head,*tail;
    char path[sizeof(((struct fs_info *)0)->mountpoint)];
};
static struct volume iso_mounts[SRV_MOUNT_VOLUME_MAX];
static bool under(const char *p,const char *prefix) {
    while(*prefix && *p==*prefix) { p++;prefix++; }
    return !*prefix && (!*p || *p=='/');
}
static unsigned iso_length(const char *p) { unsigned n=0;while(p[n]) n++;return n; }
static void iso_copy(char *d,const char *s) { while((*d++=*s++)) {} }
static unsigned iso_number(const uint8_t *p,unsigned width) {
    unsigned n=0;
    for(unsigned i=0;i<width;i++) {
        if(p[i]!=p[2*width-i-1]) return 0;
        n|=(unsigned)p[i]<<(8*i);
    }
    return n;
}
static bool iso_record(struct volume *v,const uint8_t *p,unsigned left) {
    if(left<34 || p[0]<34 || p[0]>left || p[1] || !p[32] ||
       p[32]+33u>p[0] || (p[25]&~3u) || p[26] || p[27] || iso_number(p+28,2)!=1) return false;
    unsigned block=iso_number(p+2,4),size=iso_number(p+10,4);
    if(!size) for(unsigned k=10;k<18;k++) if(p[k]) return false;
    return block>=17 && block<v->blocks && size<=(uint64_t)(v->blocks-block)*ISO_UNIT &&
        (!(p[25]&2) || (size && !(size%ISO_UNIT)));
}
static bool iso_add(struct volume *v,struct entry *parent,const uint8_t *p) {
    const char *base=parent?parent->path:v->path;
    unsigned at=iso_length(base),len=parent?p[32]:0;
    const uint8_t *name=p+33;
    bool dir=p[25]&2;
    if(parent && !dir) {
        if(len>2 && name[len-2]==';' && name[len-1]=='1') len-=2;
        if(len && name[len-1]=='.') len--;
    }
    unsigned total=at+(parent?len+1:0);
    if(total>=SRV_PATH_MAX || v->nodes>=4096 || (parent && (!len ||
       (len==1 && name[0]=='.') || (len==2 && name[0]=='.' && name[1]=='.')))) return false;
    for(unsigned i=0;i<len;i++) if(name[i]<32 || name[i]>126 || name[i]=='/' || name[i]==';') return false;
    struct entry *e=kcalloc(1,sizeof(*e)+total+1);
    if(!e) return false;
    e->volume=v;e->directory=dir;e->parent=parent?parent:e;
    e->block=iso_number(p+2,4);e->size=iso_number(p+10,4);
    iso_copy(e->path,base);
    if(parent) e->path[at++]='/';
    for(unsigned i=0;i<len;i++) e->path[at+i]=name[i];
    for(struct entry *a=v->head;a;a=a->next) {
        if((dir && a->directory && e->block==a->block) ||
           (under(e->path,a->path) && iso_length(a->path)==total)) { kfree(e);return false; }
    }
    if(dir) {
        if(e->size>ISO_DIR_LIMIT-v->dirs) { kfree(e);return false; }
        v->dirs+=e->size;
    } else v->files++;
    if(v->tail) v->tail->next=e; else v->head=e;
    v->tail=e;v->nodes++;
    return true;
}
static bool iso_walk(struct volume *v,uint8_t *buf) {
    for(unsigned b=16;b<48;b++) {
        if(!block_read(v->device,(uint64_t)b*ISO_UNIT,buf,ISO_UNIT) ||
           buf[1]!='C' || buf[2]!='D' || buf[3]!='0' || buf[4]!='0' || buf[5]!='1' || buf[6]!=1)
            return false;
        if(buf[0]==255) { if(!v->head || b>=v->blocks) return false;break; }
        if(b==47) return false;
        if(buf[0]!=1) continue;
        v->blocks=iso_number(buf+80,4);
        const uint8_t *root=buf+156;
        if(v->head || (uint64_t)v->blocks*ISO_UNIT>block_device_size(v->device) ||
           iso_number(buf+120,2)!=1 || iso_number(buf+124,2)!=1 || iso_number(buf+128,2)!=ISO_UNIT ||
           !iso_record(v,root,34) || !(root[25]&2) || root[32]!=1 || root[33] || !iso_add(v,NULL,root)) return false;
    }
    for(struct entry *d=v->head;d;d=d->next) {
        if(!d->directory) continue;
        unsigned dots=0;
        for(unsigned i=0;i<d->size/ISO_UNIT;i++) {
            if(!block_read(v->device,((uint64_t)d->block+i)*ISO_UNIT,buf,ISO_UNIT)) return false;
            for(unsigned pos=0;pos<ISO_UNIT && buf[pos];pos+=buf[pos]) {
                const uint8_t *p=buf+pos;
                if(!iso_record(v,p,ISO_UNIT-pos)) return false;
                if(dots<2) {
                    struct entry *ref=dots?d->parent:d;
                    if(p[32]!=1 || p[33]!=dots || !(p[25]&2) ||
                       iso_number(p+2,4)!=ref->block || iso_number(p+10,4)!=ref->size) return false;
                    dots++;
                } else if(!iso_add(v,d,p)) return false;
            }
        }
        if(dots!=2) return false;
    }
    return true;
}
static bool same_file(const struct entry *a,const struct entry *b) { return a==b; }
static bool read_range(const struct entry *e,uint8_t *out,unsigned pos,unsigned count,
                       unsigned *index,unsigned *cluster) {
    (void)index;(void)cluster;
    return block_read(e->volume->device,(uint64_t)e->block*ISO_UNIT+pos,out,count);
}
static bool read_all(const struct vfs_node *node,const uint8_t **data,uint64_t *size) {
    struct fs_scope scope;
    if(!data || !size || !fs_scope_enter(&scope)) return false;
    const struct entry *e=node->private_data;
    struct volume *v=e->volume;
    bool ok=false;
    if(v->ready && !v->active && block_device_online(v->device) && e->size<=64u*1024*1024) {
        v->active=true;
        uint8_t *out=kmalloc(e->size?e->size:1);
        ok=out && (!e->size || read_range(e,out,0,e->size,NULL,NULL));
        if(ok) { *data=out;*size=e->size; } else kfree(out);
        v->active=false;
    }
    fs_scope_leave(&scope);
    return ok;
}
#include "read_stream.inc"
static void iso_release(const struct vfs_node *node,const uint8_t *p) { (void)node;kfree((void *)p); }
static void iso_discard(struct volume *v) {
    while(v->head) { struct entry *e=v->head;v->head=e->next;kfree(e); }
    if(v->claim) (void)block_claim_release(v->claim);
    *v=(struct volume){0};
}
static bool iso_mount(const char *path,struct block_device *device,enum fs_admission policy) {
    if(policy!=FS_NORMAL || iso_length(path)>=sizeof iso_mounts[0].path) return false;
    struct fs_scope scope;
    if(!fs_scope_enter(&scope)) return false;
    bool ok=false;
    for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++) {
        struct volume *v=iso_mounts+i;
        if(v->device) continue;
        *v=(struct volume){.device=device,.claim=block_claim_mount(device)};
        iso_copy(v->path,path);
        uint8_t *buf=kmalloc(ISO_UNIT);
        ok=v->claim && buf && iso_walk(v,buf) && block_device_online(device);
        kfree(buf);
        for(unsigned j=0;ok && j<vfs_count();j++) {
            const struct vfs_node *n=vfs_node_at(j);
            if(under(n->path,path) || (n->type!=VFS_NODE_DIRECTORY && under(path,n->path))) ok=false;
        }
        if(ok && vfs_reserve_nodes(v->nodes)) {
            fs_bind_vfs();
            struct vfs_metadata dir={.mode=VFS_MODE_IFDIR|0555,.nlink=2};
            for(struct entry *e=v->head;ok && e;e=e->next)
                ok=e->directory?vfs_register_directory_with_metadata(e->path,&dir):
                    vfs_register_readonly_file(e->path,e->size,e,read_all,iso_release);
            if(!ok) vfs_unregister_prefix(path);
        } else ok=false;
        if(ok) v->ready=true; else iso_discard(v);
        break;
    }
    fs_scope_leave(&scope);
    return ok;
}
static bool iso_unmount(const char *path) {
    struct fs_scope scope;
    if(!fs_scope_enter(&scope)) return false;
    bool ok=false;
    for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++) {
        struct volume *v=iso_mounts+i;
        if(!v->ready || v->active || !under(path,v->path) || !under(v->path,path)) continue;
        if(!reader_busy(path,true) && !process_has_open_vfs_prefix(path)) {
            v->ready=false;vfs_unregister_prefix(path);iso_discard(v);ok=true;
        }
        break;
    }
    fs_scope_leave(&scope);
    return ok;
}
static bool iso_volume(unsigned i,struct fs_volume *out) {
    if(i>=SRV_MOUNT_VOLUME_MAX || !iso_mounts[i].device) return false;
    struct volume *v=iso_mounts+i;
    *out=(struct fs_volume){.inodes=&v->vfs_inodes,.path=v->path,.source=v->device->name,.ready=v->ready,
        .files=v->files,.allocation_unit=ISO_UNIT};
    return true;
}
static bool iso_stat(const char *path,struct fs_info *out) {
    for(unsigned i=0;i<SRV_MOUNT_VOLUME_MAX;i++) {
        struct volume *v=iso_mounts+i;
        if(!v->ready || !under(path,v->path)) continue;
        *out=(struct fs_info){.block_size=ISO_UNIT,.blocks=v->blocks,.files=v->files};
        iso_copy(out->filesystem,"iso9660");iso_copy(out->mountpoint,v->path);return true;
    }
    return false;
}
static const struct fs_driver iso_driver={
    .name="iso9660",.filesystem=SRV_MOUNT_ISO9660,.slots=SRV_MOUNT_VOLUME_MAX,
    .volume=iso_volume,.mount=iso_mount,.unmount=iso_unmount,.statfs=iso_stat,.streams=&read_streams
};
