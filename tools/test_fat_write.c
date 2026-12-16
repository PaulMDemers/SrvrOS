/* Fault injection on disposable regular files using the shared block fixture. */
#define main exfat_fixture_main
#include "exfat_host_driver.c"
#undef main
#include <srvros/fs_driver.h>

static const uint8_t update[]="replacement payload";
static void exercise(struct block_device *d,const struct fs_driver *driver) {
    struct fs_info before,after;
    assert(fs_statfs("/vol",&before) && before.blocks_free==before.blocks_available);
    assert(!fs_create_directory("/vol/SUB"));
    assert(!fs_write_file_owned("/vol/OWNER.TXT",NULL,0,0600,1000,1000));
    assert(!fs_write_file("/vol/Mixed.txt",NULL,0));
    uint64_t too_big=before.blocks_free*before.block_size+1;
    uint8_t *oversize=calloc(1,too_big);
    bool retry=false;
    assert(oversize && !fs_write_file_retryable("/vol/DATA.BIN",oversize,too_big,&retry) && retry);
    free(oversize);
    assert(!fs_write_file("/vol/too-long-name.txt",NULL,0));
    assert(!fs_write_file("/vol/data.bin",NULL,0));
    assert(!fs_write_file("/vol/NEST/LONGFI~1.TXT",NULL,0));
    assert(!fs_write_file("/vol/LOCKED.TXT",NULL,0));
    assert(!fs_delete_file("/vol/LOCKED.TXT"));
    assert(!fs_delete_file("/vol/NEST/Long File Name.txt"));
    assert(!fs_write_file("/vol/NEST/../X",NULL,0));
    assert(!writes && !flushes);
    const struct vfs_node *original=vfs_lookup("/vol/DATA.BIN");
    assert(original && !original->immutable);
    assert(fs_write_file("/vol/DATA.BIN",update,sizeof update-1));
    assert(vfs_lookup("/vol/DATA.BIN")==original);
    equal("/vol/DATA.BIN",update,sizeof update-1);
    assert(fs_write_file("/vol/NEST/Long File Name.txt",update,sizeof update-1));
    assert(fs_write_file("/vol/NEST/new.txt",update,sizeof update-1));
    assert(fs_write_file("/vol/ZERO.TXT",update,sizeof update-1));
    assert(fs_write_file("/vol/ZERO.TXT",NULL,0));
    assert(fs_write_file("/vol/DELETE.BIN",update,sizeof update-1));
    assert(fs_delete_file("/vol/DELETE.BIN") && !vfs_lookup("/vol/DELETE.BIN"));
    /* Cross packed FAT12 entry 341 and several sectors in all variants. */
    uint8_t *data=malloc(400123);
    assert(data);
    for(unsigned i=0;i<400123;i++) data[i]=i*37;
    assert(fs_write_file("/vol/BIG.BIN",data,400123));
    assert(fs_statfs("/vol",&after) && after.blocks_free<before.blocks_free);
    assert(fs_unmount("/vol") && fs_mount_block(driver,"/vol",d,FS_REQUIRE_WRITE));
    equal("/vol/BIG.BIN",data,400123);free(data);
    equal("/vol/NEST/new.txt",update,sizeof update-1);
    equal("/vol/NEST/Long File Name.txt",update,sizeof update-1);
    equal("/vol/ZERO.TXT",NULL,0);
    equal("/vol/LOCKED.TXT",(const uint8_t *)"anchor",6);
    assert(!vfs_lookup("/vol/DELETE.BIN"));
    assert(fs_statfs("/vol",&before) && before.blocks_free==after.blocks_free);
}

int main(int argc,char **argv) {
    assert(argc==5);
    fd=open(argv[1],O_RDWR);
    struct stat st;
    assert(fd>=0 && fstat(fd,&st)==0 && S_ISREG(st.st_mode));
    struct block_device d={.used=true,.name="test",.block_size=512,.block_count=st.st_size/512,
        .read=block_read,.write=block_write};
    const struct fs_driver *driver=fs_driver_named(argv[2]);
    assert(driver && vfs_register_directory("/"));
    assert(!fs_mount_block(driver,"/vol",&d,FS_REQUIRE_WRITE));
    d.flush=flush;
    bool admitted=fs_mount_block(driver,"/vol",&d,FS_REQUIRE_WRITE);
    assert(!writes && !flushes);
    if(!strcmp(argv[3],"reject")) {
        assert(!admitted && block_claim_available(&d,NULL) && !vfs_lookup("/vol"));
        close(fd);return 0;
    }
    assert(admitted && fs_is_writable("/vol"));
    unsigned at=strtoul(argv[4],NULL,10);
    if(!strcmp(argv[3],"exercise")) exercise(&d,driver);
    else {
        if(!strcmp(argv[3],"write")) fail_at=at;
        if(!strcmp(argv[3],"flush")) fail_flush_at=at;
        if(!strcmp(argv[3],"cut")) crash_at=at;
        if(!strcmp(argv[3],"flush-cut")) crash_flush_at=at;
        bool retry=true;
        bool ok=fs_write_file_retryable("/vol/DATA.BIN",update,sizeof update-1,&retry);
        assert(!retry);
        if(at) {
            assert(!ok && !fs_is_writable("/vol"));
            unsigned w=writes,f=flushes;
            assert(!fs_write_file("/vol/NEXT.TXT",NULL,0) && !fs_delete_file("/vol/DATA.BIN"));
            assert(writes==w && flushes==f);
        } else assert(ok);
    }
    assert(fs_unmount("/vol") && block_claim_available(&d,NULL) && !io_depth);
    close(fd);
    printf("%u %u\n",writes,flushes);
}
