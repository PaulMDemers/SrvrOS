#include <srvros/fs_driver.h>
/* Actual block/cache/claim + USB retirement; no controller emulation needed. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
static uint64_t block_test_irq_save(void) { return 0; }
static void block_test_irq_restore(uint64_t f) { (void)f; }
static uint64_t usb_test_irq_save(void) { return 0; }
static void usb_test_irq_restore(uint64_t f) { (void)f; }
#define SRVROS_BLOCK_HOST_TEST
#define SRVROS_BLOCK_CLAIM_HOST_TEST
#define SRVROS_USB_STORAGE_HOST_TEST
#include <stdlib.h>
void *kmalloc(size_t n) { return malloc(n); }
void kfree(void *p) { free(p); }
#include "../kernel/src/block.c"
#include "../kernel/src/block_claim.c"
#include "../kernel/src/drivers/usb_storage.c"
static unsigned reads;
bool scheduler_io_begin(void) { return false; }
bool scheduler_io_active(void) { return false; }
bool scheduler_io_yield(void) { return false; }
void scheduler_io_end(void) { abort(); }
void scheduler_io_checkpoint(void) { abort(); }
bool timer_reference_ready(void) { return false; }
uint64_t timer_monotonic_us(void) { return 0; }
void latency_usb(uint64_t bytes,uint8_t opcode) { (void)bytes;(void)opcode; }
void console_printf(const char *format,...) { (void)format; }
static bool cached_read(struct block_device *d,uint64_t o,void *b,uint64_t n) {
    (void)d;(void)o;reads++;memset(b,0x5a,n);return true;
}
#include "../kernel/src/usb_media.c"

/* Exercise the real publication and eject state machine. Only the upper
 * filesystem and transport flush are substituted here. */
static bool open_file,flush_ok;
static unsigned flushes;
static uint64_t media_claim;
bool process_has_open_vfs_prefix(const char *path) { (void)path;return open_file; }
static struct fs_driver fixture_driver={.name="exfat",.removable_writes=true};
const struct fs_driver *fs_probe(struct block_device *device) {
    uint8_t sig[8];
    return block_read(device,3,sig,sizeof sig) && !memcmp(sig,"EXFAT   ",8) ? &fixture_driver : NULL;
}
bool fs_mount_block(const struct fs_driver *driver,const char *path,struct block_device *device,enum fs_admission policy) {
    assert(driver==&fixture_driver && policy==FS_REMOVABLE);

    if(!driver->removable_writes) assert(!device->write && !device->flush);
    assert(!media_claim && !strncmp(path,"/usb",4));
    media_claim=block_claim_mount(device);
    return media_claim!=0;
}
bool fs_unmount(const char *path) {
    assert(media_claim && usb_media_managed(path));
    if(open_file)return false;
    assert(block_claim_release(media_claim));
    media_claim=0;
    return true;
}
bool fs_is_writable(const char *path) { (void)path;return fixture_driver.removable_writes; }
static bool media_flush(struct block_device *d) { (void)d;flushes++;return flush_ok; }

static void test_eject(void) {
    struct usb_storage storage={.sector_size=512,.sectors=16};
    struct block_device *d=block_register("stick",512,16,cached_read,NULL,&storage);
    assert(d);
    storage.block=d;
    struct block_cache_entry *entry=cache_get(d,0);
    assert(entry);
    memcpy(entry->data+3,"EXFAT   ",8);
    d->read=read_blocks;
    usb_media_insert(d);
    usb_media_report();
    assert(!usb_media_requested() && !flushes && media_claim);
    assert(usb_media_control(0,0)==(1<<8|SRV_USB_RW));
    assert(usb_media_control(SRV_USB_VOLUMES,0)<0 && usb_media_control(0,2)<0);
    d->flush=media_flush;
    open_file=true;
    assert(usb_media_eject("/usb1"));
    usb_media_service();
    assert(usb_media_control(0,0)==(1<<8|SRV_USB_BUSY) && media_claim && !flushes);
    open_file=false;
    assert(usb_media_eject("/usb1"));
    usb_media_service();
    usb_media_report();
    assert(usb_media_control(0,0)==(1<<8|SRV_USB_ERROR) && media_claim && flushes==1);
    flush_ok=true;
    assert(usb_media_eject("/usb1"));
    usb_media_service();
    assert(usb_media_control(0,0)==(1<<8|SRV_USB_SAFE) && !media_claim && flushes==2);
    assert(!d->write && !d->flush && !usb_media_eject("/usb1"));
    assert(usb_media_remove(d) && usb_media_safe_removals()==1);
    usb_media_insert(d);
    assert(usb_media_control(0,0)==(2<<8|SRV_USB_RW) && usb_media_control(0,1)<0);
    d->flush=media_flush;
    open_file=true;assert(!usb_media_finish() && media_claim);
    open_file=false;assert(usb_media_finish() && !media_claim);
    assert(usb_media_finish());
    assert(usb_media_remove(d) && !d->write);
    fixture_driver.removable_writes=false;
    usb_media_insert(d);
    assert(usb_media_control(0,0)==(3<<8|SRV_USB_RO) && !d->write && !d->flush);
    open_file=true;
    block_invalidate(d);
    assert(!usb_media_remove(d) && !usb_media_control(0,0) && media_claim);
    open_file=false;
    assert(usb_media_remove(d) && !media_claim && flushes==3 && usb_media_safe_removals()==2);
    assert(usb_storage_retire(&storage) && block_release_removable(d));
    puts("usb-media: PASS busy, flush error, retry, stale eject and open removal");
}

/* Exercise the lease and failure paths with one cached and one direct
 * observation. The separate BOT fixture covers probe and actual writes. */
static void test_checked_eject(void) {
    struct block_device *root=block_register("small",512,983040,cached_read,NULL,NULL);
    assert(root);
    struct removable *m=&media[0];
    *m=(struct removable){.root=root,.generation=++sequence,.state=SRV_USB_RW,.path="/usb4"};
    struct checked_volume *c=calloc(1,sizeof *c);
    assert(c);
    struct block_device *v=&m->checked;
    *v=(struct block_device){.used=true,.name=root->name,.backing=root,.block_count=2880,
        .block_size=512,.read=checked_read,.write=checked_write,.flush=checked_checkpoint,.private_data=c};
    c->claim=block_claim_raw(root,v);
    assert(c->claim && !block_claim_mount(root));
    root->sync_view=m->view=v;
    media_claim=block_claim_mount(v);
    assert(media_claim && !usb_storage_checked_close(v));
    uint8_t data[512];
    assert(block_read(v,512,data,sizeof data));
    c->state[1]=2;
    memcpy(c->expected[1],data,512);
    assert(block_flush_all() && c->checks==1 && c->state[1]==1);
    open_file=true;
    assert(usb_media_eject(m->path));
    usb_media_service();
    assert(m->state==SRV_USB_BUSY && c->checks==1);
    open_file=false;
    c->expected[1][11]^=1;
    assert(!usb_media_finish() && m->state==SRV_USB_ERROR && v->offline);
    assert(!block_read(v,512,data,sizeof data) && !block_flush_all());
    assert(!usb_media_finish() && media_claim && !block_claims_retired(root));
    block_invalidate(root);
    assert(usb_media_remove(root) && !root->sync_view && block_claims_retired(root));
    assert(!media_claim && !v->used);
    puts("usb-checked: PASS exclusive mount, global sync, busy eject, late mismatch and unplug");
}

int main(void) {
    block_init();
    struct usb_storage storage={.sector_size=512,.sectors=16};
    struct block_device *root=block_register("usb-retired",512,16,cached_read,NULL,&storage);
    struct block_device *healthy=block_register("healthy",512,16,cached_read,NULL,NULL);
    assert(root && healthy);storage.block=root;
    uint8_t buffer[512];assert(block_read(root,0,buffer,sizeof(buffer)) && reads==1);
    assert(block_read(healthy,0,buffer,sizeof(buffer)) && reads==2);
    root->read=read_blocks;root->write=write_blocks;root->flush=flush;
    block_read_fn old_read=root->read;block_write_fn old_write=root->write;block_flush_fn old_flush=root->flush;
    struct block_device alias={.used=true,.block_size=512,.block_count=16,.backing=root,.read=cached_read};
    uint64_t claim=block_claim_mount(root);assert(claim);
    storage.busy=true;assert(!usb_storage_retire(&storage));storage.busy=false;
    assert(usb_storage_retire(&storage) && usb_storage_is_device(root));
    assert(root->used && !root->private_data && root->offline && root->block_count==16);
    memset(buffer,0xcc,sizeof(buffer));
    assert(!block_read(root,0,buffer,sizeof(buffer)) && !block_read(&alias,0,buffer,sizeof(buffer)));
    assert(!old_read(root,0,buffer,sizeof(buffer)) && !old_write(root,0,buffer,sizeof(buffer)) && !old_flush(root));
    for(unsigned i=0;i<sizeof(buffer);i++)assert(buffer[i]==0xcc);
    /* Do not turn uncertain writable storage into an apparent read-only medium. */
    assert(!block_flush_all() && !usb_storage_disable_volume_writes(root));
    assert(block_read(healthy,0,buffer,sizeof(buffer)) && reads==2);
    assert(!block_release_removable(root));
    assert(block_claim_release(claim) && !block_claim_release(claim));
    assert(usb_storage_retire(&storage) && !block_flush_all());
    assert(block_release_removable(root));
    for(unsigned cycle=0;cycle<128;cycle++) {
        struct usb_storage next={0};
        next.block=block_register("usb0",512,16,cached_read,NULL,&next);
        assert(next.block && block_find("healthy")==healthy);
        assert(!block_release_removable(next.block));
        assert(usb_storage_retire(&next) && block_release_removable(next.block));
        assert(!block_find("usb0") && block_device_at(0)==healthy && !block_device_at(1));
    }
    assert(block_read(healthy,0,buffer,sizeof(buffer)) && reads==2);
    test_eject();
    test_checked_eject();
    puts("usb-retire-block: PASS offline cache/aliases, saved callbacks, claims, healthy cache and global flush refusal");
}
