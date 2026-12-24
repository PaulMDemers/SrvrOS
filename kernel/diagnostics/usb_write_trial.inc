/* Linked only into the write trial. The hotplug owner serializes this
 * check before callers can open the third volume. No raw writes. */
#include <srvros/initramfs.h>
#include <srvros/workspace.h>
#include <srvros/vfs.h>

bool usb_trial_no_sync(struct block_device *);
struct block_device *usb_trial_open(struct block_device *);
bool usb_trial_close(struct block_device *);

struct trial_target {
    bool checked,no_sync;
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
        if(!m->view || !m->root || m->generation!=i+1 ||
           workspace_references_disk(m->root) || block_parent(m->view)!=m->root ||
           m->root->block_size!=512 || m->view->block_size!=512 ||
           !block_claim_available(m->root,m->view) ||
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
           m->root->block_count!=trial_u32(spec+4) || m->view->block_count!=trial_u32(spec+8) ||
           m->view->backing_offset!=(k?1048576:0))return false;
        struct trial_target *t=&targets[k];
        t->media=m;t->driver=driver;
        t->checked=k==0 && m->root==m->view && m->root->block_count==983040 &&
            boot[19]==0x40 && boot[20]==11 && trial_u32(boot+32)==2880;
        t->no_sync=t->checked && usb_trial_no_sync(m->root);
        if(t->no_sync) {
            if(m->state!=SRV_USB_RO || fs_is_writable(m->path))return false;
        } else if(m->state!=SRV_USB_RW || !m->root->flush || !fs_is_writable(m->path))return false;
        char *p=trial_copy(t->file,m->path);
        *p++='/';
        for(unsigned j=0;j<12;j++)*p++=request[j];
        *p=0;
        trial_step="existing";
        if(vfs_lookup(t->file))return false;
    }
    return true;
}

/* Never expose an unsynchronized writable disk to Files. Mount the
 * restricted view for just this one creation under the hotplug owner,
 * then remount the original device with its original permissions. */
static bool trial_checked_file(struct trial_target *t,const uint8_t *data,uint64_t size) {
    struct removable *m=t->media;
    if(!fs_unmount(m->path))return false;
    struct block_device *v=usb_trial_open(m->root);
    bool mounted=v && fs_mount_block(t->driver,m->path,v,FS_REMOVABLE);
    bool ok=mounted && fs_is_writable(m->path) && !vfs_lookup(t->file) &&
        fs_write_file(t->file,data,size) && v->flush(v);
    if(mounted && !fs_unmount(m->path))ok=false;
    if(v && !usb_trial_close(v))ok=false;
    block_forget(m->root);
    if(!fs_mount_block(t->driver,m->path,m->root,FS_REMOVABLE)) {
        m->view=NULL;
        m->state=SRV_USB_ERROR;
        return false;
    }
    return ok && fs_is_writable(m->path)==!t->no_sync;
}

static bool trial_one(struct trial_target *t) {
    struct removable *m=t->media;
    struct block_device *d=m->view;
    char payload[64];
    char *p=trial_copy(payload,"SrvrOS USB write check ");
    p=trial_copy(p,t->driver->name);
    *p++=' ';
    p=trial_copy(p,t->file+6); /* /usb1/ through /usb3/ */
    *p++='\n';
    uint64_t length=p-payload;
    trial_format=t->driver->name;
    trial_step="write";
    console_printf("usb-write: start %s %s\n",t->driver->name,t->file);
    if(!block_device_online(d) || vfs_lookup(t->file))return false;
    if(t->checked) {
        trial_step="checked-write";
        if(!trial_checked_file(t,(const uint8_t *)payload,length))return false;
    } else {
        if(!fs_is_writable(m->path) ||
           !fs_write_file(t->file,(const uint8_t *)payload,length))return false;
        trial_step="flush";
        if(!m->root->flush(m->root))return false;
        trial_step="unmount";
        if(!fs_unmount(m->path))return false;
        trial_step="remount";
        block_forget(m->root);
        if(!fs_mount_block(t->driver,m->path,d,FS_REMOVABLE)) {
            m->view=NULL;
            m->state=SRV_USB_ERROR;
            usb_storage_disable_volume_writes(d);
            return false;
        }
        if(!fs_is_writable(m->path)) {m->state=SRV_USB_RO;return false;}
    }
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

static void usb_write_trial(void) {
    if(sequence!=3 || !workspace_active())return;
    trial_step="request";
    const struct initramfs_file *file=initramfs_find("/cfg/usb-write-trial.bin");
    if(!file || file->size!=48)return;
    const uint8_t *request=file->data;
    for(unsigned i=0;i<12;i++) {
        char c=request[i];
        if(i<2 || i>=8) {if(c!="SR000000.TXT"[i])return;}
        else if(!((c>='0' && c<='9') || (c>='A' && c<='F')))return;
    }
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
            continue;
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
