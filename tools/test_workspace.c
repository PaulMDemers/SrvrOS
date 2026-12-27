#include <srvros/fs_driver.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define SRVROS_WORKSPACE_HOST_TEST
#define SRVROS_SELFHOST
#include "../kernel/src/workspace.c"

static unsigned hold_notifications;
void process_wait_notify(void){assert(!mount_hold.token);hold_notifications++;}
static struct block_device disks[2];
static bool image_busy;
bool workspace_image_busy(void){return image_busy;}
static bool mounted, busy_files, dirty, bad_marker, missing, flush_ok, file_sync_ok, foreign;
static unsigned count, enables, disables, flushes, depth, raw_writes, invalidations;
static unsigned file_syncs;
static bool scratch_file, extent_ok, raw_write_ok, raw_read_ok, mismatch;
static uint8_t scratch_data[4096];
uint64_t timer_monotonic_us(void){return 12345;}
uint64_t block_device_size(const struct block_device *d){return d?d->block_size*d->block_count:0;}
void block_forget(struct block_device *d){assert(d==disks);invalidations++;}
bool fs_write_file(const char *path,const uint8_t *data,uint64_t size){
    assert(mounted&&!scratch_file&&strstr(path,"battery-io-")&&size==4096);
    scratch_file=true;memcpy(scratch_data,data,4096);return true;
}
bool exfat_scratch_range(const char *path,struct block_device **d,uint64_t *off){
    assert(mounted&&scratch_file&&strstr(path,"battery-io-"));
    if(!extent_ok)return false;
    *d=disks;*off=4096;return true;
}
static bool raw_read(struct block_device *d,uint64_t off,void *data,uint64_t length){
    assert(d==disks&&off==4096&&length==4096&&!mounted&&!d->write&&!d->flush);
    memcpy(data,scratch_data,4096);if(mismatch)((uint8_t *)data)[0]^=1;return raw_read_ok;
}
static struct vfs_node dir, marker;
static const char marker_text[] = "SRVROS-WORKSPACE-V1 37d8c5d0\n";
void console_write(const char *s) { (void)s; }
void console_printf(const char *f,...) { (void)f; }
bool scheduler_io_begin(void) { if(foreign)return false; depth++;return true; }
bool scheduler_io_active(void) { return foreign || depth; }
void scheduler_io_end(void) { assert(depth);depth--; }
struct block_device *block_device_at(uint64_t i) { return i<count?&disks[i]:NULL; }
struct block_device *block_parent(struct block_device *d) { return d; }
bool usb_storage_is_device(struct block_device *d) { return d!=NULL; }
bool block_read(struct block_device *d,uint64_t offset,void *data,uint64_t length) {
    (void)d;assert(!offset && length==512);memset(data,0,length);
    uint8_t *b=data;memcpy(b+3,"EXFAT   ",8);b[510]=0x55;b[511]=0xaa;
    b[100]=0xd0;b[101]=0xc5;b[102]=0xd8;b[103]=0x37;return true;
}
static bool write_stub(struct block_device *d,uint64_t o,const void *p,uint64_t n) {
    assert(d==disks&&o==4096&&n==4096&&!mounted&&!d->write&&!d->flush);
    raw_writes++;memcpy(scratch_data,p,raw_write_ok?4096:2048);return raw_write_ok;
}
static bool flush_stub(struct block_device *d) { assert(d==disks);flushes++;return flush_ok; }
bool usb_storage_enable_volume_writes(struct block_device *d) {
    enables++;d->write=write_stub;d->flush=flush_stub;return true;
}
bool usb_storage_disable_volume_writes(struct block_device *d) {
    disables++;d->write=NULL;d->flush=NULL;return true;
}
static const struct fs_driver fixture_driver={.name="exfat"};
const struct fs_driver *fs_driver_named(const char *name) {
    assert(!strcmp(name,"exfat"));
    return &fixture_driver;
}
static const char *expected_path="/work", *expected_dir="/work/srvros-work",
    *expected_marker="/work/srvros-work/.workspace";
static unsigned deployments;
bool usb_storage_deploy(struct block_device *d,uint32_t serial,unsigned slot,bool commit) {
    assert(depth && d==disks && !active && !mounted && !d->write && !d->flush);
    assert(serial==0x37d8c5d0 && slot==2 && commit);
    deployments++;
    return true;
}
bool fs_mount_block(const struct fs_driver *driver,const char *p,struct block_device *d,enum fs_admission policy) {
    assert(driver==&fixture_driver && policy==FS_NORMAL);

    assert(!strcmp(p,expected_path) && d==disks && !mounted);mounted=true;return true;
}
bool exfat_mount_inspection(const char *p,struct block_device *d) {
    assert(!d->write && !d->flush && !mounted && !strcmp(p,"/work"));
    if(dirty)return false;
    mounted=true;return true;
}
bool fs_unmount(const char *p) { assert(!strcmp(p,expected_path) && mounted);mounted=false;return true; }
bool fs_is_writable(const char *p) { assert(!strcmp(p,expected_path));return mounted && !dirty && disks[0].write; }
const struct vfs_node *vfs_lookup(const char *p) {
    if(!mounted)return NULL;
    if(strstr(p,"battery-io-")&&scratch_file)return &marker;
    if(!strcmp(p,expected_path) || !strcmp(p,expected_dir))return &dir;
    if(!strcmp(p,expected_marker) && !missing)return &marker;
    return NULL;
}
bool vfs_read_all(const struct vfs_node *n,const uint8_t **data,uint64_t *size) {
    assert(n==&marker);*data=(const uint8_t *)(bad_marker?"INVALID-WORKSPACE-V1 37d8c5d0\n":marker_text);
    *size=sizeof(marker_text)-1;return true;
}
void vfs_release_data(const struct vfs_node *n,const uint8_t *d) { (void)n;(void)d; }
bool process_has_open_vfs_prefix(const char *p) { assert(!strcmp(p,expected_path));return busy_files; }
int64_t process_file_sync_all(void) { assert(depth);file_syncs++;return file_sync_ok?0:-1; }
static void reset(void) {
    if(scratch.claim)block_claim_release(scratch.claim);
    active=NULL;parked=NULL;failed=image_busy=false;scratch=(__typeof__(scratch)){0};memset(disks,0,sizeof(disks));
    sleep_park=(__typeof__(sleep_park)){0};
    mount_generation=hold_serial=0;mount_hold=(__typeof__(mount_hold)){0};
    count=1;enables=disables=flushes=depth=raw_writes=invalidations=file_syncs=0;
    scratch_file=mismatch=false;extent_ok=raw_write_ok=raw_read_ok=true;
    disks[0].used=true;disks[0].block_count=16;disks[0].block_size=512;disks[0].read=raw_read;
    mounted=busy_files=dirty=bad_marker=missing=foreign=false;
    flush_ok=file_sync_ok=true;
    dir=(struct vfs_node){.type=VFS_NODE_DIRECTORY};
    marker=(struct vfs_node){.type=VFS_NODE_FILE,.size=sizeof(marker_text)-1};
}
static bool cpu_parked;
bool scheduler_s3_parked(void) { return cpu_parked; }
static unsigned report_fault;
static bool write_receipt(void) {
    assert(mounted && active && disks[0].write && disks[0].flush);
    return report_fault!=1;
}
static bool verify_receipt(void) {
    assert(mounted && !active && !disks[0].write && !disks[0].flush);
    return report_fault!=2;
}
static void sleep_roundtrip(void) {
    for(report_fault=0;report_fault<3;report_fault++) {
        reset();assert(workspace_mount("37d8c5d0"));
        uint64_t before=workspace_sleep_park();
        assert(before && !workspace_sleep_commit(disks,write_receipt,verify_receipt));
        cpu_parked=true;
        assert(!workspace_sleep_commit(disks+1,write_receipt,verify_receipt));
        uint64_t after=workspace_sleep_commit(disks,write_receipt,verify_receipt);
        assert(!mounted && !active && !disks[0].write && !workspace_sleep_parked(before));
        assert(report_fault?!after:after>before && workspace_sleep_parked(after));
        cpu_parked=false;
    }
    puts("workspace-host: PASS wake receipt repark and independent readback");
    reset();
    assert(!workspace_sleep_park() && !workspace_sleep_reopen(0));
    assert(workspace_mount("37d8c5d0"));
    busy_files=true;assert(!workspace_sleep_park() && mounted);busy_files=false;
    uint64_t ticket=workspace_sleep_park();
    assert(ticket && workspace_sleep_parked(ticket) && !mounted && !active);
    assert(flushes==1 && file_syncs==1 && disables==1 && !disks[0].write && !disks[0].flush);
    assert(!workspace_mount("37d8c5d0") && !workspace_sleep_reopen(ticket+1));
    assert(!workspace_sleep_inspect(NULL,NULL) && !workspace_sleep_inspect(disks+1,NULL));
    dirty=true;assert(!workspace_sleep_inspect(disks,NULL));dirty=false;
    bad_marker=true;assert(!workspace_sleep_inspect(disks,NULL) && !mounted);bad_marker=false;
    missing=true;assert(!workspace_sleep_inspect(disks,NULL) && !mounted);missing=false;
    count=2;assert(!workspace_sleep_inspect(disks,NULL) && !mounted);count=1;
    assert(workspace_sleep_inspect(disks,NULL) && !mounted && workspace_sleep_parked(ticket));
    assert(invalidations==10 && enables==1 && !raw_writes && !disks[0].write && !disks[0].flush);
    puts("workspace-host: PASS read-only inspection, cache purge and marker rejection");
    count=2;assert(!workspace_sleep_reopen(ticket) && enables==1);count=1;
    bad_marker=true;assert(!workspace_sleep_reopen(ticket) && !mounted && enables==1);bad_marker=false;
    assert(workspace_sleep_reopen(ticket) && invalidations==13 && enables==2);
    assert(!workspace_sleep_reopen(ticket) && !workspace_sleep_parked(ticket));
    uint64_t next=workspace_sleep_park();
    assert(next>ticket && !workspace_sleep_reopen(ticket));
    disks[0].offline=true;
    assert(!workspace_sleep_parked(next) && !workspace_sleep_reopen(next) && enables==2);
    reset();assert(workspace_mount("37d8c5d0"));flush_ok=false;
    assert(!workspace_sleep_park() && !sleep_park.generation);
}

int main(void) {
    sleep_roundtrip();
    reset();
    expected_path="/out"; expected_dir="/out/srvros-work"; expected_marker="/out/srvros-work/.workspace";
    workspace_boot("srvros.developer-volume=37d8c5d0 srvros.workspace-volume=37d8c5d0");
    workspace_boot("srvros.developer-volume=37d8c5d0 srvros.slot=3");
    workspace_boot("srvros.developer-volume=37d8c5d0 srvros.slot=1 srvros.slot=2");
    assert(!active && !enables && !workspace_deploy(true));
    bad_marker=true;
    workspace_boot("srvros.slot=2 srvros.developer-volume=37d8c5d0");
    assert(!mounted && !enables);
    bad_marker=false;
    workspace_boot("srvros.slot=2 srvros.developer-volume=37d8c5d0");
    assert(mounted && !strcmp(workspace_mountpoint(),"/out") && !workspace_scratch_prepare());
    assert(!workspace_sleep_park() && mounted && !sleep_park.generation);
    busy_files=true;
    assert(!workspace_deploy(true) && !deployments && mounted);
    busy_files=false;
    assert(workspace_deploy(true) && deployments==1 && !workspace_deploy(true));
    assert(!strcmp(workspace_mountpoint(),"/work"));
    expected_path="/work"; expected_dir="/work/srvros-work"; expected_marker="/work/srvros-work/.workspace";
    reset();assert(!workspace_mount_hold_acquire()&&!workspace_mount_held());
    assert(workspace_suspend_ready());
    assert(!workspace_mount_hold_valid(0)&&!workspace_mount_hold_release(0));
    assert(workspace_mount("37d8c5d0"));
    assert(workspace_suspend_ready());
    busy_files=true;assert(!workspace_suspend_ready());busy_files=false;
    foreign=true;assert(!workspace_suspend_ready());foreign=false;
    image_busy=true;assert(!workspace_suspend_ready());image_busy=false;
    assert(workspace_suspend_ready()&&!flushes&&!disables&&mounted);
    foreign=true;assert(!workspace_mount_hold_acquire());foreign=false;
    dirty=true;assert(!workspace_mount_hold_acquire());dirty=false;
    uint64_t token=workspace_mount_hold_acquire();assert(token&&workspace_mount_held());
    assert(!workspace_suspend_ready());
    assert(workspace_mount_hold_valid(token)&&!workspace_mount_hold_acquire());
    assert(!workspace_mount_hold_valid(token+1)&&!workspace_mount_hold_release(token+1));
    assert(!workspace_unmount()&&!flushes&&!disables&&mounted);
    assert(!workspace_scratch_prepare()&&!scratch_file&&!flushes&&!disables);
    assert(!workspace_mount("37d8c5d0")&&workspace_mount_hold_valid(token));
    assert(workspace_sync()&&flushes==1&&workspace_mount_hold_valid(token));
    /* File-I/O activity does not invalidate a lifetime pin. */
    foreign=true;assert(workspace_mount_hold_valid(token));foreign=false;
    unsigned notices=hold_notifications;assert(workspace_mount_hold_release(token)&&!workspace_mount_held());assert(hold_notifications==notices+1);
    assert(!workspace_mount_hold_release(token)&&!workspace_mount_hold_valid(token));
    uint64_t next=workspace_mount_hold_acquire();assert(next>token);
    assert(!workspace_mount_hold_release(token)&&workspace_mount_hold_valid(next));
    assert(workspace_mount_hold_release(next)&&workspace_unmount());
    assert(workspace_suspend_ready());
    assert(workspace_mount("37d8c5d0"));token=workspace_mount_hold_acquire();assert(token>next);
    assert(!workspace_mount_hold_valid(next)&&!workspace_mount_hold_release(next));
    /* Fail closed on an unexpected mount identity change, even the same device
     * pointer/UUID reused under a later mount. A mismatched release cannot unpin. */
    mount_generation++;assert(!workspace_mount_hold_valid(token)&&!workspace_mount_hold_release(token));
    assert(workspace_mount_held()&&!workspace_unmount());mount_generation--;
    active=&disks[1];assert(!workspace_mount_hold_valid(token)&&!workspace_mount_hold_release(token));active=disks;
    /* Storage failure must not trap a successfully retired owner forever. The
     * ordinary failed-storage policy still refuses sync/unmount after release. */
    flush_ok=false;assert(!workspace_sync()&&failed&&workspace_mount_hold_valid(token));
    assert(workspace_mount_hold_release(token)&&!workspace_mount_held());
    assert(!workspace_mount_hold_acquire()&&!workspace_unmount());
    reset();assert(workspace_mount("37d8c5d0"));hold_serial=UINT64_MAX;
    assert(!workspace_mount_hold_acquire()&&!workspace_mount_held());
    assert(workspace_unmount());mount_generation=UINT64_MAX;
    assert(!workspace_mount("37d8c5d0")&&!mounted);
    reset();image_busy=true;assert(!workspace_mount("37d8c5d0")&&!mounted&&!enables);
    reset();assert(!workspace_parked_device());workspace_boot("srvros.storage=ram");assert(!active && !enables);
    workspace_boot("srvros.workspace-volume=37d8c5d0 srvros.workspace-volume=37d8c5d0");assert(!active && !enables);
    assert(!workspace_mount("bad") && !workspace_mount("37d8/c5d0"));
    workspace_boot("srvros.workspace-volume=37d8c5d0");assert(active && mounted && enables==1);
    assert(!workspace_mount("37d8c5d0"));
    busy_files=true;assert(!workspace_unmount() && mounted && !flushes);
    busy_files=false;assert(workspace_sync() && flushes==1);
    assert(workspace_unmount() && !active && !mounted && !disks[0].write && disables==1 && !depth);
    reset();count=2;assert(!workspace_mount("37d8c5d0") && !enables && !mounted);
    reset();missing=true;assert(!workspace_mount("37d8c5d0") && !enables && !mounted);
    reset();bad_marker=true;assert(!workspace_mount("37d8c5d0") && !enables && !mounted);
    reset();dirty=true;assert(!workspace_mount("37d8c5d0") && enables==1 && disables==1 && !mounted);
    reset();foreign=true;assert(!workspace_mount("37d8c5d0") && !enables && !depth);
    reset();assert(workspace_mount("37D8-C5D0"));flush_ok=false;
    assert(!workspace_unmount() && active && mounted && !disables);
    flush_ok=true;assert(!workspace_sync());
    reset();assert(workspace_mount("37d8c5d0"));file_sync_ok=false;
    assert(!workspace_sync() && active && mounted && !flushes);
    /* A direct logger's committed data needs a device barrier, not submission
     * of another application's dirty buffers. Public sync/unmount retain it. */
    reset();assert(!workspace_flush_committed() && !flushes && !file_syncs);
    assert(workspace_mount("37d8c5d0"));busy_files=true;file_sync_ok=false;
    assert(workspace_flush_committed() && flushes==1 && !file_syncs && !failed && !depth);
    assert(!workspace_sync() && file_syncs==1 && flushes==1 && failed);
    reset();assert(workspace_mount("37d8c5d0"));
    assert(workspace_flush_committed() && flushes==1 && !file_syncs);
    assert(workspace_sync() && flushes==2 && file_syncs==1);
    assert(workspace_unmount() && flushes==3 && file_syncs==2 && !mounted && !depth);
    reset();assert(workspace_mount("37d8c5d0"));foreign=true;
    assert(!workspace_flush_committed() && !flushes && !file_syncs && !failed && !depth);foreign=false;
    dirty=true;assert(!workspace_flush_committed() && failed && !flushes && !file_syncs && !depth);
    dirty=false;assert(!workspace_flush_committed() && !flushes);
    reset();assert(workspace_mount("37d8c5d0"));flush_ok=false;
    assert(!workspace_flush_committed() && failed && flushes==1 && !file_syncs && !depth);
    flush_ok=true;assert(!workspace_flush_committed() && flushes==1);
    reset();assert(workspace_mount("37d8c5d0"));disks[0].flush=NULL;
    assert(!workspace_flush_committed() && failed && !flushes && !file_syncs && !depth);
    reset();assert(workspace_mount("37d8c5d0"));
    assert(!workspace_parked_device());assert(workspace_unmount());
    assert(workspace_parked_device()==disks);
    disks[0].write=write_stub;assert(!workspace_parked_device());disks[0].write=NULL;
    disks[0].flush=flush_stub;assert(!workspace_parked_device());disks[0].flush=NULL;
    assert(workspace_mount("37d8c5d0")&&!workspace_parked_device());
    struct block_device sibling=disks[0];sibling.backing=disks;sibling.block_count=1;
    uint64_t sibling_claim=block_claim_mount(&sibling);assert(sibling_claim);
    unsigned old_flushes=flushes;
    assert(!workspace_unmount() && mounted && flushes==old_flushes);
    assert(!workspace_scratch_prepare() && !scratch_file && flushes==old_flushes);
    assert(block_claim_release(sibling_claim));
    uint8_t data[4096];memset(data,0x72,sizeof(data));
    reset();assert(!workspace_scratch_prepare()&&!workspace_scratch_cycle(data));
    assert(workspace_mount("37d8c5d0"));extent_ok=false;
    assert(!workspace_scratch_prepare()&&mounted&&!raw_writes&&!scratch.open);
    reset();assert(workspace_mount("37d8c5d0"));scratch_file=true;
    assert(!workspace_scratch_prepare()&&!raw_writes&&mounted);
    reset();assert(workspace_mount("37d8c5d0"));
    assert(workspace_scratch_prepare()&&!mounted&&!disks[0].write&&!disks[0].flush);
    assert(!workspace_mount("37d8c5d0")&&!workspace_scratch_prepare());
    assert(!block_claim_mount(disks) && !block_claim_raw(disks,NULL));
    assert(workspace_scratch_cycle(data)&&raw_writes==1&&!memcmp(data,scratch_data,4096));
    assert(workspace_scratch_end()&&!workspace_scratch_cycle(data));
    assert(block_claim_available(disks,NULL));
    assert(workspace_mount("37d8c5d0")&&invalidations>=3);
    for(unsigned fault=0;fault<4;fault++){
        reset();assert(workspace_mount("37d8c5d0")&&workspace_scratch_prepare());
        if(fault==0)raw_write_ok=false;
        if(fault==1)flush_ok=false;
        if(fault==2)raw_read_ok=false;
        if(fault==3)mismatch=true;
        assert(!workspace_scratch_cycle(data)&&scratch.poisoned&&raw_writes==1);
        assert(!workspace_scratch_cycle(data)&&raw_writes==1);
        assert(!workspace_scratch_end()&&!scratch.open&&!scratch.write&&!scratch.flush);
        assert(!workspace_mount("37d8c5d0")&&!depth&&!disks[0].write);
        assert(!block_claim_mount(disks) && !block_claim_available(disks,NULL));
    }
    reset();assert(workspace_mount("37d8c5d0") && workspace_scratch_prepare());
    disks[0].offline=true;assert(!workspace_scratch_ready() && !workspace_parked_device());
    assert(!workspace_scratch_cycle(data) && !raw_writes && !workspace_scratch_end());
    assert(scratch.poisoned && scratch.claim);
    /* No runtime revival API: flipping this bit here only checks the retained claim. */
    disks[0].offline=false;assert(!block_claim_mount(disks));
    puts("workspace-host: PASS (mount identity/hold/release/stale tokens, UUID/marker/duplicate/dirty guards, I/O owner, busy files, flush failure, unmount/revoke)");
}

#define SRVROS_BLOCK_CLAIM_HOST_TEST
#include "../kernel/src/block_claim.c"
