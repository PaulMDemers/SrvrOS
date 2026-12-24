#ifndef SRVROS_MOUNT_SNAPSHOT_H
#define SRVROS_MOUNT_SNAPSHOT_H

#include <stdint.h>
#include <srvros/path_limits.h>

/* V3 extends the array only. Reserve room for the system, workspace
 * and eight removable volumes alongside the four installed projections. */
#define SRV_MOUNT_SNAPSHOT_VERSION 3u
#define SRV_MOUNT_SNAPSHOT_V1_MAX 9u
#define SRV_MOUNT_SNAPSHOT_V2_MAX 11u
#define SRV_MOUNT_VOLUME_MAX 10u
#define SRV_MOUNT_SNAPSHOT_MAX (1u + SRV_MOUNT_VOLUME_MAX + 4u)
#define SRV_MOUNT_VFS 1u
#define SRV_MOUNT_EXFAT 2u
#define SRV_MOUNT_FAT12 3u
#define SRV_MOUNT_FAT16 4u
#define SRV_MOUNT_FAT32 5u
#define SRV_MOUNT_EXT2 6u
#define SRV_MOUNT_EXT3 7u
#define SRV_MOUNT_EXT4 8u
#define SRV_MOUNT_ISO9660 9u
#define SRV_MOUNT_READONLY 1u
#define SRV_MOUNT_PROJECTION 2u

struct srv_mount_entry {
    uint32_t filesystem;
    uint32_t flags;
    char mount_path[SRV_PATH_MAX];
    char root_path[8]; /* Backing-relative root of an installed projection. */
    char source[32];  /* Opaque native backing label. */
};

struct srv_mount_snapshot {
    uint32_t version;
    uint32_t count;
    struct srv_mount_entry entries[SRV_MOUNT_SNAPSHOT_MAX];
};

#endif
