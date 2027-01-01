/* Real mount dispatch and VFS with read-only file descriptors. Any attempt
 * to write or flush is observable even on an error path. */
#define main exfat_fixture_main
#include "exfat_host_driver.c"
#undef main
#include <srvros/fs_driver.h>
#include <srvros/vfs_namespace.h>
#include <srvros/mount_snapshot.h>
#include "test_volume_stream.h"

static void retired(struct block_device *d,uint64_t baseline) {
    assert(!vfs_lookup("/vol") && !vfs_lookup("/vol/Hello") && !fs_same_mount("/vol","/vol"));
    assert(!writes && !flushes && !io_depth && live_bytes==baseline && block_claim_available(d,NULL));
}

int main(int argc,char **argv) {
    assert(argc==5);
    const char *type=argv[4];
    bool ext3=!strcmp(type,"ext3"),ext4=!strcmp(type,"ext4");
    fd=open(argv[1],O_RDONLY);
    struct stat st;
    assert(fd>=0 && !fstat(fd,&st) && S_ISREG(st.st_mode));
    struct block_device d={.used=true,.name="ext2-test",.block_size=512,.block_count=st.st_size/512,
        .read=block_read,.write=block_write,.flush=flush};
    const struct fs_driver *driver=fs_driver_named(type);
    assert(driver && driver->removable_writes==(strcmp(type,"iso9660")!=0) && vfs_register_directory("/"));
    bool links=!strcmp(argv[2],"links");
    if(links) {
        assert(vfs_register_directory("/outside"));
        assert(vfs_reserve_nodes(1024)); /* VFS retains slot capacity after unmount. */
    }
    uint64_t base=live_bytes;
    if(!strcmp(type,"iso9660")) {
        assert(!fs_mount_block(driver,"/vol",&d,FS_REQUIRE_WRITE));
        assert(!fs_mount_request(NULL,"/vol",&d));
        if(!strcmp(argv[2],"reject")) {
            assert(!fs_mount_request(type,"/vol",&d));
        } else {
            assert(fs_mount_request(type,"/vol",&d)==driver);
            assert(!fs_is_writable("/vol") && !fs_write_file("/vol/HELLO.TXT",NULL,0));
            struct srv_mount_snapshot mounts;
            assert(!fs_mount_snapshot(&mounts,0,0));
            assert(mounts.entries[1].filesystem==SRV_MOUNT_ISO9660 &&
                   mounts.entries[1].flags==SRV_MOUNT_READONLY);
            struct fs_info info;
            assert(fs_statfs("/vol",&info) && info.block_size==2048 && info.files==3);
            equal("/vol/HELLO.TXT",(const uint8_t *)"hello",5);
            equal("/vol/SUB/EMPTY",NULL,0);
            uint8_t expected[9001];
            for(unsigned i=0;i<sizeof expected;i++) expected[i]=i&255;
            check_range("/vol/SUB/DATA.BIN","/vol/SUB/DATA.BIN",expected,sizeof expected);
            equal("/vol/SUB/DATA.BIN",expected,sizeof expected);
            assert(fs_unmount("/vol"));
        }
        retired(&d,base);close(fd);return 0;
    }
    if(!strcmp(argv[2],"ext4-only")) {
        const struct fs_driver *modern=fs_driver_named("ext4");
        assert(modern && !ext4 && !fs_mount_request(type,"/vol",&d));
        assert(!fs_mount_block(driver,"/vol",&d,FS_REQUIRE_WRITE));
        assert(fs_mount_request(NULL,"/vol",&d)==modern);
        assert(!fs_is_writable("/vol") && fs_unmount("/vol"));
        retired(&d,base);close(fd);return 0;
    }
    if(!strcmp(argv[2],"reject")) {
        assert(!fs_mount_request(NULL,"/vol",&d));
        assert(!fs_mount_request(type,"/vol",&d));
        retired(&d,base);close(fd);return 0;
    }
    assert(fs_probe(&d)==driver);
    assert(!fs_mount_request(ext3?"ext2":"ext3","/vol",&d));
    bool installed_ext4=false;
    if(ext4) {
        assert(!fs_mount_request("ext2","/vol",&d));
        assert(driver->write && driver->rename && driver->replace);
        uint8_t compat;
        assert(pread(fd,&compat,1,1024+92)==1);
        bool writable=compat&4;
        installed_ext4=writable;
        assert(fs_mount_block(driver,"/vol",&d,FS_REQUIRE_WRITE)==writable);
        if(writable) assert(fs_is_writable("/vol") && fs_unmount("/vol"));
        retired(&d,base);
    }
    if(ext3) {
        assert(fs_mount_block(driver,"/vol",&d,FS_REQUIRE_WRITE));
        assert(fs_is_writable("/vol") && fs_unmount("/vol"));
        assert(!fs_mount_block(fs_driver_named("ext2"),"/vol",&d,FS_REQUIRE_WRITE));
        retired(&d,base);
    }
    d.write=NULL;
    assert(!fs_mount_block(driver,"/vol",&d,FS_REQUIRE_WRITE));
    assert(!fs_mount_block(driver,"/vol",&d,FS_AUTHENTICATED));
    assert(!fs_mount_block(driver,"/vol",&d,FS_CLEAN));
    d.write=block_write;
    assert(!fs_mount_block(driver,"/vol",&d,FS_BOOT_IMAGE));
    /* Only an installed ext4 partition may use the selected-root policies. */
    struct block_device partition=d;
    struct block_device parent=d;
    parent.block_count++;
    partition.backing=&parent;
    partition.backing_offset=d.block_size;
    const enum fs_admission roots[]={FS_INSTALLED,FS_INSTALLED_AUTH};
    for(unsigned i=0;i<2;i++) {
        assert(!fs_mount_block(driver,"/fat",&d,roots[i]));
        assert(!fs_mount_block(driver,"/vol",&partition,roots[i]));
        assert(fs_mount_block(driver,"/fat",&partition,roots[i])==installed_ext4);
        if(installed_ext4)assert(fs_is_writable("/fat") && fs_unmount("/fat"));
        assert(!vfs_lookup("/fat") && block_claim_available(&parent,NULL));
    }
    /* Installed ext4 requires both a clean journal and writable transport. */
    assert(fs_mount_block(driver,"/vol",&d,FS_AUTHENTICATED)==installed_ext4);
    if(installed_ext4) assert(fs_is_writable("/vol") && fs_unmount("/vol"));
    retired(&d,base);
    for(unsigned i=1;i<=12;i++) {
        fail_alloc_at=alloc_calls+i;
        assert(!fs_mount_request(NULL,"/vol",&d));
        retired(&d,base);
    }
    fail_alloc_at=0;
    assert(fs_mount_request(NULL,"/vol",&d)==driver && !fs_is_writable("/vol"));
    assert(!fs_mount_request(type,"/alias",&d));
    struct fs_info info;
    assert(fs_statfs("/vol/Hello",&info) && !strcmp(info.filesystem,type));
    assert(info.block_size==strtoul(argv[3],NULL,10) && info.blocks>info.blocks_free &&
           info.blocks_free && !info.blocks_available);
    struct srv_mount_snapshot snap={.version=SRV_MOUNT_SNAPSHOT_VERSION};
    assert(!fs_mount_snapshot(&snap,0,0) && snap.count==2);
    assert(snap.entries[1].filesystem==(ext4?SRV_MOUNT_EXT4:ext3?SRV_MOUNT_EXT3:SRV_MOUNT_EXT2) && snap.entries[1].flags==SRV_MOUNT_READONLY);
    equal("/vol/Hello",(const uint8_t *)"hello",5);
    equal("/vol/hello",(const uint8_t *)"lower",5);
    equal("/vol/nested/link",(const uint8_t *)"hello",5);
    equal("/vol/nested/empty",NULL,0);
    equal("/vol/nested/Long name.txt",(const uint8_t *)"nested",6);
    assert(!vfs_lookup("/vol/HELLO"));
    unsigned n=5*1024*1024+27;
    uint8_t *expected=malloc(n);
    assert(expected);
    for(unsigned i=0;i<n;i++) expected[i]=(i*13+7)&255;
    equal("/vol/data",expected,n);
    check_range("/vol/data","/vol/data",expected,n);
    memset(expected,0,n);expected[n-1]=42;
    equal("/vol/sparse",expected,n);
    check_range("/vol/sparse","/vol/sparse",expected,n);
    if(ext4 && !strcmp(argv[2],"extents")) {
        unsigned block=info.block_size;
        memset(expected,0,17*block);
        for(unsigned k=0;k<17;k+=2) memset(expected+k*block,k+1,block);
        equal("/vol/fragmented",expected,17*block);
        if(block==1024) {
            memset(expected,0,1600*block);
            for(unsigned k=0;k<1600;k+=2) memset(expected+k*block,k%253+1,block);
            equal("/vol/deep",expected,1600*block);
        }
    }
    if(links) {
        equal("/vol/short",(const uint8_t *)"hello",5);
        equal("/vol/long",(const uint8_t *)"hello",5);
        equal("/vol/chain",(const uint8_t *)"hello",5);
        equal("/vol/absolute",(const uint8_t *)"indexed",7);
        equal("/vol/indir/entry",(const uint8_t *)"indexed",7);
        equal("/vol/indir/up",(const uint8_t *)"hello",5);
        equal("/vol/via",(const uint8_t *)"hello",5);
        assert(vfs_lookup("/vol/indir")==vfs_lookup("/vol/index"));
        assert(vfs_lookup("/vol/root")==vfs_lookup("/vol"));
        assert(!strcmp(vfs_link_node("/vol/short")->private_data,"Hello"));
        assert(!strcmp(vfs_link_node("/vol/loose")->private_data,"missing"));
        assert(!vfs_link_node("/vol/Hello"));
        assert(!vfs_lookup("/vol/loop") && !vfs_lookup("/vol/loose"));
        assert(!vfs_lookup("/vol/a") && !vfs_lookup("/vol/notdir"));
        assert(!vfs_lookup("/vol/escape") && !vfs_lookup("/vol/out"));
        assert(!vfs_lookup("/vol/short/entry"));
        char path[SRV_PATH_MAX];
        assert(vfs_namespace_system_resolve("/vol/indir/entry",path,sizeof path));
        assert(!strcmp(path,"/vol/index/entry"));
        assert(!vfs_namespace_nofollow("/vol/indir/up",path,sizeof path));
        assert(!strcmp(path,"/vol/index/up"));
        assert(!vfs_namespace_nofollow("/vol/a",path,sizeof path) && !strcmp(path,"/vol/a"));
        assert(!vfs_namespace_system_resolve("/vol/a",path,sizeof path));
        assert(!vfs_namespace_system_resolve("/vol/escape",path,sizeof path));
        assert(!fs_write_file("/vol/short",NULL,0) && !fs_delete_file("/vol/short"));
        unsigned names=0;
        for(unsigned i=0;i<vfs_count();i++) {
            const struct vfs_node *item=vfs_node_at(i);
            if(!strncmp(item->path,"/vol/index/",11)) names++;
            if(item->type==VFS_NODE_SYMLINK)
                assert(item->immutable && (item->metadata.mode&VFS_MODE_IFMT)==VFS_MODE_IFLNK);
        }
        assert(names==622);
    }
    free(expected);
    const struct vfs_node *node=vfs_lookup("/vol/Hello");
    assert(node && node->immutable && !vfs_update_file_size(node->path,0));
    assert(!vfs_chmod(node->path,0777) && !vfs_chmod("/vol/nested",0777));
    assert(!fs_write_file(node->path,NULL,0) && !fs_delete_file(node->path));
    assert(!fs_create_directory("/vol/new") && !fs_rename(node->path,"/vol/change"));
    d.offline=true;
    const uint8_t *data;uint64_t size;
    assert(!vfs_read_all(node,&data,&size));
    assert(fs_unmount("/vol"));
    if(links) assert(!vfs_link_node("/vol/short") && !vfs_lookup("/vol/short"));
    d.offline=false;
    retired(&d,base);
    assert(fs_mount_request(type,"/vol",&d)==driver && fs_unmount("/vol"));
    retired(&d,base);
    bool eligible=fs_mount_block(driver,"/vol",&d,FS_REQUIRE_WRITE);
    if(eligible) assert(fs_unmount("/vol"));
    retired(&d,base);
    assert(fs_mount_block(driver,"/vol",&d,FS_REMOVABLE));
    assert(fs_is_writable("/vol")==eligible && fs_unmount("/vol"));
    retired(&d,base);
    d.flush=NULL;
    assert(fs_mount_block(driver,"/vol",&d,FS_REMOVABLE));
    assert(!fs_is_writable("/vol") && fs_unmount("/vol"));
    retired(&d,base);close(fd);
}
