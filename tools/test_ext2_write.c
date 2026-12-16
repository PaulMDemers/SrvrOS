/* Writable tests only operate on disposable regular-file images. */
#define main exfat_fixture_main
#include "exfat_host_driver.c"
#undef main
#include <srvros/fs_driver.h>
#include <srvros/mount_snapshot.h>

static const uint8_t payload[]="replacement payload";
static const char *large="/vol/folder/moved file";
static void exercise(struct block_device *d,const struct fs_driver *driver) {
    struct fs_info info;
    assert(fs_statfs("/vol",&info) && info.blocks_available && info.blocks_free==info.blocks_available);
    struct srv_mount_snapshot snap={.version=SRV_MOUNT_SNAPSHOT_VERSION};
    assert(!fs_mount_snapshot(&snap,0,0) && snap.count==2 &&
           snap.entries[1].filesystem==SRV_MOUNT_EXT2 && !snap.entries[1].flags);
    assert(!fs_write_file("/vol/nested/../bad",NULL,0));
    assert(!fs_write_file_owned("/vol/bad",NULL,0,0644,1000,1000));
    assert(!fs_write_file("/vol/nested",NULL,0));
    assert(!fs_delete_directory("/vol/nested") && !fs_delete_directory("/vol"));
    assert(!fs_rename("/vol/data","/vol/hello"));
    assert(!fs_rename("/vol/nested","/vol/tree"));
    bool retry=false;
    assert(!fs_write_file_retryable("/vol/data",payload,info.blocks_free*info.block_size+1,&retry) && retry);
    assert(!writes && !flushes);
    fail_alloc_at=alloc_calls+1;
    assert(!fs_write_file("/vol/new",payload,sizeof payload-1) && fs_is_writable("/vol"));
    fail_alloc_at=0;
    assert(!writes && !flushes);
    assert(fs_create_directory("/vol/folder"));
    assert(fs_write_file("/vol/folder/a",NULL,0));
    assert(fs_rename("/vol/folder/a","/vol/folder/empty"));
    assert(!vfs_lookup("/vol/folder/a"));
    assert(fs_create_directory("/vol/folder/sub"));
    assert(fs_write_file("/vol/folder/sub/New file",payload,sizeof payload-1));
    assert(!fs_delete_directory("/vol/folder/sub"));
    assert(fs_delete_file("/vol/folder/sub/New file"));
    struct fs_info after;
    assert(fs_statfs("/vol",&after) && after.files==info.files+1);
    assert(fs_delete_directory("/vol/folder/sub"));
    assert(fs_statfs("/vol",&after) && after.files==info.files+1);
    assert(fs_write_file("/vol/Hello",payload,sizeof payload-1));
    equal("/vol/nested/link",payload,sizeof payload-1);
    equal("/vol/hello",(const uint8_t *)"lower",5);
    assert(fs_delete_file("/vol/Hello"));
    assert(fs_statfs("/vol",&after) && after.files==info.files);
    equal("/vol/nested/link",payload,sizeof payload-1);
    assert(fs_write_file("/vol/sparse",NULL,0));
    assert(fs_write_file("/vol/data",payload,sizeof payload-1));
    assert(fs_write_file("/vol/nested/empty",payload,sizeof payload-1));
    unsigned n=5*1024*1024+37;
    uint8_t *big=malloc(n);
    assert(big);
    for(unsigned i=0;i<n;i++) big[i]=(i*19+5)&255;
    assert(fs_write_file("/vol/big",big,n));
    assert(fs_rename("/vol/big",large));
    assert(!vfs_lookup("/vol/big"));
    equal(large,big,n);
    char path[256];
    for(unsigned i=0;i<24;i++) {
        snprintf(path,sizeof path,"/vol/folder/%03u-%0180u",i,i);
        assert(fs_write_file(path,NULL,0));
    }
    assert(fs_unmount("/vol"));
    assert(fs_mount_block(driver,"/vol",d,FS_REQUIRE_WRITE));
    equal(large,big,n);
    equal("/vol/sparse",NULL,0);
    equal("/vol/folder/empty",NULL,0);
    equal("/vol/nested/link",payload,sizeof payload-1);
    assert(!vfs_lookup("/vol/folder/sub") && !vfs_lookup("/vol/Hello"));
    assert(fs_write_file("/vol/reuse",big,n));
    assert(fs_delete_file("/vol/reuse"));
    free(big);
}

int main(int argc,char **argv) {
    assert(argc==5);
    fd=open(argv[1],O_RDWR);
    struct stat st;
    assert(fd>=0 && !fstat(fd,&st) && S_ISREG(st.st_mode));
    struct block_device d={.used=true,.name="ext2-test",.block_size=512,.block_count=st.st_size/512,
        .read=block_read,.write=block_write,.flush=flush};
    const struct fs_driver *driver=fs_driver_named("ext2");
    assert(driver && vfs_register_directory("/"));
    uint64_t base=live_bytes;
    d.flush=NULL;
    assert(!fs_mount_block(driver,"/vol",&d,FS_REQUIRE_WRITE));
    d.flush=flush;
    const char *mode=argv[2];
    bool ok=fs_mount_block(driver,"/vol",&d,FS_REQUIRE_WRITE);
    if(!strcmp(mode,"reject")) {
        assert(!ok && !writes && !flushes);
    } else {
        assert(ok && fs_is_writable("/vol") && !writes && !flushes);
        if(!strcmp(mode,"exercise")) exercise(&d,driver);
        else if(!strcmp(mode,"protected")) {
            assert(!fs_write_file("/vol/data",payload,sizeof payload-1));
            assert(!fs_delete_file("/vol/data") && !writes && !flushes);
        } else {
            unsigned at=strtoul(argv[3],NULL,10);
            if(!strcmp(mode,"write")) fail_at=at;
            if(!strcmp(mode,"flush")) fail_flush_at=at;
            if(!strcmp(mode,"cut")) crash_at=at;
            if(!strcmp(mode,"flush-cut")) crash_flush_at=at;
            if(!strcmp(mode,"tear")) tear_at=at;
            const char *op=argv[4];
            bool changed;
            if(!strcmp(op,"mkdir")) changed=fs_create_directory("/vol/new");
            else if(!strcmp(op,"move")) changed=fs_rename("/vol/hello","/vol/nested/moved");
            else if(!strcmp(op,"unlink")) changed=fs_delete_file("/vol/hello");
            else if(!strcmp(op,"create")) changed=fs_write_file("/vol/new",payload,sizeof payload-1);
            else changed=fs_write_file("/vol/hello",payload,sizeof payload-1);
            if(!at) assert(changed);
            else {
                assert(!changed && !fs_is_writable("/vol"));
                assert(!fs_write_file("/vol/new",NULL,0));
                const uint8_t *data;uint64_t size;
                assert(!vfs_read_all(vfs_lookup("/vol/data"),&data,&size));
            }
        }
        assert(fs_unmount("/vol"));
    }
    assert(!io_depth && block_claim_available(&d,NULL) && !vfs_lookup("/vol") && live_bytes==base);
    printf("%u %u\n",writes,flushes);
    close(fd);
}
