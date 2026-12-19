/* Fault injection on disposable regular files using the shared block fixture. */
#define main exfat_fixture_main
#include "exfat_host_driver.c"
#undef main
#include <srvros/fs_driver.h>
#include <srvros/vfs_namespace.h>

static const uint8_t update[]="replacement payload";
static void exercise(struct block_device *d,const struct fs_driver *driver) {
    struct fs_info before,after;
    assert(fs_statfs("/vol",&before) && before.blocks_free==before.blocks_available);
    assert(!fs_create_directory("/vol/NEST"));
    assert(!fs_write_file_owned("/vol/OWNER.TXT",NULL,0,0600,1000,1000));
    assert(!fs_write_file("/vol/bad?.txt",NULL,0));
    uint64_t too_big=before.blocks_free*before.block_size+1;
    uint8_t *oversize=calloc(1,too_big);
    bool retry=false;
    assert(oversize && !fs_write_file_retryable("/vol/DATA.BIN",oversize,too_big,&retry) && retry);
    free(oversize);
    assert(!fs_write_file("/vol/trailing. ",NULL,0));
    assert(vfs_lookup("/vol/data.bin")==vfs_lookup("/vol/DATA.BIN"));
    assert(!fs_write_file("/vol/NEST/LONGFI~1.TXT",NULL,0));
    assert(!fs_write_file("/vol/LOCKED.TXT",NULL,0));
    assert(!fs_delete_file("/vol/LOCKED.TXT"));
    assert(!fs_delete_file("/vol/NEST"));
    assert(!fs_write_file("/vol/NEST/../X",NULL,0));
    assert(!writes && !flushes);
    assert(!fs_delete_directory("/vol/NEST"));
    assert(!fs_delete_directory("/vol"));
    assert(!fs_rename("/vol/LOCKED.TXT","/vol/OTHER"));
    assert(!fs_rename("/vol/NEST","/vol/NEST/sub"));
    assert(!fs_rename("/vol/DATA.BIN","/vol/LOCKED.TXT"));
    assert(!fs_write_file("/vol/\xc0\x80",NULL,0));
    assert(!fs_write_file("/vol/\xed\xa0\x80",NULL,0));
    assert(!writes && !flushes);
    const struct vfs_node *original=vfs_lookup("/vol/DATA.BIN");
    assert(original && !original->immutable);
    assert(fs_write_file("/vol/data.bin",update,sizeof update-1));
    assert(vfs_lookup("/vol/DATA.BIN")==original);
    equal("/vol/DATA.BIN",update,sizeof update-1);
    assert(fs_write_file("/vol/NEST/Long File Name.txt",update,sizeof update-1));
    assert(fs_write_file("/vol/NEST/new.txt",update,sizeof update-1));
    assert(fs_write_file("/vol/ZERO.TXT",update,sizeof update-1));
    assert(fs_write_file("/vol/ZERO.TXT",NULL,0));
    assert(fs_write_file("/vol/DELETE.BIN",update,sizeof update-1));
    assert(fs_delete_file("/vol/DELETE.BIN") && !vfs_lookup("/vol/DELETE.BIN"));
    assert(fs_create_directory("/vol/Straße"));
    assert(!fs_create_directory("/vol/STRASSE"));
    assert(!vfs_lookup("/VOL/STRASSE"));
    assert(fs_write_file("/vol/STRASSE/Σίσυφος ﬃ 𐐀",update,sizeof update-1));
    const char *folded="/vol/strasse/σίσυφοσ FFI 𐐨";
    equal(folded,update,sizeof update-1);
    char canonical[256];
    assert(!vfs_namespace_system_path(folded,canonical,sizeof canonical));
    assert(!strcmp(canonical,"/vol/Straße/Σίσυφος ﬃ 𐐀"));
    assert(!vfs_namespace_rename_destination("/vol/STRASSE/σίσυφοσ FFI 𐐨",
           canonical,sizeof canonical,"/vol/Straße/Σίσυφος ﬃ 𐐀"));
    assert(!strcmp(canonical,"/vol/Straße/σίσυφοσ FFI 𐐨"));
    assert(fs_rename(folded,canonical));
    assert(!strcmp(vfs_lookup(folded)->path,canonical));
    assert(fs_write_file("/vol/Straße/İ",NULL,0));
    assert(vfs_lookup("/vol/STRASSE/i̇") && !vfs_lookup("/vol/STRASSE/i"));
    assert(fs_write_file("/vol/STRASSE/Å",NULL,0));
    assert(!vfs_lookup("/vol/strasse/Å")); /* folding does not normalize */
    assert(fs_write_file("/vol/Take this file.txt",update,sizeof update-1));
    assert(fs_write_file("/vol/NEST/Old destination.txt",(const uint8_t *)"old",3));
    const struct vfs_node *take=vfs_lookup("/vol/Take this file.txt");
    uint64_t id=take->metadata.inode;
    bool published=true;
    assert(!fs_replace_file(take->path,"/vol/locked.txt",&published) && !published);
    assert(!fs_replace_file(take->path,"/vol/missing",&published) && !published);
    assert(!fs_replace_file(take->path,"/vol/TAKE THIS FILE.TXT",&published) && !published);
    assert(fs_replace_file("/vol/TAKE THIS FILE.txt","/vol/nest/OLD DESTINATION.TXT",&published));
    assert(published && !vfs_lookup("/vol/Take this file.txt"));
    assert(vfs_lookup("/vol/NEST/Old destination.txt")==take && take->metadata.inode==id);
    assert(fs_create_directory("/vol/NEST/Empty destination"));
    assert(!fs_rename("/vol/strasse","/vol/nest"));
    assert(!fs_rename("/vol/strasse","/vol/nest/old destination.txt"));
    assert(!fs_rename("/vol/nest","/vol/NEST/Empty destination"));
    assert(fs_rename("/vol/strasse","/vol/NEST/EMPTY DESTINATION"));
    assert(!vfs_lookup("/vol/STRASSE"));
    equal("/vol/nest/empty destination/Σίσυφος ﬃ 𐐀",update,sizeof update-1);
    assert(fs_create_directory("/vol/Project files"));
    assert(fs_create_directory("/vol/Project files/Year 2026"));
    assert(fs_write_file("/vol/Project files/Year 2026/Original copy.txt",update,sizeof update-1));
    const struct vfs_node *moved=vfs_lookup("/vol/Project files/Year 2026/Original copy.txt");
    assert(moved);
    uint64_t inode=moved->metadata.inode;
    assert(fs_rename("/vol/Project files","/vol/NEST/Archive"));
    assert(!vfs_lookup("/vol/Project files"));
    equal("/vol/NEST/Archive/Year 2026/Original copy.txt",update,sizeof update-1);
    assert(fs_rename("/vol/NEST/Archive/Year 2026/Original copy.txt","/vol/Mixed.txt"));
    assert(fs_rename("/vol/Mixed.txt","/vol/mixed.txt"));
    assert(vfs_lookup("/vol/mixed.txt")==moved && moved->metadata.inode==inode);
    assert(fs_delete_directory("/vol/NEST/Archive/Year 2026"));
    assert(fs_rename("/vol/NEST/Archive","/vol/Archive 2026"));
    assert(fs_delete_file("/vol/NEST/Empty File.txt"));
    assert(fs_create_directory("/vol/Temporary directory"));
    assert(fs_delete_directory("/vol/Temporary directory"));
    assert(fs_write_file("/vol/Archive 2026/café 🌎.txt",update,sizeof update-1));
    char path[300]="/vol/Archive 2026/";
    unsigned prefix=strlen(path);
    memset(path+prefix,'a',255);
    path[prefix+255]=0;
    assert(fs_write_file(path,update,sizeof update-1));
    for(int i=0;i<20;i++) {
        char name[96];
        snprintf(name,sizeof name,"/vol/Archive 2026/Weekly report %02d.txt",i);
        assert(fs_write_file(name,update,sizeof update-1));
    }
    assert(fs_write_file("/vol/1234567890123",update,sizeof update-1));
    /* Cross packed FAT12 entry 341 and several sectors in all variants. */
    uint8_t *data=malloc(400123);
    assert(data);
    for(unsigned i=0;i<400123;i++) data[i]=i*37;
    assert(fs_write_file("/vol/BIG.BIN",data,400123));
    assert(fs_statfs("/vol",&after) && after.blocks_free<before.blocks_free);
    assert(fs_unmount("/vol") && fs_mount_block(driver,"/vol",d,FS_REQUIRE_WRITE));
    equal(path,update,sizeof update-1);
    equal("/vol/nest/empty destination/Σίσυφος ﬃ 𐐀",update,sizeof update-1);
    equal("/vol/NEST/old destination.txt",update,sizeof update-1);
    assert(!vfs_lookup("/vol/Take this file.txt"));
    equal("/vol/Archive 2026/café 🌎.txt",update,sizeof update-1);
    equal("/vol/Archive 2026/Weekly report 19.txt",update,sizeof update-1);
    equal("/vol/1234567890123",update,sizeof update-1);
    equal("/vol/mixed.txt",update,sizeof update-1);
    assert(!vfs_lookup("/vol/NEST/Empty File.txt"));

    equal("/vol/BIG.BIN",data,400123);free(data);
    equal("/vol/NEST/new.txt",update,sizeof update-1);
    equal("/vol/NEST/Long File Name.txt",update,sizeof update-1);
    equal("/vol/ZERO.TXT",NULL,0);
    equal("/vol/LOCKED.TXT",(const uint8_t *)"anchor",6);
    assert(!vfs_lookup("/vol/DELETE.BIN"));
    assert(fs_statfs("/vol",&before) && before.blocks_free==after.blocks_free);
    assert(fs_delete_file(path));
    assert(fs_create_directory("/vol/Another parent"));
    assert(fs_rename("/vol/Archive 2026","/vol/Another parent/Archive 2026"));
    assert(fs_unmount("/vol") && fs_mount_block(driver,"/vol",d,FS_REQUIRE_WRITE));
    equal("/vol/Another parent/Archive 2026/Weekly report 19.txt",update,sizeof update-1);
}

int main(int argc,char **argv) {
    assert(argc==5 || argc==6);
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
    if(!strcmp(argv[3],"recover")) {
        assert(admitted && fs_is_writable("/vol") && fs_unmount("/vol"));
        assert(block_claim_available(&d,NULL) && !io_depth);
        close(fd);return 0;
    }
    assert(!writes && !flushes);
    if(!strcmp(argv[3],"reject")) {
        assert(!admitted && block_claim_available(&d,NULL) && !vfs_lookup("/vol"));
        close(fd);return 0;
    }
    assert(admitted && fs_is_writable("/vol"));
    unsigned at=strtoul(argv[4],NULL,10);
    if(!strcmp(argv[3],"exercise")) exercise(&d,driver);
    else if(!strcmp(argv[3],"full")) {
        bool expandable=!strcmp(argv[2],"fat32");
        assert(fs_create_directory("/vol/More directory space")==expandable);
        if(!expandable) {
            assert(!writes && !flushes && fs_is_writable("/vol"));
            assert(!fs_rename("/vol/DATA.BIN","/vol/Not enough slots.txt"));
            assert(!writes && !flushes);
            assert(fs_rename("/vol/data.bin","/vol/OLD.BIN"));
            assert(!vfs_lookup("/vol/DATA.BIN"));
        }
    } else {
        if(!strcmp(argv[3],"write")) fail_at=at;
        if(!strcmp(argv[3],"flush")) fail_flush_at=at;
        if(!strcmp(argv[3],"cut")) crash_at=at;
        if(!strcmp(argv[3],"flush-cut")) crash_flush_at=at;
        bool ok;
        if(argc==6 && !strcmp(argv[5],"overwrite")) {
            bool published=false;
            const struct vfs_node *node=vfs_lookup("/vol/DATA.BIN");
            ok=fs_replace_file("/vol/data.bin","/vol/old.bin",&published);
            assert((vfs_lookup("/vol/OLD.BIN")==node)==published);
            assert((vfs_lookup("/vol/DATA.BIN")==NULL)==published);
            if(ok) assert(published);
        }
        else if(argc==6 && !strcmp(argv[5],"rename")) ok=fs_rename("/vol/DATA.BIN","/vol/Yearly totals.txt");
        else if(argc==6 && !strcmp(argv[5],"mkdir")) ok=fs_create_directory("/vol/Yearly reports");
        else {
            bool retry=true;
            ok=fs_write_file_retryable("/vol/DATA.BIN",update,sizeof update-1,&retry);
            assert(!retry);
        }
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
