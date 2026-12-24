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

bool usb_media_requested(void) { return requested; }

uint32_t usb_media_safe_removals(void) { return safe_removals; }

static bool equal(const char *a,const char *b) {
    while(*a && *a==*b) {a++;b++;}
    return *a==*b;
}

static bool checked_mount(struct removable *m) {
    return m->view==&m->checked && m->root && m->root->sync_view==m->view;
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
    bool writable=driver->removable_writes && usb_storage_enable_volume_writes(d);
    if(!fs_mount_block(driver,m->path,d,FS_REMOVABLE)) {
        if(writable)usb_storage_disable_volume_writes(d);
        return false;
    }
    m->view=d;
    m->state=fs_is_writable(m->path)?SRV_USB_RW:SRV_USB_RO;
    if(m->state==SRV_USB_RO && writable)usb_storage_disable_volume_writes(d);
    return true;
}

#ifdef SRVROS_USB_WRITE_TRIAL
#include "../diagnostics/usb_write_trial.inc"
#endif

void usb_media_insert(struct block_device *root) {
    if(!root || !block_device_online(root) || !block_claim_available(root,NULL) ||
       sequence==UINT32_MAX)return;
    struct removable *m=NULL;
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++) {
        if(media[i].root==root)return;
        if(!media[i].root && !m)m=&media[i];
    }
    if(!m)return;
    *m=(struct removable){.root=root,.generation=++sequence,.path="/usb"};
    unsigned digits=1;
    for(unsigned n=sequence;n>=10;n/=10)digits++;
    for(unsigned n=sequence;n;n/=10)m->path[3+digits--]='0'+n%10;
    bool partitioned=false;
    for(unsigned i=0;i<BLOCK_MAX_DEVICES && !m->view;i++) {
        struct block_device *d=block_device_at(i);
        if(!d || d==root || block_parent(d)!=root)continue;
        partitioned=true;
        candidate(m,d);
    }
    if(!partitioned)candidate(m,root);
    if(!m->view)m->state=SRV_USB_UNSUPPORTED;
    console_printf("usb-media: inserted %s path=%s state=%u\n",root->name,m->path,(uint64_t)m->state);
#ifdef SRVROS_USB_WRITE_TRIAL
    usb_write_trial(m);
#endif
}

bool usb_media_remove(struct block_device *root) {
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++) {
        struct removable *m=&media[i];
        if(m->root!=root)continue;
        if(m->state==SRV_USB_SAFE)safe_removals++;
        m->state=0;
        if(m->view && !fs_unmount(m->path))return false;
        m->view=NULL;
        if(m->checked.used && !usb_storage_checked_close(&m->checked))return false;
        console_printf("usb-media: removed %s\n",m->path);
        *m=(struct removable){0};
    }
    return block_claims_retired(root);
}

void usb_media_service(void) {
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++) {
        struct removable *m=&media[i];
        if(m->state!=SRV_USB_EJECTING || !block_device_online(m->root))continue;
        /* The checked view already holds an exclusive whole-disk lease. */
        bool checked=checked_mount(m);
        if((!checked && !block_claim_available(m->root,m->view)) || process_has_open_vfs_prefix(m->path)) {
            m->state=SRV_USB_BUSY;
        } else if(checked ? !usb_storage_checked_verify(m->view) :
                  m->view->write && (!m->root->flush || !m->root->flush(m->root))) {
            m->state=SRV_USB_ERROR;
        } else if(!fs_unmount(m->path)) {
            m->state=SRV_USB_BUSY;
        } else {
            bool closed=checked ? usb_storage_checked_close(m->view) :
                                usb_storage_disable_volume_writes(m->view);
            m->state=closed?SRV_USB_SAFE:SRV_USB_ERROR;
            m->view=NULL;
        }
        console_printf("usb-media: eject %s state=%u\n",m->path,(uint64_t)m->state);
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
    if(!m->state || !block_device_online(m->root))return generation?SRV_ERR_INVAL:0;
    if(checked_mount(m) && m->view->offline)m->state=SRV_USB_ERROR;
    if(generation) {
        if(generation!=m->generation || !m->view)return SRV_ERR_INVAL;
        m->state=SRV_USB_EJECTING;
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
