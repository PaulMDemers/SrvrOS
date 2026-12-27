/* Build in place of boot.c in the developer ESP only. The ordinary Limine
 * entry stays in boot.c and is our immutable recovery path. */
#define stage3_common original_stage3
#include "boot.c"
#undef stage3_common
#include "calls.h"
#include <srvros/developer_slots.h>
#include <drivers/disk.h>

static unsigned char raw[4096+1024];
static char arguments[2048];

static unsigned select_slot(struct volume *disk,uint32_t *serial) {
    static const uint8_t type[]=DEV_TYPE;
    uint8_t *sector=(uint8_t *)(((uintptr_t)raw+4095)&~(uintptr_t)4095);
    EFI_BLOCK_IO *io=disk->block_io;
    if (!io || disk->sector_size!=512 || io->Media->BlockSize!=512 ||
        io->Media->IoAlign>4096 || io->Media->LastBlock<=DEV_WORK ||
        disk_read_sectors(disk,sector,2,1)!=DISK_SUCCESS ||
        memcmp(sector+384,type,16) ||
        *(uint64_t *)(sector+416)!=DEV_CONTROL || *(uint64_t *)(sector+424)!=DEV_WORK-1 ||
        disk_read_sectors(disk,sector,3,1)!=DISK_SUCCESS ||
        *(uint64_t *)(sector+32)!=DEV_WORK ||
        disk_read_sectors(disk,sector,DEV_WORK,1)!=DISK_SUCCESS ||
        memcmp(sector+3,"EXFAT   ",8)) return 0;
    uint32_t id=*(uint32_t *)(sector+100);
    struct dev_record *r=(struct dev_record *)sector;
    if (disk_read_sectors(disk,sector,DEV_CONTROL,2)!=DISK_SUCCESS ||
        !dev_valid(r,id)) return 0;
    *serial=id;
    unsigned confirmed=r->confirmed,trial=r->trial;
    if (!trial || !dev_valid(r+1,id) || r[1].generation>=r->generation)
        return confirmed;
    /* Consume before transferring control, including for an invalid kernel.
     * Refuse the trial if the receipt cannot be flushed and read back. */
    struct dev_record expected=*r;
    if (EFI_CALL(io->WriteBlocks,io,io->Media->MediaId,DEV_CONTROL+1,512,sector) ||
        EFI_CALL(io->FlushBlocks,io) ||
        disk_read_sectors(disk,sector,DEV_CONTROL+1,1)!=DISK_SUCCESS ||
        !dev_consumed(&expected,r)) return confirmed;
    print("developer: consumed trial\n");
    return trial;
}

noreturn void stage3_common(void) {
    serial=true;
    hash_mismatch_panic=true;
    struct volume *disk=boot_volume;
    if (!disk || disk->pxe || disk->is_optical) original_stage3();
    while (disk->backing_dev) disk=disk->backing_dev;
    uint32_t id=0;
    unsigned slot=select_slot(disk,&id);
    if (!id) original_stage3();
    print("Limine " LIMINE_VERSION " UEFI source build\n");
    init_flush_irqs();
    init_io_apics();
    struct volume *selected=NULL;
    volume_iterate_parts(disk,
        if (_PART->first_sect==DEV_START(slot) && _PART->sect_count==DEV_LENGTH)
            selected=_PART;
    );
    if (!selected || init_config_disk(selected) || !menu_tree || !menu_tree->body)
        panic(false,"Missing developer boot entry");
    boot_volume=selected;
    char *config=menu_tree->body;
    char *args=config_get_value(config,0,"CMDLINE");
    char suffix[]=" srvros.developer-volume=00000000 srvros.slot=0";
    if (!args || strlen(args)+sizeof suffix>sizeof arguments) panic(false,"Bad developer options");
    for (int i=0;i<8;i++) suffix[sizeof(" srvros.developer-volume=")-1+i]="0123456789abcdef"[(id>>(28-i*4))&15];
    suffix[sizeof suffix-2]+=(char)slot;
    strcpy(arguments,args);
    strcpy(arguments+strlen(args),suffix);
    print("developer: slot=%u\n",slot);
    limine_load(config,arguments);
}
