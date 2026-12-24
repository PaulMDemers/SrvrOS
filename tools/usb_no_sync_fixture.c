/* Disposable QEMU monitor only. Exercise the post-probe read-only state.
 * The BOT host fixture separately checks the actual SCSI rejection path. */
#define usb_storage_attach fixture_attach
#include "../kernel/src/drivers/usb_storage.c"
#undef usb_storage_attach

bool usb_storage_attach(struct usb_storage *s,void *ctx,usb_bulk_fn bulk,bool writable) {
    if(!fixture_attach(s,ctx,bulk,writable))return false;
    if(!writable && s->sector_size==512 && s->sectors==983040) {
        s->check_udisk_sync=true;
        s->sync_method=USB_SYNC_UNAVAILABLE;
        console_printf("usb-storage: fixture barrier=unavailable\n");
    }
    return true;
}
