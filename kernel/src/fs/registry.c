#include <srvros/fs_driver.h>
#include <stddef.h>
#include "iso9660.inc"

extern const struct fs_driver exfat_driver, fat12_driver, fat16_driver, fat32_driver, ext2_driver, ext3_driver, ext4_driver;

const struct fs_driver *const fs_drivers[] = {
    &exfat_driver,
    &fat12_driver, &fat16_driver, &fat32_driver,
    &ext2_driver, &ext3_driver, &ext4_driver, &iso_driver,
    NULL
};
