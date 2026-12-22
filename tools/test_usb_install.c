/* Fault injection for the monitor's USB writer. No files or devices are opened.
 * The two-drive VM test covers real SCSI, GPT and exFAT implementations. */
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#define SRVROS_SELFHOST
#include <srvros/usb_storage.h>
#include <srvros/console.h>

static bool read_blocks(struct block_device *,uint64_t,void *,uint64_t);
static bool write_blocks(struct block_device *,uint64_t,const void *,uint64_t);
static bool flush(struct block_device *);
#include "../kernel/src/drivers/usb_install.inc"

enum fault {
    OK, BUSY, PARTITION, FIXED, WRONG_SIZE, BAD_IMAGE, NONBLANK, DISCONNECT,
    SHORT_READ, WRITE_ERROR, PAYLOAD_FLUSH, FINAL_FLUSH, MISMATCH, CLOSE_ERROR
};
static enum fault fault;
static struct usb_storage storage;
static struct block_device disk, partition;
static bool claimed, opened, verified;
static unsigned flushes;
static uint64_t checked, written, compared;

void console_write(const char *text) { (void)text; }
void console_printf(const char *fmt,...) {
    if (strstr(fmt,"usbwrite: verified")) verified=true;
}
bool block_device_online(struct block_device *d) {
    assert(d==&disk);
    return fault!=DISCONNECT || written==0;
}
struct block_device *block_device_at(uint64_t index) {
    return fault==PARTITION && index==1 ? &partition : NULL;
}
struct block_device *block_parent(struct block_device *d) {
    assert(d==&partition);
    return &disk;
}
uint64_t block_device_size(const struct block_device *d) { return d->block_count*512; }
uint64_t block_claim_raw(struct block_device *d,struct block_device *view) {
    assert(d==&disk && !view && !claimed);
    if (fault==BUSY) return 0;
    claimed=true;
    return 1;
}
void block_forget(struct block_device *d) { assert(d==&disk && claimed); }
bool block_claim_release(uint64_t claim) {
    assert(claim==1 && claimed && !opened);
    claimed=false;
    return true;
}
bool block_gpt_fit512(uint8_t *a,uint8_t *b,uint32_t from,uint32_t to,
                      const struct block_gpt_expected *esp) {
    assert(a[0]==42 && b[0]==42 && from==INSTALL_SECTORS && to==disk.block_count && esp);
    return fault!=BAD_IMAGE;
}

static int64_t start(const char *path) {
    assert(!strcmp(path,install_path) && claimed && !opened);
    opened=true;
    return 5;
}
static int64_t info(uint64_t handle,struct srv_file_stream_stat *st) {
    assert(handle==5 && opened);
    st->size=INSTALL_BYTES;
    return 0;
}
static int64_t source(uint64_t handle,void *data,uint64_t bytes,uint64_t off) {
    assert(handle==5 && opened && off+bytes<=INSTALL_BYTES);
    memset(data,42,bytes);
    return fault==SHORT_READ && off==sizeof install_primary ? bytes-1 : bytes;
}
static int64_t finish(uint64_t handle) {
    assert(handle==5 && opened);
    opened=false;
    return fault==CLOSE_ERROR ? -1 : 0;
}
const struct fs_stream_ops *fs_stream_for(const char *path) {
    static const struct fs_stream_ops ops={.open_read=start,.stat=info,.pread=source,.close=finish};
    assert(!strcmp(path,install_path));
    return &ops;
}
static void bounds(struct block_device *d,uint64_t off,uint64_t n) {
    assert(d==&disk && claimed && opened && n && n<=USB_STORAGE_COMMAND_BYTES);
    assert(!(off%512) && !(n%512) && off+n<=block_device_size(d));
    assert(off+n<=INSTALL_BYTES-sizeof install_backup || off>=block_device_size(d)-sizeof install_backup);
}
static bool read_blocks(struct block_device *d,uint64_t off,void *data,uint64_t n) {
    bounds(d,off,n);
    if (!written) {
        checked+=n;
        memset(data,0,n);
        if (fault==NONBLANK && checked==INSTALL_BYTES) ((uint8_t *)data)[n-1]=1;
    } else {
        assert(flushes==2 && written==INSTALL_BYTES);
        compared+=n;
        memset(data,42,n);
        if (fault==MISMATCH && compared==INSTALL_BYTES) ((uint8_t *)data)[n-1]=0;
    }
    return true;
}
static bool write_blocks(struct block_device *d,uint64_t off,const void *data,uint64_t n) {
    bounds(d,off,n);
    assert(checked==INSTALL_BYTES && *(const uint8_t *)data==42 && !compared);
    bool metadata=off<sizeof install_primary || off>=block_device_size(d)-sizeof install_backup;
    assert(flushes==(unsigned)metadata);
    written+=n;
    return fault!=WRITE_ERROR;
}
static bool flush(struct block_device *d) {
    assert(d==&disk && claimed);
    flushes++;
    return !(fault==PAYLOAD_FLUSH && flushes==1) && !(fault==FINAL_FLUSH && flushes==2);
}
int main(void) {
    for (fault=OK; fault<=CLOSE_ERROR; fault++) {
        disk=(struct block_device){.read=read_blocks,.block_size=512,.block_count=524288,
                                   .private_data=&storage,.name="usb1"};
        storage.removable=fault!=FIXED;
        checked=written=compared=flushes=0;
        verified=false;
        usb_storage_install(&disk,disk.block_count-(fault==WRONG_SIZE));
        assert(!claimed && !opened && !disk.write && !disk.flush);
        assert(verified==(fault==OK));
        if (fault==OK) assert(compared==INSTALL_BYTES);
        if (fault>=BUSY && fault<=NONBLANK) assert(!written);
        if (fault==SHORT_READ) assert(!written);
        if (fault==WRITE_ERROR || fault==DISCONNECT) assert(written==USB_STORAGE_COMMAND_BYTES);
        if (fault==PAYLOAD_FLUSH) assert(written==INSTALL_BYTES-67*512);
        if (fault==FINAL_FLUSH) assert(!compared);
    }
    puts("USB installer admission, flush, disconnect and readback tests passed");
}
