#include <srvros/fs_driver.h>
#include <stddef.h>

extern const struct fs_driver exfat_driver;

const struct fs_driver *const fs_drivers[] = {
    &exfat_driver,
    NULL
};
