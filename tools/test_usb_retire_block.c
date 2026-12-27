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
static uint64_t media_claim,partition_claims[SRV_USB_VOLUMES];
static bool partitions;
static const char *busy_stream,*refuse_unmount;
bool fs_stream_busy(const char *path,bool subtree) {
    assert(subtree);
    return busy_stream && !strcmp(path,busy_stream);
}
static unsigned slot_of(const char *path) {
    for(unsigned i=0;i<SRV_USB_VOLUMES;i++)
        if(!strcmp(media[i].path,path))return i;
    abort();
}
bool process_has_open_vfs_prefix(const char *path) { (void)path;return open_file; }
static struct fs_driver fixture_driver={.name="exfat",.removable_writes=true};
const struct fs_driver *fs_probe(struct block_device *device) {
    uint8_t sig[8];
    return block_read(device,3,sig,sizeof sig) && !memcmp(sig,"EXFAT   ",8) ? &fixture_driver : NULL;
}
bool fs_mount_block(const struct fs_driver *driver,const char *path,struct block_device *device,enum fs_admission policy) {
    assert(driver==&fixture_driver && policy==FS_REMOVABLE);

    if(!driver->removable_writes) assert(!device->write && !device->flush);
    if(partitions) {
        unsigned i=slot_of(path);
        assert(!partition_claims[i] && device->write);
        partition_claims[i]=block_claim_mount(device);
        return partition_claims[i]!=0;
    }
    assert(!media_claim && !strncmp(path,"/usb",4));
    media_claim=block_claim_mount(device);
    return media_claim!=0;
}
bool fs_unmount(const char *path) {
    if(partitions) {
        unsigned i=slot_of(path);
        if(fs_stream_busy(path,true) || path==refuse_unmount)return false;
        assert(usb_media_managed(path) && block_claim_release(partition_claims[i]));
        partition_claims[i]=0;
        return true;
    }
    assert(media_claim && usb_media_managed(path));
    if(open_file)return false;
    assert(block_claim_release(media_claim));
    media_claim=0;
    return true;
}
bool fs_is_writable(const char *path) { return partitions ? slot_of(path)!=1 : fixture_driver.removable_writes; }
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

static void test_partitions(void) {
    struct usb_storage s={.sector_size=512,.sectors=16};
    struct block_device *root=block_register("multi",512,16,cached_read,NULL,&s);
    assert(root);
    s.block=root;
    struct block_cache_entry *entry=cache_get(root,0);
    assert(entry);
    memset(entry->data,0,512);
    entry->data[510]=0x55;entry->data[511]=0xaa;
    for(unsigned i=0;i<4;i++) {
        uint8_t *p=entry->data+446+i*16;
        p[4]=7;p[8]=1+3*i;p[12]=3;
        struct block_cache_entry *v=cache_get(root,p[8]);
        assert(v);
        if(i!=1)memcpy(v->data+3,"EXFAT   ",8);
    }
    assert(block_register_mbr_partitions(root)==4);
    root->read=read_blocks;
    partitions=fixture_driver.removable_writes=true;
    unsigned base=sequence,removed=usb_media_safe_removals();
    usb_media_insert(root);
    usb_media_insert(root);
    assert(sequence==base+3);
    struct block_device *one=media[0].view,*ro=media[1].view,*two=media[2].view;
    assert(one && ro && two && one->write && !ro->write && two->write && root->write);
    assert(one->backing_offset==512 && ro->backing_offset==7*512 && two->backing_offset==10*512);
    assert(media[0].state==SRV_USB_RW && media[1].state==SRV_USB_RO && media[2].state==SRV_USB_RW);
    assert(!block_claim_raw(root,NULL) && !usb_storage_disable_volume_writes(one));
    assert(!usb_storage_enable_volume_writes(one));
    struct block_device gap={.used=true,.block_size=512,.block_count=1,.backing=root};
    root->flush=media_flush;
    flushes=0;
    for(unsigned pass=0;pass<3;pass++) {
        uint64_t claim=pass==0?block_claim_raw(&gap,NULL):pass==1?block_claim_mount(&gap):0;
        if(pass<2)assert(claim);
        else busy_stream=media[2].path;
        assert(usb_media_eject(media[0].path));
        assert(media[2].state==SRV_USB_EJECTING);
        usb_media_service();
        for(unsigned i=0;i<3;i++)assert(media[i].state==SRV_USB_BUSY && partition_claims[i]);
        assert(!flushes);
        if(claim)assert(block_claim_release(claim));
        busy_stream=NULL;
    }
    flush_ok=false;
    assert(usb_media_eject(media[1].path));
    usb_media_service();
    assert(flushes==1 && one->write && two->write);
    for(unsigned i=0;i<3;i++)assert(media[i].state==SRV_USB_ERROR && partition_claims[i]);
    flush_ok=true;
    assert(usb_media_eject(media[2].path));
    usb_media_service();
    assert(flushes==2 && !root->write && !one->write && !two->write);
    for(unsigned i=0;i<3;i++)assert(media[i].state==SRV_USB_SAFE && !partition_claims[i]);
    assert(usb_media_remove(root) && usb_media_safe_removals()==removed+1);
    usb_media_insert(root);
    assert(sequence==base+6 && usb_media_control(1,base+2)<0);
    root->flush=media_flush;
    refuse_unmount=media[1].path;
    assert(usb_media_eject(media[0].path));
    usb_media_service();
    assert(!usb_media_control(0,0) && !partition_claims[0]);
    assert(media[1].state==SRV_USB_BUSY && media[2].state==SRV_USB_BUSY);
    refuse_unmount=NULL;
    assert(usb_media_finish() && usb_media_remove(root) && usb_media_safe_removals()==removed+2);
    usb_media_insert(root);
    busy_stream=media[1].path;
    block_invalidate(root);
    assert(!usb_media_remove(root) && !partition_claims[0] && partition_claims[1] && !partition_claims[2]);
    assert(!usb_media_control(1,0) && !block_claims_retired(root));
    busy_stream=NULL;
    assert(usb_media_remove(root) && usb_media_safe_removals()==removed+2);
    assert(usb_storage_retire(&s) && block_release_removable(root));
    puts("usb-media: PASS sibling RW/RO/RW, skipped partition, foreign claims, busy, retry, stale requests and removal");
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
    test_partitions();
    puts("usb-retire-block: PASS offline cache/aliases, saved callbacks, claims, healthy cache and global flush refusal");
}
