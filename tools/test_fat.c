/* Exercise real block claims, mount dispatch, VFS, and both disk families.
 * The mocked block layer exposes a write callback but opens media O_RDONLY. */
#define main exfat_fixture_main
#include "exfat_host_driver.c"
#undef main
#include <srvros/fs_driver.h>
#include <srvros/mount_snapshot.h>
#include "test_volume_stream.h"

static void retired(struct block_device *d,uint64_t baseline) {
    assert(!vfs_lookup("/vol") && !fs_same_mount("/vol","/vol") && live_bytes==baseline);
    assert(!writes && !flushes && !io_depth && block_claim_available(d,NULL));
}

int main(int argc,char **argv) {
    assert(argc==5);
    fd=open(argv[1],O_RDONLY);
    struct stat st;
    assert(fd>=0 && fstat(fd,&st)==0 && S_ISREG(st.st_mode));
    struct block_device d={.used=true,.name="fat-test",.block_size=512,
        .block_count=st.st_size/512,.read=block_read,.write=block_write,.flush=flush};
    const struct fs_driver *driver=fs_driver_named(argv[2]);
    assert(driver && driver->removable_writes==(strcmp(argv[2],"fat16")!=0) && vfs_register_directory("/"));
    uint64_t baseline=live_bytes;
    if(!strcmp(argv[3],"reject")) {
        assert(!fs_mount_request(NULL,"/vol",&d));
        assert(!fs_mount_request(argv[2],"/vol",&d));
        retired(&d,baseline);close(fd);return 0;
    }
    assert(fs_probe(&d)==driver);
    assert(!fs_mount_request(!strcmp(argv[2],"fat12")?"fat32":"fat12","/vol",&d));
    assert(!fs_mount_block(driver,"/vol",&d,FS_AUTHENTICATED));
    assert(!fs_mount_block(driver,"/vol",&d,FS_CLEAN));
    assert(!fs_mount_block(driver,"/vol",&d,FS_BOOT_IMAGE));
    for(unsigned i=1;i<=5;i++) {
        fail_alloc_at=alloc_calls+i;
        assert(!fs_mount_request(NULL,"/vol",&d));
        retired(&d,baseline);
    }
    fail_alloc_at=0;

    int other=open(argv[4],O_RDONLY);
    assert(other>=0 && fstat(other,&st)==0 && S_ISREG(st.st_mode));
    uint8_t *image=malloc(st.st_size);
    assert(image && read(other,image,st.st_size)==st.st_size);close(other);
    assert(fs_mount_image(fs_driver_named("exfat"),"/ex",image,st.st_size));
    equal("/ex/pair/anchor",(const uint8_t *)"existing",8);
    assert(fs_mount_request(NULL,"/vol",&d)==driver && !fs_is_writable("/vol"));
    assert(!fs_mount_request(NULL,"/alias",&d) && !fs_same_mount("/ex","/vol"));
    struct fs_info info;
    assert(fs_statfs("/vol/DATA.BIN",&info) && !strcmp(info.filesystem,argv[2]));
    assert(info.blocks>info.blocks_free && info.blocks_free && !info.blocks_available);
    struct srv_mount_snapshot snapshot={.version=SRV_MOUNT_SNAPSHOT_VERSION};
    assert(!fs_mount_snapshot(&snapshot,0,0) && snapshot.count==3);
    assert(snapshot.entries[1].filesystem==SRV_MOUNT_EXFAT);
    assert(snapshot.entries[2].filesystem==driver->filesystem &&
           snapshot.entries[2].flags==SRV_MOUNT_READONLY);
    uint8_t expected[9001];
    for(unsigned i=0;i<sizeof expected;i++) expected[i]=(uint8_t)(i*17+3);
    equal("/vol/DATA.BIN",expected,sizeof expected);
    check_range("/vol/DATA.BIN","/vol/data.bin",expected,sizeof expected);
    equal("/vol/NEST/Long File Name.txt",(const uint8_t *)"nested",6);
    equal("/vol/NEST/Empty File.txt",NULL,0);
    equal("/vol/nest/LONG FILE NAME.TXT",(const uint8_t *)"nested",6);
    assert(!vfs_lookup("/ex/PAIR/ANCHOR") && !vfs_lookup("/VOL/data.bin"));
    const struct vfs_node *node=vfs_lookup("/vol/DATA.BIN");
    assert(node && node->immutable && (node->metadata.mode&0777)==0444);
    assert(!fs_write_file(node->path,NULL,0) && !fs_delete_file(node->path));
    assert(!fs_create_directory("/vol/new") && !fs_rename(node->path,"/vol/change"));
    assert(!vfs_update_file_size(node->path,0) && node->size==sizeof expected);
    assert(!vfs_set_metadata(node->path,&node->metadata));
    assert(!vfs_chmod(node->path,0777) && (node->metadata.mode&0777)==0444);
    d.offline=true;
    const uint8_t *data;uint64_t n;
    assert(!vfs_read_all(node,&data,&n));
    assert(fs_unmount("/vol"));
    equal("/ex/pair/anchor",(const uint8_t *)"existing",8);
    assert(fs_unmount("/ex"));free(image);
    d.offline=false;
    retired(&d,baseline);
    assert(fs_mount_block(driver,"/vol",&d,FS_REMOVABLE));
    bool writable=driver->removable_writes && strcmp(argv[3],"readonly");
    assert(fs_is_writable("/vol")==writable && fs_unmount("/vol"));
    retired(&d,baseline);
    d.flush=NULL;
    assert(fs_mount_block(driver,"/vol",&d,FS_REMOVABLE));
    assert(!fs_is_writable("/vol") && fs_unmount("/vol"));
    retired(&d,baseline);
    close(fd);
    printf("%s: PASS mixed exFAT, reads, immutable, failure cleanup, snapshot, retirement\n",argv[2]);
}
