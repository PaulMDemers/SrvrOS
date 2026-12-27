/* Exercise the actual monitor writer with a simulated removable disk.
 * Reject every write outside the inactive slot or one decision sector. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define SRVROS_SELFHOST
#include <srvros/usb_storage.h>
#include <srvros/console.h>

static bool read_blocks(struct block_device *,uint64_t,void *,uint64_t);
static bool write_blocks(struct block_device *,uint64_t,const void *,uint64_t);
static bool flush(struct block_device *);
#include "../kernel/src/drivers/usb_install.inc"
#include "../kernel/src/drivers/usb_developer.inc"

static struct usb_storage storage={.removable=true};
static struct block_device disk={.block_count=DEV_WORK+65536,.block_size=512,
    .private_data=&storage,.read=read_blocks};
static struct block_device work={.block_count=65536-2048,.block_size=512,
    .backing=&disk,.backing_offset=DEV_WORK*512u};
static struct dev_record records[2];
static bool held, opened, busy, bad_gpt, fail_flush, fail_readback;
static unsigned destination, writes, checks, decisions;

void console_write(const char *s) { (void)s; }
void console_printf(const char *s,...) { (void)s; }
bool block_device_online(struct block_device *d) { return d==&disk || d==&work; }
struct block_device *block_device_at(uint64_t n) { (void)n; return NULL; }
struct block_device *block_parent(struct block_device *d) { return d==&work ? &disk : d; }
uint64_t block_device_size(const struct block_device *d) { return d->block_count*512; }
uint64_t block_claim_raw(struct block_device *d,struct block_device *allowed) {
    assert(!held && d==&disk && !allowed);
    held=!busy;
    return held;
}
void block_forget(struct block_device *d) { assert(d==&disk && held); }
bool block_claim_release(uint64_t id) { assert(id==1 && held && !opened);held=false;return true; }
bool block_gpt_fit512(uint8_t *a,uint8_t *b,uint32_t n,uint32_t count,const struct block_gpt_expected *esp) {
    (void)a;(void)b;(void)n;(void)count;(void)esp;
    assert(0); return false;
}
bool block_gpt_verify_pair512(const uint8_t a[34*512],const uint8_t b[33*512],uint64_t n,
                             const struct block_gpt_expected *p,unsigned count) {
    assert(a && b && held);
    if (opened) assert(n==INSTALL_SECTORS && count==1 && p==&install_esp);
    else assert(n==disk.block_count && count==5 && p[4].first==DEV_WORK && p[3].first==DEV_CONTROL);
    return !bad_gpt;
}

static void payload(uint8_t *p,uint64_t off,uint64_t n,uint32_t start) {
    memset(p,0,n);
    if (off) return;
    for (int i=0;i<2;i++,p+=6*512) {
        p[510]=0x55;p[511]=0xaa;p[14]=32;p[16]=2;p[50]=6;
        memcpy(p+28,&start,4);
    }
}
static int64_t start(const char *path) {
    assert(held && !opened && !strcmp(path,install_path));
    opened=true;return 1;
}
static int64_t info(uint64_t file,struct srv_file_stream_stat *st) {
    assert(file==1 && opened);st->size=INSTALL_BYTES;return 0;
}
static int64_t source(uint64_t file,void *data,uint64_t n,uint64_t off) {
    assert(held && opened && file==1 && off+n<=INSTALL_BYTES);
    if (off>=DEV_START(0)*512u && off<DEV_START(1)*512u)
        payload(data,off-DEV_START(0)*512u,n,DEV_START(0));
    return n;
}
static int64_t finish(uint64_t file) { assert(opened && file==1);opened=false;return 0; }
const struct fs_stream_ops *fs_stream_for(const char *path) {
    static const struct fs_stream_ops ops={.open_read=start,.stat=info,.pread=source,.close=finish};
    assert(!strcmp(path,install_path));return &ops;
}

static bool read_blocks(struct block_device *d,uint64_t off,void *data,uint64_t n) {
    assert(held && d==&disk);
    if (off==DEV_CONTROL*512u) {
        assert(n==512 || n==1024);
        memcpy(data,records,n);
    } else if (opened) {
        assert(checks+n<=DEV_LENGTH*512u && off==DEV_START(destination)*512u+checks);
        payload(data,checks,n,DEV_START(destination));
        checks+=n;
        if (fail_readback) ((uint8_t *)data)[0]^=1;
    } else assert(!off || off+n==block_device_size(d));
    return true;
}
static bool write_blocks(struct block_device *d,uint64_t off,const void *data,uint64_t n) {
    assert(held && d==&disk);
    if (off==DEV_CONTROL*512u) {
        assert(n==512 && !opened && writes==checks);
        memcpy(records,data,n); decisions++;
    } else {
        assert(destination && opened && off==DEV_START(destination)*512u+writes);
        assert(n<=USB_STORAGE_COMMAND_BYTES && writes+n<=DEV_LENGTH*512u);
        if (!writes) {
            uint32_t start=DEV_START(destination);
            assert(!memcmp((const uint8_t *)data+28,&start,4));
        }
        writes+=n;
    }
    return true;
}
static bool flush(struct block_device *d) { assert(held && d==&disk);return !fail_flush; }

int main(void) {
    records[0]=(struct dev_record){.magic=DEV_MAGIC,.serial=1234,.generation=1};
    records[0].crc=dev_crc(records);
    records[1]=records[0];
    busy=true;
    assert(!usb_storage_deploy(&work,1234,0,false));busy=false;
    bad_gpt=true;
    assert(!usb_storage_deploy(&work,1234,0,false));bad_gpt=false;
    assert(!usb_storage_deploy(&work,1235,0,false));
    assert(!usb_storage_deploy(&work,1234,1,false));
    assert(!usb_storage_deploy(&work,1234,0,true));
    assert(!writes && !decisions && !held);
    destination=1;
    fail_flush=true;
    assert(!usb_storage_deploy(&work,1234,0,false) && !decisions && !checks);
    writes=0;fail_flush=false;fail_readback=true;
    assert(!usb_storage_deploy(&work,1234,0,false) && !decisions);
    writes=checks=0;fail_readback=false;
    assert(usb_storage_deploy(&work,1234,0,false) && decisions==1 && checks==DEV_LENGTH*512u);
    assert(!usb_storage_deploy(&work,1234,0,false)); /* pending */
    assert(!usb_storage_deploy(&work,1234,1,true)); /* unconsumed */
    records[1]=records[0];
    assert(!usb_storage_deploy(&work,1234,1,false)); /* still a trial */
    assert(usb_storage_deploy(&work,1234,1,true) && records[0].confirmed==1);
    destination=2;writes=checks=0;
    assert(usb_storage_deploy(&work,1234,1,false) && records[0].trial==2);
    assert(records[0].confirmed==1 && !held && !opened && decisions==3);
    puts("developer USB inactive slot, readback and publication guards passed");
}
