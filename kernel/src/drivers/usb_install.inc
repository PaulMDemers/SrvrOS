/* Self-hosting monitor only. No raw writes are exposed to user processes,
 * filesystem mounts or the ordinary block callbacks. The storage owner and
 * exclusive whole-disk claim are held across all three passes. */
#include <srvros/fs_driver.h>

enum { INSTALL_SECTORS=425984, INSTALL_BYTES=INSTALL_SECTORS*512 };
static const char install_path[]="/build/sdk/system/srvros.img";
static const struct block_gpt_expected install_esp={
    {0x28,0x73,0x2a,0xc1,0x1f,0xf8,0xd2,0x11,0xba,0x4b,0x00,0xa0,0xc9,0x3e,0xc9,0x3b},
    2048,423935
};
static uint8_t install_primary[34*512], install_backup[33*512];
static uint8_t install_source[USB_STORAGE_COMMAND_BYTES], install_read[USB_STORAGE_COMMAND_BYTES];

enum install_pass { CHECK_BLANK, WRITE_IMAGE, VERIFY_IMAGE };

/* The stream offset matches the target offset except for the relocated GPT.
 * Both GPT buffers have already been adjusted for the destination size. */
static bool install_region(struct block_device *d, const struct fs_stream_ops *ops,
    uint64_t file, enum install_pass pass, uint64_t off, uint32_t bytes, const uint8_t *metadata) {
    while (bytes) {
        uint32_t n=bytes>sizeof install_read ? sizeof install_read : bytes;
        if (!block_device_online(d)) return false;
        if (pass!=CHECK_BLANK && !metadata &&
            ops->pread(file,install_source,n,off)!=n) return false;
        const uint8_t *expected=metadata ? metadata : install_source;
        if (pass==WRITE_IMAGE) {
            if (!write_blocks(d,off,expected,n)) return false;
        } else {
            if (!read_blocks(d,off,install_read,n)) return false;
            for (unsigned i=0; i<n; i++) {
                if (install_read[i]!=(pass==CHECK_BLANK ? 0 : expected[i])) {
                    console_printf("usbwrite: %s at byte %u\n",
                        pass==CHECK_BLANK ? "nonblank target" : "readback mismatch",off+i);
                    return false;
                }
            }
        }
        off+=n;
        bytes-=n;
        if (metadata) metadata+=n;
    }
    return true;
}

static bool install_image(struct block_device *d, const struct fs_stream_ops *ops, uint64_t file) {
    struct srv_file_stream_stat st;
    uint64_t tail=block_device_size(d)-sizeof install_backup;
    if (ops->stat(file,&st)!=0 || st.size!=INSTALL_BYTES ||
        ops->pread(file,install_primary,sizeof install_primary,0)!=sizeof install_primary ||
        ops->pread(file,install_backup,sizeof install_backup,st.size-sizeof install_backup)!=sizeof install_backup ||
        !block_gpt_fit512(install_primary,install_backup,INSTALL_SECTORS,d->block_count,&install_esp)) {
        console_write("usbwrite: invalid source size or GPT\n");
        return false;
    }
    /* Do not publish any partition metadata until the payload is durable.
     * Unpartitioned space between the original payload and backup is untouched. */
    for (enum install_pass pass=CHECK_BLANK; pass<=VERIFY_IMAGE; pass++) {
        console_printf("usbwrite: %s %s sectors=%u\n",
            pass==CHECK_BLANK ? "checking" : pass==WRITE_IMAGE ? "writing" : "verifying",
            d->name,d->block_count);
        if (!install_region(d,ops,file,pass,sizeof install_primary,
                INSTALL_BYTES-sizeof install_primary-sizeof install_backup,NULL)) return false;
        if (pass==WRITE_IMAGE && !flush(d)) return false;
        if (!install_region(d,ops,file,pass,tail,sizeof install_backup,install_backup) ||
            !install_region(d,ops,file,pass,0,sizeof install_primary,install_primary)) return false;
        if (pass==WRITE_IMAGE && !flush(d)) return false;
    }
    return true;
}

void usb_storage_install(struct block_device *d, uint32_t sectors) {
    if (!d || d->read!=read_blocks || d->backing || d->write || !block_device_online(d) ||
        !d->private_data || !((struct usb_storage *)d->private_data)->removable) {
        console_write("usbwrite: require an online removable USB disk\n");
        return;
    }
    if (d->block_size!=512 || d->block_count!=sectors || sectors<INSTALL_SECTORS) {
        console_write("usbwrite: incorrect geometry or insufficient space\n");
        return;
    }
    for (unsigned i=0; i<BLOCK_MAX_DEVICES; i++) {
        struct block_device *view=block_device_at(i);
        if (view && view!=d && block_parent(view)==d) {
            console_write("usbwrite: refusing partitioned disk\n");
            return;
        }
    }
    uint64_t claim=block_claim_raw(d,NULL);
    if (!claim) {
        console_write("usbwrite: target in use\n");
        return;
    }
    const struct fs_stream_ops *ops=fs_stream_for(install_path);
    int64_t file=ops && ops->open_read && ops->stat && ops->pread && ops->close ?
        ops->open_read(install_path) : -1;
    bool ok=false;
    if (file>0) {
        ok=install_image(d,ops,file);
        if (ops->close(file)!=0) ok=false;
    } else console_write("usbwrite: build /build/sdk/system/srvros.img first\n");
    block_forget(d);
    if (!block_claim_release(claim)) ok=false;
    if (ok) console_printf("usbwrite: verified %s sectors=%u image_bytes=%u\n",
        d->name,d->block_count,(uint64_t)INSTALL_BYTES);
    else console_write("usbwrite: failed, do not boot target\n");
}
