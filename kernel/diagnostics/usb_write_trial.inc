/* Linked only into the write trial. The hotplug owner serializes this
 * check before callers can open the newly inserted volume. No raw writes. */
#include <srvros/initramfs.h>
#include <srvros/workspace.h>
#include <srvros/vfs.h>

struct trial_target {
    bool no_sync;
    struct removable *media;
    const struct fs_driver *driver;
    char file[32];
};

/* Only retain scalar progress and static names. On a failed shutdown
 * the device may already be offline and the workspace log unavailable. */
static const char *trial_step="waiting",*trial_format="none";
static unsigned trial_verified;

static uint32_t trial_u32(const uint8_t *p) {
    return p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}

static char *trial_copy(char *out,const char *in) {
    while(*in)*out++=*in++;
    *out=0;
    return out;
}

/* Request order is FAT12, FAT32, exFAT. Match both physical and logical
 * sector counts and the on-disk volume ID, independent of enumeration. */
static bool trial_select(struct trial_target targets[3],const uint8_t *request) {
    static const char *const formats[]={"fat12","fat32","exfat"};
    static const unsigned offsets[]={39,67,100};
    uint8_t boot[512];
    for(unsigned i=0;i<3;i++) {
        struct removable *m=&media[i];
        trial_format="unknown";
        trial_step="mount";
        bool checked=checked_mount(m);
        if(!m->view || !m->root || m->generation!=i+1 ||
           workspace_references_disk(m->root) || (!checked && block_parent(m->view)!=m->root) ||
           m->root->block_size!=512 || m->view->block_size!=512 ||
           (!checked && !block_claim_available(m->root,m->view)) ||
           process_has_open_vfs_prefix(m->path) || !block_read(m->view,0,boot,sizeof boot))return false;
        trial_step="filesystem";
        const struct fs_driver *driver=fs_probe(m->view);
        unsigned k=0;
        while(k<3 && driver!=fs_driver_named(formats[k]))k++;
        if(!driver || k==3 || targets[k].media)return false;
        trial_format=formats[k];
        trial_step="identity";
        const uint8_t *spec=request+12+12*k;
        if(trial_u32(boot+offsets[k])!=trial_u32(spec) ||
           m->root->block_count!=trial_u32(spec+4) ||
           (checked?m->root:m->view)->block_count!=trial_u32(spec+8) ||
           m->view->backing_offset!=(k?1048576:0))return false;
        struct trial_target *t=&targets[k];
        t->media=m;t->driver=driver;
        t->no_sync=checked;
        if((checked && k!=0) || m->state!=SRV_USB_RW ||
           !(checked?m->view:m->root)->flush || !fs_is_writable(m->path))return false;
        char *p=trial_copy(t->file,m->path);
        *p++='/';
        for(unsigned j=0;j<12;j++)*p++=request[j];
        *p=0;
        trial_step="existing";
        if(vfs_lookup(t->file))return false;
    }
    return true;
}

static bool trial_one(struct trial_target *t) {
    struct removable *m=t->media;
    struct block_device *d=m->view;
    char payload[64];
    char *p=trial_copy(payload,"SrvrOS USB write check ");
    p=trial_copy(p,t->driver->name);
    *p++=' ';
    p=trial_copy(p,t->file+6); /* /usb1/ through /usb4/ */
    *p++='\n';
    uint64_t length=p-payload;
    trial_format=t->driver->name;
    trial_step="write";
    console_printf("usb-write: start %s %s\n",t->driver->name,t->file);
    if(!block_device_online(d) || vfs_lookup(t->file))return false;
    if(!fs_is_writable(m->path) ||
       !fs_write_file(t->file,(const uint8_t *)payload,length))return false;
    trial_step="flush";
    if(t->no_sync ? !usb_storage_checked_verify(d) : !m->root->flush(m->root))return false;
    trial_step="unmount";
    if(!fs_unmount(m->path))return false;
    trial_step="remount";
    block_forget(m->root);
    if(!fs_mount_block(t->driver,m->path,d,FS_REMOVABLE)) {
        m->view=NULL;
        m->state=SRV_USB_ERROR;
        if(t->no_sync)usb_storage_checked_close(d);
        else usb_storage_disable_volume_writes(d);
        return false;
    }
    if(!fs_is_writable(m->path)) {m->state=SRV_USB_RO;return false;}
    trial_step="readback";
    const struct vfs_node *node=vfs_lookup(t->file);
    const uint8_t *data;
    uint64_t bytes;
    if(!node || node->size!=length || !vfs_read_all(node,&data,&bytes))return false;
    bool ok=bytes==length;
    for(uint64_t j=0;ok && j<bytes;j++)ok=data[j]==(uint8_t)payload[j];
    vfs_release_data(node,data);
    if(ok)console_printf("usb-write: verified %s %s bytes=%u flush=%u remount=1\n",
                          t->driver->name,t->file,bytes,(uint64_t)!t->no_sync);
    return ok;
}

/* One disposable MBR disk. The normal media registry exposes only its
 * first readable partition. Under the same storage owner, rotate that
 * single mount through each sibling using ordinary USB admission. */
static bool trial_switch(struct removable *m,struct block_device *part) {
    if(m->view==part)return true;
    struct block_device *old=m->view;
    if(!old || !block_device_online(old) || process_has_open_vfs_prefix(m->path) ||
       !fs_unmount(m->path))return false;
    m->view=NULL;
    m->state=SRV_USB_ERROR;
    if(!usb_storage_disable_volume_writes(old))return false;
    block_forget(m->root);
    return candidate(m,part);
}

static bool trial_partitioned(struct removable *m,const uint8_t *request) {
    static const char *const types[]={"fat16","ext2","ext3","ext4"};
    struct block_device *parts[4]={0};
    struct block_device *root=m->root;
    trial_step="identity";
    if(!m->view || m->state!=SRV_USB_RW || !root->flush || checked_mount(m) ||
       workspace_references_disk(root) || !block_claim_available(root,m->view) ||
       process_has_open_vfs_prefix(m->path) || !fs_is_writable(m->path))return false;
    for(unsigned i=0;i<BLOCK_MAX_DEVICES;i++) {
        struct block_device *d=block_device_at(i);
        if(!d || d==root || block_parent(d)!=root)continue;
        unsigned k=0;
        while(k<4 && d->backing_offset!=(2048u+65536u*k)*512u)k++;
        if(k==4 || parts[k] || d->block_size!=512 || d->block_count!=65536)return false;
        parts[k]=d;
    }
    if(parts[0]!=m->view)return false;
    struct trial_target t={.media=m};
    char *p=trial_copy(t.file,m->path);
    *p++='/';
    for(unsigned j=0;j<12;j++)*p++=request[j];
    *p=0;
    /* Check all four IDs, mount modes and file absence before creating
     * even the first file. Repeat each check immediately before writing. */
    for(unsigned pass=0;pass<2;pass++)for(unsigned k=0;k<4;k++) {
        uint8_t id[16];
        trial_format=types[k];
        trial_step="identity";
        unsigned len=k?16:4;
        const uint8_t *expected=request+20+(k?4+(k-1)*16:0);
        if(!parts[k] || !block_device_online(parts[k]) ||
           !block_read(parts[k],k?1024+104:39,id,len))return false;
        for(unsigned j=0;j<len;j++)if(id[j]!=expected[j])return false;
        t.driver=fs_probe(parts[k]);
        if(!t.driver || t.driver!=fs_driver_named(types[k]))return false;
        trial_step="mount";
        if(!trial_switch(m,parts[k]) || m->state!=SRV_USB_RW ||
           !fs_is_writable(m->path) || !root->flush)return false;
        trial_step="existing";
        if(vfs_lookup(t.file))return false;
        trial_step="preflight-flush";
        if(!root->flush(root))return false;
        if(pass) {
            if(!trial_one(&t))return false;
            trial_verified++;
        }
    }
    trial_step="restore";
    if(!trial_switch(m,parts[0]) || m->state!=SRV_USB_RW)return false;
    trial_step="complete";
    console_write("usb-write: verified all four partitions\n");
    return true;
}

static void usb_write_trial(struct removable *inserted) {
    if(!workspace_active())return;
    const struct initramfs_file *file=initramfs_find("/cfg/usb-write-trial.bin");
    if(!file || (file->size!=48 && file->size!=72))return;
    const uint8_t *request=file->data;
    for(unsigned i=0;i<12;i++) {
        char c=request[i];
        if(i<2 || i>=8) {if(c!="SR000000.TXT"[i])return;}
        else if(!((c>='0' && c<='9') || (c>='A' && c<='F')))return;
    }
    if(file->size==72) {
        static bool attempted;
        if(attempted || sequence>4 || trial_u32(request+12)!=0x34525355 ||
           inserted->root->block_size!=512 ||
           inserted->root->block_count!=trial_u32(request+16))return;
        attempted=true;
        if(!trial_partitioned(inserted,request))
            console_printf("usb-write: stopped step=%s format=%s verified=%u\n",
                           trial_step,trial_format,(uint64_t)trial_verified);
        return;
    }
    if(sequence!=3)return;
    trial_step="request";
    struct trial_target targets[3]={0};
    if(!trial_select(targets,request)) {
        console_write("usb-write: refused before mutation\n");
        return;
    }
    for(unsigned i=0;i<3;i++) {
        trial_format=targets[i].driver->name;
        trial_step="preflight-flush";
        struct block_device *root=targets[i].media->root;
        if(targets[i].no_sync) {
            console_write("usb-checked: FAT12 sector readback only, no hardware flush\n");
            root=targets[i].media->view;
        }
        if(!root->flush(root)) {console_write("usb-write: flush preflight failed\n");return;}
    }
    for(unsigned i=0;i<3;i++) {
        if(!trial_one(&targets[i])) {
            console_printf("usb-write: failed %s\n",targets[i].driver->name);
            return;
        }
        trial_verified++;
    }
    trial_step="complete";
    console_write("usb-write: verified all three\n");
}
