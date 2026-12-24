#include <srvros/fs_driver.h>
#include <srvros/usb_media.h>
#include <srvros/console.h>
#include <srvros/process.h>
#include <srvros/syscall_numbers.h>
#include <srvros/usb_storage.h>

/* Publication and mount changes run under the storage owner. The syscall
 * only reads scalar state or queues a generation-checked eject request. */
struct removable {
    struct block_device *root,*view;
    struct block_device checked;
    uint32_t generation,state;
    char path[16];
};
static struct removable media[SRV_USB_VOLUMES];
static uint32_t sequence, safe_removals;
static bool requested;
static struct block_device *publishing;

bool usb_media_requested(void) { return requested; }

uint32_t usb_media_safe_removals(void) { return safe_removals; }

static bool equal(const char *a,const char *b) {
    while(*a && *a==*b) {a++;b++;}
    return *a==*b;
}

static bool checked_mount(struct removable *m) {
    return m->view==&m->checked && m->root && m->root->sync_view==m->view;
}

static unsigned mounted_views(struct block_device *root,struct block_device **views) {
    unsigned count=0;
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++)
        if(media[i].root==root && media[i].view)views[count++]=media[i].view;
    return count;
}

static bool volume_writes(struct removable *m,struct block_device *d,bool enable) {
    if(d==m->root)return enable?usb_storage_enable_volume_writes(d):usb_storage_disable_volume_writes(d);
    struct block_device *views[SRV_USB_VOLUMES];
    unsigned n=mounted_views(m->root,views);
    return usb_storage_partition_writes(d,enable,views,n);
}

static bool candidate(struct removable *m,struct block_device *d) {
    const struct fs_driver *driver=fs_probe(d);
    if(!driver)return false;
    if(d==m->root && driver->removable_writes && equal(driver->name,"fat12") &&
       usb_storage_checked_open(d,&m->checked)) {
        if(fs_mount_block(driver,m->path,&m->checked,FS_REMOVABLE)) {
            m->view=&m->checked;
            m->state=fs_is_writable(m->path)?SRV_USB_RW:SRV_USB_RO;
            if(m->state==SRV_USB_RO)m->view->write=NULL;
            else console_printf("usb-checked: mounted %s sectors=%u readback only, no hardware flush\n",
                                m->path,m->view->block_count);
            return true;
        }
        if(!usb_storage_checked_close(&m->checked))return false;
    }
    bool writable=driver->removable_writes && volume_writes(m,d,true);
    if(!fs_mount_block(driver,m->path,d,FS_REMOVABLE)) {
        if(writable)volume_writes(m,d,false);
        return false;
    }
    m->view=d;
    m->state=fs_is_writable(m->path)?SRV_USB_RW:SRV_USB_RO;
    if(m->state==SRV_USB_RO && writable)volume_writes(m,d,false);
    return true;
}

#ifdef SRVROS_USB_WRITE_TRIAL
#include "../diagnostics/usb_write_trial.inc"
#endif

/* Allocate a path only for a mounted volume, or one unsupported disk.
 * Never reuse a published number, even when a table slot is recycled. */
static struct removable *reserve_volume(struct block_device *root) {
    if(sequence==UINT32_MAX)return NULL;
    struct removable *m=NULL;
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++)
        if(!media[i].root) {m=&media[i];break;}
    if(!m)return NULL;
    *m=(struct removable){.root=root,.generation=sequence+1,.path="/usb"};
    unsigned digits=1;
    for(unsigned n=m->generation;n>=10;n/=10)digits++;
    for(unsigned n=m->generation;n;n/=10)m->path[3+digits--]='0'+n%10;
    return m;
}

void usb_media_insert(struct block_device *root) {
    if(!root || publishing || !block_device_online(root) || !block_claim_available(root,NULL))return;
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++)if(media[i].root==root)return;
    publishing=root;
    struct removable *first=NULL,*m=NULL;
    bool partitioned=false;
    for(unsigned i=0;i<BLOCK_MAX_DEVICES;i++) {
        struct block_device *d=block_device_at(i);
        if(!d || d==root || block_parent(d)!=root)continue;
        partitioned=true;
        if(!m)m=reserve_volume(root);
        if(!m) {
            console_printf("usb-media: volume limit on %s\n",root->name);
            break;
        }
        if(!candidate(m,d))continue;
        sequence=m->generation;
        if(!first)first=m;
        m=NULL;
    }
    if(!partitioned) {
        m=reserve_volume(root);
        if(m)candidate(m,root);
    }
    if(m) {
        if(first)*m=(struct removable){0};
        else {
            if(!m->view)m->state=SRV_USB_UNSUPPORTED;
            sequence=m->generation;
            first=m;
        }
    }
    publishing=NULL;
    if(!first)return;
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++)
        if(media[i].root==root)
            console_printf("usb-media: inserted %s path=%s state=%u\n",root->name,media[i].path,(uint64_t)media[i].state);
#ifdef SRVROS_USB_WRITE_TRIAL
    usb_write_trial(first);
#endif
}

bool usb_media_remove(struct block_device *root) {
    if(!root)return false;
    bool safe=false,done=true;
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++) {
        if(media[i].root!=root)continue;
        safe|=media[i].state==SRV_USB_SAFE;
        media[i].state=0;
    }
    if(safe)safe_removals++;
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++) {
        struct removable *m=&media[i];
        if(m->root!=root)continue;
        if(m->view && !fs_unmount(m->path)) {done=false;continue;}
        m->view=NULL;
        if(m->checked.used && !usb_storage_checked_close(&m->checked)) {done=false;continue;}
        console_printf("usb-media: removed %s\n",m->path);
        *m=(struct removable){0};
    }
    return done && block_claims_retired(root);
}

/* Safe removal describes a physical drive. Check every sibling before
 * flushing or unpublishing any of them. A checked lease is whole-disk. */
static unsigned eject_drive(struct block_device *root) {
    struct block_device *views[SRV_USB_VOLUMES];
    unsigned count=mounted_views(root,views);
    bool checked=count==1 && root->sync_view==views[0];
    if(!checked && !block_claim_group_available(root,views,count))return SRV_USB_BUSY;
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++) {
        struct removable *m=&media[i];
        if(m->root==root && m->view &&
           (process_has_open_vfs_prefix(m->path) || fs_stream_busy(m->path,true)))return SRV_USB_BUSY;
    }
    if(checked) {
        if(!usb_storage_checked_verify(views[0]))return SRV_USB_ERROR;
    } else if(root->write && (!root->flush || !root->flush(root)))return SRV_USB_ERROR;
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++) {
        struct removable *m=&media[i];
        if(m->root!=root || !m->view)continue;
        if(!fs_unmount(m->path))return SRV_USB_BUSY;
        m->view=NULL;
    }
    bool closed=checked ? usb_storage_checked_close(views[0]) : usb_storage_disable_volume_writes(root);
    return closed?SRV_USB_SAFE:SRV_USB_ERROR;
}

static void drive_state(struct block_device *root,unsigned state) {
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++) {
        struct removable *m=&media[i];
        if(m->root!=root)continue;
        /* A late unmount refusal can follow a successful sibling close.
         * Hide the detached path until a retry has closed the drive. */
        m->state=(!m->view && (state==SRV_USB_BUSY || state==SRV_USB_EJECTING))?0:state;
    }
}

void usb_media_service(void) {
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++) {
        struct removable *m=&media[i];
        if(m->state!=SRV_USB_EJECTING || !block_device_online(m->root))continue;
        unsigned state=eject_drive(m->root);
        drive_state(m->root,state);
        for(unsigned j=0;j<SRV_USB_VOLUMES;j++)
            if(media[j].root==m->root)
                console_printf("usb-media: eject %s state=%u\n",media[j].path,(uint64_t)media[j].state);
    }
}

/* Called by the hot-plug worker under the storage owner after Home
 * clients have closed. The workspace is never in this registry. */
bool usb_media_finish(void) {
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++)
        if(media[i].view)media[i].state=SRV_USB_EJECTING;
    usb_media_service();
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++)
        if(media[i].view || media[i].state==SRV_USB_ERROR)return false;
    return true;
}

int64_t usb_media_control(uint64_t index,uint64_t generation) {
    if(index>=SRV_USB_VOLUMES)return SRV_ERR_INVAL;
    if(!generation)requested=true;
    struct removable *m=&media[index];
    if(!m->state || m->root==publishing || !block_device_online(m->root))return generation?SRV_ERR_INVAL:0;
    if(checked_mount(m) && m->view->offline)m->state=SRV_USB_ERROR;
    if(generation) {
        if(generation!=m->generation || !m->view)return SRV_ERR_INVAL;
        drive_state(m->root,SRV_USB_EJECTING);
    }
    return ((int64_t)m->generation<<8)|m->state;
}

bool usb_media_managed(const char *path) {
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++)
        if(media[i].view && equal(path,media[i].path))return true;
    return false;
}

bool usb_media_eject(const char *path) {
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++)
        if(media[i].root && equal(path,media[i].path))
            return usb_media_control(i,media[i].generation)>0;
    return false;
}

/* A stop screen must not request discovery or dereference a retired root. */
static void report_trial(void) {
#ifdef SRVROS_USB_WRITE_TRIAL
    console_printf("usb-trial: step=%s format=%s verified=%u inserted=%u\n",
        trial_step,trial_format,(uint64_t)trial_verified,(uint64_t)sequence);
#endif
}

void usb_media_report(void) {
    report_trial();
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++)
        if(media[i].root)console_printf("usb-state: path=%s state=%u\n",media[i].path,(uint64_t)media[i].state);
}

void usb_media_print(void) {
    requested=true;
    report_trial();
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++)
        if(media[i].root)console_printf("usb-media: %s path=%s state=%u\n",
            media[i].root->name,media[i].path,(uint64_t)media[i].state);
}
